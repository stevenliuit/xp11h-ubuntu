# XP11H Ubuntu 26.10 + Phosh — 完整镜像与刷机说明

设备：Seewo XP11H（MT6771/MT8788，10.1" 1200×1920，eMMC 120 GiB）。

## 需要刷写的分区（只有两个）

| 分区 | 设备节点 | 大小 | 内容 | 文件 |
|---|---|---|---|---|
| `boot` | `/dev/mmcblk0p29` | 32 MiB | base 内核（LOCALVERSION 为空）+ initramfs（RNDIS 网络 + 首启扩容） | `boot_xp11h_cpufreqmod.img` |
| `userdata` | `/dev/mmcblk0p37` | 109 GiB | 完整 Ubuntu 26.10 + Phosh rootfs（3.7 GiB 已用） | `xp11h-rootfs-20261226.img.gz.001 … .021`（64 MiB 分卷，合并解压后即原始 ext4 镜像） |

**不要刷**：`preloader`、`lk`/`lk2`、`tee1`/`tee2`、`nvram`、`md1img`、`seccfg`、`proinfo`、`nvcfg`、`nvdata` 等。
`nvdata`（p7）里的 `APCFG/APRDEB/{WIFI,WIFI_CUSTOM,BT_Addr}` 原机已有，rootfs 里
`/mnt/vendor/nvdata/APCFG/APRDEB/` 也放了一份副本（Wi‑Fi 5G 的 NVRAM 与蓝牙地址
从这里读取）。

## 下载镜像与合并分卷（GitHub Release）

Release 页：`https://github.com/stevenliuit/xp11h-ubuntu/releases/tag/v2026.12.26`

发布资产：

- `boot_xp11h_cpufreqmod.img` — 刷到 `boot`
- `xp11h-rootfs-20261226.img.gz.001` … `xp11h-rootfs-20261226.img.gz.021` — rootfs 镜像分卷（前 20 个 64 MiB，最后一个约 13 MiB；镜像已包含 2026-12-26 的关机卡死修复，即 kexec cmdline 不再带 pstore/ramoops）
- `SHA256SUMS.txt` — 合并后的完整镜像、boot 镜像以及**每个分卷**的 sha256

把 21 个分卷放到同一目录后合并（**必须按 001→021 顺序**）：

```sh
# Linux / WSL
cat xp11h-rootfs-20261226.img.gz.0* > xp11h-rootfs-20261226.img.gz
sha256sum -c SHA256SUMS.txt   # 或只核对合并后的镜像 sha256
gunzip -k xp11h-rootfs-20261226.img.gz   # 得到 xp11h-rootfs-20261226.img
```

```bat
:: Windows cmd
copy /b xp11h-rootfs-20261226.img.gz.001+...（依次写到 .021） xp11h-rootfs-20261226.img.gz
:: 再核对 SHA256SUMS.txt 中 xp11h-rootfs-20261226.img.gz 的 sha256，然后解压（7-Zip 或 gzip）
```

合并后的 `xp11h-rootfs-20261226.img.gz` 应为 **1,355,569,345 字节**，
sha256 `304a14f95373455fafa03acae6a259f8cc6c8779988d2378c87241709f6aedce`；
解压得到的 `xp11h-rootfs-20261226.img`（约 3719 MiB，ext4 label `xp11h-root`）就是可以
直接 `dd` / SP Flash Tool 刷进 `userdata`（p37）的原始镜像（首次开机会自动扩到整个分区）。
镜像内的 `/usr/local/sbin/xp11h-kexec-wifi` 已去掉 pstore/ramoops 参数，`/lib/modules/6.12.114-xp11h-wifi1/updates/rt5509/`
预装了 `snd-soc-rt5509.ko` 和 `snd-soc-mt6771-rt5509.ko`（可供后续 RT5509 调试）。

## 刷写方法

### 方式 A：从当前已启动的 Linux 上直接 dd（推荐，最快）

```sh
# boot（把镜像放到设备 /tmp 后）
dd if=/path/to/boot_xp11h_cpufreqmod.img of=/dev/mmcblk0p29 bs=4M conv=fsync
# rootfs（gunzip 后写入 p37）
gunzip -c /path/to/xp11h-rootfs.img.gz | dd of=/dev/mmcblk0p37 bs=4M conv=fsync
sync && reboot
```

