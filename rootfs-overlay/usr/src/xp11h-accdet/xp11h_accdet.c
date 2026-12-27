// SPDX-License-Identifier: GPL-2.0
/*
 * XP11H (Seewo) MT6358 ACCDET jack detection driver.
 *
 * The MT6358 PMIC contains the ACCDET block that measures the impedance on
 * the headset mic line and publishes the result in ACCDET_STATE_RG[7:6]
 * (MEM_IN A/B):
 *
 *   AB = 00 : 3-pole headphone (no microphone)
 *   AB = 01 : 4-pole headset (with microphone)
 *   AB = 11 : nothing plugged
 *
 * Register layout, init sequence and thresholds follow MediaTek's MT6358
 * accdet driver (drivers/misc/mediatek/accdet/mt6358) and the XP11H stock DT
 * (headset-mode-setting = <0x500 0x500 0x1 0x1f0 0x8 0x8 0x20 0x44>,
 * accdet-mic-vol = 6, accdet-mic-mode = 1, eint level low).
 *
 * The block is kept running and its state register is sampled periodically
 * with software debounce.  Plug/unplug and cable type are reported through
 * an input device (EV_SW SW_HEADPHONE_INSERT / SW_MICROPHONE_INSERT) and the
 * current state is exported as /sys/.../input/inputN/jack_state
 * ("none", "headphone" or "headset") for the userspace audio router.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/workqueue.h>
#include <linux/input.h>
#include <linux/regmap.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/sysfs.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/mfd/mt6358/core.h>

/* PMIC top / analog registers */
#define AUD_TOP_RST_CON0	0x2220
#define AUD_TOP_INT_STATUS0	0x2234
#define AUDENC_ANA_CON6		0x2394
#define AUDENC_ANA_CON10	0x239c
#define AUDENC_ANA_CON11	0x239e

/* ACCDET registers (MT6358, base 0x2508) */
#define ACCDET_CTRL		0x250a
#define ACCDET_STATE_SWCTRL	0x250c
#define ACCDET_PWM_WIDTH	0x250e
#define ACCDET_PWM_THRESH	0x2510
#define ACCDET_EN_DELAY_NUM	0x2512
#define ACCDET_DEBOUNCE0	0x2514
#define ACCDET_DEBOUNCE1	0x2516
#define ACCDET_DEBOUNCE3	0x251a
#define ACCDET_DEBOUNCE4	0x251c
#define ACCDET_IRQ_STS		0x2520
#define ACCDET_STATE_RG		0x2524
#define ACCDET_HW_MODE_DFF	0x2538

#define ACCDET_ENABLE_B0	(1 << 0)
#define ACCDET_SEQ_INIT_EN_B1	(1 << 1)
#define ACCDET_PWM_EN		0x07
#define ACCDET_PWM_IDLE		(0x07 << 8)
#define ACCDET_IRQ_B0		(1 << 0)
#define ACCDET_IRQ_CLR_B8	(1 << 8)
#define ACCDET_HWMODE_SEL	(1 << 2)
#define ACCDET_FAST_DISCHARGE	(1 << 4)
#define ACCDET_STATE_MEM_IN_OFFSET 6
#define ACCDET_STATE_AB_MASK	0x3
#define RG_ACCDET_RST_B1	(1 << 1)
#define RG_INT_STATUS_ACCDET_B5	(1 << 5)
#define RG_ACCDET_MODE_ANA11_MODE1 0x0807
#define RG_AUD_MICBIAS1_LOWP_EN	(1 << 2)
#define RG_AUDSPARE_FSTDSCHRG_IMPR_EN	(1 << 5)
#define RG_AUDSPARE_FSTDSCHRG_ANALOG_DIR_EN (1 << 6)

enum {
	JACK_NONE = 0,
	JACK_HEADPHONE = 1,	/* 3-pole, no mic */
	JACK_HEADSET = 2,	/* 4-pole, with mic */
	JACK_INVALID = -1,
};

