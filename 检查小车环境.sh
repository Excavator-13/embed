#!/usr/bin/env bash
# 在本机终端运行：bash 检查小车环境.sh
# SSH 会交互询问密码；不在脚本内保存密码。
set -euo pipefail
task_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ssh -o ConnectTimeout=10 jetson@10.64.18.87 'python3 -' <<'PY' | tee "$task_dir/小车环境检查.txt"
import os
import shutil
import subprocess

def run(args):
    print('\n$ ' + ' '.join(args), flush=True)
    try:
        result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                universal_newlines=True, timeout=15)
        print(result.stdout[:18000], flush=True)
    except (OSError, subprocess.TimeoutExpired) as exc:
        print(str(exc), flush=True)

print('=== 系统与开发工具（只读检查） ===', flush=True)
run(['uname', '-a'])
try:
    with open('/etc/os-release') as stream:
        print(stream.read())
except OSError as exc:
    print(exc)
for tool in ['git', 'gcc', 'arm-none-eabi-gcc', 'clang', 'gn', 'ninja', 'hb', 'hdc', 'openocd', 'ros2']:
    print(tool + ': ' + str(shutil.which(tool)))
run(['ls', '-l', '/dev/serial/by-id'])
run(['lsusb'])
run(['docker', 'ps', '-a', '--format', '{{.ID}}\t{{.Image}}\t{{.Names}}\t{{.Status}}'])
run(['docker', 'images', '--format', '{{.Repository}}:{{.Tag}}'])

print('\n=== 工程、固件和资料路径（只列路径，不读取私钥或密码） ===', flush=True)
home_dir = os.path.expanduser('~')
skip = {'.git', '.ssh', '.aws', '.cache', '.local', '.config', '.mozilla', '.npm',
        '.vscode', '.vscode-server', 'node_modules', '__pycache__', 'venv', '.venv',
        'site-packages', 'build', 'install', 'log'}
markers = {'BUILD.gn', 'config.json', 'bundle.json', 'ohos_config.json',
           'CMakeLists.txt', 'platformio.ini', 'Makefile'}
keywords = ('icar', 'yahboom', 'ros_robot', 'openharmony', 'harmony', 'at32',
            'liteos', 'motor', 'encoder', 'hello', 'led', 'pwm', 'gpio', 'readme',
            'rosmaster', 'firmware', '底盘', '实训', '实验', '源码')
matches = 0
visited = 0
for root in [home_dir, '/opt', '/workspace', '/data']:
    if not os.path.isdir(root):
        continue
    print('\n搜索目录: ' + root)
    for current, dirs, files in os.walk(root, followlinks=False):
        visited += 1
        depth = os.path.relpath(current, root).count(os.sep)
        dirs[:] = sorted(d for d in dirs if d not in skip and not d.startswith('.')) if depth < 6 else []
        for name in sorted(files):
            low = name.lower()
            if name in markers or low.endswith(('.bin', '.hex', '.uvprojx', '.ioc', '.pdf')) or any(k in low for k in keywords):
                print(os.path.join(current, name))
                matches += 1
                if matches >= 500:
                    break
        if matches >= 500 or visited >= 12000:
            break
    if matches >= 500 or visited >= 12000:
        print('已达到路径输出上限。')
        break
print('\n检查结束：未启动容器、未打开串口、未控制电机、未烧录固件。', flush=True)
PY
printf '\n结果已保存：%s/小车环境检查.txt\n' "$task_dir"
