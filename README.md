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
- 编码器 CSV 的转速和轮缘里程列，需要提供每圈计数及轮径才能计算。
- 老师的点灯实验实际要求控制 AT32 板载 PC1 LED，与现有 RGB 串口演示不同。
- 尚未完成 OpenHarmony 编译和烧录；还需找到指导中引用的 Template/vendor、Template/device 及原理图附件。初始化指导混用了 Hi3861/RISC-V 与 AT32 步骤，需要核对配套工程。
- 2026-11-24 登录时，自带控制应用 `Rosmaster-App/rosmaster/app.py` 正在运行。PID 会变化，独立串口测试前重新检查占用，不要直接沿用上次的 PID。

具体操作见 [实验实施说明.md](实验实施说明.md)。执行硬件测试前先正常退出占用底盘串口的控制 APP，电机测试时将四轮悬空。

## 版本管理

```sh
git status
git diff
git log --oneline
```

仓库仅建在本机，尚未配置远程仓库。