static unsigned int poll_ms = 100;
static unsigned int debounce_ms = 600;
module_param(poll_ms, uint, 0444);
module_param(debounce_ms, uint, 0444);
MODULE_PARM_DESC(poll_ms, "ACCDET polling interval in ms (default 100)");
MODULE_PARM_DESC(debounce_ms, "stable time before reporting a jack change in ms (default 600)");

static struct regmap *accdet_regmap;
static struct delayed_work accdet_poll_work;
static struct input_dev *accdet_input;
static int jack_state = JACK_NONE;	/* committed state */
static int jack_pending = JACK_INVALID;
static int jack_pending_count;
static unsigned int last_state_rg;
static bool sysfs_added;

static unsigned int accdet_rd(unsigned int reg)
{
	unsigned int v = 0;

	regmap_read(accdet_regmap, reg, &v);
	return v;
}

static void accdet_wr(unsigned int reg, unsigned int val)
{
	regmap_write(accdet_regmap, reg, val);
}

static const char *jack_state_str(int state)
{
	switch (state) {
	case JACK_HEADPHONE:
		return "headphone";
	case JACK_HEADSET:
		return "headset";
	default:
		return "none";
	}
}

static void accdet_report(int state)
{
	if (!accdet_input)
		return;

	/* Order matters: a 4-pole headset implies headphone present too. */
	input_report_switch(accdet_input, SW_HEADPHONE_INSERT,
			    state == JACK_HEADPHONE || state == JACK_HEADSET);
	input_report_switch(accdet_input, SW_MICROPHONE_INSERT,
			    state == JACK_HEADSET);
	input_sync(accdet_input);
	pr_info("xp11h-accdet: jack %s (STATE_RG=0x%x)\n",
		jack_state_str(state), last_state_rg);
}

static void accdet_init_hw(void)
{
	/* Reset the ACCDET unit (read-modify-write to keep other audio bits). */
	accdet_wr(AUD_TOP_RST_CON0, accdet_rd(AUD_TOP_RST_CON0) | RG_ACCDET_RST_B1);
	accdet_wr(AUD_TOP_RST_CON0, accdet_rd(AUD_TOP_RST_CON0) & ~RG_ACCDET_RST_B1);

	/* PWM: pwm_width=0x500, pwm_thresh=0x500, fall_delay=1, rise_delay=0x1f0 */
	accdet_wr(ACCDET_PWM_WIDTH, 0x500 - 1);
	accdet_wr(ACCDET_PWM_THRESH, 0x500 - 1);
	accdet_wr(ACCDET_EN_DELAY_NUM, (0x1 << 15) | 0x1f0);

	/* mic bias: accdet-mic-vol = 6 */
	accdet_wr(AUDENC_ANA_CON10, accdet_rd(AUDENC_ANA_CON10) |
		  (6 << 4) | RG_AUD_MICBIAS1_LOWP_EN);

	/* mic mode 1 (ACC mode): accdet-mic-mode = 1 */
	accdet_wr(AUDENC_ANA_CON11, accdet_rd(AUDENC_ANA_CON11) |
		  RG_ACCDET_MODE_ANA11_MODE1);

	/* analog fast discharge, eint level low: headset-eint-level-pol = 8 */
	accdet_wr(AUDENC_ANA_CON6, accdet_rd(AUDENC_ANA_CON6) |
		  RG_AUDSPARE_FSTDSCHRG_IMPR_EN |
		  RG_AUDSPARE_FSTDSCHRG_ANALOG_DIR_EN);

	/* software mode, fast discharge */
	accdet_wr(ACCDET_HW_MODE_DFF,
		  (accdet_rd(ACCDET_HW_MODE_DFF) & ~ACCDET_HWMODE_SEL) |
		  ACCDET_FAST_DISCHARGE);

	/* pulse the sequence init bit */
	accdet_wr(ACCDET_CTRL, accdet_rd(ACCDET_CTRL) | ACCDET_SEQ_INIT_EN_B1);
	mdelay(2);
	accdet_wr(ACCDET_CTRL, accdet_rd(ACCDET_CTRL) & ~ACCDET_SEQ_INIT_EN_B1);
	mdelay(1);

	/* debounce: debounce0=0x8, debounce1=0x8, debounce3=0x20, auxadc=0x44 */
	accdet_wr(ACCDET_DEBOUNCE0, 0x8);
	accdet_wr(ACCDET_DEBOUNCE1, 0x8);
	accdet_wr(ACCDET_DEBOUNCE3, 0x20);
	accdet_wr(ACCDET_DEBOUNCE4, 0x44);

	/* enable PWM and the ACCDET unit */
	accdet_wr(ACCDET_STATE_SWCTRL, accdet_rd(ACCDET_STATE_SWCTRL) | ACCDET_PWM_IDLE);
	accdet_wr(ACCDET_STATE_SWCTRL, accdet_rd(ACCDET_STATE_SWCTRL) | ACCDET_PWM_EN);
	accdet_wr(ACCDET_CTRL, accdet_rd(ACCDET_CTRL) | ACCDET_ENABLE_B0);
	mdelay(5);

	pr_info("xp11h-accdet: hw initialised, CTRL=0x%x SWCTRL=0x%x STATE_RG=0x%x\n",
		accdet_rd(ACCDET_CTRL), accdet_rd(ACCDET_STATE_SWCTRL),
		accdet_rd(ACCDET_STATE_RG));
}

