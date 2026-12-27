# XP11H 移植状态（2026-12-27）

> 本文件是当前状态摘要。完整过程与实测记录见 `docs/xp11h-port.md`；
> 刷机见 `FLASHING.md`。

## 已完成并实测

| 子系统 | 状态 | 说明 |
|---|---|---|
| 内核 | ✅ | 6.12.114 mainline + `patches/0001..0103`，`LOCALVERSION=-xp11h-wifi1`，当前构建 `#24`（`Image-usb2`，`#23` + `i2c-mt65xx` 修复 + UDMABUF/DMABUF_HEAPS_SYSTEM） |
| 启动 | ✅ | **单次启动直接 8 核**：boot p29 = wifi 内核 + 内核直编 DTB（无 mblock 节点）+ initramfs；`smp: Brought up 1 node, 8 CPUs` @0.023s，无需 kexec 两遍启动 |
| 显示 | ✅ | Himax HX8279D 1200×1920，原厂 153.333 MHz / 1364×1946 时序 = **57.77 Hz**（DRM 显示 `58 153333 …`），无花屏/闪烁；60 Hz 与 90 Hz 均被面板否决 |
| 触摸 | ✅ | Goodix GT9110 @ i2c0 0x5d，方向与竖屏匹配 |
| CPU | ✅ | 8 核全在线，mediatek-cpufreq 793–1989 MHz schedutil |
| 内存/eMMC | ✅ | 8 GiB RAM，eMMC HS400，rootfs 109 GiB（首启自动扩容） |
| USB‑C / RNDIS | ✅ | 设备 10.42.66.66，SSH root 可登录（密码 `password`）；接 PC 时 tcpm attach 为 sink/device，RNDIS+充电自动恢复（重启验证） |
| USB‑C host/OTG | ✅（鼠标实测；扩展坞受限） | MT6370 TCPC（GPIO41，`patches/0102`）+ tcpm 经 connector↔`&ssusb` 端点图驱动 mtu3 role-switch + tcpm 按 power role 控制 OTG 5 V boost（`mt6370-usb-otg-vbus`，5.05 V）；`patches/0101` 修 `i2c-mt65xx` 把 tcpc 的 vbus-supply 误认成 i2c5 供电导致 probe 死锁。USB-C OTG 转接头 + Lenovo 鼠标（17ef:608d）自动切 host、升压、枚举 HID 并可用（用户确认）。杂牌 PD 扩展坞（HDMI/SD/USB-C）能 PD 充电（5 V/0.9 A）但拒绝 DR_SWAP（`not_dfp`），hub 不枚举；HDMI 无 DP Alt Mode 不支持。OTG source 模式约 2 分钟后 MT6370 TCPC 中断风暴被内核禁用（`irq 67: nobody cared`），之后换回 PC 线可能卡在 host（需重绑 `mt6370-tcpc.7.auto` 或重启）——已知问题待修。ADB gadget 未启用（无 adbd） |
| 充电 | ✅ | MT6370 charger：2 A 充电电流（`constant_charge_current=2000000`），按端口类型设置输入限流（DCP 2 A / CDP 1.5 A / SDP 0.5 A / Samsung 2 A 类型 1.5 A）；实测本机接 PC 口被识别为 DCP 类，`input_current_limit=1500000`，电池电流约 1.1–1.25 A（原来 0.2 A） |
| 电量计 | ✅ | MT6358 gauge（`patches/0103`）：`&pmic/gauge` 用 PMIC BATADC + FGADC 电流 + XP11H 原厂 `battery0_profile_t2`（101 点，减 640 归零，qmax 68480=6848 mAh），做 `OCV=VBAT-I*R(SOC)` IR 补偿；修复之前无 gauge 节点时回退 MT6370 VBAT ADC + 20 点 T1100 OCV 表导致 96→插电脑 99 的乱跳。实测 probe `vbat 4354 mV, current 149 mA, ocv 4346 mV, capacity 100%` |
| 开机亮度持久化 | ✅ | 空闲时 Phosh 会把背光压到 40/1023（此时 IdleHint 仍为 no、DPMS 仍为 On）；原 watcher 误把 40 当用户亮度保存导致重启很暗。已修：仅 DPMS=On、IdleHint=no、亮度≥60 且稳定 3 次采样才保存，`xp11h-backlight.service` 在 systemd-backlight 之后恢复；实测重启恢复 358/409。另已将 admin 与系统 dconf 的 `idle-dim` 设为 `false`：空闲时保持用户亮度不再掉到 40，约 2 分钟后直接 DPMS Off（唤醒仍为原亮度） |
| 关机充电（boot_reason=1） | ✅（界面/短按/长按/拔线断电实测） | MTK 在插着充电线/USB 时关机后 17 s 以 `boot_reason=1` 启动内核；initramfs 挂 rootfs 只读检查有效后进入充电模式（不 switch_root、不建 RNDIS；`scripts/xp11h-charger.c` 静态 helper）：显示原厂 `logo.bin` 第 2 帧（绿色闪电电池+光斑+沙漏，横屏逻辑画面 1920×1200 顺时针旋转 90° 写入 1200×1920 fb0），约 10 s 后熄屏；短按电源键（<0.8 s 松手）亮屏约 8 s；长按约 1.5 s（或按住 ≥0.8 s 松手）helper `exit(0)`，init 继续正常 RNDIS + `switch_root` 直接进 Ubuntu（实测日志 `boot on hold → boot_system: exit(0) for switch_root` 并进入系统；不再调用 `reboot()`，之前实测从充电模式 reboot 会挂死）；拔充电器 5 s 自动断电（实测日志 `charger removed: poweroff` 后断电） |
| 时间 | ✅ | 时区 `Asia/Shanghai`；`systemd-timesyncd.service` 完整覆盖为 `After=dbus.socket`（原版 `DefaultDependencies=no` + `Before=sysinit.target` 会在 dbus 前启动报 `Failed to connect to bus: Permission denied`），使用 `ntp.aliyun.com / ntp.tencent.com / cn.pool.ntp.org`，首次启动即 active 并同步成功（`System clock synchronized: yes`） |
| 自动息屏 | ✅ | admin：`idle-delay=120`（2 分钟）、`idle-activation-enabled=true`、`idle-dim=false`（关闭空闲调暗，不再先压到 40/1023）、`lock-enabled=false`；空闲后 Phoc/Phosh 将 DSI 置 DPMS Off（实测 `card0-DSI-1/dpms=Off`、无 active mode），唤醒仍为原亮度 |
| 关机/重启 | ✅ | 之前偶发关机慢 ~90 s：SDDM 自动登录的 Phosh 会话结束时 `gnome-session-init-worker` 偶尔不响应 SIGTERM，systemd 等 `session-N.scope` 默认 90 s 超时才 SIGKILL。`/etc/systemd/system.conf.d/10-xp11h-shutdown.conf` 设 `DefaultTimeoutStopSec=10s` 后，冻结该 worker 复现测试：10 s 超时即杀、全程约 26 s 完成重启（修复前 ~100 s） |
| Wi‑Fi | ✅ | MT6631 CONSYS；2.4/5 GHz；NVRAM 从 `/mnt/vendor/nvdata/APCFG/APRDEB/WIFI` 加载；`wlan0` 自动连接 192.168.100.174（NM 类型 wifi，connected）。`t1100-wifi-start` 已修启动竞态（等 boot-work PWR_ON 完成再 func-on，`t1100_pwr_on_done=1`） |
| 蓝牙 | ⚠️ 部分 | 经典 BR/EDR 正常；工厂 BD 地址通过 HCI 0xFC1A 恢复；**BLE 扫描被控制器拒绝**（0x12 Command Disallowed） |
| 音量键/电源键 | ✅ | 音量- = KPD（`xp11h_kpd`），音量+ = PMIC HOMEKEY（`KEY_VOLUMEUP`），电源 = PWRKEY |
| 声卡/PipeWire | ✅ | `mt6771-mt6358` 声卡；PipeWire 用自定义 sink 32（`alsa_speaker` → `hw:0,0`，显示名 “XP11H Speaker / Headphones”）+ source 33（`alsa_mic` → `hw:0,1`，“XP11H Microphone”），均为默认设备；WirePlumber 的 ALSA card 自动设备已由 `51-disable-alsa-card.conf` 禁用（不再出现重复的 `stereo-fallback` sink）；已装 `alsa-utils`（`amixer`）；音量键可调音量 |
| 麦克风（录音） | ✅ | 录音设备 `pcmC0D1c`，PipeWire source “XP11H Microphone”；`pw-record` 实测有信号（默认增益偏小） |
| 扬声器 | ✅ | 根本原因是外置功放使能 **GPIO177**（stock DT `extamp_pullhigh/low`）：DT 把 `amp-gpios = <&pio 177 GPIO_ACTIVE_HIGH>` 交给 `mt6771-mt6358` machine driver（`patches/0096`），由 DAPM `Speaker Amp` widget 在播放时拉高、停播时拉低（实测播放中 `gpio-689 out hi`、空闲 `out lo`）；MT6358 LoudSPK 模拟输出 → 外置功放 → 扬声器，冷启动实测外放正常。RT5509 驱动（`patches/0091`/`0092`）保留但非必需（芯片 i2c6 0x34 仍无 ACK） |
| 手电筒 | ✅ | MT6370 flash LED 驱动（`CONFIG_LEDS_MT6370_FLASH=y`）+ DT 节点 → `/sys/class/leds/white:flash`（`max_brightness=39`）；sysfs 写入会置位 `FLEDEN`(0x17E)=0x0b / `FLEDITOR` 电流寄存器，Phosh 的 torch-manager 按 `*:flash*` 自动发现。**用户已确认手电筒可用** |
| 重力感应/旋转 | ✅ | MPU-6500（0x68，现在与 EM3071x 一起挂在 `i2c-gpio-1` 位操作总线：GPIO81=SDA1、GPIO84=SCL1）+ iio-sensor-proxy 无 IRQ 轮询；方向矩阵走 udev 规则 `90-xp11h-accel-mount.rules`（`0,1,0;-1,0,0;0,0,1`），用户确认方向正确；`xp11h-accel.service` 必须保持 disabled |
| SD 卡 | ✅ | MSDC1（`mmc@11240000`）已启用，4-bit UHS-I，卡检测 GPIO3 |
| Docker | ✅ | 已安装 `docker.io` 29.7.2（含 containerd/runc），开机自启；内核开启 Docker 所需 cgroup/netfilter/nft 模块（`configs/xp11h.fragment`）；实测 `Storage Driver: overlayfs`、`Cgroup Driver: systemd`、cgroup v2、`--memory 64m --cpus 1`、默认 bridge（172.17.0.2）与自定义 bridge 网络（172.18.0.2）容器运行正常。**未开启 VXLAN/IPVLAN**（见下方 ABI 说明） |
| 3.5mm 耳机孔 | ✅（3 段耳机实测；4 段带麦未测） | 外置模块 `xp11h_accdet`（MT6358 ACCDET 常开 PWM + 100 ms 轮询 `STATE_RG` + 600 ms 去抖，`/sys/class/input/event*/device/jack_state` 暴露 `none/headphone/headset`，并上报 input `SW_HEADPHONE_INSERT`/`SW_MICROPHONE_INSERT`；`updates/accdet/xp11h_accdet.ko`，`modules-load.d/xp11h-accdet.conf` 开机自动加载）。用户态 `xp11h-jackd` 服务监听状态自动切换 MT6358 mixer：外放（`HPL/HPR Mux=LoudSPK Playback`、`Speaker Switch=on`）/耳机（`Speaker Switch=off`、`HPL/HPR Mux=Audio Playback`、`Headphone Volume=14,14`）。用户实测：自动切到耳机出声、拔出自动回外放出声、冷启动外放正常。4 段带麦耳机的麦克风通路尚未实测 |
| 光感/距离（EM3071x） | ✅ | Everlight EM3071x ALS/PS 已可用：芯片 7-bit 地址 **0x24**（stock DT 的 0x49 是 8-bit 写地址），ID 寄存器 0x00=0x31。发现 mainline `i2c-mt65xx` 控制器对 0x24/0x49 都 NACK，而同一 GPIO81/84 上改用 `i2c-gpio` 位操作后 MPU-6500 与 EM3071x 都正常（`patches/0094`）。新增 IIO 驱动 `drivers/iio/light/em3071x.c`（`patches/0095`，`CONFIG_EM3071X=m`，模块 `updates/em3071x/em3071x.ko`）：`in_illuminance_raw`（12-bit）+ `in_illuminance_scale=0.7`、`in_proximity_raw`；`iio-sensor-proxy` 实测 `HasAmbientLight=true`、`LightLevelUnit=lux`、`HasProximity=true`（配 udev 规则 `90-xp11h-em3071x.rules` 的 `PROXIMITY_NEAR_LEVEL="100"`） |
| 红外护眼发射（IR TX） | ❌ | `irtx@1100d000` + `irtx_pwm`（PWM_A/GPIO90）+ MT6370 `irtx_ldo` 尚未适配（光感/距离已修好，护眼屏幕色温/IR 发射待做） |
| 前后摄像头 | ✅（画质未调校） | **GC8034（cam1，libcamera 第 1 台）+ IMX214（cam0，第 2 台）** 均已出图：sensor → MIPI PHY（`phy-mtk-mipi-csi-0-5-mt8183`）→ `mtk-seninf` → `mtk-camsv` → `/dev/videoN`（8-bit Bayer，cam0 1920×1080 / cam1 3264×2448，0 错误），模块在 `updates/camera/` 开机自动加载。GC8034 从原厂内核反汇编出真实配置：**2-lane MIPI**（lane mux 0x09）、24 MHz MCLK、link 720 MHz / pixel 288 MHz、27 fps；驱动换成原厂 open+fullsize 寄存器表（`patches/0098`）。libcamera 0.7.0 simple pipeline + 软件 ISP（`/etc/libcamera/configuration.yaml`，mode cpu）识别两台相机，`cam` 可抓 RGB888；`libspa-0.2-libcamera` 让 PipeWire 暴露 gc8034/imx214 两个 Video/Source；Chrome 159 经 xdg-desktop-portal Camera → PipeWire `getUserMedia` 实测 gc8034 640×480@30fps 出帧（需 `--enable-features=WebRtcPipeWireCamera`，已写入 `google-chrome-root`；keyring 用 admin drop-in 空密码 `--unlock` 解决授权弹窗）。AWB/AGC 未标定；已加 per-sensor libcamera tuning（`/usr/share/libcamera/ipa/simple/{gc8034,imx214}.yaml`）的 CCM 对角矩阵补偿偏红（gc8034 `0.95/1.0/0.94`、imx214 `0.86/1.0/0.84`），Chrome 实测墙面恢复中性灰，但暗光下仍有残差，详见 `docs/xp11h-port.md` 8.11/8.12 |
| Modem/通话 | — | 未纳入范围 |
| FM | — | 无 mainline 驱动 |

