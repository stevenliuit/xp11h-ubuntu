# Seewo XP11H (MT6771 / MT8788) — порт mainline-ядра

> 中文版本。本篇记录把 `t1100-ubuntu` 的 mainline 6.12 移植到 **希沃 XP11（XP11H）学习平板** 的硬件依据、内核改动、构建方法和尚未上机验证的部分。

## 1. 目标设备

| 项目 | 值 |
|---|---|
| 机型 | `ro.product.model=XP11`，`ro.product.device=tb8788p1_64_bsp`，`ro.product.brand=seewo` |
| SoC | MediaTek MT6771 / MT8788（与 T1100 同 SoC 平台，12 nm，Mali-G72 MP3） |
| 内存 | 8 GiB LPDDR4X（Android `MemTotal: 8037516 kB`；stock live DT `memory reg = <0 0x40000000 2 0>`，实际由 LK 重写） |
| 出厂系统 | Android 10 GSI（LineageOS 17.1），内核 `4.4.146`，`androidboot.dtbo_idx=0` |
| 序列号（测试机） | `HRXP11H001025823200823` |
| 连接方式 | adb + root（`su -c`） |

依据文件（均为本机实测，不是猜的）：

- `work/stock/xp11h-orig-dtbo.img` 第 0 项反编译：`work/dts/xp11h-orig-dtbo-0.dts`
- stock Android 运行中的合并设备树：`work/dts/seewo-xp11h-live.dts`（`/proc/device-tree`）
- stock 内核 ELF（带 kallsyms）：`~/seewo/xp/xp11h-kernel.elf`，符号表 `xp11h.nm`
- expdb/LK 日志：`work/expdb2.out`、`work/lkctx.out`
- 模拟执行 stock LCM 驱动得到的初始化序列：`work/lcm_init_table.txt`、`work/lcm_pairs.txt`

## 2. 与 Fplus T1100 的关键差异

| 部件 | T1100 | Seewo XP11H |
|---|---|---|
| 面板 | BOE TV110XUM-LB2（1600×2176），经 ITE IT6112 桥接（i2c3 0x56/0x5e） | **直连 MIPI-DSI0** 的 10.1" 1200×1920 HX8279D（Himax DDIC，chip id 0x8279） |
| LCM 驱动名 | 厂商桥接驱动 | stock 选中 `fx_hx8279_qunchuang_wuxga_101`（preloader bootarg 里的 `pf123_xy_hx8279d_auo_wuxga_ips_101` 被 LK 覆盖） |
| 面板 GPIO | DVDD 55、RST 45、STBY 44、EXT_PWR 175、BL_EN 56 | `gpio_lcm_pwr_en` **158**、`gpio_lcm_pwr` **169**、`gpio_lcm_rst` **45**、TE 44；无 BL_EN 属性 |
| 背光 | DISP_PWM + GPIO56 使能 | **DISP_PWM 通道 0**（`pwm0` @0x1100e000），`led_mode=5`，`pwm_config=<0 1 0 0 0>`，未发现独立使能 GPIO |
| 触控 | Himax HX83102E @ i2c0 0x48，RST 158，AVDD 开关 163 | **Goodix GT9110**（vendor 驱动 `gt9xx`，配置串 `GT9110P_*`）@ **i2c0 0x5d**，EINT **GPIO1**，RST **GPIO2**，`vtouch-supply = MT6358 VLDO28`（2.8 V），无 AVDD 开关 GPIO |
| 副 PMIC | MT6370 @ i2c5 0x34，IRQ GPIO10 | 同样是 **MT6370 @ i2c5 0x34，IRQ GPIO10**，带 DSV（`vpos`/`vneg`） |
| PMIC 中断 | GPIO182 | GPIO182（live DT `pmic_irq: interrupts = <0xb6 4 0xbe 0>`） |
| i2c3 | IT6112 + IT66121 HDMI | **NFC @ 0x08**（没有 IT6112） |
| i2c1 | ICM-42607 @0x68 + STK3338 @0x57 | sensors：alsps @0x49、gsensor @0x68、gyro @0x69、msensor @0x30（暂未接驱动） |
| i2c6 | SGM41513 充电 IC | slave_charger @0x4b + speaker_amp @0x34 |
| 电池 | 双电芯 8 Ah | 暂未移植（stock 电池曲线与 T1100 不同） |
| Wi-Fi/BT/音频/相机 | 已移植 | 未开始（CONSYS/MT6631 与音频 machine driver 未在本板验证） |

> 注意：`xp11h-orig-dtbo-0.dts` 里同时含有 `es,es6311...`、`lcm@0`、`ite166121_hdmi@0` 等节点，那是通用 ODM DTBO 模板；真正生效的 LCM 由 stock LK 读 chip id 后选为 `fx_hx8279_qunchuang_wuxga_101`（见 `work/expdb2.out`：`zt qunchuang lcm id=20 chip_id = 8279` / `we will use lcm: fx_hx8279_qunchuang_wuxga_101`）。

## 3. 面板（Himax HX8279D）逆向结果

### 3.1 时序与模式

来自 stock `lcm_get_params`（`0xffffff80085f14c4`，与 `lcm_init` 同一 LCM 驱动）：

- 分辨率 1200×1920，物理尺寸 137×217 mm，4 lane，RGB888，`dsi.mode = 2`（`SYNC_EVENT_VDO_MODE`）
- `hsa=24, hbp=60, hfp=80` → htotal = 1364
- `vsa=2, vbp=10, vfp=14` → vtotal = 1946
- `PLL_CLOCK = 460`（厂商值，按对应像素时钟折算约 57.8 Hz）
- mainline 采用 60 Hz 整：`1364 × 1946 × 60 = 159,260,640 Hz`，即 `.clock = 159261 kHz`

### 3.2 上电/复位时序

模拟执行 stock `lcm_init`（`0xffffff80085f1570`）得到（`work/emu_lcm.out`）：

```
pwr_en(GPIO158)=0, pwr(GPIO169)=0
pwr_en=1, pwr=1
delay 40 ms
rst(GPIO45)=1 → 5 ms → rst=0 → 10 ms → rst=1      # 复位低有效：高(释放)→低(复位)→高(释放)
DSI: 0x10 0x00，delay 20 ms
     … 92 条 {寄存器, 值} 短写，每条后 1 ms …
     0x11 0x00，delay 120 ms
     0x29 0x00，delay 20 ms
```

完整 96 条表见 `work/lcm_pairs.txt`，已写入驱动 `drivers/gpu/drm/panel/panel-seewo-xp11h.c` 的 `xp11h_panel_on_cmds[]`。所有写都是 DCS short write 1 参数（data type 0x15，`mipi_dsi_dcs_write_buffer()` 传 2 字节即可得到同样类型）。

### 3.3 驱动实现

新增 `drivers/gpu/drm/panel/panel-seewo-xp11h.c`（compatible `seewo,xp11h-hx8279d`，Kconfig `CONFIG_DRM_PANEL_SEEWO_XP11H`）：

- `prepare()`：可选 `vpos`/`vneg` 调压器使能（MT6370 DSV）→ 2 ms → GPIO 上电/复位序列 → 发送 96 条初始化表（含表内延时）
- `unprepare()`：`0x28` 关显示、`0x10` 进睡眠、1–2 ms → 复位拉低、关 GPIO、关 DSV
- `get_modes()`：1200×1920@60，137×217 mm，8 bpc
- `dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_CLOCK_NON_CONTINUOUS | MIPI_DSI_MODE_LPM`（内核走 `SYNC_EVENT_MODE`，与 stock `mode=2` 一致，**不设** `VIDEO_SYNC_PULSE`）
- 面板节点挂在 `&dsi0` 下（`panel@0`，`port/panel_in <-> dsi_out`），由 `mediatek-drm` 自动找到并 attach

## 4. 触控（Goodix GT9110）

- stock live DT：`/i2c@11007000/cap_touch@5d`（`mediatek,cap_touch`，绑定 vendor `gt9xx`），`/sys/bus/i2c/devices/0-005d` 存在
- 输入设备 `mtk-tpd`：`ABS_X` 0..1200、`ABS_Y` 0..1920，5 点，`INPUT_PROP_DIRECT`
- stock `/proc/gt9xx_config` 有 186 字节配置（init 值与 real 值），驱动字符串含 `GT9110P_4020_V1/V2/DZ/SX`
- GPIO：EINT **GPIO1**（live DT pinctrl `eint@0`），RST **GPIO2**（`rstoutput0/1`）；`vtouch-supply` = MT6358 `vldo28`
- mainline `goodix` 驱动（`CONFIG_TOUCHSCREEN_GOODIX=y`）绑 `goodix,gt9110` @0x5d：
  - `irq-gpios = <&pio 1 GPIO_ACTIVE_HIGH>`，`reset-gpios = <&pio 2 GPIO_ACTIVE_HIGH>`（驱动逻辑里 0=拉低复位、1=释放）
  - `interrupts-extended = <&pio 1 IRQ_TYPE_EDGE_FALLING>`
  - `AVDD28-supply` 与 `VDDIO-supply` 都指向 `&mt6358_vldo28_reg`（本板只有一路 touch 供电）
  - `touchscreen-size-x = 1200`，`touchscreen-size-y = 1920`
- mainline 驱动探测到芯片 ID 后会自动匹配 `gt911` 类配置（186 字节）；如果 rootfs 放 `/lib/firmware/goodix_9110_cfg.bin` 会下发厂商配置，没有该文件时驱动也会回读芯片内配置继续工作。

## 5. 电源、背光与其它

- MT6358：`VDRAM2`、`VBIF28`、`VAUX18`、`VIO28`、`VAUD28` 设为 `regulator-always-on`（与 T1100 相同的保护，避免 `regulator_late_cleanup()` 关掉 DRAM/接口电源）；`vsys-*` 供电树照抄 T1100。
- MT6370：只描述 `regulators` 子节点（`dsvbst`、`dsvpos`、`dsvneg`、`vibldo`），不给 charger/TCPC 建子节点，避免在未确认充电曲线前触发充电。
- 背光：`pwm-backlight`，`pwms = <&pwm0 0 500000>`（`pwm0` 即 `pwm@1100e000` `mediatek,mt8183-disp-pwm`），`brightness-levels = <0 1023>`，`default-brightness-level = <576>`，无 `enable-gpios`。
- 存储：`&mmc0`（MSDC0，8-bit，HS400，`vmmc = VEMC`，`vqmmc = VIO18`），pinctrl 状态与 T1100 参考端口一致。
- USB：`&ssusb` / `&u2port0` / `&usb_host` 按 T1100 参考端口启用（MT6370 提供 `mt6370_otg_vbus`），默认 peripheral，用于 initramfs/rootfs 的 RNDIS `usb0`（10.42.66.66/29）和 SSH/telnet。
- `xp11h.fragment` 未新增 USB 选项，`configs/t1100.fragment` 已包含 `USB_MTU3_DUAL_ROLE`、`USB_CONFIGFS_RNDIS`、`USB_F_ECM`、`PHY_MTK_TPHY` 等。
- SCP 保持关闭（删掉 `memory-region` 引用，不占 0x50000000 静态保留内存）；LK 兼容层里已有 `compatible = "mediatek,scp"` 的 inert 节点。
- 未包含：Wi-Fi/CONSYS、音频、传感器、相机、电池/充电、microSD、按键（音量键）、NFC；USB host/Type-C role switch 也未做。

## 6. 内核改动与 LK 兼容层

| 文件 | 说明 |
|---|---|
| `patches/0083-drm-panel-add-Seewo-XP11H-HX8279D-panel-driver.patch` | 新增 panel 驱动、Kconfig、Makefile |
| `patches/0084-arm64-dts-mediatek-add-Seewo-XP11H-MT6771-board.patch` | 新增 `mt6771-seewo-xp11h.dts`、`mt6771-seewo-xp11h-lk-compat.dtsi`、DTS Makefile |
| `configs/xp11h.fragment` | 在 `configs/t1100.fragment` 之上追加 `CONFIG_DRM_PANEL_SEEWO_XP11H=y`、`CONFIG_TOUCHSCREEN_GOODIX=y` |
| `scripts/repack_boot_xp11h.py` | XP11H v1 boot 镜像打包/检查（`gzip(Image)+raw DTB`，无 MTK 64 字节头） |
| `scripts/make_xp11h_initramfs.sh` | 生成带 RNDIS/telnetd + switch_root 的 initramfs |
| `scripts/make_xp11h_boot.sh` | 一步生成 32 MiB `boot_xp11h_test.img`（含 sha256） |
| `scripts/build_xp11h_rootfs.sh` | 从 Ubuntu Base 26.10 arm64 生成 8 GiB ext4 rootfs 镜像 |

`patches/series` 末尾新增 0083、0084（现有 0081/0082 两个 vcodec 实验补丁不在 series 中，编号跳过以免重名）。

LK 兼容层由 `tools/lk/gen-lk-compat-dtsi.py` 针对 **XP11H 自己的 dtbo 第 0 项** 生成，提供 XP11H overlay 的 `__fixups__` 所需的全部 `__symbols__` 目标（`pio`、`i2c*`、`touch`、`mt6370_*`、`main_pmic`、`keypad` 等），并把 `chosen`/`odm`/`gpio@10005000` 映射到真实节点。

## 7. 构建与验证结果

本机 WSL（Ubuntu 24.04，`aarch64-linux-gnu-gcc`）里以 `~/seewo/linux-6.12.114` 为树、`~/seewo/out-t1100` 为输出目录完成验证：

```sh
# 1) 应用 series（或使用现成的 T1100 树 + 083/084 补丁）
scripts/kconfig/merge_config.sh -m -O out out/.config configs/xp11h.fragment
make O=out ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
make O=out ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 Image
make O=out ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- mediatek/mt6771-seewo-xp11h.dtb
```

仓库远程构建脚本（在 build-хост 上完整构建，含全部 dtbs）：

```sh
FRAGMENT=$PWD/configs/t1100.fragment \
EXTRA_FRAGMENTS=$PWD/configs/xp11h.fragment \
scripts/build-kernel-remote.sh
```

实际结果：

- `mt6771-seewo-xp11h.dtb`：**51,268 字节**（去掉 vbus-supply 后；`DTC` 通过，仅有 `__symbols__/gpio` 的 dtc `gpios_property` 警告）
- `arch/arm64/boot/Image`：**50,031,104 字节**，`panel-seewo-xp11h.o` 无警告编译链接；`vmlinux` 含 `xp11h_panel_probe/prepare/get_modes`
- `.config` 已含：`CONFIG_DRM_PANEL_SEEWO_XP11H=y`、`CONFIG_TOUCHSCREEN_GOODIX=y`、`CONFIG_MFD_MT6370=y`、`CONFIG_REGULATOR_MT6370=y`、`CONFIG_PWM_MTK_DISP=y`、`CONFIG_BACKLIGHT_PWM=y`、`CONFIG_USB_MTU3_DUAL_ROLE=y`、`CONFIG_USB_CONFIGFS_RNDIS=y`
- LK 校验（`refs/pennyos-lk/check-lk-dtb.py`，输入为我们的 DTB + `work/stock/xp11h-orig-dtbo.img` + `work/dts/seewo-xp11h-live.dts`，13 个 XP11H mblock 区间通过 `LK_EXTRA_RES` 传入）：

```
  ok   vendor dtbo overlay applies
  ok   merged size 84470 <= 524288 (DTB_MAX_SIZE)
  ok   /chosen/bootargs exists
  ok   /memory exists
  ok   node with compatible "mediatek,scp" exists
  ok   /reserved-memory exists
  ok   /odm/led@6 (LK backlight config) present after overlay
  ok   /gpio@10005000 gpio_init_default present after overlay
  ok   loaded 13 LK mblock reservations (live tree + LK_EXTRA_RES)
RESULT: LK should accept this DTB
```

### 7.1 XP11H boot 镜像格式（与 T1100 不同）

stock `boot.img`（`boot` = `/dev/block/mmcblk0p29`，32 MiB，单分区无 A/B）检查结果：

- `ANDROID!` **header v1**，page size 2048（T1100 是 v2）；
- `dtb_size`/`dtb_addr`（0x670/0x674）为 0，**没有独立 DTB 段，也没有 MTK 64 字节容器头**；
- `kernel` blob = `gzip(Image)` **紧接原始 FDT**：stock 为 gzip 流 9,193,299 B + FDT 109,087 B = `kernel_size` 9,302,386 B（`unused_data` 直接以 `d00dfeed` 开头）；
- `ramdisk` = 927,732 B 原始 newc cpio；`kernel_addr=0x40080000`，`ramdisk_addr=0x55000000`，`tags_addr=0x54000000`，cmdline `bootopt=64S3,32N2,64N2 buildvariant=user veritykeyid=...`。

`scripts/repack_boot_xp11h.py` 按此格式重打包：复制 stock header 模板，只改 `kernel_size/kernel_addr/ramdisk_size/cmdline`，kernel blob 写成 `gzip(mainline Image) + raw DTB`，ramdisk 写入 gzip cpio initramfs，补零到 32 MiB。`--inspect` 可回读验证 gzip 解压尺寸、追加 DTB 魔数、ramdisk 类型。

### 7.2 已准备的测试产物（`build/xp11h/`，均在本地生成，未写入设备）

| 产物 | 大小 | sha256 |
|---|---|---|
| `boot_xp11h_test.img` | 33,554,432 B（32 MiB） | `62027386fa9de3ed38709483723db061643bb9516ef93aa503b8a77ddd939351` |
| `initramfs.cpio.gz` | 1,328,758 B | `8270cdcb0016f9ca108b62b708056ee51bfaf8676bf08c077c19683ad1ffaaec` |
| `ubuntu-26.10-xp11h-arm64.img.gz` | 184 MiB（解压 8 GiB） | `522898fe04b48bd14d97aca2b23d0e9d4973806ed35b258a5dcd404e9aa0f5ac` |
| `stock-boot.img` | 10,235,904 B | `8e41357546970909ab607c1aaf8f13eb6f044d1d7f83a6c5088a63a952f7ac05` |
| 设备当前 boot 备份 `work/xp11h-current-boot-32M.bin` | 33,554,432 B | `3b277b0092e042a0698282b37f536d35d25cce9d78e61737f86a1a8145a4ce7f` |

