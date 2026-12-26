# 智能小车实验

本仓库保存实验脚本、操作说明和进度。原始课件位于本地 `实验2/`、`实验3/` 与 `智能小车使用手册.pdf`。这些资料、采集 CSV、环境扫描结果及 `firmware/artifacts/` 下的编译产物均保存在本地。

现场停点与下一步见[交接](交接.md)，完成和阻塞项见[任务进度](任务进度.md)。构建、联调原始记录从[固件目录](firmware/README.md)进入。

## 连接小车

```sh
ssh jetson@10.54.206.87
```

这是 2026-12-15 用户提供的最新地址，尚待连接小车时验证。原地址 `10.207.12.87` 当日连接超时。

2026-11-24 已修正小车 `~/.ssh/authorized_keys` 中原公钥的字符抄写错误，使用本机现有 Ed25519 密钥、禁用密码回退的实测登录成功。原文件已备份到小车 `~/.ssh/authorized_keys.before-fix-20261124-145957`。

需要明确使用密码时执行下列命令；密码不写入脚本或仓库。

```sh
ssh -o PubkeyAuthentication=no -o PreferredAuthentications=password,keyboard-interactive jetson@10.54.206.87
```

## 实验入口

- 小车为 Jetson / Ubuntu 20.04，底盘为 AT32F403A。教师补发的 `Template/vendor` 和 `Template/device` 在本地，AT32 使用 `arm-none-eabi-gcc`。
- 新底层固件的烧录、串口与现场诊断见[固件目录](firmware/README.md)和[下一轮步骤](交接.md#开始下一轮的步骤)。
- 拓展任务九[停车防盗报警](firmware/anti_theft/README.md)使用独立固件，已完成离线测试和构建，待烧录及实车验收。
- 原底盘固件的编码器标定、测速和轮缘里程见[实验实施说明](实验实施说明.md)。黑屏、旧电机停机异常和附件搜索见[排查记录](排查记录20261124.md)。

## 原底盘固件脚本

原底盘固件已于 2026-12-08 被覆盖。回刷后可在使用以下命令前按[交接](交接.md#连接和代码)核对串口占用和实际电压。

```sh
# 在小车终端运行；两个命令都不会启动电机。
python3 ~/icar_lab.py status
python3 ~/icar_lab.py calibrate --turns 1
```

标定时按提示只转动一个完整车轮（轮毂一起转），实际圈数必须与 `--turns` 一致。程序显示四路增量并自动识别通道，也可用 `--wheel` 显式指定。若通道错误、多个通道明显变化或每圈计数异常小，会拒绝生成标定值；其中每圈 100 次的下限仅为本课程减速编码电机的异常排查阈值，不是测速默认值。

得到 `counts_per_turn` 后，按程序生成的命令用 `encoders --wheel N --counts-per-turn C` 只采集已标定的通道。对其他通道分别确认参数，不能默认四路完全一致。轮径参数 `--diameter-m` 使用米。

`motor` 与 `stop` 现已重复发送零 PWM，并用新鲜编码器反馈检查停稳；不能确认则明确报错。软件重试仍不能保证串口断开、掉电等情况下停止指令送达。12 项协议、测速及停止重试测试在本机和小车 Python 3.8 上通过：`python3 -m unittest -v test_icar_lab.py`。

充电完成或电量恢复后，拔掉充电器并悬空四轮，再使用 [measure_motor4.py](measure_motor4.py) 一次测一个档位，保存编码器、电压和停止事件。此脚本固定只测已标定的通道 4；默认运行 2 秒、绝对 PWM 最大 40，并采用本次实验设定的 10.2V 下限。每次确认停稳后才能换档或反转。

```sh
python3 ~/measure_motor4.py --pwm 20 --seconds 2 --counts-per-turn 3846.6667
```

原始日志保存在小车用户主目录，本地备份位于 `motor_measurements/20261124/` 和 `motor_measurements/20261201/`。见[三档实测](实验实施说明.md#通道-4-三档短时对照2026-12-01)。

## 版本管理

```sh
git status
git diff
git log --oneline
```

远程仓库为 `origin`。