## 启动链

```
上电
 └─ LK 启动 boot 分区（p29）：boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img（sha256 46aaf65b…da049）
     ├─ Image-usb2（6.12.114-xp11h-wifi1，#24，Wi‑Fi/蓝牙/声卡/加速计/Docker/LED/UDMABUF+DMABUF_HEAPS_SYSTEM 内建 + i2c-mt65xx 修复，其余随 rootfs 模块）
     ├─ mt6771-seewo-xp11h.dtb（内核直接编译，带 lk-compat，不含 mblock-* 节点；摄像头（0100）、传感器走 i2c-gpio-1（0094）、声卡 amp-gpios GPIO177（0096）、USB-C TCPC/OTG（0102）、MT6358 gauge（0103））
     ├─ xp11h-backlight.service / xp11h-backlight-watch.service（开机恢复用户亮度，忽略熄屏暗值）
     ├─ xp11h-usb-perms.service（usb_role + typec data_role 可写 root:admin）
     ├─ initramfs（RNDIS 网络 + 首启扩容）
     └─ cmdline: quiet loglevel=0 systemd.show_status=0 udev.log_level=3 ... maxcpus=8 regulator_ignore_unused ramoops.mem_size=0 ramoops.console_size=0（屏幕无任何内核/systemd/udev 英文日志或红字；`0104` fbcon 补丁让 quiet/loglevel=0 下仍显示 8 个企鹅 logo）
         └─ rootfs（mmcblk0p37）
             ├─ t1100-wifi-early.service（wmt_drv 加载 ROMv4 补丁 → 等 WMT_OPID_PWR_ON → func-on → wlan0）
             ├─ t1100-bt.service（After wifi-early，hci0，工厂 BD 地址）
             ├─ modules-load.d/xp11h-accdet.conf → xp11h_accdet（MT6358 ACCDET 耳机检测）
             ├─ xp11h-audio-mixer.service（声卡路由）
             ├─ xp11h-jackd.service（按耳机插拔状态自动切换外放/耳机 mixer）
             ├─ iio-sensor-proxy.service（MPU-6500 轮询 + Phosh 旋转 + EM3071x 光感/距离；xp11h-accel.service disabled）
             ├─ systemd-timesyncd.service（/etc 完整覆盖：After=dbus.socket，首次即正常 active）
             ├─ systemd-networkd.service（drop-in After=dbus.socket，避免首次 Failed to connect to bus）
             ├─ 摄像头模块 updates/camera/{mtk-seninf,mtk-camsv,phy-mtk-mipi-csi-0-5-mt8183,gc8034,imx214}.ko（depmod 后 udev 按 modalias 自动加载）
             ├─ WirePlumber libcamera monitor + libspa-0.2-libcamera → Video/Source: gc8034、imx214
             ├─ admin 用户单元 gnome-keyring-daemon.service 的 drop-in（空密码 --unlock，供 xdg-permission-store 存相机授权）
             ├─ accounts-daemon.service（After systemd-logind，避免 /run/systemd/seats 竞态）
             ├─ docker.service（dockerd，docker0 172.17.0.1/16）
             ├─ bluetooth.service
             └─ sddm → 自动登录 admin（密码 password）→ Phosh
```