static void accdet_clear_irq(void)
{
	unsigned int sts = accdet_rd(ACCDET_IRQ_STS);

	if (!(sts & ACCDET_IRQ_B0))
		return;
	accdet_wr(ACCDET_IRQ_STS, sts | ACCDET_IRQ_CLR_B8);
	usleep_range(200, 300);
	accdet_wr(ACCDET_IRQ_STS, accdet_rd(ACCDET_IRQ_STS) & ~ACCDET_IRQ_CLR_B8);
	accdet_wr(AUD_TOP_INT_STATUS0, accdet_rd(AUD_TOP_INT_STATUS0) |
		  RG_INT_STATUS_ACCDET_B5);
}

static int accdet_ab_to_state(unsigned int ab)
{
	switch (ab) {
	case 0:
		return JACK_HEADPHONE;
	case 1:
		return JACK_HEADSET;
	case 3:
		return JACK_NONE;
	default:
		return JACK_INVALID;
	}
}

static void accdet_commit(int state)
{
	if (state == jack_state)
		return;
	jack_state = state;
	accdet_report(state);
}

static void accdet_poll(struct work_struct *work)
{
	unsigned int v = accdet_rd(ACCDET_STATE_RG);
	unsigned int ab = (v >> ACCDET_STATE_MEM_IN_OFFSET) & ACCDET_STATE_AB_MASK;
	unsigned int need;
	int cand;

	last_state_rg = v;
	accdet_clear_irq();

	cand = accdet_ab_to_state(ab);
	if (cand == JACK_INVALID) {
		/* AB = 10 is transient; wait for a valid state. */
		jack_pending = JACK_INVALID;
		jack_pending_count = 0;
	} else if (cand != jack_pending) {
		jack_pending = cand;
		jack_pending_count = 1;
	} else if (jack_pending_count < 1000) {
		jack_pending_count++;
	}

	need = DIV_ROUND_UP(debounce_ms, poll_ms);
	if (need < 1)
		need = 1;
	if (jack_pending != JACK_INVALID && jack_pending_count >= need &&
	    jack_pending != jack_state) {
		pr_info("xp11h-accdet: STATE_RG=0x%x AB=%u stable -> %s\n",
			v, ab, jack_state_str(jack_pending));
		accdet_commit(jack_pending);
	}

	schedule_delayed_work(&accdet_poll_work, msecs_to_jiffies(poll_ms));
}

