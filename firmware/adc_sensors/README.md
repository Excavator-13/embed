# 实验三任务六 · 光照、可燃气体、PM2.5

2026-12-22 按课件实现 ADC2 采集线程，共用一次 ADC 初始化与校准。引脚按课件代码配置，待现场核对传感器接线与主板实际引脚复用情况。

| 传感器 | ADC 输入 | 日志 |
| --- | --- | --- |
| GL5528 光敏电阻 | PA5 / ADC2_IN5 | `light_raw`、`light_adc_pct` |
| MQ-2 可燃气体 | PA4 / ADC2_IN4 | `gas_raw`、`gas_adc_pct` |
| GP2Y1010AU0F 粉尘 | PA6 / ADC2_IN6，PC8 控制 LED | `dust_raw`、`pm25_course_est` |

课件气体驱动中 PA4 初始化与通道 5 读取不一致，此处使用通道 4。ADC 结果范围为 0～4095，百分比按 `raw × 100 / 4095` 计算，代表 ADC 满量程比例。光敏电阻分压电路的输出与照度变化有关，还需实物标定才能换算 lux。气体传感器也需标定才能换算浓度。PM2.5 留存原始 ADC 计数，并按课件 `0.17 × raw − 0.1` 输出非负估算值（µg/m³），实际浓度换算待校准。

粉尘 LED 低电平开启，目标在 280 µs 时采样，320 µs 时关闭，采集间隔至少 200 ms。使用 Cortex-M4 DWT 周期计数器，保留 LiteOS 的 SysTick；ADC 校准、转换均有超时退出，粉尘采样超时时仍关闭 LED。串口示例线程栈为 4096 字节。

## 构建与验证

2026-12-22 使用老师的 AT32 BSP、OpenHarmony 4.1 CMSIS/初始化头文件、Arm GNU 13.3.Rel1，在 `-Wall -Wextra -Wconversion -Wstrict-prototypes -Werror` 下完成 `adc_sensors.c`、`main.c` 的 Cortex-M4 交叉编译，生成 ARM EABI5 可重定位对象。

完整构建时，将本目录复制到 `vendor/hihope/HIHOPE-HH-SLHSP104/demo/adc_sensors/`，产品 `demo/BUILD.gn` 的示例项改为 `"adc_sensors:adc_sensors"`，产品根 `BUILD.gn` 的 `explicit_libs` 中示例库改为 `"adc_sensors"`。保留 `demo:demo_group`，沿用 [PC1 构建环境](../PC1编译记录.md#完整固件构建)。

```sh
python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104
```

复用 [恢复后的完整构建环境](../i2c_sensors/README.md#完整构建环境)，GN 生成 350 个目标，Arm GNU 10.3.1 完成 840 项构建动作，报告 `HIHOPE-HH-SLHSP104 build success`。链接映射确认 `adc_sensors_init`、`adc_sensors_read` 及 `sensor_entry` 的应用初始化注册，BIN 初始栈指针 `0x20018000`、复位向量 `0x080115c1`。完整产物和构建日志保存在 [adc-sensors-20261222](../artifacts/adc-sensors-20261222/)。

- BIN 大小 159216 字节，SHA-256 `340ef759244874385f12f3560faf5a2f5d58773c44711860a1b2d3be15ae0f0d`。
- Windows [传感器烧录交付包](../artifacts/AT32-Sensors-20261222.zip) 内命名为 `AT32-ADC-Sensors-20261222.bin`，含烧录说明和校验文件。未烧录，实车验收待现场。

## 实车验收

核对课件传感器接线和主板引脚复用后，使用 USART2（PD5 TX、PD6 RX，115200 8N1）读取日志。改变光照条件观察 ADC 读数，按模块说明完成气体传感器预热并观察正常环境读数。用示波器或逻辑分析仪核对粉尘 LED 脉冲；记录实际采集值并核对传感器输出电压范围。课件中的主板原理图将 PA4～PA6 标为 SPI 相关网络、PC8 标为 PWM6，实际传感器连接还须现场确认。实车数据待补录。