`systemd-analyze` 实测：kernel 1.23s + userspace 约 9–10s 到 `graphical.target`。
（重启时 admin 用户会话的退出等待可能让“reboot 命令→真正断电重启”多花约 90s，重启后启动本身很快。）

## ABI 约束（重要）

vendor 的 `wlan_drv_gen3.ko` / `wmt_drv.ko` / `t1100_bt.ko` 是预编译模块，直接按固定偏移访问内核结构体
（尤其 `struct net_device`）。**不要开启以下配置**，否则会让 `struct net_device` 字段偏移变化：
`VXLAN`、`IPVLAN`（选 `NET_L3_MASTER_DEV`，插在 `ieee80211_ptr`/`dev_addr` 之前 → `wlanProbe` 在
`kalUpdateMACAddress` 空指针崩溃，或 `wlan0` 丢失 `phy80211` 被 NetworkManager 当成以太网）；
`NET_CLS_CGROUP`（选 `CGROUP_NET_CLASSID`）与 `CGROUP_NET_PRIO`（在 `net_device` 尾部插入字段）。
同时保持 `CONFIG_VLAN_8021Q=m`、`CONFIG_BRIDGE_VLAN_FILTERING=y` 不变。
`configs/xp11h.fragment` 已固化 Docker 所需但不改布局的选项，`xp11h.fragment` 注释里也写了此约束。