- **boot 镜像**内容：mainline Image 50,031,104 B（gzip 16,276,271 B）+ DTB 51,268 B + initramfs 1,328,758 B；`kernel_addr=0x40200000`（mainline text_offset=0 需 2 MiB 对齐），cmdline：`bootopt=64S3,32N2,64N2 console=tty0 maxcpus=1 panic=10 loglevel=7 root=/dev/mmcblk0p37 rootwait rw pstore.backend=ramoops ramoops.mem_address=0x54410000 ramoops.mem_size=0xe0000 ramoops.record_size=0x10000 ramoops.console_size=0x40000 ramoops.pmsg_size=0x10000`。
- **initramfs**（`scripts/make_xp11h_initramfs.sh`）：aarch64 静态 busybox 1.37.0；启动 USB RNDIS gadget（`0e8d:201c`，`usb0=10.42.66.66/29`，主机 `10.42.66.67/29`），启动 telnetd 23/2323；**首次启动自动装系统**：若 `/cache/xp11h-rootfs.img.gz` 存在，先把它解压写入 `/dev/mmcblk0p37`（userdata）并删掉 cache 中的镜像（只写一次），然后挂载 `/dev/mmcblk0p37` 并 `switch_root /sbin/init`；若 rootfs 缺失/挂载失败则停在 initramfs shell（可 telnet 进入）。已用 `qemu-aarch64-static ./bin/busybox sh -n init` 通过语法检查。
- **rootfs**（`scripts/build_xp11h_rootfs.sh`）：**Ubuntu 26.10 (Stonking Stingray) arm64** base 镜像，8 GiB ext4（label `xp11h-root`）；已安装 systemd/systemd-sysv、udev、dbus、openssh-server、systemd-networkd、iproute2、kmod、e2fsprogs、sudo、libdrm-tests（`modetest`）、evtest、libinput-tools 等。`root` 密码 `12345`，`PermitRootLogin yes`；`usb0.network` 配置 `10.42.66.66/29`；`xp11h-grow-root.service` 首次启动执行 `resize2fs /dev/mmcblk0p37` 把 8 GiB 扩到整个 108 GiB userdata；已用 debugfs 核对 `/etc/hostname=xp11h`、`/sbin/init -> ../lib/systemd/systemd`、ssh/networkd/grow 服务 enable 链接。

### 7.3 设备分区现状（只读探测）

- `ro.boot.slot_suffix` 为空、`ro.build.ab_update` 为空：**没有 A/B 分区**；
- `ro.boot.verifiedbootstate=orange`、`ro.boot.flash.locked=0`：bootloader 已解锁；
- 单分区：`boot` p29 (32 MiB)、`dtbo` p31 (8 MiB)、`recovery` p2 (32 MiB)、`system` p35、`vendor` p34、`userdata` p37 (**108 GiB ext4，当前仅用 155 MiB**)、`cache` p36 (432 MiB)、`metadata` p8 等；
- 双份的只有 eMMC boot 分区 `preloader_a`/`preloader_b`（mmcblk0boot0/boot1）和 `lk`/`lk2`（各 1 MiB 分区）；
- 本机 `D:\刷机\seewo_xp11h平板\原来机备份包\` 已有**全部 40 个左右分区的原始 dd 备份**（含 `boot.bin` 32 MiB、`dtbo.bin` 8 MiB、`lk.bin`/`lk2.bin`、`tee1/tee2`、`seccfg`、`gpt.bin`/`gpt_backup.bin` 等），同目录还有 `SP_Flash_Tool_v5.2032_Win` 和 `xp12修改为xp11版本-解锁去云控版本\刷机包\`（带 scatter 的完整刷机包，含 boot/dtbo/lk/preloader/system/vendor/recovery 等）。

### 7.4 当前 Android 10 GSI 完整备份（已生成并校验）

用户原有的旧备份 `D:\刷机\seewo_xp11h平板\原来机备份包\boot.bin` 与当前系统不符（当前 boot 为 Magisk 27.0 修补版，系统为 Android 10 GSI）。已按参考目录 `xp12修改为xp11版本-解锁去云控版本\刷机包` 的结构，把**当前设备状态**备份到：

`D:\刷机\seewo_xp11h平板\android10-gapps完整包\`（共 45 个文件，5.01 GiB）

- 根目录（与 `MT6771_Android_scatter.txt` 一一对应，SP Flash Tool 可直接加载）：`MT6771_Android_scatter.txt`（沿用参考包 scatter，sha256 前缀 `fb7e08cc`）、`preloader_tb8788p1_64_bsp.bin`（当前 preloader_a 前 0x40000=262,144 B）、`boot.img`（当前 32 MiB Magisk boot，sha256 `3b277b00…5a4ce7f`）、`recovery.img`、`lk.bin`/`lk2.bin`（当前已解锁 LK，sha256 前缀 `362912f2…`）、`dtbo.img`、`logo.bin`、`trustzone1.bin`/`trustzone2.bin`、`md1rom.img`（当前 md1img 100 MiB 全量）、`spmfw.img`、`tinysys-scp1.bin`/`tinysys-scp2.bin`、`sspm.img`、`cam_vpu1.img`/`cam_vpu2.img`/`cam_vpu3.img`（各 15 MiB 全量）、`items.ini`（当前 ITEMS 1 MiB 原始内容）、`vendor.img`（897,581,056 B）、`system.img`（3,221,225,472 B）、`cache.img`（452,984,832 B raw ext4）；`userdata.img` 复制自参考刷机包（空白 108 GiB Android sparse 镜像，sha256 前缀 `c32749cf…`）。
- `extra_raw_backup/`（不参与 scatter）：当前 `boot_para/para/expdb/frp/nvcfg/nvdata/nvram/metadata/protect1/protect2/seccfg/sec1/proinfo/gz1/gz2/flashinfo/otp/sspm_2/preloader_b` 的原始 dd 备份；`userdata-current-files.tar.gz`（当前 `/data` 的 tar.gz 快照，36,255,483 B，因 `/data` 中有 socket，tar 报 `unknown file type` 提前结束，只含部分文件，作为额外参考）；`SHA256SUMS_device.txt`（设备端 sha256 清单）。
- 根目录 `README_备份说明.txt` 写明刷机/校验方法；`SHA256SUMS.txt` 覆盖全包 45 个文件。所有分区 dump 均在设备端计算 sha256、拉回 PC 后逐个复核一致；备份完成后已清理设备上的 `/data/local/tmp` 临时 dump 和 `/cache` 临时 tar。

### 7.5 2026-12-25 首次上机结果与修复（第二次构建）

第一次刷入 `boot_xp11h_test.img`（sha `07d9f911…`）后，内核正常启动到 initramfs（屏幕打印 `XP11H-INITRAMFS-START`、`MemTotal: 7976320 kB`，eMMC 分区表完整），但暴露出三个问题，均已定位并修复：

1. **USB gadget 无法 probe**：日志 `mtu3 11201000.usb: failed to get vbus` → `deferred probe pending`。原因：`&ssusb` 的 `vbus-supply = <&mt6370_otg_vbus>` 指向的 OTG VBUS regulator 由 `mediatek,mt6370-charger` 子驱动注册（`drivers/power/supply/mt6370-charger.c`），而 XP11H DTS 没有实例化 charger 子节点，`devm_regulator_get(dev, "vbus")` 永远 `-EPROBE_DEFER`。修复：去掉 `vbus-supply` 和未使用的 `mt6370_otg_vbus` 节点，mtu3 拿到 dummy regulator，peripheral/RNDIS 模式即可 probe；host 模式的 OTG VBUS 等以后接入 MT6370 charger 再做。
2. **initramfs 路径错误**：脚本里用了 `/dev/block/mmcblk0p36`、`/dev/block/mmcblk0p37`，但 initramfs 的 devtmpfs 只有 `/dev/mmcblk0p36`、`/dev/mmcblk0p37`（没有 Android 的 `/dev/block/by-name` 链接），导致 `Can't lookup blockdev`。修复：改为 `/dev/mmcblk0p36` / `/dev/mmcblk0p37`，并等待 cache 节点出现。
3. **旧 Android ext4 无法挂载**：`EXT4-fs (mmcblk0p37): The kernel was not built with CONFIG_QUOTA and CONFIG_QFMT_V2`。内核原来只有 `CONFIG_QUOTA=y`，没有 V2 配额格式；在 `configs/xp11h.fragment` 增加 `CONFIG_QFMT_V2=y`（并显式保留 `CONFIG_QUOTA=y`）后重新编译 Image。
4. 新的 `boot_xp11h_test.img` sha256 = `9d045b5f547a70699857b255b9849b15aef437907029dc727a8a0154fef67b9d`，DTB 51,268 B，Image 50,031,104 B（含 QFMT_V2），initramfs 1,033,448 B，LK 校验仍通过。第一次失败没有改写 userdata/cache 分区内容（只留下 `/cache/xp11h-rootfs.img.gz` 这个普通文件，仍在设备 cache 上，后续 initramfs 可继续使用）；回 Android 只需把 `boot_current_android_magisk.img`（sha `3b277b00…`）刷回 `boot`（p29）。

### 7.6 第二次上机修复（USB UDC 等待、expdb 日志、DHCP）

- 日志里 UDC 未出现的另一个原因是 UDC 名字不是 `mtu3` 而是平台设备名 `11201000.usb`；原 init 脚本 `while [ ! -e /sys/class/udc/mtu3 ]` 会白等 50 秒。现改为等待任意 `/sys/class/udc/*`（最多 30 秒），并把 UDC 名/状态打印到屏幕。
- 为在无 USB 时也能拿到 mainline 日志，initramfs 增加 `dump_log()`：把 `dmesg` 快照（带 `=== XP11H-INITRAMFS LOG SNAPSHOT: after-net / after-rootfs-write / before-switch-root / failed-no-rootfs ===` 标记）`dd` 到 `expdb` 分区（`/dev/mmcblk0p4`）起始处。回到 Android 后可用 root 读取 `/dev/block/by-name/expdb` 前几 MiB 取回（`work/get_expdb_log.py` 已写好）。
- Ubuntu 26.10 rootfs 的 `usb0` 改为 `10.42.66.66/24` 并启用 systemd-networkd `DHCPServer=yes`（`PoolOffset=100`，`PoolSize=100`），Windows 侧网卡无需管理员手动设 IP，会自动通过 DHCP 拿到 `10.42.66.100` 并可 `ssh root@10.42.66.66`（密码 `12345`）；rootfs gz 新 sha256 见上表。
- 最新 `boot_xp11h_test.img` sha256 见上表（2ed81b8f…，含上述 initramfs 与 expdb 日志）。
- 注意：用户要求最终做成**带桌面的 Ubuntu 26.10**（不只是当前的最小 SSH/console rootfs）。由于平板只有 Type-C 口，桌面环境（Phosh/GNOME）需在显示/触控/USB 链路验证后再装入 rootfs；当前先用最小 rootfs 验证硬件。

### 7.7 第三次上机：expdb 日志确认根因（tphy 0060 被反向应用 + /cache 被清）

从 expdb 取回上一轮主线完整 dmesg（`work/linux-expdb-log.txt`），确认：

- `mtu3 11201000.usb: supply vbus not found, using dummy regulator` → mtu3 正常 probe；`UDC 'mtu3' registered`；`configfs-gadget.g1 ... MAC ...`；`mtu3 11201000.usb: gadget (high-speed) pullup D+`；`usb0 ... UP` → **gadget 侧完全正常**，vbus 修复生效。
- 但 host 侧仍枚举不到设备。检查本机 WSL 内核树发现：基础树在 series 应用前就已经带了 `phy: mediatek: tphy: Add software role switching` 提交，应用 `patches/0060` 时被 `patch` 识别为已应用而**反向删除**（commit `3acebc0f8` 显示 `1 file changed, 155 deletions(-)`），导致 MT6771 必需的 T-PHY 软件角色切换（`mediatek,software-role-switch`，设置 P2C FORCE/IDDIG 等测试模式寄存器）实际缺失，PHY 没有把 D+/D- 真正路由到 Type-C 口。已在本地树 `git revert 3acebc0f8` 恢复该 155 行代码并重编 Image。**仓库中的 `patches/0060` 本身是正确的**，只是本机构建树的基础提交重复包含它；用干净 6.12 树按 series 应用不会出现此问题。
- `/cache/xp11h-rootfs.img.gz` 在主线启动时已不存在（Android 在重启前清理/或 cache 未持久化），所以 initramfs 找不到镜像，p37 挂载的是旧 Android userdata（UUID 57f8f4bc…，无 /sbin/init）。现改为：**在 Android 中把 rootfs gz 放到 `/data/xp11h-rootfs.img.gz`**，initramfs 以只读挂载旧 userdata（QFMT_V2 已生效），把 gz 复制到 tmpfs（RAM 640 MiB），卸载旧 userdata，再解压写入 `/dev/mmcblk0p37`，完成后 `switch_root`。
- 新 boot 镜像（含 tphy 软件角色切换 + 从 /data 装系统的 initramfs）sha256 见上表（62027386…）；DTB 仍为 51,268 B；LK 校验通过。
- 下一步：回 Android 后把 rootfs 重新推到 `/data/xp11h-rootfs.img.gz`，刷此 boot，主机侧应能看到 RNDIS 设备并自动通过 DHCP 获得 10.42.66.100，随后 `ssh root@10.42.66.66`（密码 12345）验证显示/触控/构建桌面版 Ubuntu 26.10。

### 7.8 第四次构建：恢复 tphy 软件角色切换 + initramfs 内置 DHCP

- 本机 WSL 树恢复 patch 0060 后重新编译 Image（`drivers/phy/mediatek/phy-mtk-tphy.c` 含 155 行软件角色切换代码，`mediatek,software-role-switch` 生效）。
- initramfs 增加静态 aarch64 小程序 `xp11h-udhcpd`（源码 `scripts/xp11h-udhcpd.c`），在 usb0 上应答 DHCPDISCOVER/REQUEST，主机在 initramfs 阶段即可自动获得 `10.42.66.100/24`（网关/DNS 10.42.66.66）；进入 Ubuntu 后由 systemd-networkd 的 DHCPServer 接管。
- 最新 boot 镜像 sha256 = `62027386fa9de3ed38709483723db061643bb9516ef93aa503b8a77ddd939351`（initramfs 因加入 udhcpd 增至 1,328,473 B，sha256 `0caa0c8f…`），已复制到 `D:\刷机\seewo_xp11h平板\boot_xp11h_fix.img` 便于 SP Flash Tool 选择。

### 7.9 第五次修正：Windows 把 RNDIS gadget 识别成 ADB 设备

- 第四版 boot 启动后主机侧确实枚举到了 USB 设备，但 Windows 加载的是 `Android ADB Interface`（`USB\VID_0E8D&PID_201C\XP11H-NET`），原因是沿用了联发科 VID/PID `0e8d:201c`，Windows 将其匹配为 ADB 设备而不是网卡。
- initramfs 的 configfs gadget 改为 `idVendor=0x1d6b`、`idProduct=0x0104`、`bDeviceClass=0xEF/0x02/0x01`，并配置 Microsoft OS Descriptor：`os_desc/use=1`、`b_vendor_code=0xcd`、`qw_sign=MSFT100`、`functions/rndis.usb0/os_desc/interface.rndis/compatible_id=RNDIS`、`sub_compatible_id=5162001`、`ln -s configs/c.1 os_desc`。Windows 应匹配 `USB\MS_COMP_RNDIS&MS_SUBCOMP_5162001` 并加载自带 RNDIS 6.0 驱动（`Remote NDIS Compatible Device`）。
- 最新 boot 镜像 sha256 见上表（62027386…），已同步到 `D:\刷机\seewo_xp11h平板\boot_xp11h_fix.img`。
- Ubuntu 26.10 rootfs 同步优化：改为 2.5 GiB ext4 镜像（首启 `xp11h-grow-root.service` 扩到 108 GiB，首次写入从 ~170 秒降到 ~50 秒），并新增 `xp11h-save-logs.service/.timer`（每 30 秒把 Ubuntu 的 dmesg/journal 写入 expdb 分区，便于从 Android 读取）。
- 关于屏幕上的 `amba d810000/d910000/da10000/db10000.cpu-debug: deferred probe pending`：这是 4 个 A73 大核的 ARM CoreSight CPU debug 调试组件未 probe，不是 CPU 故障；`cpu0: failed to get proc regulator` 是尚未添加 CPU OPP/供电节点（cpufreq 未启用），不影响运行。文字登录界面是因为当前 rootfs 仅是最小验证镜像；后续装 Phosh 触屏桌面。

## 8. 2026-12-26：音量键、蓝牙地址与"开机即用"

这一轮把三件事做实了：音量键（全部正确上报）、蓝牙本机地址（恢复出厂地址）、
以及**上电后无人值守自动进入带 Wi-Fi/蓝牙的桌面**（不依赖 SSH、也不刷机）。

### 8.1 音量键/电源键：实测通路与修复

在真机上逐键按压 + 抓 `KP_MEM*` 寄存器（`work/start_kpd_monitor5.sh`，轮询
`/dev/mem` 的 `0x10010000`），结论：

| 按键 | 实际通路 | 修复前上报 | 修复后 |
|---|---|---|---|
| 音量- | SoC 键盘控制器 `0x10010000`（LK 留下的 `KP_SEL=0x1c70`，3 行 × 3 列） | `KEY_VOLUMEDOWN`(114) | 不变（正确） |
| 音量+ | **MT6358 PMIC 的 HOMEKEY 引脚** | `KEY_HOME`(102) | `KEY_VOLUMEUP`(115) |
| 电源键 | PMIC PWRKEY | `KEY_POWER`(116) | 不变（正确） |

