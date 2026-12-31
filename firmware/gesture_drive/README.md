# 任务十 · 四轮手势控制 V2

[烧录与悬空验收步骤](../AT32-Gesture4-V2-20261231/README.txt) · [BIN](../AT32-Gesture4-V2-20261231/AT32-Gesture4-V2-20261231.bin) · [SHA-256](../AT32-Gesture4-V2-20261231/SHA256SUMS) · [Jetson 程序](../../gesture_drive.py)

2026-12-31 已完成 OpenHarmony 4.1 mini 构建，BIN 为 163344 字节。已比对 ELF 转出的 BIN、核对栈指针、复位入口和 USART1、TMR6、四路 EXINT 中断向量。原单轮项目也通过回归构建。四轮固件已烧录，已验证悬空前进和后退，尚未验证其他方向、制动距离和带载供电。V1 单轮测试数据不能替代 V2 验收。

## 12 月 31 日在板核验

用户确认烧录。Jetson 的 `~/gesture-v2` 四个文件与本机 SHA-256 一致，8 项测试通过，video0 已完成 10 帧 640×480 彩色图像推理。未改动 V1。此次接在 USB 路径 2.3.1，对应 `/dev/ttyUSB1`，没有 `/dev/myserial`。已使用设备 ACL 临时授予 jetson 读写权限，重插后需复查路径和权限。另一台 CH340 在 2.4.1，不能仅凭型号选端口。

16:08 首次监听出现乱码与 ERR stopped，随后连续 15 组 ENC 不变。首个 stop 回执超时，换行后复查收到 STOP command 和 GESTURE4 V2.0 idle。之后 2 秒内 10 组读数均为 `ENC -1381 -4536 1730 2472`。日志归档于 `serial_logs/20261231/gesture-v2/`。只发送了 stop 和 status，未发 arm、go 或 keep。协议版本已确认，未回读 Flash 做逐字节比对。该阶段只做版本核验。

## 16:11 四轮悬空前进

用户确认电表至少 10.2 V、充电器已拔、四轮悬空且可及时断电。先无串口预演，两次识别前进。实车会话额外限制为仅允许一次 forward，其他方向拦截，未改动常规脚本。握拳待命后单伸食指，底盘收到一次 go forward 和六次 keep forward，四轮 PWM 55%，单次限时 1 秒。收到 STOP tmr6，退出时补发 stop 并收到 STOP command。随后只读 2 秒共 10 组完整计数均保持不变，复查 GESTURE4 V2.0 idle。用户确认四轮均向前转动并停稳。

| 通道 | 轮位 | 启动前 | 停稳后 | 净增量 |
| --- | --- | ---: | ---: | ---: |
| M1 | 右前 | −1384 | −1058 | +326 |
| M2 | 右后 | −4817 | −4265 | +552 |
| M3 | 左前 | 1212 | 847 | −365 |
| M4 | 左后 | 2856 | 2546 | −310 |

四轮符号符合前进。M2 的绝对增量明显较大，尚未逐轮标定，不能直接据此确定轮速差或落地直线性。带载电压未记录。待复测轮间差异、横移及提前停车。原始日志在本机 `serial_logs/20261231/gesture-v2/`，包括 `dry-forward-161027.log`、`forward-161142.log`、`20261231_161159_post_forward.log`。

## 16:15 四轮悬空后退

现场确认四轮悬空停稳、充电器已拔、电表至少 10.2 V 且能随时断电。会话仅放行一次后退。两指识别曾在 transition 和 backward 间波动，稳定后发送一次 `go backward` 和七次 `keep backward`。四轮 PWM 55%，限时 1 秒，收到 `STOP tmr6` 和退出时的 `STOP command`。现场确认四轮都反向转动并停稳。随后 2 秒 10 组计数均未变化，复查 `GESTURE4 V2.0 idle`。带载电压未记录。

| 轮位 | 后退前 | 停稳后 | 后退净增量 | 前进净增量 |
| --- | ---: | ---: | ---: | ---: |
| M1 右前 | −1058 | −1235 | −177 | +326 |
| M2 右后 | −4265 | −4788 | −523 | +552 |
| M3 左前 | 847 | 1185 | +338 | −365 |
| M4 左后 | 2546 | 2733 | +187 | −310 |

两次 M2 计数绝对值均最大，落地前需复核逐轮标定、起转差异和带载电压。原始日志在本机 `serial_logs/20261231/gesture-v2/` 下的 `backward-161426.log`、`20261231_161512_post_backward.log`。

