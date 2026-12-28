实验二任务四 · M2 极性修正版（2026-12-28）
适用板卡 AT32F403AVGT7_1024K，产品 HIHOPE-HH-SLHSP104。
M2 B 输入 PE10 / TMR1_CH2C 改为高有效。PWM 上限为 80%，单次最长 3000 ms。

1. 在 PowerShell 运行 Get-FileHash .\AT32-Motor-M2-Polarity-20261228.bin -Algorithm SHA256，和 SHA256SUMS 核对。确认原底盘固件回刷路径。
2. 按现有交接，用 Artery ISP Programmer 将 BIN 烧录至 0x08000000 并启用 Verify after download。切回正常启动模式后重启。
3. 板载 CH340 / USART1 使用 115200 8N1。确认 MOTOR READY 和 MOTOR CONFIG limit_pct=80。拔掉充电器、悬空四轮，核实电压至少 10.2 V。
4. 观察 PE10 波形和编码器，先发 run 2 -30 500，观察是否不起转。确认停稳后发 run 2 -65 1000，再与同条件下 run 2 65 1000 的方向及速度幅值对比。每次确认停稳后再发下一条命令。
