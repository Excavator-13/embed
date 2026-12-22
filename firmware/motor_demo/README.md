# 实验二任务四 · AT32 电机 PWM 与编码器驱动

2026-12-22 根据课件《16.机器人外设之电机转动》《17.机器人外设之编码器的转速调整》及其中 AM2857 驱动真值表和主板原理图，实现底盘独立 C 固件。此前使用原底盘固件的通道 4 实测结果见 [实验实施说明](../../实验实施说明.md)。本固件的物理电机与编码器对应关系待重新验收。

## 引脚对应关系

以下编号采用原理图的 M1～M4 网络标号。课件 `Motor_Set_Pwm` 中前三路的定时器编号和编码器中断计数下标与原理图不一致，按表中硬件网络重新对应。

| 电机 | AM2857 输入 A | 输入 B | 编码器 C1（双边沿中断） | C2 |
| --- | --- | --- | --- | --- |
| M1 | PA0 / TMR2_CH1 | PA1 / TMR2_CH2 | PA2 / EXINT2 | PA3 |
| M2 | PE9 / TMR1_CH1 | PE10 / TMR1_CH2C | PB0 / EXINT0 | PB1 |
| M3 | PD15 / TMR4_CH4 | PD14 / TMR4_CH3 | PB14 / EXINT14 | PB15 |
| M4 | PE5 / TMR9_CH1 | PE6 / TMR9_CH2 | PB9 / EXINT9 | PB8 |

按照 AM2857 真值表，A/B 两输入均为低电平时滑行停止，一高一低控制转向。本示例采用正 PWM 驱动 A 输入、负 PWM 驱动 B 输入，物理轮子的前进方向和编码器计数正负须现场核对。采用 4000 计数周期及计算得到的定时器时钟分频，目标 PWM 频率为 15 kHz。M2 的 B 输入是 TMR1 互补输出，现场首先核对其有效占空比和极性。

固件初始化时将八个电机输入配置为 GPIO 低电平。接收合法的 `run` 命令后仅将指定的一路引脚切换为 PWM，另一路保持低电平。采用独立 TMR6 单次定时中断切回 GPIO 低电平，并在任务线程中检查停止时限。每次只运行一个电机，PWM 范围 −40%～+40%，指令时长最多 3000 ms。串口接收溢出或接收错误时也执行停机。实际上电状态、停机时间及车轮停稳仍需现场确认。线性 PWM 不补偿起转死区。

## 串口操作和标定

本示例通过主板 CH340 接 USART1（PA9 TX、PA10 RX，115200 8N1）接收及回复 ASCII 文本命令。系统启动日志仍由原 BSP 的 USART2（PD5 TX、PD6 RX）输出。进入正常启动模式后，USART1 应打印 `MOTOR READY`，随后每约 500 ms 输出四路编码器记录。使用串口助手发送完整的一行，换行结束。

| 命令 | 含义 |
| --- | --- |
| `status` | 查看运行状态和编码器记录 |
| `run 4 20 1000` | 原理图 M4，A 输入目标占空比 20%，持续 1000 ms |
| `run 4 -20 1000` | M4，B 输入目标占空比 20%，持续 1000 ms |
| `stop` | 停止所有电机输出 |
| `cal <wheel> <counts> <turns>` | 设置本次开机该轮实测的绝对计数增量和转动圈数 |

编码器 C1 双边沿计数，C1/C2 同电平增加计数，否则减少。该计数模式每个电气脉冲周期产生两个计数。累计量以 32 位无符号数存储，取样采用关中断快照并通过模差处理回绕。各通道输出 `count`（自启动后的有符号计数）、`delta`（本周期增量）、`cps`（按实际内核 tick 间隔计算的计数/秒）。

首次实物验收时，保持电机停止，人工转动一个完整车轮的已知圈数，读取对应 `count` 增量。再发送 `cal` 设置正的绝对计数增量和实际圈数。课件的 11 PPR、56 减速比与旧固件的 3846.6667 次/圈均需和新固件的 x2 计数模式及实际电机规格核对。默认状态只输出原始计数和 cps。标定后额外输出 `rpm_milli`（除以 1000 得有符号 RPM）与 `distance_mm`（自开机以来有符号轮缘里程，采用此前约 100 mm 的轮径）。系数仅保存在本次运行内存中。

