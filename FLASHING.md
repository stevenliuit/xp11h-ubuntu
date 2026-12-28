# XP11H Ubuntu 26.10 + Phosh — 完整镜像与刷机说明

设备：Seewo XP11H（MT6771/MT8788，10.1" 1200×1920，eMMC 120 GiB）。
镜像日期：2026-12-27（最终版 **v2026.12.27**：单次启动 8 核 + 摄像头 + USB-C host/OTG + 亮度持久化 + MT6358 电量计 + 耳机/外放/手电筒/充电/Docker）。

> **最终发行版 v2026.12.27（2026-12-27）**
> Release：`https://github.com/stevenliuit/xp11h-ubuntu/releases/tag/v2026.12.27`
> - `boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img` — 32 MiB，sha256
>   `46aaf65bd9cc7877b3777264fedb1228c8a26d4caab46780a21f4ccbeb9da049`（内核 `6.12.114-xp11h-wifi1` #27 / `Image-usb2`，
>   `patches/0001..0104`；DTB 62953 B 含摄像头 + USB-C TCPC/OTG + MT6358 gauge；initramfs 1,937,985 B 含原厂图标的关机充电模式）→ 刷 `boot`（p29）
> - `xp11h-rootfs-20261227.img.gz` — **不分卷** gzip 单文件，**1,689,223,140 字节**，sha256
>   `dd915744d0e9a5ae501d6e516e18fbee24c78823496d6a55cd2660754ea7ca02`；
>   解压得到 4528 MiB（4,747,952,128 字节）ext4 镜像，sha256
>   `19a8a7c9185289c4bc38ff02b47a92fdaec9c42bcf5b9783b5ccb37e5abf0b13` → 刷 `userdata`（p37）
> - `SHA256SUMS.txt` — rootfs 压缩包与 boot 镜像的 sha256
> - **隐私清理**：rootfs 由实测系统导出后已清理：Chrome 配置/缓存/Cookies/站点登录态（含 B 站账号）、下载与 Trash、
>   GVFS/nautilus 最近记录、蓝牙配对、admin/root `.bash_history`、root 调试脚本与测试文件、Android 残留目录；
>   keyring 已清空（首次使用相机需在系统弹出的权限框点一次“允许”）；`machine-id` 置空首次启动重新生成；
>   Wi‑Fi 配置为空（需要时在桌面设置里连接）；亮度默认 443。
> - 本版新增/修复：前后摄像头（GC8034 + IMX214 → libcamera 软件 ISP → PipeWire → Chrome）、EM3071x、ACCDET/jackd 单 sink 外放/耳机切换、
>   USB-C host/OTG（OTG 转接头 + USB 鼠标实测自动 host + 5.05 V 升压 + HID；接 PC 保持 RNDIS `usb0` + 充电）、
>   开机亮度持久化（忽略熄屏暗值 40）、MT6358 电量计 + XP11H 原厂电池曲线（修 96→99 跳变）、关机超时 10 s。
> - **rev2 修复**：① 插着充电线/USB 关机后不再自动启动 Ubuntu——initramfs 检测 `boot_reason=1` 进入关机充电模式（不挂 rootfs、不建 RNDIS）；② 开机亮度不再变成 40/1023——`xp11h-backlight` watcher 改为仅在 DPMS=On、IdleHint=no、亮度≥60 且稳定时保存，忽略空闲调暗档 40。
> - **rev3 修复/最终版**：① 充电界面使用原厂 `logo.bin` 第 2 帧（绿色闪电电池 + 光斑背景 + 沙漏，横屏方向旋转写入 1200×1920 面板 fb0），显示约 10 s 后熄屏；短按电源键（<0.8 s 松手）亮屏约 8 s；**长按约 1.5 s（或按住 ≥0.8 s 松手）退出 helper，init 继续 RNDIS + `switch_root` 直接进 Ubuntu**（不调用在充电模式下会挂死的 `reboot()`，也不等 PMIC 10 s 硬件复位）；拔掉充电器 5 s 后自动断电。② cmdline `quiet loglevel=0 systemd.show_status=0 udev.log_level=3` + 内核 `patches/0104`（fbcon 在 quiet/loglevel=0 下仍画 logo）：开机只显示黑底 + 8 个企鹅，内核/systemd/udev 的英文日志和红字全部不在屏幕显示；从充电模式长按进系统时黑屏直接到 Phosh。③ 关闭空闲调暗 `idle-dim=false`：修复空闲约 20 s 被压到 40/1023 看起来像“亮度又还原”的问题，保持用户亮度直到 2 分钟直接 DPMS Off。④ rootfs 修掉首次启动失败/顺序环：`systemd-timesyncd.service` 完整覆盖改为 `After=dbus.socket`，`systemd-networkd.service` 加 drop-in `After=dbus.socket`，`xp11h-grow-root.service` 去掉 `Before=basic.target`；开机 journal 不再有 `Failed to connect to bus: Permission denied`、`Failed to start`、ordering cycle，`systemctl --failed` 为空。⑤ 摄像头偏红修复：重编 `ipa_soft_simple.so`（`libcamera/0001-...patch`）修正 AWB 增益黑电平顺序并初始化首帧参数，去掉静态 CCM 折中。⑥ EM3071x 不再持续开红外：默认仅 ALS，读取 `in_proximity_raw` 时脉冲 PS 约 50 ms 后关闭（`patches/0105`）。
> - 已知缺口（未完善）：护眼 IR TX 未适配；4 段带麦耳机未测；BLE 扫描被拒；摄像头画质未完全标定；
>   OTG host 约 2 分钟后 MT6370 TCPC 中断风暴被内核禁用（换回 PC 线可能卡 host，重绑 `mt6370-tcpc.7.auto` 或重启）；
>   杂牌 PD 充电扩展坞只充电（拒绝 DR_SWAP），HDMI 无 DP Alt Mode 不支持；Type-C 网卡未实测；ADB gadget 未做；电量计为 OCV 估算。

