# AT32 任务四至七诊断固件

目标为 HIHOPE-HH-SLHSP104 / AT32F403A。每次只选一份 BIN，按项目已有的 Windows 烧录说明操作，核对 SHA-256 并开启下载后校验。四份固件分别完整构建，现场串口与实物验收待做。

| BIN | 对应任务 | 诊断日志 |
| --- | --- | --- |
| AT32-Motor-Diagnostics-20261226.bin | 实验二任务四 | 板载 CH340 / USART1，115200 8N1。`MOTOR CONFIG` 和 `MOTOR STOPPED (timed) source=...`。 |
| AT32-I2C-Diagnostics-20261226.bin | 实验三任务五、六，温湿度和气压 | USB 转 TTL 接 USART2，115200 8N1。记录总线电平、解锁和地址扫描。 |
| AT32-ADC-Diagnostics-20261226.bin | 实验三任务六，光照、气体和粉尘 | USB 转 TTL 接 USART2，115200 8N1。记录 ADC 错误阶段或通道，出错后重试。 |
| AT32-GNSS-Diagnostics-20261226.bin | 实验三任务七，GPS / 北斗 | USB 转 TTL 接 USART2，115200 8N1。每约 5 秒输出 `GNSS RX`。 |

电机诊断版的 PWM 设定为 15 kHz，占空比上限 40%，单次最长 3 秒。电机实测按现有交接流程进行，用外部测量核实带载电压和 PWM 波形。