## 左右手映射核对

三指测试未发出运动命令。Jetson 上位机改为左手四指左移、右手四指右移，五指停车，三指无效。10 项上位机测试通过。镜像输入后按先左后右确认手别标签正确，四指组合多数帧仍未识别，未验证平移。底盘固件不变。

16:25、16:26 两轮无电机预演（`dry-left4-162548.log`、`dry-left4-162658.log`）共 9 次握拳待命，2 次进入 left ARMED，均未稳定触发 DRY go left。未发送运动指令。

## 16:31 前进复测与结项

16:30 单指未稳定触发，未发运动指令。现场确认两次静置检查间手转或挪过车。再次确认悬空和供电条件后，16:31 仅触发一次前进，收到 RUN、6 次 KEEP 和 STOP command。起始计数为 `−2974 −4855 1027 4328`，停车后为 `−2514 −4345 600 3903`，增量为 `+460 +510 −427 −425`。10 帧计数稳定，复查 idle，程序已退出。见 `forward-163051.log` 和 `20261231_163129_post_forward.log`。

[结项报告](../../任务十结项.md)汇总全部三次有效运行。以下协议和测试步骤供复现参考。

## 协议及实际限制

USART1 使用 115200 8N1，ASCII 命令以换行结束。上电默认停机，每 200 ms 输出 `ENC m1 m2 m3 m4`，数字为累计计数。驱动沿用 15 kHz、M2 互补输出高有效。每次发车先确认 500 ms 未观察到计数变化，仍需现场确认停稳。

| 命令 | 行为 |
| --- | --- |
| `stop` | 关闭四轮并清除待命，回 `STOP command` |
| `status` | 返回 `GESTURE4 V2.0` 和 idle、settling、armed 或 running，无续行效果 |
| `arm` | 静止时返回 ARMED，1500 ms 内有效，消耗一次 |
| `go <方向>` | 仅在已待命且仍静止时接受，回 RUN |
| `keep <方向>` | 仅续行当前方向，回 KEEP，已停机时不能重启 |

主机握拳稳定 0.5 秒后在本地待命，再识别稳定方向 0.5 秒才发 arm 和 go。方向为 forward、backward、left、right。保持动作时每约 90～150 ms 续行，主机帧间隔超过 200 ms 或手势中断会发 stop。TMR6 单次计时 300 ms，每次有效续行重设剩余窗口，接近 1 秒上限时将窗口缩短。续行不会断开 PWM。软件同时检查失联及总时长。超时、方向冲突、非法命令及串口错误均停止输出。停车为滑行，固件时间限制约束的是 PWM 输出。上位机默认预演，只有显式传入端口和 `--allow-run` 才会启动电机。

## 轮向推导

按[任务四标定](../motor_demo/README.md)的手转与正 PWM 数据，通道顺序为右前、右后、左前、左后，四路正 PWM 均对应负计数。下面采用 X 型麦克纳姆轮的开环混控。没有轮速闭环或自动电压保护。

| 动作 | PWM 符号 M1～M4 | 预期计数增量符号 |
| --- | --- | --- |
| 前进 | − − + + | + + − − |
| 后退 | + + − − | − − + + |
| 左移 | − + − + | + − + − |
| 右移 | + − + − | − + − + |

## 重编与测试

将本目录和同级 `motor_demo` 一并放入产品 `demo/`。产品根 BUILD.gn 的 explicit_libs 示例项选择 `gesture_drive`，demo/BUILD.gn 的 features 选择 `gesture_drive:gesture_drive`。在 OpenHarmony 源码根目录执行 `python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104`。本机 ELF、map 和日志留在 `firmware/artifacts/gesture-drive-20261231/`。

在仓库根目录运行下列离线测试。C 测试以模拟电机接口验证状态机。跨语言测试将 Python 命令交给真实 drive.c 处理，不访问串口或摄像头。

```sh
out=$(mktemp -d)
cc -std=c99 -Wall -Wextra -Wconversion -Werror -fsanitize=address,undefined -Ifirmware/motor_demo firmware/gesture_drive/drive.c firmware/gesture_drive/test_drive.c -o "$out/test"
"$out/test"
cc -std=c99 -shared -fPIC -Ifirmware/motor_demo firmware/gesture_drive/drive.c firmware/gesture_drive/test_drive.c -o "$out/drive.so"
PYTHONPATH=. python3 firmware/gesture_drive/test_link.py "$out/drive.so"
python3 -m unittest -v test_gesture_drive
```