## 系统设置

- 账户：默认桌面账户 `admin` / `password`（uid 1000，sudo、audio、video、render、input、i2c、docker 等组），
  SDDM 自动登录 `admin`；root 可通过 `sudo -i` 或 `su -` 切换（密码 `password`）。
- 语言：`zh_CN.UTF-8`（`/etc/default/locale`），中文字体 + Noto CJK。
- 屏幕键盘：Phosh 0.58 Stevia；输入源 `[('xkb','us'), ('ibus','uim:cn')]`；
  已装 `phosh-osk-stevia-uim`、`uim-data`、`uim-pinyin`、`uim-anthy`、`ibus-gtk3`；
  completer 默认 `hunspell`；`gtk-im-module=''`，`/etc/environment` 不含 `GTK_IM_MODULE/QT_IM_MODULE/XMODIFIERS`
  （否则 GTK 应用绕过 Wayland text-input，首页搜索框不弹键盘）；语言菜单可见 China (py)。
- 终端：`monospace-font-name='Monospace 10'` → 最大化终端 25 行 × 118 列（btop 要求 24 行）。
- 显示/息屏：`idle-delay=120`、`idle-activation-enabled=true`、`idle-dim=false`（Phosh 空闲调暗在 XP11H 上会压到 40/1023，看起来像亮度被还原；关闭后 120 s 直接 DPMS Off）、`lock-enabled=false`。
- 时区/NTP：`/etc/localtime → Asia/Shanghai`；`/etc/systemd/timesyncd.conf.d/10-xp11h.conf`
  指定 `ntp.aliyun.com ntp.tencent.com cn.pool.ntp.org`；`systemd-timesyncd.service` 完整覆盖在 `/etc/systemd/system/`
  （`After=dbus.socket`），drop-in 仅保留 `RestartSec=3` 重试；`systemd-networkd.service.d/10-xp11h-dbus.conf`
  同样加 `After=dbus.socket`；`xp11h-grow-root.service` 不含 `Before=basic.target`（修 ordering cycle）。
