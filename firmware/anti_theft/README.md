# 任务九 · 停车防盗报警

独立 AT32F403A 固件，复用 motor_demo 的编码器驱动和 led_demo 的 PC1 驱动，不编入电机驱动。监测线程读取四路编码器及 USART1 命令，状态变化时通过 CMSIS 消息队列通知 LED 线程。重启后撤防，报警次数清零。串口指令无密码，仅用于课程演示。

## 烧录与演示

1. 先确认回刷路径和现场电压（外部电表至少 10.2 V），拔掉充电器，四轮悬空，确保能及时断电。核对 SHA256SUMS 后按原 AT32 流程烧录包内唯一 BIN（起始地址 0x08000000），校验后切回正常启动模式。
2. 确认串口空闲，单独打开板载 CH340 / USART1，115200 8N1，无流控，命令用小写并以 CR 或 LF 结束。复位观察 GUARD READY 和 DISARMED，PC1 灭。手转轮子应无报警。
3. 停稳发送 `lock`，应显示 ARMED，PC1 每 500 ms 翻转。先静置观察，再轻微来回转动左后轮，确认不会误报。
4. 将左后轮从布防位置转约四分之一圈，预期 ALARM、alarms=1、TRIGGER M4 left-rear，PC1 每 100 ms 翻转。停转后应持续报警。`status` 重查状态和首次触发快照，继续转轮或重复 `lock` 不重复计次。
5. 发 `unlock` 撤防，确认灯灭，停稳再布防。分别复测 M1 右前、M2 右后、M3 左前，核对正反方向和累计次数。记录串口日志、灯态和烧录校验结果。

## 检测范围

任一轮相对布防位置的净计数绝对值达到 guard.h 中的 GUARD_THRESHOLD（初设 200）即报警。同一快照多轮越界只计一次，逐轮报告。tick 为触发时内核计数。左后轮按此前三圈 6002 计数估算，阈值约为 36°。其他轮尚未单独标定。现场按静止噪声和手转结果调参。未越界的往返运动不累加，采样间已复位的短促移动或整车抬起无法检测。

## 本机复验

在仓库根目录执行。完整构建依赖交接中记录的本地源码缓存和 Docker Desktop，单独运行，避免与其他示例同时切换构建目标。

```sh
cc -std=c11 -Wall -Wextra -Wconversion -Werror -fsanitize=address,undefined -Ifirmware/motor_demo firmware/anti_theft/guard.c firmware/anti_theft/test_guard.c -o /tmp/test_guard
/tmp/test_guard
python3 firmware/anti_theft/prepare_build.py
docker start embed-ohos41-at32-local
docker exec embed-ohos41-at32-local bash /ohos/.embed-build-guard.sh
```

构建输出在 firmware/artifacts/ohos41-cache/source/diagnostic-output/anti_theft/。脚本复用本地诊断构建流程，退出时恢复原示例选择。重编后以新 BIN 和对应校验值为准，旧 ZIP 不自动更新。
