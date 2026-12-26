# XP11H 硬件说明

> 设备：Seewo XP11H 学习平板（`seewo,xp11h` / `mediatek,mt6771`，MT8788/MT6771，
> 10.1" 1200×1920，120 GiB eMMC，8 GiB RAM）。数据来自原厂 live DT、
> 原厂 vendor 分区和本机实测。

## SoC / 内存 / 存储

- MT6771/MT8788：4×Cortex-A73 + 4×Cortex-A53，Mali-G72 MP3，8 GiB RAM
- eMMC：mmcblk0，120 GiB（HS400），分区表（GPT，来自本机）：

| 分区 | 块设备 | 大小 | 说明 |
|---|---|---|---|
| boot | mmcblk0p29 | 32 MiB | Android boot 格式（gzip Image + FDT 拼在一起），我们刷 `boot_xp11h_cpufreqmod.img` |
| userdata | mmcblk0p37 | 109 GiB | Ubuntu rootfs（ext4），首启 `xp11h-grow-root` 扩满 |
| nvdata | mmcblk0p7 | 64 MiB | 原机 NVRAM：`APCFG/APRDEB/{WIFI,WIFI_CUSTOM,BT_Addr}`（rootfs 里也有副本） |
| vendor | mmcblk0p34 | 856 MiB | 原厂 Android vendor（只读参考） |
| boot_para/para/expdb/frp/… | p1..p6… | — | 原厂保留，不刷 |
| lk/lk2、tee1/tee2、preloader_a/b | p27/p28、p32/p33 | — | 绝不刷写 |
| nvram | p25 | 64 MiB | 不刷写 |

其余分区（scp1/scp2、sspm、md1img、protect1/2、seccfg、proinfo、logo、dtbo、
recovery、cache、metadata、system 等）见 `docs/xp11h-port.md` 第 7 节。

## 显示 / 触摸

- 面板：Himax HX8279D，MIPI-DSI，**1200×1920（竖屏原生）**，DISP_PWM 背光（20 kHz）
- 触摸：Goodix GT9110 @ i2c0 0x5d，EINT GPIO1，复位 GPIO2，供电 MT6358 VLDO28

## Wi‑Fi / 蓝牙（MT6631 / CONSYS_6771）

- CONSYS：`0x18070000`（MCU）、WFDMA `0x180f0000`、CONN_CFG `0x180e0000`，
  IRQ 289/291（CONSYS AP/MD）、290（Wi‑Fi HIF）、118（HIF DMA）
- 驱动：`wmt_drv`（vendor，含 BTIF/STP 胶水）+ `wlan_drv_gen3`（vendor）+ `t1100_bt`（本项目 HCI over STP/BTIF）
- NVRAM：`/mnt/vendor/nvdata/APCFG/APRDEB/WIFI`、`WIFI_CUSTOM`（5G 必需），
  `BT_Addr`（出厂蓝牙地址 `dc:b1:31:05:f1:b5`，通过 HCI 0xFC1A 写入）
- 蓝牙经典正常；BLE 扫描被控制器拒绝（LE Set Scan Enable → 0x12）

## 电源 / 充电 / USB

- PMIC：MT6358（主 PMIC，含 codec、RTC、fuel gauge、vproc/vsram 等）
- sub-PMIC：MT6370 @ i2c5 0x34（charger、DSV、ADC、regulator），USB Type‑C TCPC
- USB：Peripheral 走 mtu3，RNDIS gadget（`1d6b:0104`，设备 `10.42.66.66/24`）

## 按键

- 音量-：SoC keypad 控制器 `0x10010000`（LK 设 `KP_SEL=0x1c70`，3 行×3 列），
  按下会点亮整列（slot%3==0），由轮询模块 `xp11h_kpd` 上报 `KEY_VOLUMEDOWN`
- 音量+：**MT6358 PMIC HOMEKEY** 引脚，DT 覆盖为 `KEY_VOLUMEUP`
- 电源：PMIC PWRKEY → `KEY_POWER`

## 音频

- AFE：`0x11220000`（MT6771 与 MT8183 寄存器兼容），codec：MT6358（PMIC 内）
- 机器驱动：`sound/soc/mediatek/mt6771/mt6771-mt6358.c`，声卡名 `mt6771-mt6358`
- 扬声器：**Richtek RT5509 smart PA**，I2C6（`0x11005000`）@ 0x34，
  smart PA 数据线在 GPIO138/139（`AUD_DAT_MOSI0/1` / I2S1_LRCK/DO func3），
  参考设计里还有 `SMARTPA RESET_N` GPIO 与 INT。⚠️ mainline 无 RT5509 驱动 /
  MT6358 smart PA 通路，**目前扬声器无声**。
- 3.5mm 耳机孔：原厂 `accdet`（`mediatek,pmic-accdet`，MT6358 附件检测），
  ⚠️ mainline 无 MT6358 accdet 驱动，耳机插入检测未适配。

## 传感器 / 其它

- 传感器总线 i2c1（`0x11011000`）：原厂节点 `alsps@49`、`gsensor@68`、`gyro@69`、`msensor@30`
  - 实测仅 `0x68` 应答：**InvenSense MPU-6500**（WHO_AM_I 0x70），6 轴 IMU（加速度+陀螺）
  - 无中断线（原厂轮询）；mainline `inv-mpu6050` + iio hrtimer 触发 + `iio-sensor-proxy`
  - `0x49`（alsps 光感/距离）无应答，待确认芯片型号/供电
- SD 卡：MSDC1（`mmc@11240000`），4-bit UHS-I，卡检测 GPIO3（高有效），
  GPIO29=CLK、GPIO30..34=DAT3/CMD/DAT0/DAT2/DAT1（func1）
- 红外（护眼）：`irtx@1100d000`（`mediatek,irtx`）+ `irtx_pwm`（pwm_ch=0，
  IR LED = GPIO90 func1 `PWM_A`）；⚠️ mainline 无驱动
- 摄像头、Modem、FM：不在适配范围
