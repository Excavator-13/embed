实验三任务五、六：AT32 传感器采集固件
适用板卡：AT32F403AVGT7_1024K，产品 HIHOPE-HH-SLHSP104。

交付包包含两个独立 BIN，每次只选择一个文件烧录到 0x08000000。
AT32-I2C-Sensors-20261222.bin：任务五 AHT20 温湿度（I2C1 PB6/PB7），任务六 BME280 气压（I2C3 PA8/PC9）。
AT32-ADC-Sensors-20261222.bin：任务六光照、可燃气体、PM2.5（课件 PA5/PA4/PA6，PC8 控制粉尘 LED）。

1. 解压，在 PowerShell 用 Get-FileHash .\AT32-I2C-Sensors-20261222.bin -Algorithm SHA256 和 Get-FileHash .\AT32-ADC-Sensors-20261222.bin -Algorithm SHA256 核对 SHA256SUMS.txt。
2. 确认原底盘程序回刷路径、传感器实际接线和稳定供电。按交接记录检查车轮悬空、烧录 USB 线、BOOT1 开关，确认 Artery ISP Programmer 识别为匹配芯片。
3. 选任一 BIN，起始地址 0x08000000，下载并 Verify after download。如果解除过芯片访问保护，核对 EOPB0 为 224KB SRAM、FAP 为禁用(A5)。上次实际遇到 96KB SRAM 导致 LiteOS-M 初始化 HardFault。
4. BOOT1 拨回 GND，按交接流程拔掉倒灌 USB、断电再上电。USB 转 TTL 接 USART2（PD5 TX/PD6 RX、GND 共地、不接 VCC），115200 8N1。
5. I2C 固件观察 AHT20 temp_centi_c、humidity_centi_pct（均除以100）及 BME280 pressure_pa、temp_centi_c。记录实际环境数据。ADC 固件观察 light_raw、gas_raw、dust_raw 及对应比例和课件 PM2.5 估算输出。核对 PM2.5 LED 脉冲和传感器实际连接；光照、气体比例需要实物校准后才能换算物理量。
6. 保存烧录校验截图与串口日志，再切换另一份固件验收。

2026-12-22 已完成 OpenHarmony 4.1 mini 完整构建和本地 BIN 校验，未烧录、未进行实车验收。
