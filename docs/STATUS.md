# XP11H 移植状态（2026-12-27）

> 本文件是当前状态摘要。完整过程与实测记录见 `docs/xp11h-port.md`；
> 刷机见 `FLASHING.md`。

## 已完成并实测

| 子系统 | 状态 | 说明 |
|---|---|---|
| 内核 | ✅ | 6.12.114 mainline + `patches/0001..0096`，`LOCALVERSION=-xp11h-wifi1`，当前构建 `#21` |
| 启动 | ✅ | **单次启动直接 8 核**：boot p29 = wifi 内核 + 内核直编 DTB（无 mblock 节点）+ initramfs；`smp: Brought up 1 node, 8 CPUs` @0.023s，无需 kexec 两遍启动 |
| 显示 | ✅ | Himax HX8279D 1200×1920，原厂 153.333 MHz / 1364×1946 时序 = **57.77 Hz**（DRM 显示 `58 153333 …`），无花屏/闪烁；60 Hz 与 90 Hz 均被面板否决 |
| 触摸 | ✅ | Goodix GT9110 @ i2c0 0x5d，方向与竖屏匹配 |
| CPU | ✅ | 8 核全在线，mediatek-cpufreq 793–1989 MHz schedutil |
| 内存/eMMC | ✅ | 8 GiB RAM，eMMC HS400，rootfs 109 GiB（首启自动扩容） |
| USB‑C / RNDIS | ✅ | 设备 10.42.66.66，SSH root 可登录（密码 `password`） |
| 充电 | ✅ | MT6370 charger：2 A 充电电流（`constant_charge_current=2000000`），按端口类型设置输入限流（DCP 2 A / CDP 1.5 A / SDP 0.5 A / Samsung 2 A 类型 1.5 A）；实测本机接 PC 口被识别为 DCP 类，`input_current_limit=1500000`，电池电流约 1.1–1.25 A（原来 0.2 A） |
| 时间 | ✅ | 时区 `Asia/Shanghai`；`systemd-timesyncd` 使用 `ntp.aliyun.com / ntp.tencent.com / cn.pool.ntp.org`（默认 ntp.ubuntu.com 在本地网络 UDP 123 不通），实测同步成功（`System clock synchronized: yes`） |
| 自动息屏 | ✅ | admin：`idle-delay=120`（2 分钟）、`idle-activation-enabled=true`、`idle-dim=true`、`lock-enabled=false`；空闲后 Phoc/Phosh 将 DSI 置 DPMS Off（实测 `card0-DSI-1/dpms=Off`、无 active mode） |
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
| 前后摄像头 | ❌ | 未适配：mainline 6.12 没有 MT6771 的 camsys/ISP 驱动；vendor 相机库显示 sensor 为 GC13023（`libCamera_gc13023mipiraw_*`），移植量很大 |
| Modem/通话 | — | 未纳入范围 |
| FM | — | 无 mainline 驱动 |

## 启动链

```
上电
 └─ LK 启动 boot 分区（p29）：boot_xp11h_wifi8_docker4_amp177.img（sha256 15786232…ee454）
     ├─ Image-docker4（6.12.114-xp11h-wifi1，#21，Wi‑Fi/蓝牙/声卡/加速计/Docker/LED 全部内建或随 rootfs 模块）
     ├─ mt6771-seewo-xp11h.dtb（内核直接编译，带 lk-compat，不含 mblock-* 节点；传感器走 i2c-gpio-1（0094），声卡带 amp-gpios GPIO177（0096））
     ├─ initramfs（RNDIS 网络 + 首启扩容）
     └─ cmdline: ... maxcpus=8 regulator_ignore_unused ramoops.mem_size=0 ramoops.console_size=0
         └─ rootfs（mmcblk0p37）
             ├─ t1100-wifi-early.service（wmt_drv 加载 ROMv4 补丁 → 等 WMT_OPID_PWR_ON → func-on → wlan0）
             ├─ t1100-bt.service（After wifi-early，hci0，工厂 BD 地址）
             ├─ modules-load.d/xp11h-accdet.conf → xp11h_accdet（MT6358 ACCDET 耳机检测）
             ├─ xp11h-audio-mixer.service（声卡路由）
             ├─ xp11h-jackd.service（按耳机插拔状态自动切换外放/耳机 mixer）
             ├─ iio-sensor-proxy.service（MPU-6500 轮询 + Phosh 旋转 + EM3071x 光感/距离；xp11h-accel.service disabled）
             ├─ systemd-timesyncd.service（After dbus.socket 启动失败时按 3s 重试，最终 active）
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
- 显示/息屏：`idle-delay=120`、`idle-activation-enabled=true`、`idle-dim=true`、`lock-enabled=false`。
- 时区/NTP：`/etc/localtime → Asia/Shanghai`；`/etc/systemd/timesyncd.conf.d/10-xp11h.conf`
  指定 `ntp.aliyun.com ntp.tencent.com cn.pool.ntp.org`；`systemd-timesyncd` drop-in 改为 `RestartSec=3`。
- Chrome：`/usr/local/bin/google-chrome-root` 包装脚本（root 加 `--no-sandbox --test-type --password-store=basic`，
  非 root 只加 `--password-store=basic`），desktop 文件 Exec 指向它；`/root/.local/share/keyrings` 已删，无“需要认证”弹窗/警告条。
- 旋转：`/etc/udev/rules.d/90-xp11h-accel-mount.rules` 设置 `ACCEL_MOUNT_MATRIX="0, 1, 0; -1, 0, 0; 0, 0, 1"`。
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

（0001–0082 为原 T1100 项目的补丁，同 SoC 通用基础设施。）

## 已知缺口 / 待做

1. 红外护眼发射（IR TX）：光感/距离（EM3071x ALS/PS）已修好并接入 iio-sensor-proxy；但 `irtx@1100d000` + `irtx_pwm`（PWM_A/GPIO90）+ `irtx_ldo` 的 IR LED 发射尚未适配（屏幕色温/护眼 IR 部分待做）。
2. 4 段带麦耳机的麦克风通路未实测（当前只有 3 段耳机；驱动可识别 `headset` 状态，但 headset mic 的 PGA/ADC 路由尚未验证）；耳机按键/线控未做。
3. 前后摄像头：mainline 无 MT6771 camsys/ISP，sensor 为 GC13023，需要移植整条 camsys/ISP/CCU 栈，工作量最大。
4. BLE 扫描：控制器拒绝 LE 扫描（需 MTK 私有初始化）。
5. RT5509 i2c6 0x34 仍无 ACK（不影响扬声器：外放实际走 MT6358 LoudSPK + 外置功放 GPIO177）。
6. 新一轮 rootfs 镜像（含 em3071x.ko/i2c-gpio、accdet、jackd、单 sink 清理和 `alsa-utils`）尚未替换 Release 的 55882348 镜像；当前 p29 新 boot（`15786232…`，amp177 DTB）需要配合含上述改动的新 rootfs，Release 旧 boot/rootfs 配对仍可用（无 EM3071x/ACCDET/jackd）。
