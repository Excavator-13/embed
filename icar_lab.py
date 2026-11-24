#!/usr/bin/env python3
"""iCar 现有底盘固件的功能演示；不替代 OpenHarmony 底层驱动实验。"""
import argparse
import csv
import json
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


def read_status(serial_port, duration=0.6):
    """丢弃积压数据后接收当前自动上报；不发送控制指令。"""
    serial_port.reset_input_buffer()
    buffer = bytearray()
    result = {'encoder_frames': 0}
    deadline = time.monotonic() + duration
    while time.monotonic() < deadline:
        buffer.extend(serial_port.read(max(1, min(serial_port.in_waiting, 4096))))
        for function, payload in receive_frames(buffer):
            if function == 0x0D and len(payload) == 16:
                result['encoders'] = list(struct.unpack('<4i', payload))
                result['encoder_frames'] += 1
            elif function == 0x0A and len(payload) >= 7:
                vx, vy, vz, battery = struct.unpack('<3hB', payload[:7])
                result['battery_v'] = battery / 10.0
                result['reported_motion'] = [vx / 1000.0, vy / 1000.0, vz / 1000.0]
    if 'encoders' not in result and 'battery_v' not in result:
        raise RuntimeError('没有收到有效状态帧；请检查串口和固件自动上报。')
    return result


def calibration_result(start_all, end_all, wheel, turns):
    delta_all = [count_delta(end, start) for start, end in zip(start_all, end_all)]
    dominant = max(range(4), key=lambda index: abs(delta_all[index])) + 1
    selected = wheel if wheel is not None else dominant
    delta = delta_all[selected - 1]
    counts = abs(delta) / turns
    result = {'wheel': selected, 'turns': turns, 'start_all': start_all, 'end_all': end_all,
              'delta_all': delta_all, 'dominant_wheel': dominant,
              'start': start_all[selected - 1], 'end': end_all[selected - 1], 'delta': delta}
    reason = None
    if dominant != selected and abs(delta_all[dominant - 1]) > max(20, abs(delta) * 3):
        reason = '主要变化在通道 %d，所选通道 %d 不对应本次转动的车轮。' % (dominant, selected)
    elif counts < 100:
        # 本课程的编码减速电机理论上每轮一圈有数百次以上计数。
        # 100 仅用于发现错误通道或异常采集，不是测速默认标定值。
        reason = '每圈计数异常偏小；本车不应只得到几次或几十次，先核对通道与实际完整圈数。'
    elif any(abs(value) > max(20, abs(delta) * 0.1)
             for index, value in enumerate(delta_all) if index != selected - 1):
        reason = '多个通道明显变化；请只转动一个车轮，排除其他运动后重新标定。'
    result['valid'] = reason is None
    if reason:
        result['reason'] = reason
    else:
        result['counts_per_turn'] = counts
    return result


def calibrate(serial_port, wheel, turns):
    input('将所选车轮对齐一个标记，保持静止，按 Enter 记录起点：')
    before = read_status(serial_port)
    if 'encoders' not in before:
        raise RuntimeError('没有收到编码器起点。')
    input('起点四路计数 %s。只选一个完整车轮，沿同一方向转动 %g 整圈，停稳后按 Enter：'
          % (before['encoders'], turns))
    after = read_status(serial_port)
    if 'encoders' not in after:
        raise RuntimeError('没有收到编码器终点。')
    result = calibration_result(before['encoders'], after['encoders'], wheel, turns)
    print(json.dumps(result, ensure_ascii=False, indent=2))
    if not result['valid']:
        raise RuntimeError(result['reason'])
    print('本次标定只适用于该通道及当前固件计数方式。')
    print('采集转速：python3 ~/icar_lab.py encoders --wheel %d --seconds 10 --counts-per-turn %.8g'
          % (result['wheel'], result['counts_per_turn']))