static ssize_t jack_state_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%s\n", jack_state_str(READ_ONCE(jack_state)));
}
static DEVICE_ATTR_RO(jack_state);

static ssize_t headphone_show(struct device *dev,
			      struct device_attribute *attr, char *buf)
{
	int s = READ_ONCE(jack_state);

	return sysfs_emit(buf, "%d\n", s == JACK_HEADPHONE || s == JACK_HEADSET);
}
static DEVICE_ATTR_RO(headphone);

static ssize_t headset_mic_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(jack_state) == JACK_HEADSET);
}
static DEVICE_ATTR_RO(headset_mic);

static struct attribute *accdet_attrs[] = {
	&dev_attr_jack_state.attr,
	&dev_attr_headphone.attr,
	&dev_attr_headset_mic.attr,
	NULL,
};
static const struct attribute_group accdet_attr_group = {
	.attrs = accdet_attrs,
};

static int __init xp11h_accdet_init(void)
{
	struct device_node *np;
	struct platform_device *pdev;
	struct mt6397_chip *chip;
	unsigned int v;
	int ret;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6358");
	if (!np) {
		pr_err("xp11h-accdet: no mt6358 DT node\n");
		return -ENODEV;
	}
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev) {
		pr_err("xp11h-accdet: no mt6358 platform device\n");
		return -ENODEV;
	}
	chip = dev_get_drvdata(&pdev->dev);
	if (!chip || !chip->regmap) {
		pr_err("xp11h-accdet: mt6358 chip data not ready\n");
		return -ENODEV;
	}
	accdet_regmap = chip->regmap;

	accdet_input = input_allocate_device();
	if (!accdet_input)
		return -ENOMEM;
	accdet_input->name = "xp11h-accdet";
	accdet_input->phys = "xp11h-accdet/input0";
	accdet_input->id.bustype = BUS_HOST;
	input_set_capability(accdet_input, EV_SW, SW_HEADPHONE_INSERT);
	input_set_capability(accdet_input, EV_SW, SW_MICROPHONE_INSERT);
	ret = input_register_device(accdet_input);
	if (ret) {
		dev_err(&accdet_input->dev, "input_register_device failed: %d\n", ret);
		input_free_device(accdet_input);
		accdet_input = NULL;
		return ret;
	}
	ret = sysfs_create_group(&accdet_input->dev.kobj, &accdet_attr_group);
	if (ret)
		pr_warn("xp11h-accdet: sysfs_create_group failed: %d\n", ret);
	else
		sysfs_added = true;

	accdet_init_hw();

	/* Seed the initial state right away (no debounce needed at probe). */
	v = accdet_rd(ACCDET_STATE_RG);
	last_state_rg = v;
	jack_state = accdet_ab_to_state((v >> ACCDET_STATE_MEM_IN_OFFSET) &
					ACCDET_STATE_AB_MASK);
	if (jack_state == JACK_INVALID)
		jack_state = JACK_NONE;
	jack_pending = jack_state;
	jack_pending_count = 0;
	accdet_report(jack_state);
	pr_info("xp11h-accdet: loaded, initial jack=%s (STATE_RG=0x%x), poll=%ums debounce=%ums\n",
		jack_state_str(jack_state), v, poll_ms, debounce_ms);

	INIT_DELAYED_WORK(&accdet_poll_work, accdet_poll);
	schedule_delayed_work(&accdet_poll_work, msecs_to_jiffies(poll_ms));
	return 0;
}

static void __exit xp11h_accdet_exit(void)
{
	cancel_delayed_work_sync(&accdet_poll_work);
	if (sysfs_added)
		sysfs_remove_group(&accdet_input->dev.kobj, &accdet_attr_group);
	if (accdet_input)
		input_unregister_device(accdet_input);
	/* leave the analog block enabled; ACCDET is re-initialised on next load */
}

module_init(xp11h_accdet_init);
module_exit(xp11h_accdet_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("XP11H MT6358 ACCDET jack detection driver");