- Chrome：`/usr/local/bin/google-chrome-root` 包装脚本（root 加 `--no-sandbox --test-type --password-store=basic`，
  非 root 只加 `--password-store=basic`；两者都加 `--enable-features=WebRtcPipeWireCamera` 以启用摄像头），desktop 文件 Exec 指向它；`/root/.local/share/keyrings` 已删，无“需要认证”弹窗/警告条。
- 相机授权：admin 的 login keyring 为空密码，由 `~/.config/systemd/user/gnome-keyring-daemon.service.d/unlock.conf` 在登录时静默解锁；
  xdg-permission-store 中 google-chrome 的 camera 权限为 `yes`（新 rootfs 首次用相机时弹出的授权框点允许即可）。
- 旋转：`/etc/udev/rules.d/90-xp11h-accel-mount.rules` 设置 `ACCEL_MOUNT_MATRIX="0, 1, 0; -1, 0, 0; 0, 0, 1"`。
- 关机超时：`/etc/systemd/system.conf.d/10-xp11h-shutdown.conf` 的 `DefaultTimeoutStopSec=10s`，把慢关机从 90 s 降到最多 10 s。
- 相机 tuning：`/usr/share/libcamera/ipa/simple/gc8034.yaml`、`imx214.yaml`（uncalibrated + CCM 对角矩阵，减轻偏红）。
- 重复应用以上设置：`/usr/local/sbin/xp11h-provision-admin`（幂等）。

