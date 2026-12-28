# XP11H Ubuntu 26.10 + Phosh（Seewo XP11H / MT6771 / MT8788）

本项目是把 mainline Linux（6.12）移植到 **Seewo XP11H 学习平板**（SoC **MT6771 / MT8788**，
GPU **Mali-G72 MP3 Bifrost**，10.1" 1200×1920 竖屏，120 GiB eMMC）的移植仓库，
目标是一个**以触摸为主的 Ubuntu 26.10 + Phosh 平板**。

> 本仓库最初来自 `t1100-ubuntu` 移植项目（同 SoC 的 Fplus T1100），
> 现已改为 **XP11H** 专用：设备树、Wi‑Fi/蓝牙、按键、声卡、加速计、SD 卡、
> 自动启动等都针对 XP11H 适配，文档统一为中文。
> XP11H 的完整移植记录见 `docs/xp11h-port.md`，刷机见 `FLASHING.md`。

## 最终发行版 v2026.12.27（2026-12-27）

Release：`https://github.com/stevenliuit/xp11h-ubuntu/releases/tag/v2026.12.27`

- boot：`boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`（sha256 `46aaf65b…da049`，内核 #27 `Image-usb2` + `patches/0104` fbcon 补丁 + 摄像头/USB-C TCPC/OTG/MT6358 gauge DTB；充电模式显示原厂 `logo.bin` 绿色闪电电池+光斑+沙漏图、短按亮屏/长按约 2 秒退出 helper 直接 `switch_root` 开机/拔线 5 秒断电；`quiet loglevel=0 systemd.show_status=0 udev.log_level=3` 屏幕无任何日志、只显示 8 个企鹅 logo）→ 刷 `boot`（/dev/mmcblk0p29）
- rootfs：`xp11h-rootfs-20261227.img.gz`（**不分卷单文件**，1,689,223,140 字节，sha256 `dd915744…a7ca02`；解压得 4528 MiB ext4 镜像，sha256 `19a8a7c9…abf0b13`；已做隐私清理：无 Chrome 配置/Cookies/站点登录态、无蓝牙配对/历史/keyring/调试文件/Android 残留；关闭空闲调暗 `idle-dim=false`、修复 timesyncd/networkd/grow-root 启动顺序；摄像头偏红修复（重编 `ipa_soft_simple.so`）；EM3071x 距离红外改为仅读取时短脉冲、不再持续探测）→ 刷 `userdata`（/dev/mmcblk0p37）
- 详见 `FLASHING.md` 与 Release 的 `RELEASE_NOTES.md`。

## 当前状态（2026-12-27）

