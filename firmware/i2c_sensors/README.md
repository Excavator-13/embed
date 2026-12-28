# 实验三任务五、六 · AHT20 温湿度与 BME280 气压

2026-12-22 已找回课件引用的 `i2c_application.c/.h`。`vendor/` 保存 Artery 官方 [AT32F403A/407 固件库 v2.0.7](https://github.com/ArteryTek/AT32F403A_407_Firmware_Library/tree/v2.0.7/middlewares/i2c_application_library) 中的原文件（commit `eb00682e95fdaa8236dce4c2e923c9b218acede4`）。官方相同版本底层 I²C 驱动 C/H 与老师模板逐字节一致。

| 传感器 | 总线 | 7 位设备地址 | 数据输出 |
| --- | --- | --- | --- |
| AHT20 | I2C1，PB6 SCL / PB7 SDA | `0x38` | `temp_centi_c`，`humidity_centi_pct` |
| BME280 | I2C3，PA8 SCL / PC9 SDA | `0x76` | `temp_centi_c`，`pressure_pa` |

两路 I²C 均为 100 kHz。AHT20 读取状态、按需复位校准、触发测量并读取 7 字节带 CRC 的帧，检查忙状态、校准状态及 CRC-8。BME280 读芯片 ID `0x60`、复位、读取补偿系数，在强制测量模式采集温度和气压，按 Bosch 数据手册的补偿公式计算 Pa。采集线程分别处理两路传感器错误并重试初始化；正常日志使用整数单位，温度和相对湿度数值分别除以 100。

## 离线验证

- Arm GNU 13.3.Rel1 在老师模板和 OpenHarmony 4.1 头文件下完成 `main.c`、`sensor_values.c` 的 Cortex-M4 严格交叉编译（`-Wall -Wextra -Wconversion -Wstrict-prototypes -Werror`）；Artery 原始辅助文件也成功编译（原文件的弱回调未用参数、读状态寄存器临时变量存在编译告警）。
- AHT20 测试验证 25.00 °C、50.00% RH，−25.00 °C、0% RH，并验证忙、未校准、坏 CRC 帧被拒绝。
- 使用 Bosch BMP280 数据手册参考系数及原始样本（BME280 的温度、气压补偿公式及寄存器布局相同），验证 25.08 °C、100653 Pa；同时检查有符号系数、无效采样和无效校准系数。
- 测试使用合成及数据手册参考数据，AddressSanitizer、UndefinedBehaviorSanitizer 通过。

在仓库根目录复现。

```sh
build_dir=$(mktemp -d /tmp/embed-i2c-test.XXXXXXXX)
cc -std=c99 -Wall -Wextra -Wstrict-prototypes -Wconversion -Werror \
  -fsanitize=address,undefined -g firmware/i2c_sensors/sensor_values.c \
  firmware/i2c_sensors/test_sensor_values.c -o "$build_dir/test_sensor_values"
"$build_dir/test_sensor_values"
```

## 固件构建

将本目录复制到 `vendor/hihope/HIHOPE-HH-SLHSP104/demo/i2c_sensors/`，产品 `demo/BUILD.gn` 的示例项改为 `"i2c_sensors:i2c_sensors"`，产品根 `BUILD.gn` 的 `explicit_libs` 中示例库改为 `"i2c_sensors"`。保留 `demo:demo_group`，沿用 [PC1 构建环境](../PC1编译记录.md#完整固件构建)。

```sh
python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104
```

2026-12-22 GN 生成 350 个目标，沿用 ADC 固件已完成的编译结果，Arm GNU 10.3.1 完成 67 项增量构建，报告 `HIHOPE-HH-SLHSP104 build success`。链接映射确认应用初始化注册、`i2c_lowlevel_init`、`i2c_master_transmit`、`i2c_master_receive`、`aht20_decode` 和 `bme280_decode`。BIN 初始栈指针为 `0x20018000`，复位向量为 `0x08012909`。

- BIN 大小 164128 字节，SHA-256 `022627d3b733ecde84ea1d99ccf50104aa0075554151d022c2a554c4795df99a`。
- ELF、BIN、链接映射和完整构建日志保存在 [i2c-sensors-20261222](../artifacts/i2c-sensors-20261222/)。Windows [传感器烧录交付包](../artifacts/AT32-Sensors-20261222.zip) 内命名为 `AT32-I2C-Sensors-20261222.bin`，含烧录说明和校验文件。

### 完整构建环境

2026-12-22 恢复了临时目录 `/tmp/embed-ohos41.z7KUw3Zy`。由于 GitHub Git 下载超时，使用 GitHub 官方 `codeload` 的 `OpenHarmony-v4.1-Release` 标签归档及已下载的 CMSIS、utils_lite 源码，按 AT32 产品依赖恢复 52 个项目（官方 manifest 标签 commit `eb9ea591c81e41cefa3dc891038337d24edeb2c4`）。复制老师的 `Template/device`、`Template/vendor` 和两组传感器示例；按 manifest 创建根目录 `build.sh`、`build.py`、`.gn` 链接。

复用 Ubuntu 22.04 `linux/amd64` 容器 `embed-ohos41-build-env`，目标编译器为 GCC 10.3.1，主机 Clang/LLD 14，Ninja 为容器已有版本。容器系统 GN 过旧，使用该版本 `build/prebuilts_download_config.json` 指定的 [官方 GN 20240115](https://repo.huaweicloud.com/openharmony/compiler/gn/20240115/linux/gn-linux-x86-20240115.tar.gz)（版本 2021 / `1cdd270b`）解压到 `prebuilts/build-tools/linux-x86/bin/gn`。在临时源码树中将同目录 `ninja` 链接到 `/usr/bin/ninja`，`prebuilts/clang/ohos/linux-x86_64/llvm` 链接到 `/usr/lib/llvm-14`。沿用 PC1 构建记录中的 `AttestWriteNetworkConfig` 非 Hi3861 存根参数名修正 `(void)len`。两组固件均使用教师原产品配置分别构建。

### 实车验收

#### 2026-12-22 烧录与联调记录

- **烧录与串口**：核对本地 `AT32-I2C-Sensors-20261222.bin` SHA-256 为 `022627d3b733ecde84ea1d99ccf50104aa0075554151d022c2a554c4795df99a`，与校验文件一致。烧录并切回正常启动模式后，使用 USB 转 TTL 模块接底盘调试排针（`TX→RX`、`RX→TX`、`GND→GND`，`3V3` 与 SWD 悬空），在 Windows `COM5`（USART2，115200 8N1）正常收到周期性诊断日志（无 HardFault）。
- **三次 10 秒抓取结果**（另有两次切换期间 0 字节）：

| 轮次 | 字节数 | AHT20（I2C1 `0x38`） | BME280（I2C3 `0x76`） | 现场变化 |
| --- | --- | --- | --- | --- |
| 第 1 次 | 1528 B | `error=1`（`AHT20 sample failed`） | `error=1`（`BME280 sample failed`） | 初始连接 |
| 第 2 次 | 1515 B | **`error=2`**（`AHT20 sample failed`） | `error=1`（`BME280 sample failed`） | 将线插紧后复测 |
| 第 3 次 | 1523 B | `error=1`（`AHT20 sample failed`） | `error=1`（`BME280 sample failed`） | 未改接线再次复测 |

- **错误码定位**（对照 [i2c_application.h](vendor/i2c_application.h) 与 [i2c_application.c](vendor/i2c_application.c)）：
  - `error=1` = `I2C_ERR_STEP_1`：卡在发 START 前的 `I2C_BUSYF_FLAG`（总线忙/未上拉至高电平）超时。
  - `error=2` = `I2C_ERR_STEP_2`：等待总线空闲后，START 或地址阶段失败。旧固件只打印步骤码，无法区分 START 超时、地址无 ACK 和地址等待超时。
- **课件核对与现场状态**：已逐行核对课程文档 `07.AT32芯片外设驱动_车身传感器之温湿度数据采集.docx` 与 `11.AT32芯片外设驱动_车身传感器之气压数据采集.docx`，I2C1（`PB6/PB7`、`0x38`）、I2C3（`PA8/PC9`、`0x76`）、`GPIO_MODE_MUX` 开漏及传输函数调用完全一致。现场观察传感器块表面灯亮、内部灯不亮（小车开机且充电中）；`0x38` 随按紧线在 `error=1`/`2` 间切换，指向传感器子板排线接触、供电或上拉异常，与 USB 转 TTL 线无关。
- **阻塞项与下一步**：待排查传感器子板排线、供电与外部上拉后复测 AHT20/BME280。同日随后烧录 `AT32-ADC-Sensors-20261222.bin`（`340ef759...`），通过同一 `COM5` 抓取[任务六 ADC 联调日志](../adc_sensors/README.md#实车验收)。

#### 2026-12-26 诊断版

- 启动时记录两路 I²C 的 SCL、SDA 和控制器 BUSY。若 SCL 为高、SDA 为低，尝试以开漏方式发送最多 9 个 SCL 脉冲。两线释放后发 STOP 并恢复 I²C 配置。SCL 被拉低时跳过解锁。
- 两线均为高且控制器空闲后，各扫描一次 `0x03`～`0x77`。探测只发送地址，打印应答地址和合计。总线仍忙时跳过扫描，遇到地址无应答继续探测，遇到其他错误打印原因并结束该路扫描。
- 正常采集失败时打印总线电平、步骤和 `stage`。`bus_busy_timeout`、`start_timeout`、`address_nack`、`address_timeout` 分别对应等待总线空闲、等待 START、地址 NACK 和等待地址超时。`phase=after_error` 是驱动完成错误处理后的电平快照。BME280 ID 不符时同时打印实读 ID。

#### 2026-12-28 诊断版插线与拔线对照记录

烧录 `AT32-I2C-Diagnostics-20261226.bin`（`USART2 / COM5`，115200 8N1）。现场确认接线正确且不变，传感器块内部指示灯不亮（与 12 月 22 日一致）。

| 测试状态 | `I2C1`（AHT20，`PB6/PB7`） | `I2C3`（BME280，`PA8/PC9`） | 本地日志 |
| --- | --- | --- | --- |
| 插线热接（12 s） | `before_transfer` 在 `1,1,0` 与 `1,0,1` 间循环，`after_error` 出现 `1,0,1` 及 `0,0,1`；在 `address_timeout`（`detail=15`）与 `start_timeout`（`detail=13`）间交替 | 前后始终 `scl=1 sda=1 busy=0`，全部 `address_timeout`（`detail=15`，约 `44 ms`） | `20261228_095659_i2c_diag.log` |
| 插线复位扫描（15 s，抓到 2 次启动） | `before_scan scl=1 sda=1 busy=0` → `after_error scl=1 sda=0 busy=1` → `scan_aborted addr=0x03 detail=15 stage=address_timeout` | `before_scan scl=1 sda=1 busy=0` → `after_error scl=1 sda=1 busy=0` → `scan_aborted addr=0x03 detail=15 stage=address_timeout` | `20261228_100015_i2c_diag_boot_scan.log` |
| 拔掉传感器空载（12 s，含复位） | `scl=0 sda=1 busy=1`（偶发飘成 `1,1,1`），`scan skipped: bus_not_idle`，全部 `bus_busy_timeout` | `scl=0 sda=0 busy=1`，`scan skipped: bus_not_idle`，全部 `bus_busy_timeout` | `20261228_101149_i2c_diag_unplugged.log` |

- **事实小结**：插线时两路均被外部上拉保持为 `1,1,0`，拔线后立刻跌 `0`；但两路全地址扫描都在首个空地址 `0x03` 报 `address_timeout` 而非 `address_nack`。后续固件调整建议见[交接](../../交接.md#2026-12-28-固件调整建议事实与推测)。

### 2026-12-28 GPIO 软件 I²C 对照版

GPIO 版沿用两路原引脚，释放开漏输出后由外部上拉，总线节拍使用 Cortex-M4 DWT。每个时钟高、低相位各留至少 10 µs，释放 SCL 后等待回读变高，约 1 ms 等不到就退出。启动时记录总线电平，SDA 被拉低时尝试最多 9 个恢复脉冲并发 STOP，然后扫描 `0x03～0x77`，最后复用 AHT20、BME280 的原采样流程。

扫描时，串口打印 `0x03`、预期地址、任何应答及总线异常的地址阶段回读。`clocks=9` 时，`scl`、`sda` 各含 8 个地址与方向位以及第 9 个应答位的实测电平。正常空地址 `0x03` 预期为 `stage=address_nack clocks=9 scl=111111111 sda=000001101`。遇到正常 NACK 时扫描继续，遇到电平异常时结束该路扫描。后续读写失败时也会打印该次传输的地址阶段回读和出错后的总线电平。

- **离线验证**已通过软件 I²C 模拟总线测试和 AHT20、BME280 样值测试，两组均使用 AddressSanitizer、UndefinedBehaviorSanitizer。模拟总线覆盖地址 ACK/NACK、数据 NACK、连续读的 ACK 与末字节 NACK、SCL 拉伸与超时、总线恢复。
- **构建**使用 OpenHarmony 4.1 mini 和 GNU Arm 10.3.1，软件版与默认硬件版均完成整机链接。软件版 BIN 与 ELF 转换结果一致，已核对 GPIO 启动标识和软件探测、读写符号。[本机 ELF、链接映射和日志](../artifacts/i2c-gpio-diagnostics-20261228/)
- **烧录与实测**已完成（2026-12-28，见下节）。[烧录说明](../AT32-I2C-GPIO-Diagnostics-20261228/README.txt)

#### 2026-12-28 GPIO 软件 I²C 实车结果

烧录 `AT32-I2C-GPIO-Diagnostics-20261228.bin`（SHA-256 `9ca55f66ee9be3ac0ca937fa99dbb835fdbf7c84e469756a00026e9403eabdcf`，`USART2 / COM5`，115200 8N1），保持原接线抓取运行 20 s（`20261228_112135_i2c_gpio_diag.log`）与复位启动扫描 15 s（`20261228_112255_i2c_gpio_diag_boot.log`）。

```text
I2C GPIO diagnostics: AHT20 I2C1 PB6/PB7 0x38, BME280 I2C3 PA8/PC9 0x76
I2C1 gpio lines phase=before_scan scl=1 sda=1
I2C1 gpio recovery clock_attempts=0 stage=ok
I2C1 gpio lines phase=after_recovery scl=1 sda=1
I2C1 gpio probe addr=0x03 stage=scl_timeout clocks=1 scl=0 sda=0
I2C1 gpio lines phase=scan_aborted scl=0 sda=1
I2C3 gpio lines phase=before_scan scl=1 sda=1
I2C3 gpio recovery clock_attempts=0 stage=ok
I2C3 gpio lines phase=after_recovery scl=1 sda=1
I2C3 gpio probe addr=0x03 stage=address_nack clocks=9 scl=111111111 sda=000001101
I2C3 gpio probe addr=0x76 stage=ack clocks=9 scl=111111111 sda=111011000
I2C3 gpio scan complete found=1
```

| 传感器 / 总线 | GPIO 软件 I²C 实测 | 结论 |
| --- | --- | --- |
| **BME280**（`I2C3`，`PA8/PC9`，`0x76`） | `0x03` 返回 9 位 `address_nack`，`0x76` 返回 `ack`（`found=1`）；持续稳定输出 `temp_centi_c=2956～2962`（**29.56～29.62 °C**）、`pressure_pa=101882～101903`（**1018.82～1019.03 hPa**） | **实物验收通过！** 证明此前 `I2C3` 超时系 AT32 硬件 I²C 驱动问题，传感器与接线完好 |
| **AHT20**（`I2C1`，`PB6/PB7`，`0x38`） | `before_scan`/`before_transfer` 空闲多数为 `scl=1 sda=1`（偶见 `scl=0`），一旦释放第 1 个时钟位即报 `stage=scl_timeout clocks=1 scl=0 sda=0`，`scan_aborted` 时 `scl=0 sda=1`；下一轮（约 0.6 s 后）又恢复为 `scl=1 sda=1` | **`PB6 (SCL)` 释放后无法在 1 ms 内拉回高电平，但约 0.6 s 内可自行恢复**——高度疑似 `I2C1` 上拉过弱 / 电容负载过大（RC 上升极慢），或 `PB6` 挂载异常/从机持续拉低 `SCL` |

- **1 号车拔插复测与 2 号车换车验收（同日后续）**：
  - 1 号车重插模块后（`20261228_113729_i2c_gpio_replugged.log`），`BME280` 仍稳定（`29.38～29.40 °C`、`101880～101886 Pa`），`I2C1` 仍交替出现 `scl_timeout` 与 `sda_held_low`（拔下期间 `COM5` 一度静默 `0` 字节）。
  - **换用 2 号车复测**（`20261228_114302_car2_i2c_gpio_check.log`，8 s / 13 组完整采样，**零报错**）：
    - **`AHT20`（`I2C1`, `0x38`）**：`temp_centi_c=2881～2884`（**`28.81～28.84 °C`**）、`humidity_centi_pct=897～907`（**`8.97%～9.07% RH`**），连续 13 帧全部通过 CRC-8 校验。
    - **`BME280`（`I2C3`, `0x76`）**：`temp_centi_c=2962～2965`（**`29.62～29.65 °C`**）、`pressure_pa=101911～101926`（**`1019.11～1019.26 hPa`**）。
  - **最终结论**：**AHT20 温湿度与 BME280 气压（含温度）实物验收全部通过！** 证明 GPIO 软件 I²C 驱动本身无缺陷，1 号车 `I2C1` 异常系 1 号车 AHT20 硬件/接线故障，而此前硬件 I²C `I2C3` 超时系 AT32 硬件 I²C 驱动问题。

在仓库根目录运行软件 I²C 离线测试。

```sh
build_dir=$(mktemp -d /tmp/embed-soft-i2c.XXXXXXXX)
cc -std=c99 -Wall -Wextra -Wstrict-prototypes -Wconversion -Werror \
  -fsanitize=address,undefined -g firmware/i2c_sensors/soft_i2c.c \
  firmware/i2c_sensors/test_soft_i2c.c -o "$build_dir/test_soft_i2c"
"$build_dir/test_soft_i2c"
```

在 OpenHarmony 源码中按上文选中 `i2c_sensors` 后，运行下列命令。省略 `--gn-args` 时构建默认的硬件 I²C 版。复用同一输出目录并切换实现时，可先移走输出目录 `libs/` 下上一次生成的 `libi2c_sensors.a`，避免增量归档保留旧对象。

```sh
python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104 \
  --gn-args embed_i2c_gpio_diagnostics=true
```