> **历史更新记录（2026-12-27 早前，已包含在 v2026.12.27）**：仓库已加入 EM3071x 光感/距离驱动（`patches/0095`）与传感器 `i2c-gpio` 总线（`patches/0094`）、
> 外置功放使能 GPIO177（`patches/0096`）、MT6358 ACCDET 耳机检测模块 `xp11h_accdet`、自动换路服务 `xp11h-jackd`，
> 并清理了 PipeWire 双 sink（仅保留自定义 sink/source；rootfs 包补 `alsa-utils`）。
> **2026-12-27 下午补充**：摄像头已打通（GC8034 2-lane + IMX214 4-lane → `mtk-seninf`/`mtk-camsv` → libcamera 0.7
> 软件 ISP → PipeWire → Chrome）。当前设备 boot p29 为 `boot_xp11h_wifi8_docker4_amp177_cam3.img`（sha256
> `8b1e162aac1adbd213a04f059806b5228af07f318a80d0b265b6276f1ad59580`，内核 #23 = `Image-cam3` 加 `UDMABUF`/`DMABUF_HEAPS_SYSTEM`，
> 摄像头 DTB），对应 rootfs 需含 `updates/camera/`、libcamera 套件与 `/etc/libcamera/configuration.yaml`、
> 相机 tuning `/usr/share/libcamera/ipa/simple/{gc8034,imx214}.yaml`、关机超时 `/etc/systemd/system.conf.d/10-xp11h-shutdown.conf`、
> admin 的 keyring drop-in、更新后的 `/usr/local/bin/google-chrome-root`。
>
> **2026-12-27 傍晚补充**：USB-C host/OTG、开机亮度持久化、MT6358 电量计。当前设备 boot p29 为
> `boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`（sha256
> `f0b9bfa1a65ebbb18080801f57c19f453908a349395d4ac9823d7e8c4deeb6e6`；内核 #24 = `Image-usb2`，
> 在 #23 基础上只改 `i2c-mt65xx` 防 i2c5 deferred 死锁；DTB 62953 B 含摄像头 + USB TCPC/OTG + MT6358 gauge；
> initramfs 1328972 B；`patches/0101..0103`）。对应 rootfs overlay 新增 `xp11h-usb-host`、
> `xp11h-usb-perms.service`、`xp11h-backlight`、`xp11h-backlight.service`、`xp11h-backlight-watch.service`。
> 实测：OTG 转接头 + USB 鼠标自动切 host 并开 5.05 V 升压、HID 可用；接 PC 自动回 device，
> RNDIS usb0 10.42.66.66 + 充电（重启后自动恢复）；开机恢复用户亮度（熄屏暗值 40 不再覆盖）；
> 电量由 MT6358 gauge + XP11H 原厂 `battery0_profile_t2` 提供（修复回退 OCV 表导致的 96→99 跳变）。
> 已知：OTG host 模式约 2 分钟后 MT6370 TCPC 中断风暴被内核禁用（`irq 67: nobody cared`），
> 此时换回 PC 线可能卡在 host，重绑 `echo mt6370-tcpc.7.auto > /sys/bus/platform/drivers/mt6370-tcpc/unbind`
> 再 `bind`（或重启）恢复；PD 充电扩展坞只能充电（拒绝 DR_SWAP，hub/SD 不枚举），HDMI 无 DP Alt Mode 不支持；
> Type-C 网卡驱动在但未实测；ADB gadget 未做（接电脑用 RNDIS+SSH）。
>
> 上一版 boot p29 为 `boot_xp11h_wifi8_docker4_amp177.img`（sha256 `157862323a5a46cb90b55b6fe95230ca2d92119fea0769451657ade1dbcee454`，
> 在 `81bac3…` EM3071x DTB 基础上加 `amp-gpios`），对应 rootfs 内含 `updates/em3071x/`、`updates/accdet/`、
> `etc/modules-load.d/xp11h-accdet.conf`、`xp11h-jackd`、`etc/wireplumber/wireplumber.conf.d/51-disable-alsa-card.conf` 等。
> 本页 Release 资产（boot `88cbaf2c…` + rootfs `55882348…`）仍是配套的上一版（无 EM3071x/ACCDET/GPIO177 功放/单 sink 清理，其余功能相同）；
> 含以上全部修复的新 rootfs 会在后续重新打包上传。若只手动升级当前设备：刷新 boot 并把 `updates/em3071x/em3071x.ko`、
> `updates/accdet/xp11h_accdet.ko` 及对应配置/服务/udev 规则放进 rootfs 后 `depmod -a` 重启。手电筒已由用户确认可用。