| 项目 | 状态 |
|---|---|
| 内核 | 6.12.114（mainline + `patches/0001..0103`，`LOCALVERSION=-xp11h-wifi1`，当前构建 #24 = `Image-usb2`） |
| 启动 | **单次启动直接 8 核**：boot p29 放 wifi 内核 + 内核直编 DTB（无 mblock）+ initramfs，不再 kexec 两遍启动 |
| 显示 | 1200×1920 竖屏（Himax HX8279D），原厂 153.333 MHz 时序 = **57.77 Hz**（60 Hz/90 Hz 会花屏/闪烁，面板不支持） |
| 触摸 | Goodix GT9110（方向已校准） |
| CPU | 8 核全部在线（4×A73 + 4×A53），mediatek-cpufreq 793–1989 MHz schedutil |
| Wi‑Fi | MT6631（CONSYS），2.4G/5G，自动连接；启动竞态已修（等 wmt_drv PWR_ON 完成再开 WLAN） |
| 蓝牙 | 经典 BR/EDR 正常；**BLE 扫描被控制器固件拒绝**（0x12 Command Disallowed）；出厂 BD 地址已恢复（HCI 0xFC1A） |
| 音量/电源键 | 音量- = KPD（`xp11h_kpd`），音量+ = PMIC HOMEKEY（`KEY_VOLUMEUP`），电源 = PWRKEY |
| 声卡/麦克风 | MT6771 AFE + MT6358 codec（`mt6771-mt6358`），单 sink “XP11H Speaker / Headphones”（`hw:0,0`）+ 单 source “XP11H Microphone”（`hw:0,1`）；WirePlumber ALSA card 自动设备已禁用，`alsa-utils` 已装；录音实测有信号 |
| 扬声器 | 用户实测外放正常（含冷启动）：MT6358 LoudSPK → 外置功放，使能脚 **GPIO177** 由 DAPM `Speaker Amp` 控 `amp-gpios`（`patches/0096`），播放时拉高、空闲拉低；RT5509 驱动保留但非必需（i2c6 0x34 仍无 ACK） |
| 手电筒 | MT6370 flash LED → `/sys/class/leds/white:flash`（Phosh 快捷开关可发现；用户已确认可用） |
| 重力感应/旋转 | MPU-6500（i2c1 0x68），iio-sensor-proxy 轮询；udev 方向矩阵已校准（Phosh 自动旋转正常） |
| 充电 | MT6370：充电电流 2 A，输入限流按端口类型（DCP 2 A / CDP 1.5 A / SDP 0.5 A）；实测电池电流约 1.1–1.25 A |
| 时间 | 时区 `Asia/Shanghai`，NTP 用 aliyun/tencent/cn.pool（默认 ubuntu NTP 本地不通），`System clock synchronized: yes` |
| 息屏 | 空闲 2 分钟自动 DPMS Off，不锁屏；关闭 `idle-dim` 空闲调暗（不再先压到 40/1023），保持用户亮度直到熄屏 |
| Docker | `docker.io` 29.7.2，overlayfs + systemd cgroup v2；bridge 网络与 `--memory/--cpus` 实测可用（VXLAN/IPVLAN 因 vendor Wi‑Fi 模块 ABI 未开启） |
| 系统/键盘 | 默认账户 `admin` / `password`（自动登录，root 可 `sudo -i`，密码 `password`）；Stevia 键盘 + uim 拼音（China (py)）；Chrome 包装脚本无认证弹窗/无 `--no-sandbox` 警告；终端 Monospace 10（btop 25 行） |
| 光感/距离（EM3071x） | ✅ Everlight EM3071x ALS/PS：芯片地址 0x24；mainline i2c1 控制器不认，改用 GPIO81/84 的 i2c-gpio 位操作总线后 IMU+ALS 都正常；IIO 驱动（`patches/0095`/`0105`、`updates/em3071x/em3071x.ko`）默认只开 ALS（`CFG=0x06`），PS 红外发射仅在读取距离时脉冲使能约 50 ms 后立刻关闭，不再持续探测；iio-sensor-proxy 报告 `HasAmbientLight=true`（lux）、`HasProximity=true` |
| 红外护眼发射（IR TX） | 未适配：`irtx@1100d000` + `irtx_pwm`（PWM_A/GPIO90）+ `irtx_ldo` |
| 3.5mm 耳机孔 | ✅ 3 段耳机实测：外置 `xp11h_accdet` 模块（MT6358 ACCDET 轮询+去抖+sysfs/input）+ `xp11h-jackd` 自动切换外放/耳机 mixer，插耳机自动出声、拔出自动回外放、冷启动正常；4 段带麦耳机麦克风通路未测 |
| 前后摄像头 | ✅（偏红已修，画质未完整标定）：GC8034（2-lane CSI1）+ IMX214（4-lane CSI0）→ `mtk-seninf` → `mtk-camsv` → libcamera 0.7 simple pipeline + CPU 软件 ISP → PipeWire → xdg-desktop-portal Camera → Chrome；`cam -l`/`cam`/`wpctl` 与 Chrome `getUserMedia`（gc8034 640×480@30fps）实测出图；已重编 `ipa_soft_simple.so` 修复 AWB 黑电平顺序（不再偏红，灰墙 R/G≈0.98、B/G≈0.99）并初始化首帧参数避免崩溃；不再用静态 CCM 折中 |
| USB-C host/OTG | ✅（鼠标实测；扩展坞受限）：MT6370 TCPC + tcpm 驱动 mtu3 角色切换与 OTG 5 V 升压（`patches/0101`/`0102`）；OTG 转接头 + USB 鼠标自动 host、5.05 V、HID 可用；接 PC 保持 device + RNDIS `usb0` + 充电。已知：OTG host 约 2 分钟后 TCPC 中断风暴被内核禁用（换回 PC 线可能卡 host，重绑 `mt6370-tcpc.7.auto` 或重启）；杂牌 PD 充电扩展坞只充电（拒绝 DR_SWAP），HDMI 不支持；Type-C 网卡未实测；ADB gadget 未做 |
| 开机亮度持久化 | ✅ `xp11h-backlight` watcher 只记活跃用户亮度（忽略熄屏暗值 40），`xp11h-backlight.service` 开机恢复；实测 358 重启恢复；`idle-dim=false` 后空闲保持原亮度不再掉到 40 |
| 电量计 | ✅ MT6358 gauge（`patches/0103`）+ XP11H 原厂 `battery0_profile_t2` + IR 补偿，修复回退 OCV 表导致的 96→99 跳变 |

## 目录

- `FLASHING.md` — **完整镜像与刷机说明**（只刷 `boot` 和 `userdata` 两个分区）
- `docs/xp11h-port.md` — XP11H 移植日志（中文，含全部实测与已知缺口）
- `docs/STATUS.md` — 当前状态、启动链、系统设置、关键补丁
- `docs/hardware.md` — XP11H 硬件说明
- `patches/` — 内核补丁序列（`patches/series`）
- `configs/` — 内核配置片段（`xp11h.fragment` 等；含 Docker/LED 与 net_device ABI 约束说明）
- `rootfs-overlay/` — 覆盖进 rootfs 的 systemd 服务、脚本、配置（含 `xp11h-provision-admin`）
- `bt/` — `t1100_bt`（XP11H 蓝牙 HCI over STP/BTIF，含 NVRAM 地址设置）
- `scripts/` — 构建/打包脚本
- `tools/` — 辅助工具（`device/ctl*` 等）

## 重新生成 rootfs 后的默认项

- 默认账户 `admin` / `password`，SDDM 自动登录 `admin` → Phosh；root 密码 `password`。
- 中文拼音键盘：Stevia → 语言菜单 China (py)；`rootfs-overlay/usr/local/sbin/xp11h-provision-admin` 可幂等重放
  账户、时区/NTP、息屏、字体、输入源、旋转矩阵、accel 服务禁用等设置。
- 只刷 `boot`（p29）和 `userdata`（p37），**不要刷** preloader/lk/tee/nvram/md1img/seccfg。