- 按下音量- 时 `KP_MEM1..KP_MEM4` 会清掉**一整列**（bit 0, 9, 18, … 63，
  即 slot % 3 == 0 的那一列）。slot 0 正是原厂 DT `kpd-hw-init-map` 里的
  "hardware key 0" = `KEY_VOLUMEDOWN`，与实测一致。`xp11h_kpd`（轮询式模块，
  不用中断，因为 in-tree `mt6779-keypad` 一打开就把板子挂死）据此上报。
- 音量+ 根本不在键盘控制器上：它接的是 PMIC HOMEKEY，`mtk-pmic-keys` 只能
  报成 `KEY_HOME`。修法是 DT 覆盖：

```dts
&mt6358keys {
	home {
		linux,keycodes = <KEY_VOLUMEUP>;
	};
};
```

  改动落在 `patches/0085-arm64-dts-mediatek-xp11h-volume-key-mapping.patch`。
  设备上验证：新 DT 里 `.../pmic/keys/home/linux,keycodes = 00000073`（=115），
  按音量+ → `event0 code=115`，按音量- → `event2 code=114`，按电源键 →
  `event0 code=116`。

- 顺带确认：LK 已经把 KPCOL/KPROW 引脚切到键盘功能（`mt8183-pinctrl` 看到
  GPIO57/58/59/60/63/64/70/71、GPIO91/92/93/94 的 mode 是 8/9，即 KP 功能），
  Linux 侧 `&keyboard` 保持 `status = "disabled"`（in-tree 驱动的
  ROWMASK/COLMASK 与这块 3×3 矩阵对不上，且会算越界 scancode）。

### 8.2 蓝牙：出厂 BD 地址 + BLE 的硬限制

- **本机地址**：控制器上电后是芯片 ID 派生的假地址 `00:00:46:07:88:01`；
  真正的出厂地址在 `nvdata/APCFG/APRDEB/BT_Addr`（前 6 字节
  `dc:b1:31:05:f1:b5`，flash 里的 nvdata 完好，也已复制进 rootfs）。标准
  HCI `Write BD Addr` 被拒（`Command Disallowed`），但 MTK 的厂商命令
  **HCI 0xFC1A** 可以写（mainline `btmtk_set_bdaddr()` 用的是同一个 opcode）：
  载荷 6 字节按 **LSB 优先** 排（`b5 f1 05 31 b1 dc`）。已在
  `bt/t1100_bt.c` 里实现：开 BT 电源后自动读 NVRAM 并下发，同时更新
  `hdev->bdaddr`。验证：`Controller DC:B1:31:05:F1:B5 (public)`，
  `Read BD Address` 回读 `B5 F1 05 31 B1 DC`。
- **BLE 扫描在本机不可用**（实测，非猜测）：
  - `LE Set Scan Parameters` 返回 `Success`，但 `LE Set Scan Enable`
    返回 **`0x12 Command Disallowed`**；LE5 的 `0x2041/0x2042`（扩展扫描）
    被接受，但 20 秒内 **0 条** `LE Advertising Report`；
  - `Read LE Host Supported Features`(0x0C52/0x0C53) → `0x0C Command
    Disallowed`，`Read Local Supported Features`(0x1003) → `Unknown HCI
    Command`：这块控制器的 HCI 实现是精简子集；
  - 控制器能力位 `Read LE Features` = `10 00 BF 3E 8D FE DB FF 5B 87`
    （有 LE Privacy，无 LE Extended Advertising）；
  - 结论：BLE 广播在控制器/固件层就被挡住，主机栈无法绕过（缺的是 MTK
    私有的 BT 固件初始化序列，我们的 vendor 树里没有）。
  - **经典蓝牙（BR/EDR）正常**：Inquiry 能稳定看到手机
    `40:45:DA:09:70:91 GigaX Y11`（RSSI −46 dBm）。
- 因此"手机能搜到很多、平板只能搜到手机"的原因是：手机同时在做 BLE 扫描，
  而平板的 BLE 扫描是死的；能看到的只有经典蓝牙设备。用户要用的遥控器
  （`YYYKQ`）在手机里可见，但**在经典 Inquiry 下从不出现**（配对模式下也不
  出现），符合"纯 BLE 设备"的特征。

### 8.3 开机即用：base 内核 → 自动 kexec → Wi-Fi/蓝牙内核

boot 分区里放的是 **base 内核**（`boot_xp11h_cpufreqmod.img`），它没有
`CONFIG_CFG80211/WEXT/TESTMODE/BT`，vendor 的 MT6631 模块在它里面加载不了；
带 Wi-Fi/蓝牙的内核是 `wifi-Image`（`LOCALVERSION=-xp11h-wifi1`），但 LK 直接
引导那个 boot.img 会在 initramfs 之前卡死（原因未查清，两份 boot.img 的
cmdline 都已带 `maxcpus=1`，不是参数问题）。

于是用**不刷机**的办法补上：rootfs 里新增 `xp11h-kexec-wifi.service`
（`rootfs-overlay/usr/local/sbin/xp11h-kexec-wifi`），开机早期把 wifi 内核
用 `kexec -c -l` 装进内存再 `kexec -e` 切过去；切过去后 systemd 重新起来，
`xp11h-in-wifi-kernel` 这个 ExecCondition 放行 `t1100-wifi-early.service`
和 `t1100-bt.service`（在 base 内核里跳过，避免去动没有 CFG80211 的模块）。

实测重启时间线（2026-12-26）：

```
04:16:47  base 内核启动 → xp11h-kexec-wifi.service 开始装 wifi 内核
04:16:52  kexec -e 切换
04:17:26  wifi 内核启动（服务自检："already running the wifi kernel"）
          → wlan0 up（扫描到 20 个热点）、hci0 = DC:B1:31:05:F1:B5、
            SDDM 自动登录 root、Phosh 桌面起来
```

`/usr/local/sbin/t1100-bt-up` 里原来的 `modprobe bluetooth` 要去掉：
wifi 内核是 `CONFIG_BT=y`（内建），没有 `bluetooth.ko`，modprobe 会 FATAL
并让 `t1100-bt.service` 失败。

### 8.4 音频：声卡起来了，音量键真的在调音量

XP11H 之前**完全没有声卡**（`/dev/snd` 里只有 timer），所以音量键即使上报了也无处可调。
这一轮把 MT6771/MT6358 声卡接上了：

- DTS 里加了一个 `sound` 节点（`compatible = "mediatek,mt6771-mt6358"`）。AFE 在
  0x11220000（mt8183.dtsi 继承，MT6771 与 MT8183 寄存器兼容），codec 是 PMIC 里的
  MT6358（mt6358.dtsi 的 `mediatek,mt6358-sound`），machine driver 用的是本项目为
  T1100 写的 `sound/soc/mediatek/mt6771/mt6771-mt6358.c`（DL1/ADDA 播放、UL1/ADDA 录音）。
  T1100 需要 `amp-gpios = <&pio 159>`（外接功放使能），XP11H 的功放在 MT6370 里，
  没有这个 GPIO，故省略（驱动把它当可选）。
- 内核配置本来就有 `CONFIG_SND_SOC_MT6358=y` 和 `CONFIG_SND_SOC_MT6771_MT6358=y`。
- 结果：声卡注册为 `mt6771-mt6358`（`pcmC0D0p` 播放、`pcmC0D1c` 录音），
  PipeWire 把它认成 "MT6358 speaker" sink / "MT6358 microphone" source。
- **PipeWire 之前在 root 会话里根本没跑**（发行版的服务带 `ConditionUser=!root`）。
  把仓库 `rootfs-overlay/etc/systemd/user/*/90-allow-root.conf`（`ConditionUser=`）
  部署到设备后，PipeWire/WirePlumber 在 root 会话里正常起来。
- 路由要手动设一次（和 T1100 一样）：AFE 的 `ADDA_DL_CH*→DL1_CH*` 开关、codec 的
  `DAC In Mux = Normal Path`、`HPL/HPR Mux = LoudSPK Playback`，以及声卡自己的
  "Speaker Switch"（pin switch，**必须先 Off 再 On**，直接写 on 是空操作）。
  这些都收进了 `rootfs-overlay/usr/local/bin/xp11h-audio-mixer.sh` +
  `xp11h-audio-mixer.service`（开机自动执行）。
  小工具 `ctlroute`/`ctlenum`（仓库 `tools/device/`）只能操作枚举量，
  为此新增了 `tools/device/ctlset.c`（布尔/整数开关）。
- **音量键实测生效**：音量 30% 时按 3 下音量+，PipeWire 音量 0.30 → 0.36 → 0.42 → 0.48
  （每次 +6%），音量- 同理。（Phosh 下拉菜单里的音量条不会跟着硬件键刷新，
  但 OSD 弹窗显示的是真实音量。）
- **扬声器仍然没有声音**（下一步）：XP11H 的喇叭不是接 MT6358 的 SPK 模拟输出，
  而是 MTK 的 "smart PA"：MT6358 用 I2S（aud_smartpa 那组 pin: aud_clk_mosi /
  aud_dat_mosi / aud_dat_miso）把数据送给 **Richtek RT5509**（i2c6 0x34，即原厂 DT 里
  那个空的 `speaker_amp@34` 桩节点；MT6771 参考设计里也是 RT5509，带 SMARTPA RESET_N
  和 INT）。mainline 的 mt6358 codec 没有 smart PA 的 AIF，也没有 RT5509 驱动，
  所以模拟输出路径怎么配都没有声音。要出声需要：① 移植 MT6358 的 smart PA I2S 通路；
  ② 移植/新写 RT5509 的 I2C 驱动（含复位 GPIO 与初始化寄存器序列）。
  目前数字侧已经完全正常（PCM 持续 RUNNING、hw_ptr 推进、DAPM Speaker/Headphone Jack
  都是 On），缺的就是最后这两步。


### 8.5 CPU 多核：8 核全部上线

之前内核以 `maxcpus=1` 启动（当时 PSCI 拉起副核会在 initramfs 之前挂死），所以
系统里只看得见一个核。实测这**不是 PSCI 的问题**：XP11H 的 DTS 里现在已经给全部 8 个
核配好了 OPP 表（cluster0_opp_xp11h / cluster1_opp_xp11h）和 vproc/vsram 供电
（每个 CPU 的 proc-supply / sram-supply），补齐之后 PSCI 在约 20 ms 内就把
CPU1..CPU7 全部拉起来：

```
smp: Brought up 1 node, 8 CPUs
SMP: Total of 8 processors activated.
```

- kexec 到 wifi 内核时用 `maxcpus=8`，mediatek-cpufreq 也改成开机自动加载
  （`/etc/modules-load.d/xp11h-cpufreq.conf`），8 个核全部由 schedutil 在
  793 MHz–1989 MHz 之间调频。
- **交接规则（实测得出）**：执行 kexec 的那个内核不能带着"副核在线"的状态。PSCI 对
  已经在运行的 CPU 再发 CPU_ON 永远不会完成，新内核会干等 35 秒然后只带一个核起来
  （`smp: Brought up 1 node, 1 CPU`）。所以 boot 分区里的 base 内核保持 `maxcpus=1`
  （它只是跳板），并且 service 在切换前会把副核下线，两种情况下交接都是干净的。


### 8.6 出声的最后一步：RT5509 smart PA（已勘察，待移植驱动）

XP11H 的喇叭不是接在 MT6358 的模拟 SPK 脚上，而是 **Richtek RT5509 smart PA**：

- 芯片位置：**I2C6 (0x11005000) @ 0x34**（原厂 live DT 里 `i2c@11005000` 下那个空的
  `speaker_amp@34 { compatible = "mediatek,speaker_amp"; }` 桩节点；MT6771 参考设计
  里就是 RT5509：I2C-6 0x34，另有 `SMARTPA RESET_N` GPIO 和 `SMARTPA INT`）。
  MT6370 在 I2C5 @0x34，两者不冲突。
- 输入：**AP 的 I2S1**，引脚是 GPIO138 func3 = `I2S1_LRCK`、GPIO139 func3 =
  `I2S1_DO`（同一组脚 func1 是 AUD_DAT_MOSI0/1，即 SoC 的 smart PA 数据线；
  stock DT 的 `aud_pins_smartpa_on` 把 GPIO174 切到 func2 = I2S0_DI 作参考回路）。
- 已经做的：DTS 里打开 i2c6 并加上 `speaker_amp@34` 节点（补丁 0087）。
  但 **RT5509 目前在 i2c6 上不应答（I2C 传输超时）**——很可能是 `SMARTPA RESET_N`
  还拉着（GPIO 没释放），也可能是芯片没贴。
- 还缺的两块（都是 BSP 级移植）：
  1. **RT5509 驱动**：MTK BSP 里有 `sound/soc/codecs/rt5509.c`（I2S 输入的 ASoC
     codec + I2C 初始化/校准），公开的 vendor 树（如 unplugged-vendor kernel-4.19、
     ZTE mt6761 树）里有参考实现；还需要先把 RESET_N GPIO 拉高。
  2. **machine driver 增加一条 DAI link**：AFE 的 `I2S1` DAI（mainline
     `mt8183-dai-i2s.c` 已支持）→ RT5509 的 `rt5509-aif1`；同时 pinmux I2S1 三根线
     （LRCK=GPIO138、DO=GPIO139、BCK 需再查原厂 `aud_clk_mosi` 那组引脚）。
- 数字侧（AFE → ADDA → MT6358 → DAC）已验证完全正常，声卡/音量键/PipeWire 都在工作；
  现在缺的只是"I2S1 → RT5509 → 喇叭"这一段。


### 8.7 重力感应：MPU-6500 已可用；系统语言/中文/密码/红外现状

**重力感应（已打通）**
- 原厂 DT 把传感器挂在 i2c1 (0x11011000)：`alsps@49`、`gsensor@68`、`gyro@69`、
  `msensor@30`（全是 MTK 私有的 `mediatek,*` sensor-hub 兼容串）。实测只有 0x68
  应答，`WHO_AM_I (0x75) = 0x70` → **InvenSense MPU-6500**（6 轴 IMU，加速度计 +
  陀螺仪）。
- DTS 里打开 `&i2c1` 并加 `imu@68 { compatible = "invensense,mpu6500"; reg = <0x68>; }`
  （补丁 0089）；内核配置加 `CONFIG_INV_MPU6050_I2C=m`、`CONFIG_IIO_CONFIGFS=y`、
  `CONFIG_IIO_SW_TRIGGER=y`、`CONFIG_IIO_HRTIMER_TRIGGER=y`。
- 原厂 DT 没给 gsensor 中断线（MTK 传感器 hub 是轮询），而 mainline `inv-mpu6050`
  驱动要求有 IRQ 才建 buffer/trigger。补丁 0088：无 IRQ 时也建 triggered buffer，
  并允许外部触发器（configfs 的 hrtimer trigger）。
- 实测：`iio:device2 = mpu6500`，原始值 `in_accel_x/y/z_raw` 可读；
  `xp11h-accel.service` 开机创建并挂上 `mpu-trig` hrtimer 触发器、使能 buffer；
  `iio-sensor-proxy` 报告 `HasAccelerometer=true`，
  `monitor-sensor` 输出 `Has accelerometer (orientation: normal, tilt: vertical)`。
  Phosh 的自动旋转依赖这个 D-Bus 属性（方向矩阵默认 identity，实际摆放方向可能
  需要在 DTS 加 `mount-matrix` 校正）。
- 注意：内核需要按新配置重建（wifi-Image 已重建并安装），旧的 `wifi-Image` 备份在
  `/root/kt/wifi/wifi-Image.bak`。构建时 `make LOCALVERSION=` 用于去掉 git 脏树
  带来的 "+" 后缀，保证 vendor 模块 vermagic 匹配。

**系统设置（已做，rootfs 内）**
- 默认 locale：`zh_CN.UTF-8`（`/etc/default/locale`），已生成 `zh_CN.UTF-8` /
  `en_US.UTF-8`。
- root 密码：`password`（`chpasswd`；SSH 脚本已同步为新密码）。
- 中文：`fonts-noto-cjk`、`fonts-noto-cjk-extra`、`language-pack-zh-hans`、
  `language-pack-gnome-zh-hans`、`ibus-libpinyin`、`ibus-table-wubi`。
- 输入法：ibus 输入源 `[('xkb','us'), ('ibus','libpinyin')]`（写进 root 的 dconf），
  `/etc/environment` 加 `GTK_IM_MODULE=ibus`/`QT_IM_MODULE=ibus`/`XMODIFIERS=@im=ibus`，
  `/root/.config/autostart/ibus.desktop` 自动启动 `ibus-daemon -drxR`。

**红外（已勘察，未适配驱动）**
- 硬件：`irtx@1100d000`（`compatible = "mediatek,irtx"`，MT6771 的 IRTX 发射器），
  另有 `irtx_pwm`（pwm_ch=0，`pinctrl` 用 GPIO90 = `0x5a00/0x5a01` 驱动 IR LED）。
- mainline 6.12 没有 `mediatek,irtx` 的驱动（`drivers/media/rc` 里只有 MT7622/
  MT7623 的红外**接收**驱动 `mtk-cir.c`）。要支持发射需要移植 MTK 的 IRTX 驱动
  （vendor 树里的 `drivers/misc/mediatek/irtx/`，按寄存器写载波/时序，注册成
  rc-core 的 `IR_TX` 设备；用户态可用 `ir-ctl -s` 发 NEC 码）。
- 已把 `irtx@1100d000` / `irtx_pwm` 的硬件事实记录在此，DT 节点尚未添加。