## 需要刷写的分区（只有两个）

| 分区 | 设备节点 | 大小 | 内容 | 文件 |
|---|---|---|---|---|
| `boot` | `/dev/mmcblk0p29` | 32 MiB | **单次启动 wifi 内核**（6.12.114-xp11h-wifi1 #27，含 Wi‑Fi/蓝牙/声卡/加速计/MT6370 flashlight/Docker/UDMABUF/DMABUF_HEAPS_SYSTEM + i2c-mt65xx 修复 + `0104` fbcon 保留 logo 补丁，摄像头/USB OTG/gauge DTB）+ 内核直编 DTB（无 mblock）+ initramfs（RNDIS + 首启扩容 + boot_reason=1 关机充电原厂图标） | 最终 `boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`（sha256 `46aaf65bd9cc7877b3777264fedb1228c8a26d4caab46780a21f4ccbeb9da049`）；上一版 `boot_xp11h_wifi8_docker4_amp177_cam3.img`（`8b1e162a…`）；Release 旧 boot `boot_xp11h_wifi8_docker4.img`（`88cbaf2c…`） |
| `userdata` | `/dev/mmcblk0p37` | 109 GiB | Ubuntu 26.10 + Phosh rootfs（含摄像头模块/tuning、Docker、内核模块、admin 账户、xp11h-usb-host/backlight 等；已隐私清理） | `xp11h-rootfs-20261227.img.gz`（单文件 gzip，解压后即 4528 MiB ext4 镜像） |