### 方式 B：SP Flash Tool（设备变砖/首次刷机）

用仓库里的分区表（`MT6771_Android_scatter.txt` 同款），只勾选：

- `boot` → `boot_xp11h_cpufreqmod.img`（地址 0x0，分区 `boot`）
- `userdata` → 解压 `xp11h-rootfs.img.gz` 得到 rootfs 镜像

其余分区一律**不勾**。

### 方式 C：`fastboot flash boot` / `fastboot flash userdata`

如果 LK 进了 fastboot，同上两个分区。

## 启动流程（刷完后的表现）

1. LK 启动 `boot` 分区里的 base 内核（`maxcpus=1`，无 CFG80211/BT），挂载 rootfs。
2. rootfs 里 `xp11h-kexec-wifi.service` 用 `kexec` 把 wifi 内核（8 核、带
   Wi‑Fi/蓝牙/声卡/加速计驱动）装进内存并切换。
3. wifi 内核再启动 rootfs：Phosh 自动登录 root（密码 `password`），
   `t1100-wifi-early` / `t1100-bt` / `xp11h-audio-mixer` / `xp11h-accel` /
   `iio-sensor-proxy` 全部自动拉起。全程无需 SSH，约 75–95 秒到桌面。

## 首次开机注意

- 密码：`password`（root）。
- 默认语言：`zh_CN.UTF-8`，输入法：ibus-libpinyin（超空格切换中英文）。
- 屏幕竖屏为面板原生方向（1200×1920）；重力感应由 MPU-6500 提供（Phosh 旋转）。
- 首次启动 `xp11h-grow-root.service` 会把 ext4 扩到整个 userdata 分区。
- **Chrome 打不开**：Phosh 以 root 自动登录，而 Chrome 以 root 运行必须加
  `--no-sandbox`（否则报 `Running as root without --no-sandbox is not supported`）。
  仓库 `rootfs-overlay` 已带 `/usr/local/bin/google-chrome-root` 包装脚本和
  `/root/.local/share/applications/{google-chrome,com.google.Chrome}.desktop`
  覆盖（Exec 指向包装脚本）。如果已刷的镜像里 Chrome 图标仍无反应，在平板上执行：

  ```sh
  printf '#!/bin/sh\nexec /usr/bin/google-chrome-stable --no-sandbox "$@"\n' > /usr/local/bin/google-chrome-root
  chmod 755 /usr/local/bin/google-chrome-root
  sed -i 's#^Exec=/usr/bin/google-chrome-stable#Exec=/usr/local/bin/google-chrome-root#' \
      /usr/share/applications/google-chrome.desktop /usr/share/applications/com.google.Chrome.desktop
  mkdir -p /root/.local/share/applications
  cp /usr/share/applications/google-chrome.desktop /usr/share/applications/com.google.Chrome.desktop \
      /root/.local/share/applications/
  update-desktop-database /usr/share/applications; update-desktop-database /root/.local/share/applications
  ```

  命令行同样可用：`google-chrome-root`（或 `google-chrome-stable --no-sandbox`）。

## 已知缺口（未适配）

- 扬声器：XP11H 用 Richtek RT5509 smart PA（I2C6 0x34）。mainline 版 RT5509 驱动
  和独立 I2S1→RT5509 声卡驱动已移植（`patches/0091`、`0092`，编译通过，**尚未上机验证**）；
  芯片目前在 i2c6 上不应答（待查 RESET_N/供电与 I2S1 接线），所以还没出声。
  数字侧/PCM/PipeWire/音量键/麦克风（MT6358 录音）已全部可用。
- 3.5mm 耳机孔：原厂 `mediatek,pmic-accdet` 的 MT6358 accdet 驱动 mainline 没有。
- 红外护眼：`irtx@1100d000` + `irtx_pwm`（PWM_A/GPIO90）+ i2c1 0x49 的 `alsps`
  光感/距离传感器无 mainline 驱动（alsps 当前在总线上无应答）。
- 前后摄像头：均未适配（mainline 6.12 没有 MT6771 的 camsys/ISP 驱动）。
- BLE：控制器固件拒绝 LE 扫描（`0x12 Command Disallowed`），纯 BLE 遥控器搜不到；
  经典蓝牙与工厂 BD 地址正常。