**2026-12-26 后续进展（麦克风 / 摄像头 / i2c6 引脚 / RT5509 驱动）**
- **麦克风（已实测可用）**：录音设备 `pcmC0D1c`，PipeWire 显示 source
  “MT6358 microphone”，开机脚本已设 `Mic Type Mux=ACC`、`PGA L/R Mux=AIN0`、
  `ADC L/R Mux=Left/Right Preamplifier`。`pw-record` 录 3 秒得到 553 KB wav，
  波形有信号（max 669 / RMS 26，默认增益偏小）。
- **前后摄像头（未适配）**：mainline 6.12 的 `drivers/media/platform/mediatek/`
  只有 jpeg/mdp/vcodec/vpu，没有 MT6771 的 camsys/ISP；OPPO 4.19 vendor 内核里
  的相机栈（camsys + imgsensor + ISP）移植量很大，且 XP11H 实际贴的 sensor
  型号尚未确认。目前前后摄像头都不可用。
- **i2c6 引脚（已定位，待重启验证）**：MT6771 的 **GPIO11/GPIO12 在 func3 下是
  SCL6/SDA6**（OPPO `pinctrl-mtk-mt6771.h` 的 `PINMUX_GPIO11__FUNC_SCL6` /
  `PINMUX_GPIO12__FUNC_SDA6` 与 MT8183 pinfunc 头一致）。板级 DTS 之前没给
  i2c6 配 pinmux，控制器访问 0x34 一直超时；在设备上通过 pinctrl debugfs 把
  GPIO11/12 切到 func3 后，i2c6 立即能完成传输并对 0x34 返回 NACK（ENXIO），
  而其它候选脚（GPIO25/26、113/114、156/157 func3）仍然超时。对应 DTS pinmux
  已写入 `work/mt6771-seewo-xp11h.dts` 并重新生成 `kexec-wifi-dtb`；硬重启后实测
  生效：`pin 11/12 ... 11005000.i2c function func3`，i2c6 立即返回 NACK（ENXIO），
  8 核/服务/加速计/SD 卡主机都正常。RT5509 仍不应答（0x34 无 ACK），下一步查
  RESET_N/供电。

- **关机卡死（已定位并修复）**：加完 i2c6 pinmux 的那次 `reboot` 后设备"死了"
  （USB 网卡在、无 IP/SSH，硬重启后才恢复）。查 journal（boot -2）看到 09:08:49
  UTC 关机开始，`t1100-bt: close` → `wmt_drv` 的 `wmt_func_bt_off` 打印警告 →
  `printk` → `console_flush_all` → `pstore_console_write` →
  `ramoops_pstore_write` → `persistent_ram_write` → `__memcpy_toio` 在
  ramoops 内存区发生 page fault（level 2 translation fault），CPU1 在 console
  上下文里 oops，随后 RCU stall、关机永远走不完（只剩 initramfs 的 USB gadget）。
  触发条件是 kexec cmdline 里的 `pstore.backend=ramoops ramoops.*`（`0x54410000`）。
  **修复**：`/usr/local/sbin/xp11h-kexec-wifi` 的 kexec cmdline 去掉全部
  pstore/ramoops 参数（`rootfs-overlay` 已同步）；修完立刻 `reboot` 实测
  ~50 秒正常回到 8 核 wifi 内核。镜像 rootfs 已按此修复重新生成。

- **冷启动时"只有 1 个核"是正常阶段**：boot 分区里的 base 内核故意
  `maxcpus=1`（kexec 跳板，副核不能在线），约 4–6 秒后 `xp11h-kexec-wifi`
  切到 wifi 内核（`maxcpus=8`），之后才是 8 核。开机前 ~10–30 秒看到
  `nproc=1` / 在线 CPU=0 是 base 内核阶段；wifi 内核起来后
  `nproc=8`、`online=0-7`。
- **RT5509 扬声器驱动（已移植并编译通过，未上机验证）**：参考同 SoC 的 OPPO
  开源内核 `sound/soc/codecs/rt5509.c` 写成了 mainline ASoC component 驱动
  `sound/soc/codecs/rt5509.c` + `rt5509.h`（补丁 `0091`，配置
  `CONFIG_SND_SOC_RT5509=m`）：保留 vendor 寄存器表/初始化表/上下电 DAPM
  序列/DAI `rt5509-aif1`，去掉 rt-regmap 与 sysfs 校准。`LOCALVERSION=` 下
  编译出 `snd-soc-rt5509.ko` 通过。另加了独立声卡驱动 `mt6771-rt5509.c`
  （补丁 `0092`，`CONFIG_SND_SOC_MT6771_RT5509=m`，编译通过）：单独注册
  “I2S1 ↔ rt5509-aif1” 的声卡，不动现有的 `mt6771-mt6358` 声卡，即使 RT5509
  没探到也只影响这张卡、不会破坏麦克风/MT6358 声卡。由于芯片目前在 i2c6 上
  仍无 ACK，该卡的 DT 节点与 I2S1 pinmux 暂未加入板级 DTS。硬件侧已确认：stock DT 的
  `extamp_pullhigh/low` 是 **GPIO177**（外置功放使能），实测把 GPIO177
  拉高后 0x34 仍不应答，需继续查 RT5509 的 RESET_N/供电或 I2S1 引脚
  （参考设计/k71v1 用 GPIO170/171/172 func1 = I2S1_BCK/LRCK/DO + GPIO174
  func2 = I2S0_DI；XP11H 的 stock `aud_pins_smartpa_on` 只列了 GPIO174）。

**完整镜像**
- rootfs 目前 3.x GiB / 109 GiB（扩展分区），可直接 `dd` userdata 分区压缩成
  `img.gz` 或做 tar；boot 分区仍是 `boot_xp11h_cpufreqmod.img`（需要连同新的
  `wifi-Image`/`kexec-wifi-dtb`/模块一起打进 rootfs 才算完整可刷写镜像）。


## 9. 尚未上机验证 / 下一步

**没有刷机，也没有对设备做任何写入。** 以下都只是静态/离线验证结果，需要在获得机主明确同意后实测：

1. 显示：先验证 `SYNC_EVENT` 模式 + `LPM`/`NON_CONTINUOUS` 这套 DSI flags 是否与 HX8279D 兼容；若黑屏/花屏，按 stock 参数调整 flags（如加 `VIDEO_SYNC_PULSE`、改回 460 MHz 对应像素时钟）并读 ramoops/pstore。
2. MT6370 DSV：确认 `vpos`/`vneg` 实际电压与上电时序；若面板不需要外部 DSV 或时序冲突，可去掉面板节点的 `vpos-supply`/`vneg-supply`（驱动已按可选处理）。
3. 背光：确认 `pwm_config=<0 1 0 0 0>` 是否等价于 DISP_PWM 通道 0 / 周期 500000 ns，以及背光供电是否确实跟随 LCM 电源（本板无 BL_EN 属性）。
4. 触控：验证 GT9110 的 ID 读取、触发方式（当前 `EDGE_FALLING`）、坐标方向，以及是否需要把 stock `/proc/gt9xx_config` real 值保存为 `/lib/firmware/goodix_9110_cfg.bin`。
5. USB：验证 XP11H 上 `ssusb/u2port0` 的 UDC 是否能像 T1100 一样枚举（需上机）；之后是 PMIC 按键/音量键，Wi-Fi/CONSYS、音频、传感器、电池充放电。
6. 低风险刷机方案（待机主同意）：
   - 在 Android 中把 `ubuntu-26.10-xp11h-arm64.img.gz` 推到 `/cache/xp11h-rootfs.img.gz` 并核对 sha256（不动分区表，只是 cache 上的普通文件）；
   - 把 `boot_xp11h_test.img` 通过 `dd` 写入 `/dev/block/by-name/boot`（p29，32 MiB），写后回读 sha256 核对；
   - 重启：initramfs 自动把 `/cache/xp11h-rootfs.img.gz` 写入 `/dev/block/mmcblk0p37` 并删除 cache 文件，随后 `switch_root` 进入 Ubuntu；USB RNDIS `usb0` 应出现在主机侧（`10.42.66.67/29`，设备 `10.42.66.66/29`），可 `ssh root@10.42.66.66`（密码 `12345`）或 `telnet 10.42.66.66 2323`；即使内核/显示失败，也可从 telnet 或 pstore 获取日志；
   - 只改 `boot` 和 `userdata` 两个分区，**不动** `dtbo`、`recovery`、`system`、`vendor`、`lk`、`preloader`、`tee`、`nvram`、`md1img`、`seccfg`；
   - 回滚：设备当前 boot 已完整备份为 `work/xp11h-current-boot-32M.bin`（32 MiB，sha256 `3b277b00…5a4ce7f`，Android 10 GSI + Magisk 27.0）；把它 dd 回 `boot`（p29）即可恢复原 Android；如果 userdata 已被 Linux rootfs 覆盖，恢复 Android 时首次启动会重建 userdata（原 Android 数据本来只有 155 MiB，无关紧要），也可以用 `D:\刷机\seewo_xp11h平板\原来机备份包\` 的原始分区或 SP Flash Tool + 刷机包全量恢复。

### 8.8 2026-12-26 晚：单次启动 8 核、57.77 Hz、充电、时间/息屏、Docker、手电筒、键盘/Chrome、Wi‑Fi 启动竞态

**单内核直启 8 核（boot p29）**
- 之前 boot p29 是 base 内核（1 核）再由 `xp11h-kexec-wifi.service` kexec 到 wifi 内核（8 核），两次启动。
- 直接做单次启动的关键：boot 镜像里的 DTB 必须是**内核直接编译**的 `mt6771-seewo-xp11h.dtb`
  （带 `mt6771-seewo-xp11h-lk-compat.dtsi`，**不带任何 `mblock-*` 节点**）。
  - 第一次尝试用了 kexec 的 `kexec-wifi-final.dtb`（从 stock DT 补了 14 个 `mblock-*`/`reserve-memory-*` 节点），
    刷入后 LK 无限重启；从 expdb（p4）读到 `reserved_memory_conflict_check:1168 failed i:11 0:1:1:1` 与
    `reserved_memory_conflict_check fatal error keep while (1)`。
  - 恢复办法：SP Flash Tool + `MT6771_recover_boot_only_scatter.txt` 只刷 boot。
  - 正确镜像：`boot_xp11h_wifi8_docker4.img`（32 MiB，sha256 `88cbaf2cbd09a0243f2c8e5ff2042c1ab4ffecc4ecb9fa6d9be9f086615b5989`）
    = gzip(`Image-docker4` 50,700,800 B，sha256 `f9a90100a4acb884509e357f8db217b989da84de5d9992e8a643e20e6f3cd3cb`)
    + 上述 DTB + initramfs + cmdline `... maxcpus=8 regulator_ignore_unused ramoops.mem_size=0 ramoops.console_size=0`。
  - 实测：`Linux 6.12.114-xp11h-wifi1 #21`，`smp: Brought up 1 node, 8 CPUs` @0.0235s，`nproc=8`，无 kexec 切换；
    `/sys/bus/platform/devices` 无 `ramoops` 设备（关机卡死修复仍生效）；`systemd-analyze` = kernel 1.23s + userspace ~9.2s。

**显示：回退原厂 57.77 Hz 时序**
- 面板原厂：153.333 MHz 像素时钟，htotal 1364（hfp 80 / hsa 24 / hbp 60），vtotal 1946（vfp 14 / vsa 2 / vbp 10）
  → 57.77 Hz。DRM 当前模式：`"1200x1920": 58 153333 1200 1280 1304 1364 1920 1934 1936 1946`。
- 四种 60 Hz/90 Hz 尝试均失败并已回退：vfp=4 或 hfp=29（压 blanking）→ 边框一条细花屏；
  157 MHz / 159.261 MHz（保持 porch 提时钟）→ 整屏块状闪烁。已写入 `patches/0083`（57.77 Hz）。
- 无花屏/闪烁，用户确认显示正常。

**充电：MT6370 ICHG/输入限流（patches/0093）**
- 原因：mainline `mt6370-charger` 在 `mt6370_chg_init_setting()` 里把 ICHG 设成 900 mA（workaround 最小值）后再没改，
  IAICR 一直是上电默认 500 mA；BC12 检测完也不更新 IAICR。寄存器实测 0x113=0x22（IAICR=500 mA）、0x117=0x20（ICHG=900 mA），
  电池电流只有 0.2 A 左右，边用边充赶不上耗电。
- 修复（`patches/0093`）：init 里 ICHG=2 A；BC12 完成后按端口类型设 IAICR：SDP 0.5 A、CDP 1.5 A、DCP 2 A、
  Samsung 2 A 类型（USB_STAT=6，部分 PC/充电器口会报这个值，归为 DCP）1.5 A、未知 0.5 A。
- 实测（接 PC 口，被识别为 Samsung 2 A 类型→DCP）：`usb_type=Unknown SDP [DCP] CDP`，`input_current_limit=1500000`，
  `constant_charge_current=2000000`，电池 `current_now` 从 0.2 A 升到约 1.1–1.25 A（cap 持续上涨）。充满/用原装头走 DCP 时输入可到 2 A。
- 注：接 PC USB 口时仍受端口供电能力限制（BC12 报 DCP 类才给 1.5 A）；用 5V/2A 充电头效果最好。

**时间 / NTP**
- 默认时区是 UTC、且镜像里没装 `systemd-timesyncd`。修复：`timedatectl set-timezone Asia/Shanghai`；安装并启用 `systemd-timesyncd`。
- 本地网络到 `ntp.ubuntu.com`（185.125.190.x）UDP 123 超时，而 `ntp.aliyun.com`(203.107.6.88)、`ntp.tencent.com`(106.55.184.199)、
  `cn.pool.ntp.org` 正常。写 `/etc/systemd/timesyncd.conf.d/10-xp11h.conf`：
  `NTP=ntp.aliyun.com ntp.tencent.com cn.pool.ntp.org`，`FallbackNTP=` 同上。
- 竞态修复：重启后 `systemd-timesyncd` 曾因 `DefaultDependencies=no` 在 dbus 之前启动，报
  `Failed to connect to bus: Permission denied` 5 次后 `start-limit-hit` 变 failed。drop-in（`systemd-timesyncd.service.d/10-xp11h.conf`）
  只加 `RestartSec=3`、`StartLimitBurst=20`（**不能加 `After=dbus.socket`**：dbus.socket 在 sysinit.target 之后，会形成 ordering cycle 被 systemd 丢弃）。
  实测重启后 active 且 `System clock synchronized: yes`，`Server: 106.55.184.199 (ntp.tencent.com)`。
- `accounts-daemon` 重启后曾因 `Failed to set up mount namespacing: /run/systemd/seats: No such file or directory`（226/NAMESPACE）失败；
  drop-in `accounts-daemon.service.d/10-xp11h-after-logind.conf` 加 `After=systemd-logind.service` 后正常。

**自动息屏**
- gsd-power 读取 `org.gnome.desktop.session idle-delay`。在 admin 上设置：`idle-delay=120`、`screensaver idle-activation-enabled=true`、
  `idle-dim=true`、`lock-enabled=false`。实测空闲后 `/sys/class/drm/card0-DSI-1/dpms=Off`（DPMS 关屏；backlight 节点仍保留亮度值），
  唤醒后恢复 `On`；触屏即可唤醒。
- 说明：Phosh 下设置入口在 GNOME 设置→电源（“屏幕空白”总开关），没有单独的“分钟数”UI 控件；分钟数用 gsettings/dconf（已写入 `xp11h-provision-admin`）。

**账户、键盘/中文、Chrome、btop**
- 默认账户 `admin`/`password`（uid 1000，sudo/audio/video/render/input/i2c/docker 等组），SDDM 自动登录 admin → Phosh；root 仍可用 `sudo -i`/`su -`（密码 `password`）。
- 屏幕键盘 Phosh 0.58 Stevia：中文走 **uim completer**；装 `phosh-osk-stevia-uim uim-data uim-pinyin uim-anthy ibus-gtk3`；
  输入源 `[('xkb','us'),('ibus','uim:cn')]`；`mobi.phosh.osk.Completers default='hunspell'`；`gtk-im-module=''`；
  `/etc/environment` 去掉 `GTK_IM_MODULE/QT_IM_MODULE/XMODIFIERS`（否则 GTK 应用绕过 Wayland text-input，首页搜索框不弹键盘）；
  去掉 admin/root 的 ibus 自启动与 `~/.config/environment.d/10-ibus.conf`。键盘收起手势=在键盘上向下滑（无收起按钮），长按底部 home bar 再弹出；Stevia 语言菜单有 English (US) / China (py)。
- Chrome：`/usr/local/bin/google-chrome-root` 包装脚本（root 时 `--no-sandbox --test-type --password-store=basic`，非 root 只 `--password-store=basic`），
  desktop Exec 指向它；删 `/root/.local/share/keyrings`。admin 下实测正常、无“需要认证”弹窗、无 `--no-sandbox` 警告条。
- btop 行数：用户要求 24 行（原 22 行）。给 admin 设 `monospace-font-name='Monospace 10'`，实测最大化终端 **25 行 × 118 列**（`stty size`）。

**Docker（已安装并实测）**
- 安装 `docker.io` 29.7.2（含 containerd 2.3.4、runc 1.5.1），默认 enable/active，`docker0` 172.17.0.1/16。
- 内核配置（`configs/xp11h.fragment`）：`CFS_BANDWIDTH`、`BLK_DEV_THROTTLING`、`BLK_CGROUP_IOCOST` 以及一整套 nftables/netfilter/xt 模块
  （`NF_TABLES`、`NFT_*`、`NFT_COMPAT`、`nf_nat`、`iptable_nat`、`br_netfilter` 等）；旧内核只有 `=y` 的 vmlinux，没有把 `=m` 的标准模块装进 rootfs，
  这次 `modules_install` 把 1300+ 个模块装进 `/lib/modules/6.12.114-xp11h-wifi1/` 并 `depmod`。