def capture(serial_port, duration, counts_per_turn, diameter, wheel=None):
    writer = csv.writer(sys.stdout)
    writer.writerow(['elapsed_s', 'motor', 'count', 'delta', 'dt_s', 'rpm', 'signed_wheel_m', 'wheel_travel_m', 'counts_per_second'])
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
                    if wheel is not None and i + 1 != wheel:
                        continue
                    delta = count_delta(value, previous[i])
                    totals[i] += delta
                    travels[i] += abs(delta)
                    rpm = delta * 60 / (counts_per_turn * dt) if counts_per_turn else ''
                    scale = math.pi * diameter / counts_per_turn if counts_per_turn and diameter else None
                    writer.writerow([round(now - start, 6), i + 1, value, delta, round(dt, 6),
                                     rpm, totals[i] * scale if scale else '', travels[i] * scale if scale else '', delta / dt])
                sys.stdout.flush()
                samples += 1
            previous, last_time = values, now
    if samples == 0:
        raise RuntimeError('未收到足够的有效编码器帧；请检查固件是否开启自动上报。未接收数据不能视为零转速。')


def interrupted(signum, frame):
    raise KeyboardInterrupt


def stop_motors(send, serial_port, wheel=None):
    """重复发送零 PWM，并用新鲜编码器读数确认停稳；未确认时明确报错。"""
    indices = [wheel - 1] if wheel is not None else range(4)
    reason = '编码器仍在变化'
    for _ in range(3):
        sent = False
        for _ in range(5):
            try:
                send(0x10, [0] * 4)
                sent = True
            except Exception as exc:
                reason = str(exc)
            time.sleep(0.05)
        if not sent:
            continue
        try:
            before = read_status(serial_port, duration=0.25)
            after = read_status(serial_port, duration=0.6)
        except RuntimeError as exc:
            reason = str(exc)
            continue
        if 'encoders' not in before or 'encoders' not in after:
            reason = '缺少编码器反馈'
            continue
        if all(count_delta(after['encoders'][i], before['encoders'][i]) == 0 for i in indices):
            return after
        reason = '编码器仍在变化'
    raise RuntimeError('已重复发送停止指令，但未确认停稳：%s；请现场检查，必要时断开电机电源。' % reason)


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
    sub.add_parser('status', help='只读取当前底盘电压、编码器及固件上报速度')
    calibration = sub.add_parser('calibrate', help='手动转动车轮标定每圈计数，不启动电机')
    calibration.add_argument('--wheel', type=int, choices=range(1, 5), help='可选；省略时按四路增量自动识别通道')
    calibration.add_argument('--turns', type=float, default=3.0, help='沿同一方向手动旋转的完整圈数，默认 3')
    enc = sub.add_parser('encoders', help='只接收自动上报的编码器计数，输出 CSV')
    enc.add_argument('--wheel', type=int, choices=range(1, 5), help='只输出指定通道，避免混用单轮标定值')
    enc.add_argument('--seconds', type=float, default=10)
    enc.add_argument('--counts-per-turn', type=float, help='实测车轮每转一圈的计数')
    enc.add_argument('--diameter-m', type=float, help='实测轮径，米')
    args = parser.parse_args()
    if args.action == 'rgb' and any(not 0 <= v <= 255 for v in args.color):
        parser.error('RGB 值必须在 0 到 255 之间')
    if args.action == 'motor' and (abs(args.pwm) > 40 or not 0 < args.seconds <= 3):
        parser.error('本演示限定 PWM 在 -40 到 40，持续时间在 0 到 3 秒之间')
    if args.action == 'calibrate' and (not math.isfinite(args.turns) or not 1 <= args.turns <= 100 or not args.turns.is_integer()):
        parser.error('手动旋转圈数必须是 1 到 100 之间的整数')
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
            capture(port, args.seconds, args.counts_per_turn, args.diameter_m, args.wheel)
        elif args.action == 'status':
            print(json.dumps(read_status(port), ensure_ascii=False, indent=2))
        elif args.action == 'calibrate':
            calibrate(port, args.wheel, args.turns)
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
            stop_motors(send, port)
        elif args.action == 'motor':
            values = [0] * 4
            values[args.wheel - 1] = args.pwm & 255
            try:
                send(0x10, values)
                time.sleep(args.seconds)
            finally:
                stop_motors(send, port, wheel=args.wheel)
    if args.action in ('light', 'rgb', 'stop', 'motor'):
        print('指令已发送；实际灯光/转动效果需现场观察。')


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(130)
    except Exception as exc:
        print('失败: ' + str(exc), file=sys.stderr)
        sys.exit(1)
