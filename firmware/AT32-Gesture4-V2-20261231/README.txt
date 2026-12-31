任务十 · 四轮手势固件 GESTURE4 V2.0（2026-12-31）
目标 HIHOPE-HH-SLHSP104 / AT32F403A。已烧录并核对版本，四轮悬空前进两次、后退一次，停车后计数稳定。四指预演不稳定，平移、提前停车、带载供电和落地行驶未验收。
单轮固件与 gesture_motor.py 仍可配套使用。新版必须配 gesture_drive.py，拒绝旧 run 命令。

一、先预演
在解压目录将 gesture_drive.py、at32_serial.py、test_gesture_drive.py、requirements-gesture.txt 复制到 Jetson 新目录，保留原先的 ~/gesture-v1。示例地址需现场确认。

ssh jetson@10.211.211.87 'mkdir -p ~/gesture-v2'
scp gesture_drive.py at32_serial.py test_gesture_drive.py requirements-gesture.txt jetson@10.211.211.87:gesture-v2/
ssh jetson@10.211.211.87
cd ~/gesture-v2
python3 -m unittest -v test_gesture_drive
python3 -u gesture_drive.py --camera 0

现有 Jetson 环境已运行过 V1，可先直接用 python3。requirements-gesture.txt 用于新建 Python 3.10 环境，不要覆盖原系统环境。无串口参数时只输出 DRY，有桌面可加 --preview。Ctrl+C 退出。
单手掌心朝镜头，握拳至 fist ARMED，再稳定保持下列手势至少 0.5 秒。
1  仅食指伸直                 前进 forward
2  食指、中指伸直             后退 backward
左手四指伸直，拇指内扣在掌心   左移 left
右手四指伸直，拇指内扣在掌心   右移 right
按操作者自身左右手区分。三指不触发。
握拳、张开五指、丢手、出现多只手、识别不确定或变方向都停止当前动作。握拳保持半秒可重新待命。首次先验证四指与五指能可靠区分，若不稳不要接电机试车。

二、烧录和核验
确认已备份回刷文件，断开充电器，四轮架空，手、线缆远离轮子，确保可立即断电。用外部电表核实电压至少 10.2 V。先退出串口程序。核对 SHA256SUMS，Windows 可执行
Get-FileHash .\AT32-Gesture4-V2-20261231.bin -Algorithm SHA256

按原流程用 Artery ISP Programmer 从 0x08000000 烧录 BIN，开启 Verify after download。恢复正常启动后将底盘 CH340 接回 Jetson。USART1 115200 8N1，复位输出 GESTURE4 V2.0 pwm=55 watchdog_ms=300 max_ms=1000。现场可重新查询版本，无需靠文件名猜测。

python3 at32_serial.py ports
ls -l /dev/myserial /dev/serial/by-path/
fuser -v /dev/myserial /dev/video0
python3 gesture_drive.py --probe --port /dev/myserial

先核对占用程序，协调退出原厂 APP。使用实际底盘端口，现场曾同时有两台 CH340。--probe 仅发 stop 和 status，预期 STOP command 和 GESTURE4 V2.0 idle。若报错先检查接线、串口独占、固件版本和四轮是否静止，勿启动。

三、单次悬空测试
本版四轮同时输出 55% PWM，每次最长 1 秒。先告知现场方向、参数，实测电压并观察带载变化。仅在上述条件均满足后执行一次，先测前进。不要直接落地试车。

python3 -u gesture_drive.py --camera 0 --port /dev/myserial --allow-run --once 2>&1 | tee gesture4.log

握拳后伸食指并保持 2 秒。预期收到 ARMED、RUN、若干 KEEP 和 STOP。每次停稳后重启命令测下一方向。保留每轮独立日志，避免覆盖。保持同一手势不会重复启动。动作中握拳或离开画面应提前停车。串口中断后，TMR6 应在最后一次有效续行后约 300 ms 以内切断 PWM。停车为滑行停机，观察车轮实际停稳。
ENC 后依次是 M1 右前、M2 右后、M3 左前、M4 左后的累计计数。以启动前后差值判断轮向。
前进预期计数符号 + + - -，后退 - - + +，左移 + - + -，右移 - + - +。方向来自历史标定和 X 型麦克纳姆轮假设，必须现场复核。
电压跌破 10.2 V、任何轮子不起转或方向不符、串口掉线、板卡重启或无法确认停车时立即断电排查。不要在异常条件下增加占空比或时长。