**不要刷**：`preloader`、`lk`/`lk2`、`tee1`/`tee2`、`nvram`、`md1img`、`seccfg`、`proinfo`、`nvcfg`、`nvdata` 等。
`nvdata`（p7）里的 `APCFG/APRDEB/{WIFI,WIFI_CUSTOM,BT_Addr}` 原机已有，rootfs 里
`/mnt/vendor/nvdata/APCFG/APRDEB/` 也放了一份副本（Wi‑Fi 5G 的 NVRAM 与蓝牙地址从这里读取）。

## 下载镜像与合并分卷（GitHub Release）

Release 页（最终版）：`https://github.com/stevenliuit/xp11h-ubuntu/releases/tag/v2026.12.27`

发布资产（**不再分卷**，gzip 单文件 1.57 GiB < GitHub 2 GiB 上限）：

- `boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img` — 刷到 `boot`（sha256 `46aaf65b…da049`）
- `xp11h-rootfs-20261227.img.gz` — rootfs 镜像单文件（**1,689,223,140 字节**，sha256 `dd915744…a7ca02`）
- `SHA256SUMS.txt` — rootfs 压缩包与 boot 镜像 sha256（另有 `RELEASE_NOTES.md` 发行说明）

解压（不需要合并分卷）：

```sh
# Linux / WSL
sha256sum -c SHA256SUMS.txt
gunzip -k xp11h-rootfs-20261227.img.gz   # 得到 xp11h-rootfs-20261227.img
```

```bat
:: Windows：核对 SHA256 后直接用 7-Zip 解压 xp11h-rootfs-20261227.img.gz（或 gzip -d）
```

解压得到的 `xp11h-rootfs-20261227.img` 为 **4,747,952,128 字节（4528 MiB）**，ext4 label `xp11h-root`，
sha256 `19a8a7c9185289c4bc38ff02b47a92fdaec9c42bcf5b9783b5ccb37e5abf0b13`，可直接 `dd` / SP Flash Tool 刷进
`userdata`（p37；首次开机会自动扩到整个分区）。镜像内 `/lib/modules/6.12.114-xp11h-wifi1/` 预装完整内核模块 + `updates/`（wifi/mpu/cpufreq/accdet/em3071x/camera/xp11h 等）。

## 刷写方法

### 方式 A：从当前已启动的 Linux 上直接 dd（推荐，最快）

```sh
# boot（把镜像放到设备 /tmp 或 /root 后；先备份当前 p29 并核对 sha256！）
dd if=/dev/mmcblk0p29 of=/root/boot-backup.img bs=1M
dd if=boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img of=/dev/mmcblk0p29 bs=1M conv=fsync
dd if=/dev/mmcblk0p29 bs=1M 2>/dev/null | sha256sum   # 应等于 46aaf65b…da049
# rootfs（gunzip 后写入 p37）
gunzip -c xp11h-rootfs-20261227.img.gz | dd of=/dev/mmcblk0p37 bs=4M conv=fsync
sync && reboot
```

### 方式 B：SP Flash Tool（设备变砖/首次刷机）

用仓库里的分区表（`MT6771_Android_scatter.txt` 同款），只勾选：

- `boot` → `boot_xp11h_wifi8_docker4_amp177_cam3_usb2_gauge.img`（分区 `boot`，p29）
- `userdata` → 解压 `xp11h-rootfs-20261227.img.gz` 得到的 `xp11h-rootfs-20261227.img`

其余分区一律**不勾**。直启 boot 若实验失败导致无限重启，可用
`MT6771_recover_boot_only_scatter.txt` 只刷 boot 救回（SP Flash Tool，boot 分区地址 0x0）。

### 方式 C：`fastboot flash boot` / `fastboot flash userdata`

