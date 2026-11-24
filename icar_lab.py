#!/usr/bin/env python3
"""iCar 现有底盘固件的功能演示；不替代 OpenHarmony 底层驱动实验。"""
import argparse
import csv
import math
import os
from pathlib import Path
import signal
import struct
import sys
import time


def command_frame(function, payload):
    # 与实车 Rosmaster_Lib 的 FF FC 帧、长度及校验算法一致。
    body = bytes([len(payload) + 3, function]) + bytes(payload)
    return b'\xff\xfc' + body + bytes([sum(body) & 255])


def receive_frames(buffer):
    """保留跨 read 的残帧；校验失败后重新寻找 FF FB。"""
    while True:
        index = buffer.find(b'\xff\xfb')
        if index < 0:
            buffer[:] = b'\xff' if buffer.endswith(b'\xff') else b''
            return
        del buffer[:index]
        if len(buffer) < 4:
            return
        length = buffer[2]
        if not 3 <= length <= 64:
            del buffer[0]
            continue
        total = length + 2
        if len(buffer) < total:
            return
        frame = bytes(buffer[:total])
        if sum(frame[2:-1]) & 255 != frame[-1]:
            del buffer[0]
            continue
        del buffer[:total]
        yield frame[3], frame[4:-1]


def count_delta(current, previous):
    return (current - previous + 2**31) % 2**32 - 2**31


def port_owners(port):
    target = os.path.realpath(port)
    owners = set()
    for proc in Path('/proc').glob('[0-9]*'):
        try:
            for fd in (proc / 'fd').iterdir():
                if os.path.realpath(str(fd)) == target:
                    owners.add(proc.name)
        except OSError:
            continue
    return sorted(owners)


def capture(serial_port, duration, counts_per_turn, diameter):
    writer = csv.writer(sys.stdout)
    writer.writerow(['elapsed_s', 'motor', 'count', 'delta', 'dt_s', 'rpm', 'signed_wheel_m', 'wheel_travel_m'])
    buffer = bytearray()
    start = time.monotonic()
    last_time = None
    previous = None
    totals = [0] * 4
    travels = [0] * 4
    samples = 0
    while time.monotonic() - start < duration:
        buffer.extend(serial_port.read(max(1, min(serial_port.in_waiting, 4096))))
        for function, payload in receive_frames(buffer):
            if function != 0x0D or len(payload) != 16:
                continue
            now = time.monotonic()
            values = struct.unpack('<4i', payload)
            if previous is not None:
                dt = now - last_time
                # 不按串口批量交付时的微小间隔计算瞬时转速。
                if dt < 0.2:
                    continue
                for i, value in enumerate(values):
                    delta = count_delta(value, previous[i])
                    totals[i] += delta
                    travels[i] += abs(delta)
                    rpm = delta * 60 / (counts_per_turn * dt) if counts_per_turn else ''
                    scale = math.pi * diameter / counts_per_turn if counts_per_turn and diameter else None
                    writer.writerow([round(now - start, 6), i + 1, value, delta, round(dt, 6),
                                     rpm, totals[i] * scale if scale else '', travels[i] * scale if scale else ''])
                sys.stdout.flush()
                samples += 1
            previous, last_time = values, now
    if samples == 0:
        raise RuntimeError('未收到足够的有效编码器帧；请检查固件是否开启自动上报。未接收数据不能视为零转速。')


def interrupted(signum, frame):
    raise KeyboardInterrupt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', default='/dev/myserial')
    sub = parser.add_subparsers(dest='action', required=True)
    light = sub.add_parser('light', help='大灯开关或短时闪烁')
    light.add_argument('state', choices=['on', 'off', 'blink'])
    rgb = sub.add_parser('rgb', help='单颗 RGB 灯；停用灯效后设置颜色')
    rgb.add_argument('led', type=int, choices=range(14))
    rgb.add_argument('color', type=int, nargs=3, metavar=('R', 'G', 'B'))
    motor = sub.add_parser('motor', help='单轮短时低速测试；先将四轮悬空')
    motor.add_argument('--wheel', type=int, required=True, choices=range(1, 5))
    motor.add_argument('--pwm', type=int, required=True, help='-40 到 40；正负号代表驱动方向')
    motor.add_argument('--seconds', type=float, default=1.0)
    sub.add_parser('stop', help='向四路电机发送零 PWM')
    enc = sub.add_parser('encoders', help='只接收自动上报的编码器计数，输出 CSV')
    enc.add_argument('--seconds', type=float, default=10)
    enc.add_argument('--counts-per-turn', type=float, help='实测车轮每转一圈的计数')
    enc.add_argument('--diameter-m', type=float, help='实测轮径，米')
    args = parser.parse_args()
    if args.action == 'rgb' and any(not 0 <= v <= 255 for v in args.color):
        parser.error('RGB 值必须在 0 到 255 之间')
    if args.action == 'motor' and (abs(args.pwm) > 40 or not 0 < args.seconds <= 3):
        parser.error('本演示限定 PWM 在 -40 到 40，持续时间在 0 到 3 秒之间')
    if args.action == 'encoders':
        if not 0 < args.seconds <= 300:
            parser.error('采集时间必须在 0 到 300 秒之间')
        if args.counts_per_turn is not None and not 0 < args.counts_per_turn < float('inf'):
            parser.error('每圈计数必须为有限正数')
        if args.diameter_m is not None and not 0 < args.diameter_m < float('inf'):
            parser.error('轮径必须为有限正数')
        if args.diameter_m is not None and args.counts_per_turn is None:
            parser.error('计算轮缘位移需要同时指定每圈计数')
    owners = port_owners(args.port)
    if owners:
        parser.error('串口被进程占用，先正常退出小车控制 APP。PID: ' + ', '.join(owners))
    import serial
    signal.signal(signal.SIGTERM, interrupted)
    with serial.Serial(args.port, 115200, timeout=0.1, write_timeout=1, exclusive=True) as port:
        def send(function, payload):
            data = command_frame(function, payload)
            if port.write(data) != len(data):
                raise IOError('串口帧未完整发送')
            port.flush()
            time.sleep(0.01)
        if args.action == 'encoders':
            capture(port, args.seconds, args.counts_per_turn, args.diameter_m)
        elif args.action == 'light':
            if args.state == 'blink':
                try:
                    for _ in range(3):
                        send(0x37, [1])
                        time.sleep(0.5)
                        send(0x37, [0])
                        time.sleep(0.5)
                finally:
                    send(0x37, [0])
            else:
                send(0x37, [int(args.state == 'on')])
        elif args.action == 'rgb':
            send(0x06, [0, 255, 255])
            send(0x05, [args.led] + args.color)
        elif args.action == 'stop':
            send(0x10, [0] * 4)
        elif args.action == 'motor':
            values = [0] * 4
            values[args.wheel - 1] = args.pwm & 255
            try:
                send(0x10, values)
                time.sleep(args.seconds)
            finally:
                send(0x10, [0] * 4)
    if args.action != 'encoders':
        print('指令已发送；实际灯光/转动效果需现场观察。')


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(130)
    except Exception as exc:
        print('失败: ' + str(exc), file=sys.stderr)
        sys.exit(1)
