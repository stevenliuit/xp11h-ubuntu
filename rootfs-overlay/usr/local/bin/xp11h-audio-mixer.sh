#!/bin/sh
# XP11H: route the MT6358 codec to the loudspeaker path.
#
# The MT6358 codec is inside the PMIC; its "smart PA" variant (an external
# Richtek RT5509 on i2c6 0x34, driven over the aud_smartpa I2S pins) is not
# supported by the mainline codec driver, so this script prepares what the
# mainline path can do:
#
#   - AFE routing: DL1 -> ADDA (the playback path of the mt6771-mt6358 card)
#   - codec muxes: DACL/DACR -> the loudspeaker amplifier pins
#   - the card's "Speaker" pin switch on (otherwise the DAPM route stays idle)
#
# The tools are the small ioctl-only helpers from tools/device/ (ctlenum,
# ctlroute, ctlset); they are built for aarch64 and installed in
# /usr/local/bin.
set -u

for i in $(seq 1 40); do [ -e /dev/snd/controlC0 ] && break; sleep 0.25; done
[ -e /dev/snd/controlC0 ] || exit 0

# AFE: playback through DL1 into the codec's ADDA, capture back through UL1.
for c in "ADDA_DL_CH1 DL1_CH1" "ADDA_DL_CH2 DL1_CH2" "ADDA_DL_CH2 DL1_CH1" \
         "PCM_1_PB_CH4 DL1_CH1" "UL1_CH1 ADDA_UL_CH1" "UL1_CH2 ADDA_UL_CH2"; do
	/usr/local/bin/ctlset /dev/snd/controlC0 SET "$c" 1 >/dev/null 2>&1
done

# Codec: the DAC feeds the loudspeaker amplifier pins.
ctlenum() { /usr/local/bin/ctlenum "$@"; }
ctlenum /dev/snd/controlC0 SET "DAC In Mux" "Normal Path" >/dev/null 2>&1
ctlenum /dev/snd/controlC0 SET "HPL Mux" "LoudSPK Playback" >/dev/null 2>&1
ctlenum /dev/snd/controlC0 SET "HPR Mux" "LoudSPK Playback" >/dev/null 2>&1

# The card's pin switch has to be toggled: writing "on" to a switch that
# already reads "on" is a no-op and the analogue stage stays down.
/usr/local/bin/ctlset /dev/snd/controlC0 SET "Speaker Switch" 0 >/dev/null 2>&1
/usr/local/bin/ctlset /dev/snd/controlC0 SET "Speaker Switch" 1 >/dev/null 2>&1

# Capture: the analog microphone (AIN0) through the preamplifier.
ctlenum /dev/snd/controlC0 SET "Mic Type Mux" "ACC" >/dev/null 2>&1
ctlenum /dev/snd/controlC0 SET "ADC L Mux" "Left Preamplifier" >/dev/null 2>&1
ctlenum /dev/snd/controlC0 SET "ADC R Mux" "Right Preamplifier" >/dev/null 2>&1
ctlenum /dev/snd/controlC0 SET "PGA L Mux" "AIN0" >/dev/null 2>&1
ctlenum /dev/snd/controlC0 SET "PGA R Mux" "AIN0" >/dev/null 2>&1

exit 0