如果 LK 进了 fastboot，同上两个分区。

## 启动流程（刷完后的表现）

1. LK 直接启动 `boot` 分区里的 **wifi 内核**（`Image-usb2` #24，8 核，Wi‑Fi/蓝牙/声卡/加速计/Docker/LED/UDMABUF+DMABUF_HEAPS_SYSTEM + i2c-mt65xx 修复全部就绪）+
   内核直编 DTB（`mt6771-seewo-xp11h.dtb`，带 lk-compat，**不含 `mblock-*` 节点**）+ initramfs；
   cmdline 含 `quiet loglevel=0 systemd.show_status=0 udev.log_level=3 ... maxcpus=8 regulator_ignore_unused ramoops.mem_size=0 ramoops.console_size=0`
   （屏幕不显示任何内核/systemd/udev 日志；内核 `0104` 补丁让 fbcon 在 quiet/loglevel=0 下仍画 8 个企鹅 logo；中和 LK 自带 ramoops，避免关机时 WMT pstore 写入 Oops 卡死）。
2. 只启动一次：`smp: Brought up 1 node, 8 CPUs` @0.023s，**不再 kexec 两遍**。`systemd-analyze` 实测 kernel 1.23s + userspace ~9–10s。
3. 服务自动拉起：`t1100-wifi-early`（先等 wmt_drv PWR_ON 完成再 func-on）→ `t1100-bt` → `xp11h-audio-mixer` →
   `iio-sensor-proxy`（MPU-6500 轮询；`xp11h-accel.service` 保持 disabled）→ `bluetooth` → `systemd-timesyncd`（完整 unit 覆盖为 `After=dbus.socket`，首次即正常启动）→
   `accounts-daemon`（After logind）→ `docker` → `sddm` 自动登录 **admin** → Phosh。
4. 开机后 `wlan0` 自动连接（当前测试环境 192.168.100.174），NTP 同步到 `ntp.tencent.com/aliyun`，`docker0` 172.17.0.1/16。

## 首次开机注意

- 默认桌面账户：`admin` / `password`（uid 1000，有 sudo/管理权限）。root 可用 `sudo -i` 或 `su -` 切换（root 密码也是 `password`）；
  SSH `root@10.42.66.66` 密码 `password`（USB RNDIS）。
- 默认语言 `zh_CN.UTF-8`。屏幕键盘 Stevia：语言菜单选 **China (py)** 为拼音；在键盘上**向下滑**收起，长按底部 home bar 再弹出。
  `/etc/environment` 不设 `GTK_IM_MODULE`（否则 GTK 应用绕过 Wayland text-input，首页搜索框不弹键盘）。
- 时区：`Asia/Shanghai`；NTP：`ntp.aliyun.com ntp.tencent.com cn.pool.ntp.org`（写在 `/etc/systemd/timesyncd.conf.d/10-xp11h.conf`）。
- 自动息屏：空闲 2 分钟关屏（DPMS Off，不锁屏；触屏唤醒）；`idle-dim=false` 关闭空闲调暗，保持用户亮度直到熄屏。修改分钟数：
  `gsettings set org.gnome.desktop.session idle-delay 300`（admin 用户下）；总开关在 GNOME 设置→电源。
- 终端字体 `Monospace 10`：最大化终端 25 行 × 118 列，btop 显示 24 行无压力。
- Chrome：`/usr/local/bin/google-chrome-root` 包装脚本，root 时自动 `--no-sandbox --test-type --password-store=basic`，
  不会出现“需要认证”弹窗或“不受支持的命令行标记 --no-sandbox”警告条；桌面图标与命令行均可直接打开。
