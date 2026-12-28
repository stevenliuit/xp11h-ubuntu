# AGENTS.md — XP11H Ubuntu 26.10 + Phosh 移植项目（Seewo XP11H / MT6771）

给 opencode 代理的规则。开始会话时先读。

## 这是什么

把 mainline Linux（6.12）移植到 **Seewo XP11H 学习平板**
（SoC **MT6771 / MT8788 = Helio P60/P70**，GPU **Mali-G72 MP3 Bifrost**，
10.1" 1200×1920 竖屏，120 GiB eMMC）的仓库，目标：
**Ubuntu 26.10 + Phosh 触摸平板**（触摸/显示/Wi‑Fi/蓝牙/音量键/充电/USB‑C 可用）。

- 本仓库最初由同 SoC 的 **Fplus T1100** 移植项目（`t1100-ubuntu`）派生，
  现在所有设备适配都针对 **XP11H**：DTS `mt6771-seewo-xp11h.dts`、
  `patches/0083..0103`、`configs/xp11h*.fragment`、`rootfs-overlay/xp11h-*`。
- 完整移植记录与实测见 **`docs/xp11h-port.md`**（中文）；刷机见 **`FLASHING.md`**。

## 硬件速查（XP11H）

- SoC：MT6771（4×Cortex-A73 + 4×Cortex-A53），RAM 8 GiB，eMMC 120 GiB（mmcblk0）
- 显示：Himax HX8279D MIPI-DSI 1200×1920（竖屏原生），`panel-seewo-xp11h`
- 触摸：Goodix GT9110 @ i2c0 0x5d（EINT GPIO1，复位 GPIO2）
- 充电：MT6370 sub-PMIC（i2c5 0x34）+ MT6358 ADC
- 电量计：MT6358 gauge（`&pmic/gauge`，`patches/0103`）：PMIC BATADC（BATSNS/3）+ FGADC 电流 + XP11H 原厂
  `battery0_profile_t2`（101 点，容量统一减 640，qmax 68480=6848 mAh），`OCV=VBAT-I*R(SOC)` IR 补偿。
  缺这个节点时 mt6358-gauge probe 失败，mt6370-battery 回退 MT6370 VBAT ADC + 20 点 T1100 OCV 表，
  会出现一插充电器就 96→99 的跳变
- USB-C：MT6771 mtu3（`11201000.usb`）+ xHCI（`11200000.usb`）+ MT6370 TCPC（alert GPIO41，`patches/0102`）；
  tcpm 经 connector↔`&ssusb` 端点图驱动 mtu3 role-switch；OTG 5 V boost（`mt6370-usb-otg-vbus`，必须是
  charger 子节点）归 tcpc `vbus-supply` 管理（source 才开），`&ssusb` 不要加 vbus-supply；`i2c-mt65xx`
  只查控制器自身 `vbus-supply`（`patches/0101`，否则 i2c5 递归扫到 tcpc 的 vbus-supply 会永久 deferred）。
  USB 2.0 High-Speed only，**无 DP Alt Mode（不能 HDMI 输出）**。实测：接 PC = sink/device + RNDIS usb0
  + 充电；USB-C OTG 转接头 + 鼠标 = 自动 source/host + 5.05 V boost + HID 可用；杂牌 PD 充电扩展坞
  只充电（拒绝 DR_SWAP，hub/SD 不枚举）；Type-C/USB 网卡驱动齐全（r8152/ax88179/asix/cdc_ether/cdc_ncm）
  但未实测；ADB gadget 未启用（无 adbd，接电脑走 RNDIS+SSH）。
  **已知问题**：OTG source 模式约 2 分钟后 MT6370 TCPC 中断风暴被内核禁用（`irq 67: nobody cared`），
  之后换回 PC 线可能卡在 host/source；临时重绑 `mt6370-tcpc.7.auto`（unbind→bind）或重启恢复