- 实测：`docker version` client/server 29.7.2；`Storage Driver: overlayfs`、`Cgroup Driver: systemd`、cgroup v2（cpuset cpu io memory hugetlb pids）；
  busybox-static 导入镜像后 `docker run --rm`、`--memory 64m --cpus 1`、默认 bridge（172.17.0.2）、自定义 bridge 网络（172.18.0.2）、`--network host` 均通过。
- **ABI 教训**：开启 `VXLAN`/`IPVLAN`（`select NET_L3_MASTER_DEV`）会让 `struct net_device` 在 `ieee80211_ptr`/`dev_addr` 前多一个字段，
  预编译 `wlan_drv_gen3.ko` 偏移全错：`wlanProbe` 在 `kalUpdateMACAddress` 空指针 Oops（`ldr x0,[prDevHandler+1008]` 得到 NULL），
  或 `wlan0` 注册但无 `phy80211`、NetworkManager 当成 ethernet。`NET_CLS_CGROUP`（选 `CGROUP_NET_CLASSID`）与 `CGROUP_NET_PRIO` 也会往
  `struct net_device` 插字段。最终不启用这些选项，并由 `wsl_fix_abi_kbuild2.sh` 校验 `net_device` 相关守卫配置与旧内核完全一致（`CONFIG_VLAN_8021Q=m`、
  `BRIDGE_VLAN_FILTERING=y`、`GARP/MRP=m` 等也恢复）。因此当前不支持 Docker overlay(VXLAN)/ipvlan 网络，单机 bridge 网络完全可用。

**手电筒（MT6370 flash LED）**
- mainline 有 `drivers/leds/flash/leds-mt6370-flash.c`，启用 `CONFIG_LEDS_CLASS_FLASH=y`、`CONFIG_LEDS_MT6370_FLASH=y`，
  DT 在 `pmic@34` 下加 `flashlight` 节点（`mediatek,mt6370-flashlight`）和 `led@0`（`function="flash"`、`color=white`、
  `led-sources=<0 1>` 两通道联合、`led-max-microamp=<500000>`、`flash-max-microamp=<2000000>`、`flash-max-timeout-us=<512000>`）。
- 启动后 `/sys/class/leds/white:flash` 出现，`max_brightness=39`；写 `brightness=39`：`FLEDEN(0x17E)` 0x00→0x0b（TORCHEN + 两路 FLCSEN），
  `FLEDITOR(0x175)` 0x01→0x13（两通道各约 262 mA）；写 0 后 FLEDEN 回 0。名称符合 Phosh torch-manager 的 `*:flash*` 匹配，
  快捷设置里应出现手电筒按钮；**物理 LED 是否点亮待用户目视确认**。

**Wi‑Fi 启动竞态与 `t1100_pwr_on_done`**
- 新内核/新模块条件下重启后偶发 `wlan0` 不出来：日志 `t1100-wifi-func-on: ioctl ret=-1 errno=14`、`OPID(32) timeout`，
  dmesg `wmt_core_stp_init: no hif info`。原因：`t1100-wifi-start` 在 `modprobe wlan_drv_gen3` 后立刻 func-on，
  抢在 wmt_drv 的异步 boot-work（`WMT_OPID_HIF_CONF` → `WMT_OPID_PWR_ON` 下载两份 ROMv4 补丁）完成之前。
- 修复（`rootfs-overlay/usr/local/sbin/t1100-wifi-start`）：先等待 `WMT_OPID_PWR_ON (BTIF STP, ROM patch) -> 1`（dmesg，最长 40s；0 为失败）再调用 func-on；
  同时 `WLAN_PARAMS` 里的 `t1100_pwr_on_done` 改为 **1**（与 `modprobe.d/99-t1100-wifi.conf` 一致；=0 时 wlanProbe 会重复操作 CONSYS）。
  `t1100-wifi-early.service` 的 `TimeoutStartSec` 提到 120。
- 实测修复后重启：`t1100-wifi-start: func on (ioctl)` → `t1100-wifi-func-on: wlan0 is up (attempt 1)` → `helper rc=0`，
  `wlan0 UP 192.168.100.174/24`，`nmcli` 显示 `wifi 100 (connected)`。
- 另外注意：**编辑/上传脚本必须用 LF 换行**。Windows 工作区的 `t1100-wifi-start` 曾被 edit 保留为 CRLF，上传后 systemd 报
  `Failed to execute /usr/local/sbin/t1100-wifi-start: No such file or directory`（shebang 变成 `#!/bin/sh\r`），导致 Wi‑Fi 服务根本不执行；
  上传前需 `CRLF=0`。

**护眼/耳机/摄像头现状（2026-12-26 晚）**
- 护眼 EM3071x：stock 内核有驱动且 probe OK（i2c1 0x49，IRQ GPIO6）；mainline i2c1 只有 0x68（MPU-6500），0x49 无 ACK；
  已试 100k/400k、11 个候选 MT6358 电源轨、i2c-12 mux 均无效；DT 已加 `alsps@49 { compatible = "everlight,em3071x"; }`（patches/0094，groundwork）。
  尚需查供电/使能时序并写 mainline IIO ALS/PS 驱动；IR TX 未做。
- 3.5mm 耳机：MT6358 accdet 无 mainline 驱动，未做（OPPO 参考 `drivers/misc/mediatek/accdet/mt6358/`）。
- 前后摄像头：mainline 无 MT6771 camsys/ISP；vendor 相机库显示 GC13023 MIPI RAW sensor，未做。
- 麦克风：已可用（`pcmC0D1c`，MT6358 microphone，默认增益偏小），见上文 8.7。

**镜像 / Release（2026-12-26 晚）**
- 设备端重新生成 rootfs 镜像（`/root/rebuild2.sh` → `/root/mkimg.sh`），内容包含：admin 账户 + uim 拼音 + Chrome wrapper + 旋转矩阵 +
  Monospace 10 + 息屏/时区/NTP drop-ins + Wi‑Fi 启动修复 + timesyncd/accounts-daemon drop-ins + Docker 29.7.2 + 全量内核模块（1322 kernel + 10 updates）。
- 新 boot：`boot_xp11h_wifi8_docker4.img`（32 MiB，sha256 `88cbaf2c…5b5989`）；旧 boot 备份：`/root/boot-p29-backup.img`（原来的 base/cpufreqmod boot）、
  `/root/boot-p29-wifi8-v2-backup.img`（`bb039044…a3e91f3`）、`/root/boot-p29-docker1-backup.img`（`2a16977a…9fd56`）、
  `/root/boot-p29-docker2-backup.img`（`accef7c7…39ebaf`）。镜像与分卷哈希见 `FLASHING.md` / `SHA256SUMS.txt`。

### 8.9 2026-12-27 凌晨：光感/距离 EM3071x 修好（i2c-gpio + IIO 驱动）

**结论：EM3071x 在 XP11H 上已可用（ALS + PS），iio-sensor-proxy 实测 `HasAmbientLight=true`、`HasProximity=true`。**

- 之前的误判：把 stock DT `alsps@49 reg=0x49` 当成 7-bit 地址去主 i2c1 扫不到 ACK。实际上 **EM3071x 的 7-bit 地址是 0x24**（0x49 是 8-bit 写地址/读地址 0x49），ID 寄存器 `0x00 = 0x31`。但改用 0x24 在 mainline `i2c-mt65xx` 控制器上也 NACK，而同一总线上 MPU-6500(0x68) 正常；说明不是供电（MT6358 全部 LDO 用 regon 模块强制打开、冷启动断电重启都试过，均无效），而是 mainline i2c-mt65xx 控制器对这颗芯片的时序/格式不兼容（stock 4.4 用的是 MTK 自家控制器驱动，expdb 里可见 stock 读 ID 成功：`em3071x_init_client READ id`）。
- 解决：**把传感器总线改成 GPIO 位操作的 i2c-gpio**（`patches/0094`）：
  - `&i2c1 { status = "disabled"; }`（mt65xx i2c1 不再使用）
  - `&pio i2c1_gpio_pins`: `PINMUX_GPIO81__FUNC_GPIO81`(SDA1)、`PINMUX_GPIO84__FUNC_GPIO84`(SCL1)，bias-pull-up；
  - `i2c-gpio-1 { compatible="i2c-gpio"; sda-gpios=<&pio 81 (GPIO_ACTIVE_HIGH|GPIO_OPEN_DRAIN)>; scl-gpios=<&pio 84 ...>; i2c-gpio,delay-us=<5>; }`，其下挂 `imu@68`（MPU-6500）与 `alsps@24`（`everlight,em3071x`）。
  - 实测：i2c-gpio 总线（枚举为 i2c-12）上 0x24 与 0x68 都 ACK（`i2cscan 12`: `0x24 ACK`、`0x68 ACK`）；MPU-6500 仍为 `iio:device3: mpu6500`，iio-sensor-proxy 报告 `HasAccelerometer=true, AccelerometerOrientation=right-up`；GPIO 位操作 100 kHz 对传感器足够。
- **EM3071x IIO 驱动**（`patches/0095`，`drivers/iio/light/em3071x.c`，`CONFIG_EM3071X=m`）：
  - 寄存器（Rockchip GPL `ls_em3071x.c`/`ps_em3071x.c` 同款）：`ID=0x00`、`CFG=0x01`（写 `0xB6` 同时开 ALS 2T/200ms + PS 200mA/30ms）、`STA=0x02`、`PS_L/H=0x03/0x04`、`ALS_THDL1=0x05`、`ALS_THDL2=0x06`、`ALS_THDH1=0x07`、`PS_DATA=0x08`、`ALS_DT1=0x09`、`ALS_DT2=0x0a`、`SW_RESET=0x0e`、`PS_OFFSET=0x0f`。
  - probe 校验 ID=0x31，初始化阈值并 `CFG=0xB6`；IIO 通道 `IIO_LIGHT`（raw=12-bit ALS 计数，scale=0.7 lux/count，LIGHT 读数 `in_illuminance_raw=4`、`in_illuminance_scale=0.700000`）、`IIO_PROXIMITY`（raw=PS_DATA，scale=1；当前环境 raw≈69）。
  - 内核模块：`updates/em3071x/em3071x.ko`（外置编译，vermagic 6.12.114-xp11h-wifi1；源码在 `patches/0095` 与 `rootfs-overlay/lib/modules/.../updates/em3071x/`）。DT 节点 modalias 自动加载。
  - iio-sensor-proxy：新增 udev 规则 `/etc/udev/rules.d/90-xp11h-em3071x.rules`（`SUBSYSTEM=="iio", ATTR{name}=="em3071x", ENV{PROXIMITY_NEAR_LEVEL}="100"`），重启服务后 D-Bus 属性：`HasAmbientLight=true`、`LightLevelUnit="lux"`、`HasProximity=true`、`ProximityNear=false`。`LightLevel` 在很暗环境（raw=4）显示 0，遮光/强光下应随之变化（
  需用户实际遮挡/照光验证自动亮度联动；Phosh/GNOME 的自动亮度开关可打开测试）。
- 新 boot 镜像：`boot_xp11h_wifi8_docker4_em3071x.img`（32 MiB，sha256 `81bac3f3fc3b02f5e0ec481524e1c166c2331c63f070c8edb7fccfbc539fbcbc`），已写入 boot p29；内核仍 `Image-docker4`（#21），只换了 DTB。旧 boot 备份：`/root/boot-p29-boot4-backup.img`（88cbaf…，Release 用的 boot）、`/root/boot-p29-i2cgpio-test-backup.img`（0e9ac4…，实验 DTB）。
- 注意：**正在上传的 Release rootfs（sha 55882348…）是在本次改动之前生成的**，不含 `updates/em3071x/em3071x.ko` 与 udev 规则；Release 的 boot `88cbaf…` + rootfs `55882348…` 仍是配套可用的上一版（无 EM3071x）。新 boot `81bac3…` 需要配合含 em3071x.ko 的 rootfs（当前设备已是）。下一版 rootfs 会包含 EM3071x、并在后续把 accdet 等一起纳入。

**下一步（未完成）**
- 耳机 3.5mm：MT6358 accdet。已验证 ACCDET 寄存器可经 `/sys/kernel/debug/regmap/1000d000.pwrap/registers` 读写（0x2522 CON13=0x700e 由 codec probe 写入；0x2524 STATE=0x70ff；0x2520 IRQ_STS），OPPO 参考驱动在 `drivers/misc/mediatek/accdet/mt6358/`（accdet.c 78 KB，含 PWM/debounce/校准/状态机），mainline 有结构相似的 `sound/soc/codecs/mt6359-accdet.c`（但 MT6359 ACCDET 基址 0x2688，MT6358 在 0x2508）。需要移植/精简一套 MT6358 accdet 驱动（可先做轮询版），并在 UCM 加 Headphone 设备、在声卡驱动注册 jack kcontrol 完成自动换路。
- 前后摄像头：MT6771 camsys/ISP/CCU 栈在 mainline 完全缺失（OPPO 4.19 参考），sensor 为 GC13023，需整栈移植，工作量最大。
- IR 护眼发射（irtx_pwm + irtx_ldo）仍未做。

### 8.10 2026-12-27：外放根因 GPIO177、ACCDET 耳机检测与自动换路、单 sink 清理

**外放终于稳定出声：外置功放使能是 GPIO177（`patches/0096`）**
- 之前一直以为喇叭走 RT5509 smart PA；实际硬件是 **MT6358 LoudSPK 模拟输出 → 外置功放 → 扬声器**，
  该外置功放的使能脚是 stock DT 里的 `extamp_pullhigh` / `extamp_pulllow`：**GPIO177**。
  实测在播放 MT6358 LoudSPK 通路（`HPL/HPR Mux = LoudSPK Playback`、`Speaker Switch = on`，
  DAPM `Speaker`/`Speaker Amp` 为 On）的同时用 `xp11h-gpio` 把 GPIO177 拉高，用户确认扬声器立即出声；
  拉低后无声。之前所谓“扬声器出声但路径不明”就是缺少这个使能。
- 修复：`patches/0096` 在 DTS 声卡节点加 `amp-gpios = <&pio 177 GPIO_ACTIVE_HIGH>`；
  machine driver（`patches/0057`/`0071`）本来就有 DAPM `Speaker Amp` widget，
  `SND_SOC_DAPM_PRE_PMU` 拉高 GPIO、`SND_SOC_DAPM_POST_PMD` 拉低。实测：
  - probe 后 `/sys/kernel/debug/gpio`：`gpio-689 ( |amp ) out lo`（空闲低）；
  - 播放中：DAPM `Speaker: On in 2 out 1`、`Speaker Amp: On in 2 out 1`，`gpio-689 out hi`，
    codec 寄存器 `2408=35f9`、`2416=011b`；停播后 DAPM 断电、GPIO 回到 `out lo`。
  - 注意声卡 pin switch `Speaker Switch` 必须做一次 **off → on** 才会刷新 DAPM 状态；
    `xp11h-jackd` 以及开机脚本都按此顺序操作。
- 新 boot：`boot_xp11h_wifi8_docker4_amp177.img`（32 MiB，sha256
  `157862323a5a46cb90b55b6fe95230ca2d92119fea0769451657ade1dbcee454`，已刷 p29；内核仍 `Image-docker4` #21，
  仅 DTB 增加 `amp-gpios`）。刷前备份 `/root/boot-p29-em3071x-backup.img`（`81bac3f3…fbcbc`）。
- 用户实测：冷启动后播放测试音，扬声器正常出声。RT5509 驱动（0091/0092）保留但非必需，i2c6 0x34 无 ACK 不再阻塞外放。

**MT6358 ACCDET 耳机检测（外置模块 `xp11h_accdet`）**
- 不移植完整 OPPO 中断状态机，采用“ACCDET 常开 PWM + 轮询 STATE_RG + 软件去抖”方案：
  - 通过 `mediatek,mt6358` MFD 的 regmap（pwrap）初始化 ACCDET：`CTRL(0x250a)=1`、`SWCTRL(0x250c)=0x707`；
    `STATE_RG(0x2524)` 高字节 `AB`：`0x70ff`（AB=3）=未插、`0x7000`（AB=0）=3 段耳机；
    插入/拔出瞬间会有 `0x7055`/`0x70fc` 等抖动值；
  - 每 100 ms 轮询一次，连续 600 ms 稳定后才更新状态；输入设备名 `xp11h-accdet`，
    上报 `EV_SW` 的 `SW_HEADPHONE_INSERT` / `SW_MICROPHONE_INSERT`；
  - sysfs（input 设备目录）暴露 `jack_state`（`none`/`headphone`/`headset`）、`headphone`、`headset_mic`。
- 源码在 `rootfs-overlay/usr/src/xp11h-accdet/`，模块 `updates/accdet/xp11h_accdet.ko`
  （`rootfs-overlay/lib/modules/6.12.114-xp11h-wifi1/updates/accdet/`），
  `/etc/modules-load.d/xp11h-accdet.conf` 写 `xp11h_accdet`，开机自动加载（冷启动实测已加载）。
- 实测 3 段耳机：未插 `0x70ff` → `none`；插入 `0x7000` → `headphone`；拔出回 `none`。
  偶见插拔抖动短暂报 `headset` 后稳定为 `headphone`，去抖与 daemon 均能正确处理。
  **4 段带麦耳机的麦克风通路尚未实测**（当前只有 3 段耳机）。

**自动换路 `xp11h-jackd`（root，systemd 常驻）**
- `rootfs-overlay/usr/local/sbin/xp11h-jackd` 每 150 ms 读取 `xp11h-accdet` 的 `jack_state`，
  状态变化时用 `amixer -c 0` 切换 MT6358 mixer：
  - `none`（外放）：`HPL Mux`/`HPR Mux` = `LoudSPK Playback`，再 `Speaker Switch=off` → `on`
    （DAPM 上电后由驱动拉高 GPIO177）；
  - `headphone`/`headset`（耳机）：先 `Speaker Switch=off`（DAPM 断开功放并拉低 GPIO177），
    再 `HPL Mux`/`HPR Mux` = `Audio Playback`，`Headphone Volume` = `14,14`。
