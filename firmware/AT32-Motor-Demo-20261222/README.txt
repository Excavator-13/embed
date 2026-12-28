实验二任务四：AT32 电机 PWM 与编码器采集
适用板卡：AT32F403AVGT7_1024K，产品 HIHOPE-HH-SLHSP104。

交付文件 AT32-Motor-Demo-20261222.bin，烧录地址 0x08000000。
SHA-256 5c62adb36f290abf8bc18155a03a10e547309c1c938eb40d8f866e794c8b7135

1. 在 Windows 解压本包，用 PowerShell 的 Get-FileHash .\AT32-Motor-Demo-20261222.bin -Algorithm SHA256 核对 SHA256SUMS.txt。按交接核对原底盘固件回刷路径、供电和接线。
2. Artery ISP Programmer 识别为匹配芯片后下载并 Verify after download。解除过访问保护时核对 EOPB0 为 224KB SRAM、FAP 为禁用(A5)。BOOT1 拨回 GND，按交接流程断电重启。
3. CH340 控制线正常启动模式下接 USART1（PA9 TX/PA10 RX），在对应 COM 口以 115200 8N1、无流控打开串口助手。USART2（PD5 TX/PD6 RX，GND 共地、TTL 模块不接 VCC）可观察系统启动日志。USART1 应输出 MOTOR READY 和四路编码器记录。
4. 初次验证可先断电拔下电机负载插头，再上电确认各 AM2857 输入 A/B 的实际空闲电平，发送短时 run 命令核对 PWM 波形、M2 的 TMR1_CH2C 极性及到时输出停止。断电复接电机后重新上电，手动转轮，记录对应电机计数增量和转动圈数。使用 cal <wheel> <counts> <turns> 进行本次开机标定。旧底盘固件的标定系数需重新核实。
5. 拔掉充电器，四轮悬空，用外部测量核实真实底盘电压至少 10.2 V，再向 USART1 发送一行 run 4 20 1000（带换行），测试原理图 M4、目标 PWM 20%、1 秒，确认实物停稳及日志 MOTOR STOPPED。发送 stop 可提前停机。只有现场确认停稳后才继续下一档或反向；持续转动时现场及时断电。
6. 本固件每次只运行一个电机，PWM 绝对值不超过 40%，单次最多 3000 ms。status 查看运行状态和编码器；标定后 rpm_milli 除以 1000 得 RPM，distance_mm 为累计轮缘里程。保存实际烧录、PWM 波形、编码器计数和停机记录。

2026-12-22 已完成离线测试、OpenHarmony 4.1 mini 完整固件构建和 BIN 校验，未烧录或实车验收。
