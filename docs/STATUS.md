# XP11H 移植状态（2026-12-26）

> 本文件是当前状态摘要。完整过程与实测记录见 `docs/xp11h-port.md`；
> 刷机见 `FLASHING.md`。

## 已完成并实测

| 子系统 | 状态 | 说明 |
|---|---|---|
| 内核 | ✅ | 6.12.114 mainline + `patches/0001..0090`，`LOCALVERSION=-xp11h-wifi1` |
| 显示 | ✅ | Himax HX8279D 1200×1920（面板原生竖屏），Phosh 桌面正常 |
| 触摸 | ✅ | Goodix GT9110 @ i2c0 0x5d，方向与竖屏匹配 |
| CPU | ✅ | **8 核全在线**（PSCI bring-up 约 20 ms），mediatek-cpufreq 793–1989 MHz schedutil |
| 内存/eMMC | ✅ | 8 GiB RAM，eMMC HS400，rootfs 109 GiB（首启自动扩容） |
| USB‑C / RNDIS | ✅ | 设备 10.42.66.66，SSH root 可登录（密码 `password`） |
| 充电 | ✅ | MT6370 charger + MT6358/MT6370 ADC |
| Wi‑Fi | ✅ | MT6631 CONSYS，2.4/5 GHz，NVRAM 从 `/mnt/vendor/nvdata/APCFG/APRDEB/WIFI` 加载；`wlan0` 自动连接 |
| 蓝牙 | ⚠️ 部分 | 经典 BR/EDR 正常；工厂 BD 地址通过 HCI 0xFC1A 恢复；**BLE 扫描被控制器拒绝**（0x12 Command Disallowed） |
| 音量键/电源键 | ✅ | 音量- = KPD（`xp11h_kpd`），音量+ = PMIC HOMEKEY（`KEY_VOLUMEUP`），电源 = PWRKEY |
| 声卡/PipeWire | ✅ | `mt6771-mt6358` 声卡；PipeWire/WirePlumber 以 root 运行；音量键实测可调音量（0.30→0.36→0.42→0.48） |
| 扬声器 | ❌ | 需 Richtek RT5509 smart PA 驱动（i2c6 0x34）+ MT6358 smart PA I2S 通路（AP 的 I2S1，GPIO138/139） |
| 重力感应 | ✅ | InvenSense MPU-6500（i2c1 0x68，WHO_AM_I=0x70），补丁 0088/0089 + hrtimer 触发 + iio-sensor-proxy；`HasAccelerometer=true` |
| SD 卡 | ✅ | MSDC1（mmc@11240000）已启用，4-bit UHS-I，卡检测 GPIO3 |
| 3.5mm 耳机孔 | ❌ | 原厂 `mediatek,pmic-accdet`（MT6358 accdet）无 mainline 驱动 |
| 红外（护眼） | ❌ | `irtx@1100d000` + `irtx_pwm`（PWM_A/GPIO90）+ i2c1 0x49 `alsps`（总线上无应答）；无 mainline 驱动 |
| 拍照/视频 | — | 未纳入范围（原厂相机节点保留在 DT 中未启用） |
| Modem/通话 | — | 未纳入范围 |
| FM | — | 无 mainline 驱动（主line 有 mt6358 相关但未接） |

## 启动链

```
上电
 └─ LK 启动 boot 分区（boot_xp11h_cpufreqmod.img，base 内核，maxcpus=1）
     └─ rootfs（mmcblk0p37）
         └─ xp11h-kexec-wifi.service：kexec 到 wifi 内核（maxcpus=8）
             └─ 重启进 wifi 内核：8 核 + Wi‑Fi/蓝牙/声卡/加速计
                 ├─ t1100-wifi-early.service（CONSYS/WLAN）
                 ├─ t1100-bt.service（hci0，工厂 BD 地址）
                 ├─ xp11h-audio-mixer.service（声卡路由）
                 ├─ xp11h-accel.service（MPU-6500 hrtimer 触发）
                 ├─ iio-sensor-proxy.service（Phosh 旋转）
                 ├─ bluetooth.service
                 └─ sddm → Phosh（root 自动登录，密码 password）
```

约 75–95 秒到桌面，无需 SSH。

## 系统设置

- 语言：`zh_CN.UTF-8`（`/etc/default/locale`）
- 中文：`fonts-noto-cjk`、`fonts-noto-cjk-extra`、`language-pack-zh-hans`、
  `language-pack-gnome-zh-hans`
- 输入法：`ibus-libpinyin`、`ibus-table-wubi`；输入源 `[('xkb','us'), ('ibus','libpinyin')]`；
  `/etc/environment` 设 `GTK_IM_MODULE=ibus` 等；`/root/.config/autostart/ibus.desktop`
- 密码：`password`

## 关键补丁（XP11H 相关）

| 补丁 | 作用 |
|---|---|
| 0083 | Seewo XP11H HX8279D 面板驱动 |
| 0084 | 添加 Seewo XP11H MT6771 板级 DTS |
| 0085 | 音量+ 映射为 PMIC HOMEKEY → `KEY_VOLUMEUP` |
| 0086 | 添加 MT6771/MT6358 声卡节点 |
| 0087 | 打开 I2C6 并添加 RT5509 `speaker_amp@34` 节点 |
| 0088 | inv-mpu6050：无 IRQ 也建 buffer，允许外部触发器 |
| 0089 | 打开 I2C1 并描述 MPU-6500（`invensense,mpu6500`） |
| 0090 | 启用 SD 卡（MSDC1 + 卡检测 GPIO3） |

（0001–0082 为原 T1100 项目的补丁，同 SoC 通用基础设施。）
