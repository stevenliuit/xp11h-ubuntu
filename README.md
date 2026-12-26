# XP11H Ubuntu 26.10 + Phosh（Seewo XP11H / MT6771 / MT8788）

本项目是把 mainline Linux（6.12）移植到 **Seewo XP11H 学习平板**（SoC **MT6771 / MT8788**，
GPU **Mali-G72 MP3 Bifrost**，10.1" 1200×1920 竖屏，120 GiB eMMC）的移植仓库，
目标是一个**以触摸为主的 Ubuntu 26.10 + Phosh 平板**。

> 本仓库最初来自 `t1100-ubuntu` 移植项目（同 SoC 的 Fplus T1100），
> 现已改为 **XP11H** 专用：设备树、Wi‑Fi/蓝牙、按键、声卡、加速计、SD 卡、
> 自动启动等都针对 XP11H 适配，文档统一为中文。
> XP11H 的完整移植记录见 `docs/xp11h-port.md`，刷机见 `FLASHING.md`。

## 当前状态（2026-12-26）

| 项目 | 状态 |
|---|---|
| 内核 | 6.12.114（mainline + `patches/`，`LOCALVERSION=-xp11h-wifi1`） |
| 显示 | 1200×1920 竖屏（Himax HX8279D，面板原生竖屏），Phosh 桌面 |
| 触摸 | Goodix GT9110（方向已校准） |
| CPU | **8 核全部在线**（4×A73 + 4×A53），mediatek-cpufreq 793–1989 MHz schedutil |
| Wi‑Fi | MT6631（CONSYS），2.4G/5G，NVRAM 从 `/mnt/vendor/nvdata/APCFG/APRDEB/WIFI` 读取 |
| 蓝牙 | 经典 BR/EDR 正常；**BLE 扫描被控制器固件拒绝**（0x12 Command Disallowed）；出厂 BD 地址已恢复（HCI 0xFC1A） |
| 音量键 | 音量- = KPD（`xp11h_kpd`），音量+ = PMIC HOMEKEY（DT 改为 `KEY_VOLUMEUP`），电源 = PWRKEY |
| 声卡 | MT6771 AFE + MT6358 codec（`mt6771-mt6358`），PipeWire 以 root 运行，音量键可调音量 |
| 扬声器 | ⚠️ 仍未出声：XP11H 用 Richtek RT5509 smart PA（I2C6 0x34，AP 的 I2S1），mainline 缺驱动 |
| 重力感应 | ✅ InvenSense MPU-6500（i2c1 0x68）+ iio hrtimer 触发 + iio-sensor-proxy（Phosh 可旋转） |
| 耳机孔 | ⚠️ 未适配：原厂 `mediatek,pmic-accdet`（MT6358 附件检测）无 mainline 驱动 |
| 红外（护眼） | ⚠️ 未适配：`irtx@1100d000` + `irtx_pwm`（PWM_A/GPIO90）+ i2c1 0x49 `alsps`（总线上无应答） |
| SD 卡 | ✅ MSDC1 已启用（4-bit UHS-I，卡检测 GPIO3） |
| 充电 | MT6370（经 MT6358/MT6370 ADC），USB Type‑C |
| 启动 | 上电 → boot 分区 base 内核（`maxcpus=1`）→ 自动 `kexec` → 8 核 Wi‑Fi/蓝牙内核 → Phosh，无需 SSH |
| 系统语言 | `zh_CN.UTF-8`；中文字体 + ibus-libpinyin/ibus-table-wubi；root 密码 `password` |

## 目录

- `FLASHING.md` — **完整镜像与刷机说明**（只刷 `boot` 和 `userdata` 两个分区）
- `docs/xp11h-port.md` — XP11H 移植日志（中文，含全部实测与已知缺口）
- `docs/STATUS.md` — 当前状态与历史摘要
- `docs/hardware.md` — XP11H 硬件说明
- `patches/` — 内核补丁序列（`patches/series`）
- `configs/` — 内核配置片段（`xp11h.fragment` / `xp11h-wifi.fragment`）
- `rootfs-overlay/` — 覆盖进 rootfs 的 systemd 服务、脚本、配置
- `bt/` — `t1100_bt`（XP11H 蓝牙 HCI over STP/BTIF，含 NVRAM 地址设置）
- `scripts/` — 构建/打包脚本
- `tools/` — 辅助工具（`device/ctl*` 等）
