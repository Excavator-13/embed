# 智能小车实验

本仓库保存实验脚本、操作说明和进度。原始课件位于本地 `实验2/` 与 `智能小车使用手册.pdf`，不纳入 Git；采集 CSV 和环境扫描结果也不纳入 Git。

## 连接小车

```sh
ssh -o PubkeyAuthentication=no -o PreferredAuthentications=password,keyboard-interactive jetson@10.64.18.87
```

使用密码交互登录，密码不写入脚本或仓库。2026-11-24 已验证密码登录成功。

## 当前状态

- 小车为 Jetson / Ubuntu 20.04，底盘为 AT32F403A。
- 实车脚本：`/home/jetson/icar_lab.py`；本地源文件：`icar_lab.py`。
- 已由现场观察确认：大灯闪烁；手动转轮时编码器计数有反馈。
- 尚待解决：RGB 单灯无反应，电机 PWM 测试未转动。
- 脚本新增只读 `status` 和手动 `calibrate` 命令；编码器 CSV 会输出计数/秒，转速和轮缘里程列仍需实测每圈计数及轮径。
- 通道 4 手动标定：1 圈为 3856 次，3 圈为 11540 次（3846.67 次/圈），两次每圈结果相差约 0.24%。采用三圈结果采集到 63 条手动转轮数据，初始为 0 RPM，速度幅值最高约 12.18 RPM；末尾仍为 -1.84 RPM，尚未记录末尾停稳归零。其他通道需分别标定，电机驱动测速尚未完成。
- 老师的点灯实验实际要求控制 AT32 板载 PC1 LED，与现有 RGB 串口演示不同。
- 老师已同意先跳过缺附件部分。尚未完成 OpenHarmony 编译和烧录；还需找到指导中引用的 Template/vendor、Template/device 及原理图附件。初始化指导混用了 Hi3861/RISC-V 与 AT32 步骤，需要核对配套工程。
- PC1 点灯的 C 源码与 GN 片段已整理在 [firmware/](firmware/README.md)，尚未构建、烧录或验证实物。
- 2026-11-24 小车重启后已正常中断自带控制应用 `Rosmaster-App/rosmaster/app.py`，释放串口供独立实验使用。下次重启可能再次自启，测试前重新检查，不沿用旧 PID。
- 继续测试时底盘电压曾上报 9.1V，之后为 9.6V；用户确认尚未充分充电，所以未启动电机。预装控制 APP 的电压显示被写死为 12.3V，不能作为实测电压依据。

具体操作见 [实验实施说明.md](实验实施说明.md)。执行硬件测试前先正常退出占用底盘串口的控制 APP，电机测试时将四轮悬空。

```sh
# 在小车终端运行；两个命令都不会启动电机。
python3 ~/icar_lab.py status
python3 ~/icar_lab.py calibrate --turns 1
```

标定时按提示只转动一个完整车轮（轮毂一起转），实际圈数必须与 `--turns` 一致。程序显示四路增量并自动识别通道，也可用 `--wheel` 显式指定。若通道错误、多个通道明显变化或每圈计数异常小，会拒绝生成标定值；其中每圈 100 次的下限仅为本课程减速编码电机的异常排查阈值，不是测速默认值。

得到 `counts_per_turn` 后，按程序生成的命令用 `encoders --wheel N --counts-per-turn C` 只采集已标定的通道。对其他通道分别确认参数，不能默认四路完全一致。轮径参数 `--diameter-m` 使用米。

本地或小车上运行协议与测速测试：`python3 -m unittest -v test_icar_lab.py`。当前 9 项测试在本机及小车 Python 3.8 上均通过。

## 版本管理

```sh
git status
git diff
git log --oneline
```

仓库仅建在本机，尚未配置远程仓库。