- 手电筒：`/sys/class/leds/white:flash`（MT6370 flash LED）；Phosh 快捷设置里应出现手电筒按钮。
- 显示刷新率：原厂 57.77 Hz（DRM 显示 `58 153333 1200 1280 1304 1364 1920 1934 1936 1946`），无花屏/闪烁；**60 Hz/90 Hz 面板不支持**。
- 充电：MT6370 充电电流 2 A，输入限流按端口类型（DCP 2 A / CDP 1.5 A / SDP 0.5 A / Samsung 2 A 类型 1.5 A）。
  接 PC USB 口可能被限在 1.5 A；用 5V/2A 充电头走 DCP 时输入 2 A。实测电池电流约 1.1–1.25 A。
- Docker：已装 `docker.io` 29.7.2 并开机自启（`admin` 在 docker 组，也可 `sudo docker`）。
  `docker run --rm ...` 可用；仅支持单机 bridge 网络，**未开启 VXLAN/IPVLAN**（会改变 `struct net_device` 布局破坏预编译 Wi‑Fi 模块，见 `docs/STATUS.md` ABI 约束）。
- 旋转：MPU-6500 方向矩阵由 `/etc/udev/rules.d/90-xp11h-accel-mount.rules` 设置（`0, 1, 0; -1, 0, 0; 0, 0, 1`），Phosh 自动旋转/锁定正常。
- 首启自动扩容：`xp11h-grow-root.service` 把 ext4 扩到整个 userdata 分区（已去掉 `Before=basic.target` 顺序环）。
- 关机充电：插着充电线/USB 关机后约 17 秒进入充电模式（显示原厂 `logo.bin` 绿色闪电电池+光斑+沙漏图，约 10 秒后熄屏；短按电源键亮屏约 8 秒；长按约 1.5 秒或按住 ≥0.8 秒松手退出 helper 直接 `switch_root` 进 Ubuntu；拔充电器 5 秒自动断电）。
- 摄像头：Chrome/桌面图标启动的 `/usr/local/bin/google-chrome-root` 已带 `--enable-features=WebRtcPipeWireCamera`，网页调用摄像头时走
  xdg-desktop-portal Camera → PipeWire（libcamera 软件 ISP）。首次使用会弹系统授权框，点“允许”即可（授权记录在 admin 的空密码
  login keyring 里，由 `~/.config/systemd/user/gnome-keyring-daemon.service.d/unlock.conf` 开机静默解锁）。命令行验证：
  `cam -l` 应列出 `gc8034` 与 `imx214`；`wpctl status` 的 Video/Sources 应有这两个设备。
- 若要重放系统设置（账户、自动登录、时区、NTP、息屏、字体、输入源、旋转矩阵、禁用 accel 服务）：
  `sudo /usr/local/sbin/xp11h-provision-admin`（幂等）。

## 已知缺口（未适配）

- 护眼 IR TX（`irtx@1100d000` + `irtx_pwm`/GPIO90 + `irtx_ldo`）：未适配（EM3071x 光感/距离已修好，见 `docs/STATUS.md`）。
- 3.5mm 耳机孔：3 段耳机已可用（`xp11h_accdet` + `xp11h-jackd` 自动切外放/耳机，用户实测出声）；4 段带麦耳机麦克风通路未测，线控按键未做。
- 摄像头画质：已加 CCM tuning 减轻偏红（正常室内亮度基本中性），但暗光下仍有偏色、无 AGC/AWB 标定；详见 `docs/xp11h-port.md` 8.11/8.12。
- BLE：控制器固件拒绝 LE 扫描（`0x12 Command Disallowed`），纯 BLE 遥控器搜不到；经典蓝牙与工厂 BD 地址正常。
- RT5509 i2c6 0x34 仍无 ACK；扬声器实际由 MT6358 LoudSPK + 外置功放（使能 GPIO177，已由 DAPM `Speaker Amp` 经 `amp-gpios` 控制）驱动，RT5509 非必需。
- Docker overlay(VXLAN)/ipvlan 网络：为保 vendor Wi‑Fi 模块 ABI 未开启（单机 bridge 正常）。
- 重启时 admin 用户会话退出等待可能让 reboot 命令到真正重启多花约 90s（重启后启动本身 ~10s）。
