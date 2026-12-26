# 实验三任务七：GPS/北斗 RMC 离线解析

12 月 1 日完成可移植 C 解析模块，12 月 8 日完成 UART7 接收和 AT32 完整固件构建。离线样例使用测试数据，实车定位待验收。

## 已验证结果

- 支持课件使用的 `GPRMC`、`GNRMC`，也接受北斗的 `GBRMC`、`BDRMC`。检查 `*HH` 校验、定位状态、UTC 和经纬度字段；状态 `V` 或定位模式 `N` 不产出坐标，非 RMC 报文忽略。
- 样例 `4807.038,N`、`01131.000,E` 在 UTC `12:35:19` 解析为纬度 `48.117300°`、经度 `11.516667°`；南纬、西经样例均转成负数。
- 5 组 C 测试通过，覆盖逐字节接收、不同报文标识、无定位、坏校验、越界坐标、噪声与超长报文后的重新同步；本次同时开启 AddressSanitizer 和 UndefinedBehaviorSanitizer。
- Arm GNU 13.3.Rel1 交叉编译成功，对象为 ARM EABI5 可重定位 ELF，`size` 报告 `text=962` 字节。这不是可烧录固件。

## 复现命令

在仓库根目录运行：

```sh
build_dir=$(mktemp -d /tmp/embed-gnss-test.XXXXXXXX)
cc -std=c99 -Wall -Wextra -Wconversion -Wstrict-prototypes -Werror -g \
  -fsanitize=address,undefined firmware/gps_demo/gnss_rmc.c \
  firmware/gps_demo/test_gnss_rmc.c -o "$build_dir/test_gnss_rmc"
"$build_dir/test_gnss_rmc"
arm-none-eabi-gcc -std=c99 -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 \
  -mfloat-abi=hard -Os -Wall -Wextra -Wconversion -Wstrict-prototypes -Werror \
  -c firmware/gps_demo/gnss_rmc.c -o "$build_dir/gnss_rmc.o"
```

## UART7 固件

`uart7_gps.c` 按课件在 PE7 接收，默认 115200、8N1，可通过编译宏 `GNSS_UART7_BAUD` 调整。模块只需向底盘发送数据，PE8 无需连接。UART7 中断将字节放入缓冲区，GPS 线程调用 `gnss_rmc_feed`，在调试串口 USART2 上输出有效定位。接收错误或缓冲区溢出时，丢弃队列和当前半帧，从下一条 NMEA 报文重新同步。输出形式如下。

```text
GNSS UART7 RX 115200 8N1
GNSS UTC=123519 lat=48.117300 lon=11.516667
```

在 OpenHarmony 4.1 mini 源码树放入老师的 `Template/device` 和 `Template/vendor`，再把本目录复制到 `vendor/hihope/HIHOPE-HH-SLHSP104/demo/gps_demo/`。该产品的 `demo/BUILD.gn` 中将 `"led_demo:led_demo"` 改为 `"gps_demo:gps_demo"`，产品根 `BUILD.gn` 的 `explicit_libs` 中将 `"led_demo"` 改为 `"gps_demo"`，保留 `demo:demo_group` 依赖。使用与 [PC1 完整固件构建](../PC1编译记录.md#完整固件构建)相同的板级工程和临时兼容修正。

```sh
python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104
```

复测 5 组解析测试，通过 UART7 源码的 Cortex-M4 严格编译，并用 Arm GNU 10.3.1 完整构建产品。产物为 159096 字节的 BIN，核对了 `UART7_IRQn` 的向量指向 `UART7_IRQHandler`，以及 `gps_entry` 和 `gnss_rmc_feed` 链接结果。BIN 的 SHA-256 为 `060bb85f389b79c2544ae39529f60532b0f7fcc3981c13c297d278a9e84b6a34`。产物和构建日志保存在 [gps-uart7-20261208](../artifacts/gps-uart7-20261208/)。

实车验收前，确认有可回刷的原底盘固件，再与实验二烧录人员协调使用小车。现场核对模块供电、PE7 接线和实际波特率，采集原始 NMEA 报文，并在 USART2 日志中核对有效定位的 UTC 和经纬度。

### 2026-12-15 烧录与启动验证

- **固件校验与烧录**：确认 `HIHOPE-HH-SLHSP104.bin`（159096 字节）SHA-256 为 `060bb85f389b79c2544ae39529f60532b0f7fcc3981c13c297d278a9e84b6a34`，与构建记录一致。烧录时遇到芯片开启访问保护提示，在 `Artery ISP Multi-Port Programmer_ V2.0.27` 解除访问保护后重新烧录；但解除保护会将用户系统数据 `EOPB0` 复位为默认 `96KB SRAM`，导致上电时 LiteOS-M 初始化 200 KB 系统堆（`R6=0x32000`）在 `PC=0x0800d3d6` 触发 `exc in init`（Type 785）HardFault。
- **选项字节修复与重刷**：通过「用户系统数据文件」编辑将 `EOPB0` 改为 `224KB SRAM`、`FAP` 改为 `禁用`（`A5`）写入芯片（写入关闭保护会自动擦除主 Flash），随后重新烧录任务七 BIN。
- **串口启动日志**：`BOOT1` 拨回 `GND` 并断电重启，通过 USB 转 TTL 接主板 USART2（`COM5`，115200 8N1）在 30 秒内抓到 150 字节完整启动日志（零报错）：

```text
entering kernel init...
hilog will init.

hievent will init.

hievent init success.
Entering scheduler
hiview init success.
GNSS UART7 RX 115200 8N1
```

- **当前停点**：室内 30 秒内未输出有效定位坐标（固件仅在 RMC 状态为 `A` 时打印 `GNSS UTC=...`）。下一步需核对 GPS/北斗模块供电与 `PE7` 接线、确认模块实际波特率（常见出厂默认 9600 与当前固件 115200 是否匹配），并在靠窗或室外环境完成有效定位验收。

### 2026-12-26 诊断版

每约 5 秒输出一行 `GNSS RX` 累计计数。`bytes` 是 UART7 收到的字节，`uart_errors` 是串口接收错误次数，`queue_overflows` 是队列满后进入重新同步的次数。`other` 是解析器忽略的非支持句型，`invalid` 是无效输入，`no_fix` 是通过 RMC 校验但未定位的句子，`fixes` 是有效定位次数。

- `bytes` 一直为 0 时先核对模块供电、地线和模块 TX 到 PE7 的信号。
- `bytes` 增长但主要出现 `uart_errors` 或 `invalid` 时核对信号质量和实际波特率。
- `no_fix` 增长时，模块已送来有效 RMC 报文，可以到室外继续搜星并检查 `fixes` 和坐标。