## 关键补丁（XP11H 相关）

| 补丁 | 作用 |
|---|---|
| 0083 | Seewo XP11H HX8279D 面板驱动（已回退为原厂 153.333 MHz / 57.77 Hz 时序） |
| 0084 | 添加 Seewo XP11H MT6771 板级 DTS |
| 0085 | 音量+ 映射为 PMIC HOMEKEY → `KEY_VOLUMEUP` |
| 0086 | 添加 MT6771/MT6358 声卡节点 |
| 0087 | 打开 I2C6 并添加 RT5509 `speaker_amp@34` 节点 |
| 0088 | inv-mpu6050：无 IRQ 也建 buffer，允许外部触发器 |
| 0089 | 打开 I2C1 并描述 MPU-6500（`invensense,mpu6500`） |
| 0090 | 启用 SD 卡（MSDC1 + 卡检测 GPIO3） |
| 0091 | ASoC: rt5509 mainline 驱动 |
| 0092 | ASoC: mt6771 I2S1→RT5509 声卡驱动 |
| 0093 | power: supply: mt6370-charger：ICHG=2 A，BC12 后按端口类型设 IAICR（DCP 2 A / CDP、Samsung 1.5 A / SDP 0.5 A） |
| 0094 | DTS：i2c6 pinmux(GPIO11/12 func3)+400 kHz；i2c1 关闭、GPIO81/84 改 i2c-gpio-1 位操作总线承载 MPU-6500 + EM3071x(0x24)；MT6370 flashlight 节点（`white:flash`） |
| 0095 | iio: light: Everlight EM3071x ALS/PS 驱动（IIO_LIGHT + IIO_PROXIMITY，`CONFIG_EM3071X=m`） |
| 0096 | DTS：声卡节点加 `amp-gpios = <&pio 177 GPIO_ACTIVE_HIGH>`，由 DAPM Speaker Amp widget 控制外置功放使能 GPIO177 |
| 0097 | media: v4l2-subdev：`v4l2_subdev_enable_streams_api = true`（libcamera 需要 subdev streams/routing uAPI） |
| 0098 | media: i2c：GC8034 驱动（原厂 open+fullsize 寄存器表、2-lane、720 MHz/288 MHz、VBLANK/HBLANK/增益/曝光控制） |
| 0099 | media: i2c：IMX214 加 VBLANK/HBLANK/ANALOGUE_GAIN 控制项，只保留 1920×1080 模式 |
| 0100 | DTS：两路摄像头（IMX214 4-lane CSI0 + GC8034 2-lane CSI1 lane mux 0x09）、mipi_csi0/1 PHY、seninf 端口/路由、两个 camsv |
| 0101 | i2c: mt65xx：只查控制器节点自身的 `vbus-supply`，避免 i2c5 递归子节点扫到 `tcpc` 的 vbus-supply 而永久 deferred（否则 MT6370/充电/TCPC/usb0 全失） |
| 0102 | DTS：MT6370 TCPC + DRP connector、tcpm↔mtu3 role-switch 端点图、OTG 5 V boost 移到 charger 子节点并作为 tcpc vbus-supply（tcpm 按 power role 开关），`&ssusb` 去掉 vbus-supply |
| 0103 | DTS：`&pmic/gauge` MT6358 电量计（BATADC + FGADC 电流 + XP11H 原厂 battery0_profile_t2，减 640 归一化），修复回退 OCV 表导致的电量跳变 |