## 离线测试与构建

严格交叉编译使用老师的 AT32 BSP、OpenHarmony 4.1 CMSIS/初始化头文件和 Arm GNU 13.3.Rel1。四个自编驱动/示例源文件均通过 `-Wall -Wextra -Wconversion -Wstrict-prototypes -Werror`。本机 C 测试覆盖命令边界、非法控制命令、PWM 映射、编码器正反计数回绕、实际时间间隔和转速/里程计算，AddressSanitizer 和 UndefinedBehaviorSanitizer 通过。计算参考样例采用已记录的旧固件计数作为合成输入，给定精确 3 秒时计算结果为 −11.501 RPM，约 −180.65 mm。

```sh
build_dir=$(mktemp -d /tmp/embed-motor-test.XXXXXXXX)
cc -std=c99 -Wall -Wextra -Wconversion -Wstrict-prototypes -Werror \
  -fsanitize=address,undefined -g firmware/motor_demo/motor_logic.c \
  firmware/motor_demo/test_motor_logic.c -o "$build_dir/test_motor_logic"
"$build_dir/test_motor_logic"
```

将本目录复制到 `vendor/hihope/HIHOPE-HH-SLHSP104/demo/motor_demo/`。产品 `demo/BUILD.gn` 中示例项改为 `"motor_demo:motor_demo"`，产品根 `BUILD.gn` 的 `explicit_libs` 中示例库改为 `"motor_demo"`。保留 `demo:demo_group`，沿用 [传感器完整构建环境](../i2c_sensors/README.md#完整构建环境)。

```sh
python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104
```

2026-12-22 在 Ubuntu 22.04 容器 `embed-ohos41-build-env` 中使用 Arm GNU 10.3.1 完成 350 个 GN 目标生成与 68 项增量构建，报告 `HIHOPE-HH-SLHSP104 build success`。校验 ELF 转换得到的 BIN 与交付 BIN 逐字节一致，初始栈指针 `0x20018000`，复位向量 `0x080129c9`。链接映射和 BIN 向量表确认 EXINT0/2/9_5/15_10、USART1、TMR6 六个中断入口以及 `motor_entry` 的应用初始化注册。

- BIN 大小 165408 字节，SHA-256 `5c62adb36f290abf8bc18155a03a10e547309c1c938eb40d8f866e794c8b7135`。
- 完整 ELF、BIN、链接映射和构建日志位于 [motor-demo-20261222](../artifacts/motor-demo-20261222/)。[Windows 烧录交付包](../artifacts/AT32-Motor-Demo-20261222.zip) 含独立电机固件、操作说明与 SHA-256 校验值。

## 待实车验收

1. 确认原底盘固件回刷路径、实际电机/编码器接线、供电和现场条件。首次波形测试可先断电拔下电机负载插头，再给底盘上电观察 `MOTOR READY` 及各路输入 A/B 的空闲电平。发送短时 `run` 命令，用示波器或逻辑分析仪核对 PWM 频率、占空比及 TMR1_CH2C 极性，确认 TMR6 到时将输出复位为低电平。断电后复接电机。
2. 手动转轮并记录各通道标定计数。运动前按交接要求拔掉充电器、四轮悬空，使用外部测量确认真实底盘电压至少 10.2 V。本独立示例尚无经核实的电压采样驱动。
3. 从 M4 +20%、1 秒开始，核对方向、计数及超时后 PWM 复位和实物停稳。每次确认停稳后再变更占空比、方向或电机。若需更早停止，发送 `stop`。TMR6 停车依赖中断正常执行，现场仍应能及时断电。
4. 保存烧录校验记录、串口日志、占空比和实测转速/里程；分别记录驱动功能及编码器实际方向的验收结果。

本固件尚未烧录，以上为现场验收方案。
