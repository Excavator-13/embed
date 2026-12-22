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

尚未烧录。现场使用 USART2（PD5 TX、PD6 RX，115200 8N1）查看日志，核对 AHT20 温湿度、BME280 气压和温度读数，记录实际环境条件。若 I²C 通信失败，检查接线、供电、上拉与 BME280 实际地址（课件为 `0x76`）。