- 亮度持久化：空闲时 Phosh 把背光压到 40/1023 而 IdleHint 仍可能为 no、DPMS 仍为 On；
  `/usr/local/sbin/xp11h-backlight` watcher 只在 DPMS=On、IdleHint=no、亮度>=60 且稳定 3 次采样后保存到
  `/var/lib/xp11h-backlight/brightness`（忽略 40 暗档），`xp11h-backlight.service` 在 `systemd-backlight`
  之后恢复（别删；系统自带 `systemd-backlight` 只会在熄屏时保存 40）。另将 admin/系统 dconf 的
  `idle-dim` 设为 `false`（默认空闲 20 s 会把背光压到 40/1023，看起来像亮度被还原；现在保持用户亮度直到
  120 s DPMS Off）。
- 关机充电：插着充电线/USB 关机时 MTK LK/PMIC 17 s 后以 `boot_reason=1` 重新启动内核进入充电启动模式；
  `scripts/make_xp11h_initramfs.sh` 生成的 initramfs 在 boot_reason=1 且 rootfs 已有 /sbin/init 时
  运行静态 `xp11h-charger`（`scripts/xp11h-charger.c`）：不挂 rootfs、不建 RNDIS；显示原厂 `logo.bin` 第 2 帧
  （绿色闪电电池+光斑+沙漏，`scripts/charger-assets/lk_charge.png`，1920×1200 逻辑画面旋转 90° 写入
  1200×1920 面板 fb0，与 Phoc panel orientation 一致），显示约 10 s 后熄屏；短按电源键（<0.8 s 松手）亮屏约 8 s；
  长按约 1.5 s 或按住 ≥0.8 s 松手即 `exit(0)`，init 继续正常 RNDIS + `switch_root` 直接进 Ubuntu（不要用
  `reboot()`：这台 DRM/fbdev 从充电模式调 reboot/关屏再 reboot 都会挂死）；拔充电器 5 s 后 poweroff。
  调试版可用 `-DXP11H_CHARGER_DEBUG` 把事件写到 expdb p4 偏移 4 MiB（正式版关闭，不写 expdb）。首次
  Android->Ubuntu 部署（rootfs 为 `/xp11h-rootfs.img.gz`）不会进充电模式。
- 开机屏幕无日志：cmdline `quiet loglevel=0 systemd.show_status=0 udev.log_level=3`；内核 `patches/0104`
  改 `fbcon.c` 使 quiet/loglevel=0 下仍画 8 个企鹅 logo，但不输出任何内核/systemd/udev 文字日志/红字。
  rootfs 内 `/etc/systemd/system/systemd-timesyncd.service` 完整覆盖为 `After=dbus.socket`（原版 Before=sysinit
  会在 dbus 前启动报 `Failed to connect to bus: Permission denied`），`systemd-networkd.service.d/10-xp11h-dbus.conf`
  同样 `After=dbus.socket`，`xp11h-grow-root.service` 去掉 `Before=basic.target` 顺序环。
- 助手 `xp11h-usb-host on|off|status` 走 `/sys/class/typec/port0/data_role` 向 tcpm 请求 DR_SWAP；
  `xp11h-usb-perms.service` 让 usb_role 与 typec data_role 对 admin 可写
- Wi‑Fi/蓝牙：MT6631（CONSYS_6771，wmt_drv + wlan_drv_gen3 + t1100_bt）
- 按键：音量- = SoC keypad（0x10010000，轮询模块 `xp11h_kpd`）；
  音量+ = PMIC HOMEKEY（DT 改为 `KEY_VOLUMEUP`）；电源 = PMIC PWRKEY