- 服务 `xp11h-jackd.service` 已 enable（After sound.target / xp11h-audio-mixer.service），
  `alsa-utils` 已写入 `configs/rootfs-packages.txt`。
- 实测完整链路（用户听音确认）：
  1. 冷启动未插耳机：jackd 记录 `jack=none -> mixer updated`，外放播放正常；
  2. 插入 3 段耳机：自动 `headset → headphone` 切换 mixer（`Speaker Switch=off`、`HPL/HPR Mux=2`、
     `Headphone Volume=14,14`），播放时 DAPM `HPL Mux`/`Headphone L` On、`Speaker`/`Speaker Amp` Off、
     GPIO177 保持 `lo`，用户确认**耳机有声音**；
  3. 拔出耳机：自动 `jack=none -> mixer updated`，恢复 `LoudSPK Playback` + `Speaker Switch=on`，
     播放时 DAPM `Speaker`/`Speaker Amp` On、GPIO177 `hi`，用户确认**扬声器有声音**。

**单 sink 清理（PipeWire/WirePlumber）**
- 之前同时存在自定义 sink 32（`alsa_speaker`，`hw:0,0`）和 WirePlumber 给声卡自动建的 ACP
  `stereo-fallback` sink（ID 53/57 等），容易混淆默认设备与音量。
- 删除 `rootfs-overlay/etc/wireplumber/wireplumber.conf.d/52-auto-profile.conf`，
  新增 `51-disable-alsa-card.conf`：`monitor.alsa.rules` 匹配 `device.name = "~alsa_card.*"` 并设
  `device.disabled = true`，禁止 WirePlumber 为该声卡建 ACP 设备/节点。
- 更新 `51-alsa-sink.conf` 描述为 **“XP11H Speaker / Headphones”**，`52-alsa-mic.conf` 描述为
  **“XP11H Microphone”**；`node.name` 仍为 `alsa_speaker`/`alsa_mic`，默认设备保持 sink 32 + source 33。
- 实测重启 PipeWire/WirePlumber 后 `wpctl status`：Audio 下仅 1 个 sink（32，带 `*` 默认）和
  1 个 source（33，带 `*` 默认），无多余 ACP sink；冷启动后同样只有这两个设备且默认配置为 `alsa_speaker`。
- 测试音播放方法（admin 用户会话）：
  `runuser -u admin -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus pw-play --target=32 /tmp/test_tone.wav`
  （root 直接跑会在 root 会话下找不到 admin 的 PipeWire 实例）。

**当前镜像状态（2026-12-27）**
- 设备 boot p29 = `boot_xp11h_wifi8_docker4_amp177.img`（`15786232…ee454`）；rootfs 已含 EM3071x、ACCDET、
  jackd、单 sink 配置与 `alsa-utils`，但尚未重新打包上传 Release。
- Release `v2026.12.26` 仍是旧配对：boot `88cbaf2c…` + rootfs `55882348…`（不含 EM3071x/ACCDET/GPIO177 功放/单 sink 清理）。
- 下一步：前后摄像头（MT6771 camsys/ISP/CCU + GC13023 移植评估），以及 IR 护眼发射（irtx_pwm + irtx_ldo）。

### 8.11 2026-12-27 下午：前后摄像头打通（IMX214 + GC8034 → libcamera 软件 ISP → PipeWire → Chrome）

**路线**：不走 MT6771 的 SCP/硬件 ISP（vendor camsys/ISP 栈在 mainline 6.12 缺失），改用
sensor → MIPI D-PHY（`phy-mtk-mipi-csi-0-5-mt8183`）→ `mtk-seninf`（MT8183 版 mainline 驱动）→
`mtk-camsv`（CAMSV 抓帧到 `/dev/videoN`）→ libcamera 0.7.0 simple pipeline + 软件 ISP（CPU debayer）→
PipeWire（WirePlumber libcamera monitor）→ xdg-desktop-portal Camera portal → Chrome。

**硬件与总线**
- mainline `i2c-mt65xx` 在 MT6771 上不可用，两路摄像头 I2C 同样用 i2c-gpio 位操作：
  cam0 = GPIO103(SCL)/104(SDA)，cam1 = GPIO105(SCL)/106(SDA)，`delay-us=5`。
- cam0：Sony IMX214（7-bit 0x10，16-bit 寄存器地址，I2C 14=13-0010），4-lane MIPI → CSI0/SENINF1/CAMSV `1a050510`；
  MCLK = GPIO99 func1（CAMTG 24 MHz），enable = GPIO101；供电 vcama2(2.9V)/vcamd(1.2V)/vcamio(1.8V)。
- cam1：GalaxyCore GC8034（7-bit 0x37，8-bit 寄存器地址，I2C 14=14-0037），**2-lane** MIPI → CSI1/SENINF3/CAMSV `1a051510`；
  MCLK = GPIO100 func1（CAMTG2 24 MHz），reset = GPIO102，powerdown = GPIO98；供电 vcama1/vcamd/vcamio。
- `mtk-seninf`（MT8183 版，来自 `vpavlin/mt8183-camera`）把输入端口 0/1 映到 SENINF1/3，输出端口 4/5 经
  CAM MUX（CAM2→`1a050510`，CAM3→`1a051510`）接到两个 CAMSV；DTS 见 `patches/0100`。

**cam0（IMX214）**：`media-ctl -e "1a050510.camsv video stream"` 设好格式后，视频节点 `pixelformat=RGGB`
（8-bit，CAMSV IMGO 输出）即可抓 1920×1080：3 帧 6,220,800 B、`frames 3 errors 0`。IMX214 用 mainline 驱动
（4-lane，link 600 MHz，MCLK 24 MHz）。

**cam1（GC8034）根因与修复（2-lane + 原厂寄存器序列）**
- 症状：I2C 可读写、`0x3f=0xd0` 已进 stream、供电/时钟/GPIO 正常，但 CAMSV1 无中断无帧；seninf3 的
  MIPI lane mux（0xC9 = krane 4-lane 配置）与 CSI2_CTL（4 lane）已按 cam0 写法使能，CSI2 状态寄存器显示
  lane 同步状态与 cam0 不同。
- 定位手段：`/dev/mem` 直接改 seninf3 `CSI2_CTL`（0x1a042a00）和 `SENINF_TOP_PHY_SENINF_CTL_CSI1`
  （0x1a040020，CK_SEL_1），配合 `lane_mux_override` 扫描 2-lane 组合：只有 clk=2、lane mux=0x09
  （lane0→PHY lane1，lane1→PHY lane2）时 CAMSV1 出现 CSI2 错误中断，说明该相机物理上就是 2 条数据 lane。
- 真正的配置来自**原厂内核**：`stock-vmlinux.elf` 的 `GC8034MIPI_RAW_SensorInit` 指向 `open()` /
  `fullsize_setting()`，里面是展开的 259 条 `iWriteRegI2C`（0x6e = 7-bit 0x37），反汇编解析出完整的原厂
  初始化序列和模式序列；`get_info()` 给出 `SensorClockFreq=24` MHz、`SensorMIPILaneNumber=SENSOR_MIPI_2_LANE`。
  原厂 full-size 模式用 2-lane MIPI：PLL f4=0x90/f5=0x3d/f8=0x59/fa=0x3c（**link 720 MHz，pixel rate 288 MHz**），
  HTS 4272（0x05/0x06=0x0216×8），VTS 2500（vblank 52，0x07/0x08=0x0010），窗口 3284×2464 + crop → 3264×2448，
  `0x3f=0x91` 开流；实测帧间隔 37.08 ms（26.97 fps），与 4272×2500×26.97 ≈ 288 MHz 完全吻合。
- 修复：`gc8034.c` 驱动换成原厂 `open` + `fullsize` 两张表（`patches/0098`），`GC8034_DATA_LANES=2`、
  720 MHz/288 MHz、VBLANK 默认 52；DTS 改为 gc8034 endpoint `data-lanes=<1 2>`、seninf port@1
  `clock-lanes=<2>; data-lanes=<1 3>`（→ lane mux 0x09，2 lane）；4-lane 配置废弃。
- 实测（新 boot + 新驱动，无需任何 poke）：cam1 3264×2448 RGGB 3 帧 23,970,816 B、`frames 4 errors 0`；
  cam0 1920×1080 3 帧 6,220,800 B、`errors 0`。

**内核**（`patches/0097..0100` + `configs/xp11h.fragment`）
- `0097`：`v4l2_subdev_enable_streams_api = true`（重建 videodev.ko，libcamera 需要 subdev streams/routing uAPI）。
- `0098`：GC8034 驱动（新文件 + Kconfig/Makefile，`CONFIG_VIDEO_GC8034=m`）。
- `0099`：IMX214 加 VBLANK/HBLANK/ANALOGUE_GAIN 控制项（libcamera legacy CameraSensor 必需），只保留 1920×1080
  模式（simple pipeline 总是选最大模式，CPU 软件 ISP 扛不住 4096×2304）。
- `0100`：DTS 摄像头节点（两路 i2c-gpio、sensor、mipi_csi0/1 PHY、seninf 端口/路由、两个 camsv）。
- `xp11h.fragment`：`CONFIG_UDMABUF=y`、`CONFIG_DMABUF_HEAPS=y`、`CONFIG_DMABUF_HEAPS_SYSTEM=y`；
  **故意不开 `DMABUF_HEAPS_CMA`**：该机 CMA 只有 32 MiB，libcamera 会优先选 `/dev/dma_heap/reserved`，
  全分辨率帧（3260×2448 RGB888 ≈ 24 MB/帧）第二帧就分配失败（`dma-heap allocation failure for frame-1`）。
- 内核 `#23`：`6.12.114-xp11h-wifi1 #23 SMP PREEMPT Sun Dec 27 12:04:02 CST 2026`，boot p29 =
  `boot_xp11h_wifi8_docker4_amp177_cam3.img`（sha256 `8b1e162aac1adbd213a04f059806b5228af07f318a80d0b265b6276f1ad59580`，
  Image-cam3 `a9a542dd9f2671eca1f7d6de0e165126f2be33539ff287d847394abafa1fe2da` 50700800 B，DTB 60625 B，initramfs 1328972 B）。
- 模块树 `/lib/modules/6.12.114-xp11h-wifi1/updates/camera/`（已同步进 `rootfs-overlay`，`depmod -a` 后开机自动加载）：
  `mtk-seninf.ko`、`mtk-camsv.ko`、`phy-mtk-mipi-csi-0-5-mt8183.ko`（来自 `vpavlin/mt8183-camera` 的外部模块）、
  `drivers/media/i2c/{gc8034,imx214}.ko`、`drivers/media/v4l2-core/{videodev,v4l2-cci,v4l2-fwnode,v4l2-async,v4l2-dv-timings}.ko`、
  `drivers/media/mc/mc.ko`、`drivers/media/common/videobuf2/*.ko`（patched videodev.ko 覆盖内核树版本，
  开机 `lsmod` 可见 gc8034/imx214/mtk_seninf/mtk_camsv 自动加载）。

**用户态（libcamera 0.7.0 + 软件 ISP + PipeWire + Chrome）**
- 安装 `libcamera-tools libcamera-ipa libcamera-v4l2 libspa-0.2-libcamera`（+ 已有 `v4l-utils`）。
- `/etc/libcamera/configuration.yaml`：simple pipeline 对 `driver: mtk-seninf` 打开 `software_isp: true`，
  `software_isp: mode: cpu`（GPU debayer 按 256 字节对齐输出行，浏览器里画面会歪）。
- `cam -l`：`1: gc8034 (/base/i2c-gpio-cam1/camera@37)`、`2: imx214 (/base/i2c-gpio-cam0/camera@10)`；
  imx214 补上控制项后被 libcamera 接受，两台相机都列出。
- `cam` 抓帧实测：gc8034 1280×960 RGB888 27 fps；3260×2448 RGB888 可出帧（CPU 软件 ISP 受限，约 9–27 fps）；
  imx214 1920×1080 RGB888 27 fps（30 帧）。AGC 约 1 秒收敛（30–40 帧后亮度稳定），AWB 未标定、略偏品红；
  gc8034 没有 libcamera camera sensor helper（gain 步进按线性处理），画质“可用但未调校”。
- PipeWire/WirePlumber：装 `libspa-0.2-libcamera` 后自动出现 libcamera Video/Device 与两个 Video/Source
  （`libcamera_input._base_i2c-gpio-cam1_camera_37` = gc8034、`..._cam0_camera_10` = imx214），无需额外配置；
  `wpctl status` 的 Video/Sources 列出 gc8034（58）与 imx214（60），默认 source 为 gc8034。
- Chrome 159：`getUserMedia` 走 xdg-desktop-portal Camera portal → PipeWire 摄像头；Chrome 159 默认不开
  `WebRtcPipeWireCamera`（不加参数时 `enumerateDevices` 为空、`NotFoundError`），已把
  `--enable-features=WebRtcPipeWireCamera` 写进 `/usr/local/bin/google-chrome-root` 包装脚本。
- **keyring 坑**：Camera portal 的权限记录在 xdg-permission-store（libsecret → gnome-keyring 的 `login` 集合）。
  SDDM 自动登录没有 PAM 密码 → login keyring 未解锁/不存在，首次授权时 gnome-keyring 弹出
  “选择新密钥环的密码 / 需要认证”模态框并把 Chrome 的 portal 请求卡住或拒绝（日志 `Collection login doesn't exist`）。
  修复：① 空密码创建 login 密钥环（`printf '\n' | gnome-keyring-daemon --unlock`）；
  ② `rootfs-overlay/home/admin/.config/systemd/user/gnome-keyring-daemon.service.d/unlock.conf` 覆盖
  `gnome-keyring-daemon.service` 的 ExecStart，会话启动后用空密码 `--unlock` 静默解锁（密钥环不存在时会自动创建）；
  ③ 给 Chrome 授权一次：`PermissionStore.SetPermission devices true camera google-chrome "['yes']"`
  （或在弹出的授权框点允许）。
- 实测（重启后无人工干预）：keyring 服务带 `--unlock` 运行；`wpctl status` Video/Sources = gc8034 / imx214；
  通过 `google-chrome-root` 打开本地 getUserMedia 测试页，返回 `gc8034` 640×480@30fps，连续抓到 120 帧并回传 PNG
  （室内实景，亮度/颜色正常，mean ≈ (130,120,130)）。

**已知限制 / 后续**
- 画质未调校（AWB 略偏品红；gc8034 缺 libcamera sensor helper 与 tuning yaml；AGC 收敛前几帧偏暗）。
- gc8034 只有 3264×2448 全尺寸模式，libcamera simple pipeline 即使输出 640×480 也按 3264×2448 做 CPU 软件 ISP，负载高。
- IMX214 只保留 1920×1080 模式（4096×2304 在 simple pipeline + CPU ISP 下不现实）。
- CAMSV 的 12-bit 格式（RG12）会报 IMGO 错误，目前只用 8-bit Bayer 输出（libcamera 软件 ISP 可消费）。
- `cam -l` 的相机编号顺序由 libcamera 异步探测决定，重启后可能对调（见过 1=gc8034 / 1=imx214 两种）；
  PipeWire 默认 Video/Source 是 gc8034，Chrome 的 `getUserMedia` 实测也选中 gc8034；imx214 在 `cam`/`wpctl`
  可见并可抓帧，浏览器里选第二台未单独验证。
- 新 rootfs 镜像（含相机模块、libcamera 配置、keyring drop-in、Chrome 包装更新及前面全部音频/光感改动）尚未重建上传 Release。

### 8.12 2026-12-27 下午：关机/重启有时快有时慢（约 90 秒）；摄像头画面偏红

**关机时长不定（约 8 秒 vs 约 100 秒）**
- 现象：按电源键关机/重启有时几秒完成，有时屏幕黑后还要等约 90 秒才断电/重启。
- 日志对比（`journalctl -b -1/-2`）：快的一次 `session-2.scope` 立刻 deactivate；慢的一次
  `systemd[1]: Stopping session-1.scope - Session 1 of User admin...` 之后 90 秒才出现
  `session-1.scope: Stopping timed out. Killing.`，被 SIGKILL 的残留进程只有
  `gnome-session-init-worker`（phoc 的子进程，会话初始化 worker）。期间 systemd --user 的
  `exit.target` 也一直等到该 scope 被清理后才继续（还出现过 `pipewire-pulse.service` 在关机过程中
  被 socket 重新拉起）。
- 根因：SDDM 自动登录的 Phosh 会话结束时，`gnome-session-init-worker` 偶尔不响应 SIGTERM
  （与正在退出的 systemd --user manager 互相等待的竞态），systemd 只能等 `session-N.scope`
  的默认 `TimeoutStopSec=1min 30s` 超时后 SIGKILL。
- 修复：`/etc/systemd/system.conf.d/10-xp11h-shutdown.conf` 设 `[Manager] DefaultTimeoutStopSec=10s`
  （未单独设置超时的单元——包括 logind 创建的 session-N.scope——停止上限从 90 s 降到 10 s；
  `docker.service` 自身是 `TimeoutStopUSec=infinity`，不受影响），`systemctl daemon-reexec` 后生效。
- 实测：重启后 `systemctl show session-1.scope -p TimeoutStopUSec` = `10s`。为确定性复现，
  先 `kill -STOP` 冻结 `gnome-session-init-worker` 再 `systemctl reboot`：journal 显示 10 秒后
  `session-1.scope: Stopping timed out. Killing.`（`Killing process ... (gnome-session-i) with signal SIGKILL`）
  并继续关机，从发起到 SSH 恢复约 26 秒（修复前同样的卡住要 ~100 秒）。

**摄像头画面偏红/偏品红（软件 ISP 的 AWB 残差 + CCM 补偿）**
- 原因：libcamera 0.7 软件 ISP 的 AWB 在统计量里**先减黑电平**（BlackLevel 默认 16/255）再算增益，
  而 debayer 是**增益之后**才减黑电平，灰世界均衡不严格成立：增益越大、画面越暗，残差越大，
  输出整体呈偏红/品红（gc8034 灰墙 R/G≈1.10–1.12，imx214 更明显；纯灰墙下 AWB 仍留 ~6–10% 偏差）。
