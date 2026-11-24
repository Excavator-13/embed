#!/usr/bin/env python3
"""通道4短时电机测速：先拔掉充电器并悬空四轮。

每次只测一个PWM档，结束后重复停止并用编码器确认停稳。
10.2V是本次实验采用的保守启动/中止下限，不代表厂家欠压阈值。
CSV和JSON保存在用户主目录；平均RPM含启动过程，不是稳态标定结果。
"""
import argparse
import csv
import json
import signal
import struct
import time
from pathlib import Path
import serial
import icar_lab as lab


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pwm',type=int,required=True)
    parser.add_argument('--seconds',type=float,default=2)
    parser.add_argument('--counts-per-turn',type=float,required=True,help='通道4当前固件的实测每圈计数')
    args=parser.parse_args()
    if not (0 < abs(args.pwm) <= 40 and 0 < args.seconds <= 3):
        parser.error('PWM 绝对值须为 1～40，持续时间须大于 0 且不超过 3 秒')
    if not 0 < args.counts_per_turn < float('inf'):
        parser.error('每圈计数须为有限正数')
    if lab.port_owners('/dev/myserial'):
        parser.error('串口被占用，先正常退出控制 APP')

    def interrupted(*unused):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM,interrupted)
    records=[]
    batteries=[]
    events=[]
    started=time.monotonic()
    error=None
    stop_confirmed=False
    stamp=time.strftime('%Y%m%dT%H%M%SZ',time.gmtime())
    stem='motor4_pwm%s_%ss_%s'%(args.pwm,str(args.seconds).replace('.','p'),stamp)
    csv_path=Path.home()/(stem+'.csv')
    json_path=Path.home()/(stem+'.json')
    try:
        with serial.Serial('/dev/myserial',115200,timeout=0.02,write_timeout=0.3,exclusive=True) as port:
            port.reset_input_buffer()
            buffer=bytearray()
            def send(values):
                data=lab.command_frame(0x10,[v & 255 for v in values])
                if port.write(data)!=len(data):raise IOError('short serial write')
                port.flush()
                events.append({'time':time.monotonic()-started,'pwm':values})
            def collect(phase,seconds):
                deadline=time.monotonic()+seconds
                while time.monotonic()<deadline:
                    buffer.extend(port.read(max(1,min(port.in_waiting,4096))))
                    for function,payload in lab.receive_frames(buffer):
                        now=time.monotonic()-started
                        if function==0x0D and len(payload)==16:
                            records.append([phase,now,*struct.unpack('<4i',payload)])
                        elif function==0x0A and len(payload)>=7:
                            voltage=payload[6]/10.0
                            batteries.append([phase,now,voltage])
                            if phase=='active' and voltage<10.2:
                                raise RuntimeError('触发本次实验设定的 10.2V 电压下限，停止测试')
            try:
                collect('before',0.6)
                if not records or not batteries:
                    raise RuntimeError('缺少起始编码器或电压反馈')
                if batteries[-1][2] < 10.2:
                    raise RuntimeError('电压低于本次实验设定的 10.2V 下限，未启动电机')
                base=records[-1][2:]
                if not all(r[2:] == base for r in records):
                    raise RuntimeError('起始车轮未静止，未启动电机')
                print('START',json.dumps({'pwm':args.pwm,'seconds':args.seconds,'battery_v':batteries[-1][2]}),flush=True)
                send([0,0,0,args.pwm])
                collect('active',args.seconds)
                if len([r for r in records if r[0] == 'active']) < 5:
                    raise RuntimeError('运行期间编码器反馈不足')
            finally:
                lab.stop_motors(lambda function,values: send(values),port,wheel=4)
                stop_confirmed=True
            buffer.clear()
            port.reset_input_buffer()
            collect('stopped',2)
    except BaseException as exc:
        error=type(exc).__name__+': '+str(exc)
    finally:
        with csv_path.open('w',newline='') as f:
            writer=csv.writer(f)
            writer.writerow(['phase','elapsed_s','count1','count2','count3','count4'])
            writer.writerows(records)
        summary={'csv':str(csv_path),'pwm':args.pwm,'seconds':args.seconds,'counts_per_turn':args.counts_per_turn,'error':error,'stop_confirmed':stop_confirmed,'events':events,'phases':{}}
        for phase in ['before','active','stopped']:
            rows=[r for r in records if r[0]==phase]
            volts=[r[2] for r in batteries if r[0]==phase]
            if rows:
                dt=rows[-1][1]-rows[0][1]
                delta=lab.count_delta(rows[-1][5],rows[0][5])
                summary['phases'][phase]={'frames':len(rows),'first':rows[0][2:],'last':rows[-1][2:],'delta_within_phase':[lab.count_delta(b,a) for a,b in zip(rows[0][2:],rows[-1][2:])],'mean_rpm_within_phase':delta*60/(args.counts_per_turn*dt) if dt else None,'battery_range_v':[min(volts),max(volts)] if volts else None}
        tail=[r for r in records if r[0]=='stopped'][-10:]
        summary['stop_tail']={'frames':len(tail),'span_s':tail[-1][1]-tail[0][1] if tail else 0,'ranges':[max(r[i] for r in tail)-min(r[i] for r in tail) for i in range(2,6)] if tail else None}
        if records:
            summary['total_delta']=[lab.count_delta(b,a) for a,b in zip(records[0][2:],records[-1][2:])]
        json_path.write_text(json.dumps({'summary':summary,'battery_samples':batteries},indent=2))
        print(json.dumps(summary,indent=2),flush=True)
    if error:raise SystemExit(1)


if __name__ == "__main__":
    main()