- 加速度计：InvenSense MPU-6500 @ i2c1 0x68（无 INT 线，iio hrtimer 触发）
- SD 卡：MSDC1（mmc@11240000），卡检测 GPIO3
- 声卡：MT6771 AFE 0x11220000 + MT6358 codec（`mt6771-mt6358`）
- 扬声器：MT6358 LoudSPK → 外置功放，使能 GPIO177（DTS `amp-gpios`，`patches/0096`，DAPM `Speaker Amp` 控制）— 已适配
- 红外（护眼）：EM3071x ALS/PS 已用 i2c-gpio + IIO 驱动修好；IR TX（`irtx@1100d000` + `irtx_pwm`/GPIO90 + `irtx_ldo`）— 未适配
- 3.5mm 耳机孔：MT6358 ACCDET 外置模块 `xp11h_accdet` + `xp11h-jackd` 自动换路 — 3 段耳机已适配，4 段带麦未测
- 摄像头：IMX214（cam0，i2c-gpio GPIO103/104，0x10，4-lane CSI0/SENINF1/CAMSV `1a050510`，1920×1080）与
  GC8034（cam1，i2c-gpio GPIO105/106，0x37，**2-lane** CSI1/SENINF3/CAMSV `1a051510`，lane mux 0x09，
  3264×2448，link 720 MHz，原厂寄存器表）→ `mtk-seninf`/`mtk-camsv`/`phy-mtk-mipi-csi-0-5-mt8183`（来自
  `vpavlin/mt8183-camera`，模块在 `/lib/modules/6.12.114-xp11h-wifi1/updates/camera/` 开机自动加载）→
  libcamera 0.7.0 simple pipeline + 软件 ISP（`/etc/libcamera/configuration.yaml`，`mode: cpu`）→
  PipeWire（`libspa-0.2-libcamera`）→ xdg-desktop-portal Camera → Chrome（`google-chrome-root` 带
  `--enable-features=WebRtcPipeWireCamera`；admin login keyring 空密码由 gnome-keyring drop-in 解锁）
- 关机慢（偶发 ~90 s）：SDDM 自动登录的 Phosh 会话结束时 `gnome-session-init-worker` 偶尔不响应 SIGTERM；
  `/etc/systemd/system.conf.d/10-xp11h-shutdown.conf` 的 `DefaultTimeoutStopSec=10s` 把上限压到 10 s，别删

## 规则

1. **不要刷写** `preloader` / `lk` / `tee` / `nvram` / `md1img` / `seccfg`；
   刷 `boot`（p29）/`userdata`（p37）之前先备份并核对 sha256。
2. 不碰 MTK 的 SoC 固件分区；NVRAM 文件（`WIFI`/`WIFI_CUSTOM`/`BT_Addr`）从
   `/mnt/vendor/nvdata/APCFG/APRDEB/` 读取，rootfs 里有副本。
3. 触摸/显示/按键/声卡/加速计等改动必须**上机实测**后再写进文档。
4. 避免高风险启动实验：当前为单次启动（boot p29 直接放 wifi 内核 + 内核直编 DTB，不含
   `mblock-*` 节点 + initramfs）；刷 boot 前备份旧 boot 并核对 sha256。
5. 文档统一用**中文**，型号统一写 **XP11H**。
6. 提交原子化：一个提交 = 一件事；提交时写明确路径，不 `git add -A`。
7. 推送到 `https://github.com/stevenliuit/xp11h-ubuntu`（`origin`）——这是用户仓库；
   不要推送到旧的 `py6on/t1100-ubuntu`。
8. 编译内核/工具在 WSL（`Ubuntu-24.04`）里做：
   - 内核源码 `/home/steven/seewo/linux-6.12.114/`
   - 输出 `/home/steven/seewo/out-t1100/`
   - 注意 `make LOCALVERSION=` 去掉 git 脏树带来的 `+` 后缀，保证模块 vermagic 匹配。
9. 设备通过 USB RNDIS 访问：主机 `10.42.66.100/24`，设备 `10.42.66.66/24`，
   SSH `root/password`（2026-12-26 起密码为 `password`）。
10. 不要在蓝牙上做 power off/on 或 `hciconfig hci0 down/up` 热复位；控制器挂了
    只能 kexec/冷启动恢复。

## 已知缺口（待做）

- 摄像头画质：AWB/AGC 未标定、gc8034 无 libcamera sensor helper；软 ISP 的 AWB/debayer 黑电平顺序导致偏红，已用
  `/usr/share/libcamera/ipa/simple/{gc8034,imx214}.yaml` 的 CCM 对角矩阵缓解（正常亮度基本中性，暗光仍有残差）；
  仅 8-bit Bayer 输出（12-bit 报错）；gc8034 仅 3264×2448、IMX214 仅 1920×1080 模式（CPU 软件 ISP）；
  `cam -l` 编号顺序重启后可能对调；详见 `docs/xp11h-port.md` 8.11/8.12
