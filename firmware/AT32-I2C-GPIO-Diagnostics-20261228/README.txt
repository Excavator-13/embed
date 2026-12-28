实验三任务五、六 · GPIO 软件 I²C 对照固件（2026-12-28）
适用板卡 AT32F403AVGT7_1024K，产品 HIHOPE-HH-SLHSP104。
AHT20 用 PB6/PB7、地址 0x38。BME280 用 PA8/PC9、地址 0x76。

1. 确认原固件回刷路径。用 PowerShell 核对 BIN 的 SHA-256，与包内 SHA256SUMS 比对。
   Get-FileHash .\AT32-I2C-GPIO-Diagnostics-20261228.bin -Algorithm SHA256
2. 释放串口，用 Artery ISP Programmer 烧录至 0x08000000 并启用 Verify after download。切回正常启动模式。
3. USB 转 TTL 接 USART2（PD5 TX、PD6 RX、共地，VCC 悬空），用 115200 8N1 从复位前开始抓取至少 15 秒。
   python at32_serial.py capture --port COM5 --seconds 20 --tag i2c_gpio_diag
   COM5 按实际端口替换。启动标识为 I2C GPIO diagnostics。
4. 保持与硬件 I²C 那轮相同的传感器接线。记录子板实测供电及传感器内部灯状态，保存两路完整日志。
   重点看 0x03 能否完成 9 个时钟位并返回 address_nack，0x38 和 0x76 是否应答，以及是否输出有效采样。
5. 如果需要空载对照，关电后拔下传感器，再上电重复抓取。原硬件 I²C 对照 BIN 为 AT32-I2C-Diagnostics-20261226.bin。

probe 日志的 scl、sda 按时钟释放顺序排列，包含地址的 8 位及第 9 位 ACK/NACK。clocks 为实际记录的位数。
有应答时 SDA 最后一位为 0，无应答时为 1。scl_timeout 表示释放后未读到高电平，sda_held_low 表示 SDA 电平异常偏低。
扫描结束后，AHT20 输出温度和相对湿度，BME280 输出温度和气压。地址应答和有效采样分别记录。