（0001–0082 为原 T1100 项目的补丁，同 SoC 通用基础设施。）

## 已知缺口 / 待做

1. 红外护眼发射（IR TX）：光感/距离（EM3071x ALS/PS）已修好并接入 iio-sensor-proxy；但 `irtx@1100d000` + `irtx_pwm`（PWM_A/GPIO90）+ `irtx_ldo` 的 IR LED 发射尚未适配（屏幕色温/护眼 IR 部分待做）。
2. 4 段带麦耳机的麦克风通路未实测（当前只有 3 段耳机；驱动可识别 `headset` 状态，但 headset mic 的 PGA/ADC 路由尚未验证）；耳机按键/线控未做。
3. 摄像头画质未完全标定：AWB/AGC 无标定、gc8034 缺 libcamera camera sensor helper（gain 步进按线性处理），软 ISP 的 AWB 与 debayer 黑电平扣除顺序不一致导致偏红；已用 per-sensor tuning 的 CCM 对角矩阵缓解（gc8034 `0.95/1.0/0.94`、imx214 `0.86/1.0/0.84`），正常室内亮度灰墙基本中性，暗光下仍有残差。gc8034 只有 3264×2448 全尺寸模式（输出 640×480 时 CPU 软件 ISP 仍按全尺寸处理），IMX214 只保留 1920×1080；CAMSV 12-bit 格式（RG12）报 IMGO 错，只用 8-bit Bayer；`cam -l` 编号顺序重启后可能对调，PipeWire/Chrome 默认源是 gc8034，imx214 在 `cam`/`wpctl` 中可用。
4. BLE 扫描：控制器拒绝 LE 扫描（需 MTK 私有初始化）。
5. RT5509 i2c6 0x34 仍无 ACK（不影响扬声器：外放实际走 MT6358 LoudSPK + 外置功放 GPIO177）。
6. 最终 rootfs 镜像随 **Release `v2026.12.27`** 发布（不分卷，rev3）：`xp11h-rootfs-20261227.img.gz`（单文件 1,689,147,208 字节，sha256 `ccaaf6fc…15061`；解压 4528 MiB ext4 镜像，sha256 `c351e69f…3d55a`），boot 为 `boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`（`46aaf65b…da049`，Image-usb2 #27 + `0104` fbcon 补丁 + 原厂充电图标/无屏幕日志 initramfs）。rootfs 由实测设备导出后已做隐私清理（删除 Chrome 配置/Cookies/登录态、蓝牙配对、历史、keyring、root 调试文件、Android 残留；machine-id 置空；Wi‑Fi 配置为空；亮度默认 443），并用 debugfs 写入 dconf `idle-dim=false`、更新后的 `xp11h-provision-admin`、timesyncd 完整覆盖/networkd drop-in/修正后的 grow-root unit。首次使用相机需在系统权限框点一次允许。旧 Release `v2026.12.26` 保留。
7. USB-C host/OTG 遗留：OTG source 模式约 2 分钟后 MT6370 TCPC 中断风暴被内核禁用（`irq 67: nobody cared / Disabling IRQ #67`），之后换回 PC 线可能卡在 host，临时重绑 `mt6370-tcpc.7.auto`（或重启）；PD 充电扩展坞拒绝 DR_SWAP 导致其 hub/SD 不可用（只能充电），HDMI 无 DP Alt Mode；Type-C/USB 网卡驱动已在但未实测；ADB gadget（ffs.adb + adbd）未做。
8. 电量计仍是 OCV 估算（无库仑计），日常放电若仍有小幅跳动可再加滤波/迟滞；亮度 watcher 依赖 Phosh/logind 的 IdleHint 且忽略 <60 的暗档（用户设更低亮度不会跨重启保留）；充电模式调试版（`-DXP11H_CHARGER_DEBUG` 写 expdb p4 偏移 4 MiB）仅用于排查，正式版已关闭；长按电源键菜单仍只有关机/挂起（Phosh 0.58 原版设计，重启在顶部下拉菜单 `Restart…`）。