- 红外护眼发射（IR TX）：`irtx@1100d000` + `irtx_pwm`（PWM_A/GPIO90）+ `irtx_ldo`
- 4 段带麦耳机：`headset` 状态已能识别，麦克风通路/线控按键未实测
- BLE：控制器固件拒绝 LE 扫描（0x12 Command Disallowed），需 MTK 私有初始化序列
- USB-C host/OTG 遗留：OTG source 约 2 分钟后 TCPC IRQ 风暴被内核禁用（换 PC 线卡 host，重绑
  `mt6370-tcpc.7.auto`）；PD 充电扩展坞拒绝 DR_SWAP（只能充电，hub/SD 不可用）；
  Type-C/USB 网卡未实测（USB 2.0 上限）；ADB gadget（ffs.adb + 交叉编译 adbd）未做
- 电量计仍为 OCV 估算（无库仑计）；亮度 watcher 依赖 Phosh/logind IdleHint
- 最终发行版 `v2026.12.27`（rev3）资产：`boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`
  （`46aaf65b…da049`，内核 #27 + `0104`）与 `xp11h-rootfs-20261227.img.gz`（1,689,223,140 字节，`dd915744…a7ca02`；
  解压后 `19a8a7c9…abf0b13`），含原厂充电图标/按键、开机无日志仅企鹅、亮度 `idle-dim=false`、timesyncd/networkd/grow-root 顺序修复、摄像头 AWB 偏红修复（重编 `ipa_soft_simple.so`）、EM3071x 距离红外按需脉冲（`patches/0105`）
- 相机偏红根因与修复：libcamera 0.7 软 ISP 在 debayer 中先乘 AWB 增益再减黑电平，原 AWB 却用 `(sum - black)` 算增益，导致增益>1 时多出 `black*(gain-1)` 偏红；修 `awb.cpp` 用原始 sum（`sum_g/sum_r`）并在 `soft_simple.cpp` configure 末尾发布初始 `DebayerParams`（修首帧未初始化导致的 `gammaTable_` 越界崩溃）；`ipa_soft_simple.so` 预编译放在 `rootfs-overlay/usr/lib/aarch64-linux-gnu/libcamera/ipa/`，源码补丁在 `libcamera/0001-...patch`。tuning yaml 不再加 CCM 对角矩阵。
- EM3071x：`CFG=0x06` 只开 ALS；`IIO_PROXIMITY` 读取时临时写 `0xB6` 脉冲约 50 ms 后恢复 `0x06`（PS 红外发射不再常开），`patches/0105` + 更新 `em3071x.ko`。

### 参考源码（同 SoC，OPPO 开源内核）

`https://github.com/oppo-source/android_kernel_oppo_mt6771`（分支 `oppo/mt6771_r_11`，
OPPO R 系列 MT6771 开源内核）里有我们缺的 vendor 驱动的**参考实现**：

- 耳机检测（MT6358 accdet）：`drivers/misc/mediatek/accdet/mt6358/accdet.c`、
  `accdet.h`、`reg_accdet.h`（以及 `accdet_drv.c`）
- 红外发射（护眼 IR LED，PWM）：`drivers/misc/mediatek/irtx/mtk_irtx_pwm.c`、
  `mtk_irtx.h`
- 传感器（alsps/gsensor 等）：树较大（6 万+ 文件，GitHub tree API 会截断），
  需在本地 clone 后查 `drivers/misc/mediatek/sensors*` / `hwmon` / `alsps`

移植思路：以这些 driver 为参考写 mainline 驱动（accdet → 一个 input/extcon 设备；
irtx_pwm → 一个 LED/PWM 或 rc-core 发射器；alsps → 确认芯片后找 mainline iio 驱动）。

## 相关文档

- `docs/xp11h-port.md` — XP11H 移植主日志（中文）
- `FLASHING.md` — 完整镜像与刷机（分区：boot + userdata）
- `docs/STATUS.md` — 状态摘要
- `docs/hardware.md` — 硬件说明