- 缓解：给两个 sensor 各写一份 simple IPA tuning（`/usr/share/libcamera/ipa/simple/{gc8034,imx214}.yaml`，
  基于 `uncalibrated.yaml` 加一个 `Ccm` 对角矩阵；同时写进 `rootfs-overlay`）：
  - gc8034：`[0.95, 1.0, 0.94]`——正常室内亮度下灰墙 40 帧实测 R/G≈0.99–1.02、B/G≈1.01–1.02；
    Chrome `getUserMedia` 640×480 帧均值 R=152.0 G=149.9 B=151.3，墙面色调恢复中性。
  - imx214：`[0.86, 1.0, 0.84]`——正常室内亮度 R/G≈1.0；亮光下略偏冷、暗光下仍偏暖，是折中值。
- 局限：AWB/AGC 未标定、无 sensor helper（gc8034），偏色随亮度变化，静态 CCM 只能折中；
  彻底解决需要在 libcamera 软 ISP 里统一黑电平扣除顺序/修 AWB，或重编 libcamera 加入 gc8034 helper + 标定。

### 8.13 2026-12-27 下午：USB-C host/OTG（MT6370 TCPC + tcpm）；开机亮度变暗；电量百分比乱跳

**硬件结论（不变）**
- XP11H 的 USB-C 口是 MT6771 双角色 mtu3 控制器（`11201000.usb`）+ xHCI（`11200000.usb`），
  经 MT6370 TCPC（PD 能力，alert = GPIO41，独立于 PMIC 中断 GPIO10）接 Type-C 座；
  只有 USB 2.0 High-Speed（`maximum-speed = "high-speed"`、`mediatek,u3p-dis-msk = <1>`），
  **没有 DP Alt Mode**，不能通过 USB-C/扩展坞输出 HDMI；OTG 5 V 由 MT6370 内部 boost
  （`mt6370-usb-otg-vbus`）提供。

**DTS / 驱动结构（`patches/0101` + `0102`，内核 `Image-usb2` #24）**
- `pmic@34` 下新增 `tcpc`（`mediatek,mt6370-tcpc`，`interrupts-extended = <&pio 41 IRQ_TYPE_LEVEL_LOW>`），
  `connector` 为 DRP（`power-role="dual"`、`data-role="dual"`、`try-power-role="sink"`，
  源 PDO 5 V/3 A + 3 A，sink PDO 5 V/3 A、9 V/2 A）；`tcpc` 的 `vbus-supply = <&mt6370_otg_vbus>`。
- OTG 5 V 稳压器节点必须是 `charger` 的子节点（`usb-otg-vbus-regulator`）：`mt6370-charger` 用
  `of_match = "usb-otg-vbus-regulator"` 注册它，`regulator_of_get_init_node()` 只搜 charger 节点的子节点；
  放到 `pmic@34` 下会注册成没有 DT node 的 regulator，`tcpc` 的 `vbus-supply` 永远 defer。
- `&ssusb` **不再带 vbus-supply**，由 tcpm 按 power role 通过 `tcpci_mt6370.set_vbus()` 开关 boost
  （source 才开，sink 时保持关闭，避免和充电器/扩展坞的 VBUS 冲突）；mtu3 只负责数据角色。
- `connector/ports/port@0` ↔ `&ssusb/ports/port@1` 端点图让 tcpm 通过 `fwnode_usb_role_switch_get()`
  找到 mtu3 注册的 `usb-role-switch`；`&ssusb` 的 port@0 仍连 `&u2port0`（T-PHY 软件角色切换），
  `role-switch-default-mode = "peripheral"` 保持默认 device（RNDIS gadget `usb0`/10.42.66.66 不受影响）。
- **i2c5 死锁修复（`patches/0101`）**：`i2c-mt65xx` 探测时对 "vbus" 可选总线稳压器调用
  `devm_regulator_get_optional(&pdev->dev, "vbus")`，regulator core 的 `of_get_regulator()` 找不到本节点属性时
  会扫描**所有后代节点**的 `vbus-supply`；于是 i2c5 扫到 `tcpc` 的 vbus-supply，等待挂在同一 i2c5 下的
  mt6370-charger 注册 OTG 稳压器 → i2c5 永久 deferred（MT6370/充电/TCPC 全不 probe，usb0 消失）。
  修复：只有控制器节点自身有 `vbus-supply` 才去取（`device_property_present()`），否则保持 NULL。
  之前启动失败的根源是 `tcpc` 的 vbus-supply 被 i2c5 误认成自己的供电。
- 用户态：`/usr/local/sbin/xp11h-usb-host on|off|status` 通过 `/sys/class/typec/port0/data_role`
  向 tcpm 请求 PD DR_SWAP（不直接写 mtu3 role，避免绕过 tcpm 的 power-role 记账误开升压）；
  `xp11h-usb-perms.service` 开机把 `usb_role` 与 `typec/port0/data_role` 都 chown `root:admin` 664。

**实测**
- 接 PC（USB-C 数据线）：tcpm attach 为 sink，`data_role=[device]`、`power_role=[sink]`，boost disabled；
  `usb_role=device`、UDC `configured`、RNDIS `usb0` UP 10.42.66.66、SSH/充电（`charger online=1`）正常，
  重启后自动恢复（已多次验证）。
- OTG 适配器 + 罗技/联想 USB 鼠标（`17ef:608d` SiGmaMicro）：tcpm 自动切 source/host，
  `mt6370-usb-otg-vbus` enabled 5.05 V，xhci 枚举出 `1-1: 17ef:608d`，`hid-generic` 生成
  `event4` 输入设备，用户确认鼠标可用（host 模式 + 5 V 升压 + HID 全链路通过）。
- 杂牌 PD 扩展坞（HDMI + SD + USB-C/USB-A）：PD 协商 5 V/900 mA 并正常给平板充电（`charger online=1`），
  但扩展坞把自己声明为 source + not_dfp，向它发 PD DR_SWAP 被 `Reject`（`PD RX header 0x964`）；
  强制把 mtu3 切 host（不升压，用扩展坞的 5 V）时 xhci 只看到根 hub，扩展坞内部 hub 不枚举
  （数据通路要等 PD 角色协商）。所以这个扩展坞目前只能充电；HDMI 本来也不支持。
- Type-C/USB 网卡：内核驱动齐全（`r8152`、`ax88179_178a`、`asix`、`cdc_ether`、`cdc_ncm`、`smsc95xx` 等模块在
  `/lib/modules/6.12.114-xp11h-wifi1/kernel/drivers/net/usb/`），理论链路同 OTG 鼠标（Rd → source → 升压 → host）；
  **尚未用真实网卡实测**，且口只有 USB 2.0（千兆网卡上限约 300 Mbps）。
- **已知问题（OTG → PC 切回）**：OTG host（source）模式下 MT6370 TCPC 中断脚出现大量无效中断，
  约 2 分钟后内核报 `irq 67: nobody cared (try booting with the "irqpoll" option)` 并 `Disabling IRQ #67`；
  之后 tcpm 收不到 CC 变化，拔掉 OTG 换 PC 线时会卡在 host/source（`otg-reg enabled`、`charger online=0`），
  不识别 PC。临时恢复：`echo mt6370-tcpc.7.auto > /sys/bus/platform/drivers/mt6370-tcpc/unbind` 再 `bind`
  （立即重新探测，PC 线已插好则恢复 device/RNDIS/充电）；重启也能恢复。根因（TCPC alert 寄存器在
  source 模式下为何持续拉低中断线）待继续抓寄存器/修驱动。
- 开机 adb：目前没有。系统只有 RNDIS 网络（`usb0` + SSH）；内核有 FunctionFS（`CONFIG_USB_F_FS=y`、
  `CONFIG_USB_CONFIGFS_F_FS=y`），但 rootfs 没有 `adbd`，Ubuntu 26.10 仓库也无 `android-tools-adbd`，
  要做需交叉编译 AOSP adbd + 加 `ffs.adb` gadget 功能（未做）。

**开机亮度被调回很暗**
- 现象：设好亮度后重启/关机再开，屏幕变得很暗（实测 `brightness=40`/1023）。
- 原因：空闲 120 s 后 Phosh/gsd-power 熄屏时把 PWM 背光降到 40/1023；若此时关机/重启，
  `systemd-backlight@backlight:backlight` 的 ExecStop 把这个熄屏值存到
  `/var/lib/systemd/backlight/platform-backlight:backlight:backlight`，下次开机恢复 40。
- 修复：`/usr/local/sbin/xp11h-backlight`（`rootfs-overlay`）+ `xp11h-backlight.service` +
  `xp11h-backlight-watch.service`：
  - watcher 每秒读 `/sys/class/backlight/backlight/brightness`，只在 admin Wayland 会话
    `IdleHint=no`（用户活跃）且亮度连续 3 次采样不变时，写入 `/var/lib/xp11h-backlight/brightness`
    （空闲变暗/熄屏的 40 不会覆盖）；
  - `xp11h-backlight.service` 在 `systemd-backlight@backlight:backlight.service` 之后执行 `load`，
    恢复记录值；系统自带的 systemd-backlight 保存值被忽略（不再改它的 drop-in，避免 Windows 仓库文件名带 `:`）。
- 实测：记录 443，重启后 `brightness=443`、`dpms=On`、日志 `xp11h-backlight: restored 443`；
  活跃状态下改到 600 再改回 443，watcher 日志分别 `saved 600`、`saved 443`。

**电量百分比乱跳（96 → 插电脑 99）**
- 原因：`mt6358-gauge` MFD cell 因 XP11H DTS 没有 gauge 子节点而 probe 失败
  （`mt6358-gauge: Failed to locate of_node [id: -1]` / `error -ENODEV: no BATADC IIO channel`），
  `mt6370-battery` 回退到 MT6370 的 VBAT ADC + 20 个点的 T1100 1S OCV 表（无电流补偿）：
  一插充电器端电压立刻抬高就跳 96→99，负载大时电压掉又往下跳。
- 修复（`patches/0103`）：在 `&pmic` 下加 `gauge`（`mediatek,mt6358-gauge`，
  `io-channels = <&pmic_adc MT6358_AUXADC_BATADC>`，`io-channel-names = "bat_adc"`，
  `mediatek,car-tune-value = <100>`、`mediatek,r-fg-value = <5>`），电池曲线使用 XP11H 原厂
  live DT 的 `battery0_profile_t2`（101 点 `<放电 0.1 mAh, OCV 0.1 mV, 内阻 0.1 mOhm>`；
  原表首点 640（PSEUDO100 偏移），已统一减 640 → 0..6848 mAh，满 OCV 4.308 V 对应 100%，
  3.545 V 对应 0%）。gauge 用 PMIC BATADC（BATSNS/3，15-bit）读电压、FGADC_CUR_CON0 读电流，
  按 `OCV = VBAT - I*R(SOC)` 两次迭代做 IR 补偿后再查表。
- 实测：dmesg `mt6358-gauge: battery profile: 101 points, qmax 68480 (0.1 mAh)`；
  `mt6358-gauge: vbat 4354 mV, current 149 mA, ocv 4346 mV, capacity 100%`；
  `mt6370-battery` 的 capacity/voltage_now/current_now/status 改由 gauge 提供。
  仍是 OCV 估算（无库仑计），但不再因插拔充电器瞬间大幅跳变；待用户日常放电观察确认。

**当前 boot（p29，rev3 最终版）**
- `boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`，sha256
  `46aaf65bd9cc7877b3777264fedb1228c8a26d4caab46780a21f4ccbeb9da049`；
  内核 `Image-usb2`（`#27 SMP PREEMPT Sun Dec 27 22:11:39 CST 2026`，sha256
  `9c92cddcbea3e57638cf2c5ef5c15dbc95d3c938ddc015062ffb64b0e318a0e8`，50700800 B，在 #24 基础上增加
  `patches/0104` fbcon 补丁，其余同 #24）；DTB 62953 B（摄像头 + USB OTG/TCPC + gauge）；initramfs 1,937,985 B
  （含原厂 `logo.bin` 充电图标）。
  cmdline `bootopt=64S3,32N2,64N2 panic=10 quiet loglevel=0 systemd.show_status=0 udev.log_level=3 root=/dev/mmcblk0p37 rootwait rw maxcpus=8 regulator_ignore_unused ramoops.mem_size=0 ramoops.console_size=0`。
  备份：`/root/boot-p29-cam3-backup.img`（8b1e162a…）、`/root/boot-p29-usb1-backup.img`（179c6a24…）、
  `/root/boot-p29-usb2-backup.img`（877be8de…）以及 `/root/boot-p29-charger{,-2..12}-backup.img`。

### 8.14 2026-12-27 晚：修复「插充电线关机又自动开机」与「重启后亮度变很暗」

**插充电线关机后自动开机（boot_reason=1 充电启动模式）**
- 日志证据：19:42:01 `systemctl poweroff` 完成，17 秒后 19:42:18 内核以 `boot_reason=1`（充电启动）再次启动；
  19:40 那次同样；正常 `reboot`/按键开机是 `boot_reason=4/0`。原因是 MTK LK/PMIC 在检测到充电器/USB VBUS 时，
  关机后会进入 charger boot 模式重新加载 boot 分区内核；原厂 Android 的 ramdisk init 识别它并留在充电 UI，
  我们的 mainline initramfs 忽略 `boot_reason` 直接 `switch_root` 到 Ubuntu，表现为关机十几秒后自动进系统。
- 修复：`scripts/make_xp11h_initramfs.sh` 在 `boot_reason=1` 且 `p37` 已存在有效 rootfs（`/sbin/init`，避免跳过首次
  Android->Ubuntu 部署）时，不建网络、不挂 rootfs，运行静态 aarch64 helper `scripts/xp11h-charger.c`：
  - 关闭背光（brightness=0、bl_power=4）和 DSI DPMS Off，保持黑屏低功耗；
  - 不配置 RNDIS/configfs gadget，PC 不会看到网络/默认路由，充电仍由内核 MT6370 驱动完成；
  - 长按电源键 3 秒（读 `/dev/input/event*` 的 `KEY_POWER`）→ `reboot(RB_AUTOBOOT)` 进入正常 Ubuntu；
  - `/sys/class/power_supply/mt6370-charger/online` 连续 5 秒为 0（拔掉充电器）→ `reboot(RB_POWER_OFF)` 断电。
- 实测（新 boot，initramfs 1,610,179 B）：`systemctl poweroff`（插 USB 线）后 2 分钟以上 10.42.66.66 与
  192.168.100.174 均不可达、PC 上 RNDIS 路由消失（不再自动进 Ubuntu）；长按电源键 3 秒后正常重启进入 Ubuntu
  （`boot_reason=0`，充电/RNDIS/服务都正常）。拔充电器 5 秒自动断电逻辑已写入，尚未单独拔线验证。
- 限制：充电模式屏幕是黑的（没有电池图标 UI），长按 3 秒开机；若 helper 异常，长按电源键约 10 秒可硬件复位。

**重启后亮度变很暗（40/1023）——亮度 watcher 的 bug**
- 原因：Phosh 空闲时先把背光压到最低档 40/1023，此时 logind `IdleHint` 仍是 `no`、DPMS 仍是 `On`；
  之前的 watcher 只判 `IdleHint=no` 且稳定 3 次，把 40 也当成用户亮度写进 `/var/lib/xp11h-backlight/brightness`。
  日志可见 15:47–19:53 一直在 `saved 40` / `saved 333` 间反复覆盖，19:53 存成 40，19:54 重启即 `restored 40`。
- 修复：watcher 增加条件 `DPMS=On` 且亮度 `>=60`（忽略 40 空闲暗档）。实测：重启 `restored 409`；
  空闲调暗时 `brightness=40` 持续数十秒，`saved` 保持 409 不再被覆盖。
- 新版 rootfs 镜像已用 `debugfs` 把修复后的 `/usr/local/sbin/xp11h-backlight` 写回 ext4 镜像（其余文件不变）。

**最终包 rev2（v2026.12.27，已被 8.15 rev3 取代）**
- boot：`boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`，sha256
  `f0b9bfa1a65ebbb18080801f57c19f453908a349395d4ac9823d7e8c4deeb6e6`（Image-usb2 #24 + gauge DTB + 新 initramfs）
- rootfs：`xp11h-rootfs-20261227.img.gz`（单文件不分卷，1,689,157,065 字节，sha256
  `d88ca4d634be96d207d33f998a3373a4c7658b9c3a76c497364a3441a9bff1de`；解压后 4,747,952,128 字节 ext4，
  sha256 `794064c8a2b99e872e4b5f4e0006a4b0921e45d04007166d49a09f973c2248b6`）
- Phosh 0.58 长按电源键菜单只有 Power Off（+ Suspend），没有 Restart；重启入口在顶部下拉快捷设置/系统菜单
  底部的 `Restart…`（`panel.restart`，会弹 end-session 对话框），或终端 `systemctl reboot`。

### 8.15 2026-12-27 深夜：充电模式 UI/按键修复、开机企鹅与红字、空闲调暗 → 最终 rev3

**充电模式界面与电源键（rev3）**
- 问题：rev1 充电模式黑屏，长按 3 s 开机体验差；rev2 在 fb0 画横排电池+右侧正极+下方百分比+`CHARGING`，
  用户反馈“不对称、不符合原有逻辑”，且长按 3 s 不生效、仍要按十几秒再按几秒才进系统；开机出现红字英文。
