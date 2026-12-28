实验二任务四 · AT32 电机诊断固件（2026-12-28）
适用板卡 AT32F403AVGT7_1024K，产品 HIHOPE-HH-SLHSP104。
PWM 上限 ±80%，目标频率 15 kHz，单次最长 3000 ms。

1. 解压后在 PowerShell 运行 Get-FileHash .\AT32-Motor-Diagnostics-20261228.bin -Algorithm SHA256，与 SHA256SUMS 核对。确认原底盘固件回刷路径。
2. 使用 Artery ISP Programmer 按现有交接流程烧录到 0x08000000，开启 Verify after download。切回正常启动模式后重启。
3. 板载 CH340 / USART1 使用 115200 8N1。上电后核对 MOTOR READY 和 MOTOR CONFIG 中的 limit_pct=80、max_ms=3000。
4. 按交接核实电池电压至少 10.2 V、拔掉充电器并悬空四轮。以 run 4 20 1000 开始短时单轮复测。每次确认停稳后再逐档提高占空比或换向，必要时发送 stop 或及时断电。
5. 记录带载电压、PWM 波形、编码器计数及 MOTOR STOPPED 的停机来源。当前已完成离线测试和完整构建，待烧录和实车验收。