- 调试：给 helper 加可选持久日志（仅 `-DXP11H_CHARGER_DEBUG` 时把 4 KiB 环形缓冲写到 expdb 分区
  `/dev/mmcblk0p4` 偏移 4 MiB；正式版默认关闭，不碰 expdb）。实测读回：
  `xp11h-charger start` → `fb 1200x1920 bpp=32 stride=4800` → `open_inputs nfds=2` →
  `ev fd=0 code=116 val=1` → `power press` → `ev fd=0 code=116 val=0` → `power release held=9036` →
  `reboot RB_AUTOBOOT`。说明 input 设备（`mtk-pmic-keys` 的 `KEY_POWER`=116）正常，helper 也确实收到按键，
  但旧逻辑只在松手时判定且门槛高，用户实际按了约 9 秒松手才重启；此时已非常接近 MT6358 PMIC 硬件长按复位
  （DT `power-off-time-sec=<10>`），继续按住跨重启就会被硬件复位，看起来像“长按十几秒再按几秒才进系统”。
  第二次调试（rev3 中间版）读回 `power release held=297`（<0.8 s 松手，仅亮屏）→ `power press` →
  `reboot RB_AUTOBOOT on hold`，确认按住计时路径生效并成功重启进 Ubuntu（`boot_reason=0`、亮度恢复 358）。
- 最终逻辑：`<0.8 s` 松手只亮屏约 8 s；按住 `≥1.8 s` 立即 `reboot(RB_AUTOBOOT)`（不必等松手）；按住
  `≥0.8 s` 松手也重启。取消防跨 PMIC 10 s 硬复位的长按等待。重启前清空 `/dev/fb0` 并向
  `/sys/class/vtconsole/vtcon*/bind` 写 0 解绑 fbcon，避免内核 `reboot: Restarting system` 在屏幕闪一行英文。
- 界面：`draw_charging_screen()` 改为**竖排电池**（顶部正极帽、下方电池主体从底部按电量填充，主体下方百分比
  文本），整体在 1200×1920 上水平+垂直居中，去掉 `CHARGING` 英文；进入充电模式显示约 10 s 后熄屏。
- 说明：`loglevel=5` 时充电模式启动阶段 fbcon 仍可能先画企鹅/少量内核消息，随后 helper `memset(fb,0)` 清屏
  覆盖为充电界面；init 脚本的 stdout/stderr 仍重定向到 `/dev/null`。

**开机 8 个企鹅消失与红字**
- 企鹅消失原因：rev2 为隐藏充电模式 initramfs 英文加了 `quiet loglevel=0`；`fbcon.c` 在
  `console_loglevel <= CONSOLE_LOGLEVEL_QUIET (4)` 时不画 logo（`logo_shown = FBCON_LOGO_DONTSHOW`）。
  改为 `loglevel=5 systemd.show_status=0`：保留 logo（默认 8 个 = `num_online_cpus()`），不打印
  notice/info 级英文且 systemd 不输出状态/失败红字。
- 红字根因（journal）：`basic.target: Found ordering cycle: xp11h-grow-root.service/start after basic.target`
  （unit 同时 `Before=basic.target` 与 `WantedBy=multi-user.target`）；`systemd-timesyncd[289]: Failed to connect
  to bus: Permission denied` → `Failed to start`（原版 unit `DefaultDependencies=no`、`Before=sysinit.target`，
  在 `dbus.socket` 之前启动）；`systemd-networkd[370]` 同样在 dbus.socket 前启动失败一次再自动重启成功。
- 修复：`rootfs-overlay/etc/systemd/system/systemd-timesyncd.service` 完整覆盖（`After=systemd-sysusers.service
  dbus.socket`、`Before=time-set.target shutdown.target`、`Wants=time-set.target dbus.socket`；drop-in 里的空
  `Before=` 实测无法清掉主 unit 的 `Before=sysinit.target`，所以用完整覆盖，drop-in 只留 `RestartSec=3`）；
  `systemd-networkd.service.d/10-xp11h-dbus.conf` 加 `After=dbus.socket` / `Wants=dbus.socket`；
  `xp11h-grow-root.service` 去掉 `Before=basic.target`（并放入 overlay）。实测重启后 journal 无 ordering cycle、
  无 `Permission denied`、无 `Failed to start`，`systemctl --failed` 0 个，timesyncd/networkd 首次即 active。

**空闲约 20 秒后亮度又变暗（用户反馈“亮度还原”）**
- 开机日志显示 `xp11h-backlight: restored 358`，保存值一直 358；但空闲后 `brightness=40`、`IdleHint=no`/`DPMS=On`
  时 Phosh 的 `idle-dim=true` 会把硬件背光压到 40/1023（熄屏前调暗）。用户观感就是亮度又回去了。
- 修复：`gsettings set org.gnome.settings-daemon.plugins.power idle-dim false`，`xp11h-provision-admin` 同步改为
  `false`（系统 dconf `/etc/dconf/db/local.d/00-xp11h` 本来也是 false，但 admin 用户 dconf 里是 true 优先级更高）。
  实测空闲 80 s 期间 `brightness` 保持 358，约 21 s 后 `IdleHint=yes` → 紧接着 DPMS Off；唤醒仍为 358。
  最终 rootfs 镜像内 `/home/admin/.config/dconf/user` 已替换为改好 `idle-dim=false` 的设备文件（仅此 1 字节不同）。

**最终包 rev3（v2026.12.27，boot 哈希已由 8.16 更新为 `46aaf65b…da049`）**
- boot（8.15 中间版）：`f5d962e788473f9c03348542f7e8ee752e4f8e414413a7fc5e5ac5d47c368bc7`（32,554,432 B；Image-usb2 #24 + gauge
  DTB + initramfs 1,650,437 B）
- rootfs：`xp11h-rootfs-20261227.img.gz`（单文件不分卷，**1,689,147,208 字节**，sha256
  `ccaaf6fcdb08287d5723b82b37560bb927bba7e31480a0de758fbfe000615061`；解压后 4,747,952,128 字节 ext4，
  sha256 `c351e69f0eec6eb961594018f8fb7ff38029dd9f3a87f8d672e735c622b3d55a`）。在 rev2 rootfs 基础上用 debugfs
  写入：admin dconf `idle-dim=false`、`xp11h-provision-admin`、timesyncd 完整覆盖与 drop-in、networkd drop-in、
  grow-root unit；`e2fsck -fy` 干净（61,570 inodes，1,028,011/1,159,168 blocks），`gzip -6` 重压。
- 其余功能（8.13/8.14）不变。

### 8.16 2026-12-27 深夜最终收尾：原厂充电图标、充电模式直接 switch_root、屏幕零日志（rev3 final）

**充电模式只能 reboot 会挂死 → 按原厂做法直接继续启动**
- 调试日志（expdb）：`boot on hold` / `reboot RB_AUTOBOOT` 后最多记录到 `quiet_reboot: calling reboot`，随后设备
  卡住，必须长按约 10 s 让 PMIC 硬复位再开机（实测 `boot_reason=0`），说明在这台 DRM/fbdev 的充电模式下
  `reboot(RB_AUTOBOOT)` 不会完成；无论是否清屏、关屏、写 `/proc/sys/kernel/printk`、解绑 fbcon 都一样。
  在 Ubuntu 里 `systemctl reboot`/`reboot` 正常（boot_reason=4），唯独充电 initramfs 环境会挂。
- 原厂 Android/LK 的长按开机也不是重启内核：charger 设置 `sys.boot_from_charger_mode=1` 后 init 停止 charger
  服务并继续启动系统。照此改成：helper 长按（按住 ≥1.5 s，或按住 ≥0.8 s 松手）清 fb 并 `exit(0)`；
  `make_xp11h_initramfs.sh` 收到 rc=0 后不再 `while true`，直接落入正常 RNDIS + 挂 rootfs + `switch_root`
  路径，从同一个内核直接启动 Ubuntu（cmdline 仍带 `boot_reason=1`，系统不关心）。实测 expdb 日志：
  `power press → release held=258 → power press → boot on hold → boot_system: clear fb, exit(0) for switch_root`，
  随后 10 余秒进入 Ubuntu（RNDIS/Wi-Fi/服务正常）。
- 拔充电器 5 s 自动断电实测有效：expdb `charger removed: poweroff` 后设备离线，power 键可正常冷启动（boot_reason=0）。

**充电界面最终版：原厂 logo.bin 第 2 帧（不是自己画的电池/圆环）**
- 走了一圈：v1 黑屏 → v2 自绘横排电池+`CHARGING` → v3 竖排双色电池 → 尝试 Android charger 的
  `/system/etc/charger/1200x1920` 圆环/百分比 PNG → 又尝试 `logo.bin` 的 v1 电池填充动画；用户均反馈“和原来不一样”。
  最终用户贴出原厂界面照片：**绿色闪电电池 + 光斑背景 + 右下角沙漏**——正是 `logo.bin` 的第 2 帧
  （`get_actual_logo_index(ANIM_V0_BACKGROUND_INDEX=1)`，单 bin +1 → idx 2）；照片里的
  “device has been unlocked…” 是解锁 bootloader 的 Android 验证警告文字，不属于充电图本身。
- 从 `android10-gapps完整包/logo.bin` 解出该帧（1920×1200 逻辑横屏），保存为
  `scripts/charger-assets/lk_charge.png`（145 KB），`scripts/make_charger_assets.py` 在构建 initramfs 时转成
  raw RGBA 放到 `/usr/share/xp11h-charger/lk_charge.rgba`；`xp11h-charger.c` 以与 Phoc 相同的 panel orientation
  （DT `rotation=<90>` → Right Side Up，逻辑画面顺时针旋转 90° 写入 1200×1920 的 `/dev/fb0`）整屏绘制，
  方向与原厂横屏一致。显示约 10 s 后熄屏，短按亮屏约 8 s。正式版 helper 关闭 `XP11H_CHARGER_DEBUG`，不写 expdb。
- 调试日志工具：`-DXP11H_CHARGER_DEBUG` 时把事件写 `/dev/mmcblk0p4` 偏移 4 MiB（expdb p4，20 MiB；不影响分区表）。

**屏幕彻底无日志（保留 8 个企鹅 logo）**
- 需求：屏幕上不显示任何日志，包括开机内核/systemd/udev 英文与红字，但保留开机企鹅 logo。
- 方案：cmdline 改为 `quiet loglevel=0 systemd.show_status=0 udev.log_level=3`（内核/用户态日志全部不打屏）；
  但 `fbcon.c` 原来在 `console_loglevel <= CONSOLE_LOGLEVEL_QUIET (4)` 时不画 logo，因此增加内核补丁
  `patches/0104-fbcon-keep-boot-logo-with-quiet-loglevel-0.patch`：删除 `fbcon_init()` 里
  `if (logo_shown < 0 && console_loglevel <= CONSOLE_LOGLEVEL_QUIET) logo_shown = FBCON_LOGO_DONTSHOW;`
  两行，让 quiet/loglevel=0 时仍绘制 `num_online_cpus()`=8 个企鹅 logo。
- 内核重建为 `6.12.114-xp11h-wifi1 #27`（`make LOCALVERSION=` 保持模块 vermagic 无 `+` 后缀），sha256
  `9c92cddcbea3e57638cf2c5ef5c15dbc95d3c938ddc015062ffb64b0e318a0e8`，50700800 B；DTB 未变。
  实测正常启动：8 个企鹅、无任何文字/红字，Wi‑Fi/蓝牙模块加载正常（lsmod 3 个）、`systemctl --failed` 0 个、
  亮度恢复 459；从充电模式长按进系统：清屏后黑屏直接到 Phosh（不重启内核，无日志）。用户确认“说得过去了”。

**最终包 rev3 final（v2026.12.27）**
- boot：`boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`，sha256
  `46aaf65bd9cc7877b3777264fedb1228c8a26d4caab46780a21f4ccbeb9da049`（33,554,432 B；Image-usb2 #27 + `0104`
  fbcon 补丁 + gauge DTB + initramfs 1,937,985 B：原厂充电图标 + exit(0) 直接 switch_root）
- rootfs（8.16 时）：`xp11h-rootfs-20261227.img.gz`（单文件不分卷，**1,689,147,208 字节**，sha256
  `ccaaf6fcdb08287d5723b82b37560bb927bba7e31480a0de758fbfe000615061`；解压后 4,747,952,128 字节 ext4，
  sha256 `c351e69f0eec6eb961594018f8fb7ff38029dd9f3a87f8d672e735c622b3d55a`）；8.17 再次更新为含
  EM3071x/摄像头修复的 rootfs（见下）。
- 其余功能（8.11–8.14）不变。

### 8.17 2026-12-28：EM3071x 红外测距不再常开；摄像头偏红根因修复（AWB 黑电平顺序）

**EM3071x 红外一直探测**
- 问题：EM3071x 的 `CFG`（寄存器 0x01）原驱动 probe 时写 `0xB6`（PS 0xB0 + ALS 0x06）并一直保持，
  PS 红外发射器在芯片内连续测量（iio-sensor-proxy 再持续轮询），所以红外不是只在需要时探测。
- 验证寄存器位：在设备上临时 unbind 驱动后用 i2c-smbus 实测：`CFG=0x06`（仅 ALS）时 ALS 正常刷新
  （33→35）而 PS_DATA 冻结在旧值；`CFG=0xB6` 才同时刷新 PS/ALS（说明 0x06=ALS，0xB0=PS）。
- 修复（`patches/0105-iio-em3071x-only-pulse-proximity-on-demand.patch` + 重编
  `updates/em3071x/em3071x.ko`）：probe/初始化只写 `CFG=0x06`（仅 ALS，无红外发射）；只有读取
  `IIO_PROXIMITY`（`in_proximity_raw`）时才临时写 `CFG=0xB6`，`msleep(50)` 等 PS 测量，
  读 `PS_DATA` 后立即写回 `CFG=0x06` 关闭 PS，整个操作在 mutex 内。实测重载后 ALS 正常
  （678/680/681），proximity 按需读取 50/52，iio-sensor-proxy active。

**摄像头偏红**
- 根因确认：libcamera 0.7 软 ISP 的 `DebayerCpu` 在 CCM/增益 LUT 中**先乘 AWB 增益再在 gamma 表里减黑电平**，
  而 `src/ipa/simple/algorithms/awb.cpp` 却用 `(sum - blackLevel*nPixels)` 的已减黑电平通道和算增益
  `gain = (G-b)/(R-b)`；输出实际为 `gain*raw - b = (G-b) + b*(gain-1)`，增益>1 时多出 `b*(gain-1)`
  的红色/品红偏移，越暗增益越大越偏红。原静态 CCM 对角矩阵只是按正常亮度折中。
- 修复（`libcamera/0001-ipa-simple-fix-awb-gains-and-init-params.patch`，重编
  `/usr/lib/aarch64-linux-gnu/libcamera/ipa/ipa_soft_simple.so`，已放入 rootfs-overlay 与 rootfs 镜像）：
  1. `awb.cpp`：不再减黑电平偏置，直接用原始 RGB 和 `sum_g/sum_r`、`sum_g/sum_b` 计算增益
     （与 debayer 的“先增益后减黑电平”严格匹配，输出 `gain*raw-b` 对灰世界等于 `G-b`）；
  2. `soft_simple.cpp`：`configure()` 末尾用已配置的 blackLevel/gamma 设置 `DebayerParams` 并 `setIspParams.emit()`，
     保证 `SoftwareIsp::debayerParams_` 在首帧前已初始化（否则首帧可能读到未初始化内存中
     `blackLevel>1`，导致 `DebayerCpu::updateGammaTable()` 的 `gammaTable_[blackIndex]` 越界触发
     `std::array` 断言崩溃；该问题在原 IPA 上偶发，修改 AWB 后更易暴露，日志见
     `/usr/include/c++/15/array:210 Assertion '__n < this->size()' failed`）。
  3. 去掉 tuning 里的静态 CCM 折中：`/usr/share/libcamera/ipa/simple/{gc8034,imx214}.yaml` 恢复标准
     `BlackLevel/Awb/Adjust/Agc`（不启用 Ccm，也降低 CPU 开销）。
- 构建：WSL 装 `g++-aarch64-linux-gnu`，用 Ubuntu libcamera 0.7.0 源码（GitHub v0.7.0 / Launchpad orig tar
  与设备一致）+ 从 `libcamera-dev:arm64 0.7.0-1ubuntu2` 取公共和 IPA 头文件，直接编译
  `src/ipa/simple/` 5 个算法 + `src/ipa/libipa/` 源文件链接设备 `libcamera.so.0.7.0` /
  `libcamera-base.so.0.7.0` 得到 `ipa_soft_simple.so`（446,600 B，已替换设备与 rootfs-overlay）。
- 实测：设备上部署后 `cam -c 1`（imx214）与 `cam -c 2`（gc8034）各多次 25 帧捕获均 rc=0、无崩溃：
  imx214 R/G=0.980–0.981、B/G=0.987–0.988；gc8034 R/G=0.964–0.987、B/G=0.960–0.985（此前偏红时
  R/G 可达 1.10–1.66）。不再依赖静态 CCM；AWB/AGC 仍未完整标定，暗光可能有轻微残差。

**最终 rootfs 更新（含上述两项）**
- `xp11h-rootfs-20261227.img.gz`：单文件 **1,689,223,140 字节**，sha256
  `dd915744d0e9a5ae501d6e516e18fbee24c78823496d6a55cd2660754ea7ca02`；解压后 4,747,952,128 字节，
  sha256 `19a8a7c9185289c4bc38ff02b47a92fdaec9c42bcf5b9783b5ccb37e5abf0b13`。用 debugfs 在 8.16 rootfs 中替换：
  `/lib/modules/6.12.114-xp11h-wifi1/updates/em3071x/em3071x.ko`、
  `/usr/lib/aarch64-linux-gnu/libcamera/ipa/ipa_soft_simple.so`、
  `/usr/share/libcamera/ipa/simple/{gc8034,imx214}.yaml`；`e2fsck -fy` 干净（61,570 inodes，1,028,077/1,159,168 blocks），
  `gzip -6` 重压。boot 不变（`46aaf65b…da049`）。
