#!/usr/bin/env python3
"""AT32 现场串口联调与日志归档工具（Windows 优先，兼容 Linux）。

适用固件与串口：
- USART1（板载 CH340，115200 8N1）：实验四 motor_demo、任务九 anti_theft。
- USART2（USB 转 TTL，PD5 TX / PD6 RX / GND，不接 VCC，115200 8N1）：
  实验五/六 i2c_sensors、adc_sensors 与任务七 gps_demo。
"""
import argparse
import os
import re
import sys
import threading
import time
from datetime import datetime
from pathlib import Path

import serial
from serial.tools import list_ports

DEFAULT_BAUD = 115200
DEFAULT_LOG_DIR = Path("serial_logs")
RUN_COMMAND_RE = re.compile(r"^(?:run|go|keep)(?:\s|$)")
TAG_SANITIZE_RE = re.compile(r"[^A-Za-z0-9._-]+")


def is_run_command(text):
    """判断是否为启动或维持电机的 run、go 或 keep 指令。"""
    return bool(RUN_COMMAND_RE.match(text.strip()))


def format_ascii_command(text):
    """去除首尾空白并校验可打印 ASCII，附加单个换行符编码为字节。"""
    cleaned = text.strip()
    if not cleaned:
        raise ValueError("命令为空，未发送。")
    for ch in cleaned:
        code = ord(ch)
        if code < 32 or code > 126:
            raise ValueError(f"命令包含非可打印 ASCII 字符 {ch!r}（请检查输入法），未发送。")
    return (cleaned + "\n").encode("ascii")


def validate_commands(commands, allow_run=False):
    """在打开串口前统一校验命令行传入的 --send 指令。"""
    prepared = []
    for raw in commands:
        payload = format_ascii_command(raw)
        canonical = payload.decode("ascii").rstrip("\n")
        if is_run_command(canonical) and not allow_run:
            raise ValueError(
                "拒绝发送电机 run/go/keep 命令：请先确认已拔充电器、四轮悬空、"
                "万用表实测电压 ≥ 10.2 V 后再加 --allow-run。"
            )
        prepared.append((canonical, payload))
    return prepared


class LineDecoder:
    """按行切分串口字节流，兼容 \\r\\n 与 \\n，并对非 UTF-8 字节做转义保留。"""

    def __init__(self):
        self._buffer = bytearray()

    def _decode(self, raw_line):
        if raw_line.endswith(b"\r"):
            raw_line = raw_line[:-1]
        return raw_line.decode("utf-8", errors="backslashreplace")

    def feed(self, data):
        lines = []
        if not data:
            return lines
        self._buffer.extend(data)
        while True:
            idx = self._buffer.find(b"\n")
            if idx < 0:
                break
            raw_line = bytes(self._buffer[:idx])
            del self._buffer[: idx + 1]
            lines.append(self._decode(raw_line))
        return lines

    def flush(self):
        if not self._buffer:
            return []
        raw_line = bytes(self._buffer)
        self._buffer.clear()
        return [self._decode(raw_line)]


def local_timestamp():
    return datetime.now().strftime("%H:%M:%S.%f")[:-3]


def resolve_log_path(tag, log_dir=DEFAULT_LOG_DIR, out=None):
    if out:
        return Path(out)
    safe_tag = TAG_SANITIZE_RE.sub("_", (tag or "session").strip()).strip("_.") or "session"
    now = datetime.now()
    return Path(log_dir) / now.strftime("%Y%m%d") / f"{now.strftime('%Y%m%d_%H%M%S')}_{safe_tag}.log"


class SessionLogger:
    """同步向终端和日志文件写入带时间戳的串口交互记录。"""

    def __init__(self, path, port, baud, mode, tag, notes=None):
        self.path = Path(path)
        self.port = port
        self.baud = baud
        self.mode = mode
        self.tag = tag
        self._lock = threading.Lock()
        self._file = None
        self._started_monotonic = time.monotonic()
        self._summary_written = False
        self.rx_bytes = 0
        self.rx_lines = 0
        self.tx_commands = 0
        self._notes = list(notes or [])

    def open(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self._file = self.path.open("w", encoding="utf-8", newline="\n")
        started_iso = datetime.now().isoformat(timespec="milliseconds")
        self._emit_raw(
            f"# started_at={started_iso} port={self.port} baud={self.baud} "
            f"mode={self.mode} tag={self.tag}"
        )
        for note in self._notes:
            self._emit_raw(f"# note: {note}")
        return self

    def __enter__(self):
        return self.open()

    def __exit__(self, exc_type, exc_val, exc_tb):
        self.close()
        return False

    def _emit_raw(self, line):
        with self._lock:
            print(line, flush=True)
            if self._file is not None and not self._file.closed:
                self._file.write(line + "\n")
                self._file.flush()

    def add_rx_bytes(self, count):
        with self._lock:
            self.rx_bytes += int(count)

    def log_rx(self, text):
        with self._lock:
            self.rx_lines += 1
        self._emit_raw(f"[{local_timestamp()}] RX {text}")

    def log_tx(self, text):
        with self._lock:
            self.tx_commands += 1
        self._emit_raw(f"[{local_timestamp()}] TX {text}")

    def log_note(self, text):
        self._emit_raw(f"[{local_timestamp()}] NOTE {text}")

    def stats(self):
        elapsed = max(0.0, time.monotonic() - self._started_monotonic)
        with self._lock:
            return {
                "rx_bytes": self.rx_bytes,
                "rx_lines": self.rx_lines,
                "tx_commands": self.tx_commands,
                "elapsed_s": elapsed,
                "log": str(self.path),
            }

    def write_summary(self):
        with self._lock:
            if self._summary_written:
                return
            self._summary_written = True
        info = self.stats()
        self._emit_raw(
            f"# summary rx_bytes={info['rx_bytes']} rx_lines={info['rx_lines']} "
            f"tx_commands={info['tx_commands']} elapsed_s={info['elapsed_s']:.3f} "
            f"log={info['log']}"
        )

    def close(self):
        self.write_summary()
        with self._lock:
            if self._file is not None and not self._file.closed:
                self._file.close()


def open_serial_port(port, baud=DEFAULT_BAUD, timeout=0.05, write_timeout=0.5):
    """打开串口前显式拉低 DTR/RTS 避免误复位；仅 POSIX 设置 exclusive=True。"""
    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.bytesize = serial.EIGHTBITS
    ser.parity = serial.PARITY_NONE
    ser.stopbits = serial.STOPBITS_ONE
    ser.timeout = timeout
    ser.write_timeout = write_timeout
    ser.xonxoff = False
    ser.rtscts = False
    ser.dsrdtr = False
    ser.dtr = False
    ser.rts = False
    if os.name == "posix":
        ser.exclusive = True
    ser.open()
    return ser


def _read_chunk(ser):
    waiting = getattr(ser, "in_waiting", 0)
    size = max(1, min(waiting, 4096)) if waiting else 1
    return ser.read(size)


def _send_stop_best_effort(ser, logger):
    try:
        ser.write(b"stop\n")
        ser.flush()
        logger.log_tx("stop")
        logger.log_note("退出前已自动补发 stop")
    except Exception as exc:
        logger.log_note(f"退出前自动补发 stop 失败: {type(exc).__name__}: {exc}")


def run_capture(ser, logger, seconds=15.0):
    """只读监听串口，不发送任何字节。"""
    decoder = LineDecoder()
    deadline = None if seconds == 0 else time.monotonic() + seconds
    try:
        while deadline is None or time.monotonic() < deadline:
            chunk = _read_chunk(ser)
            if chunk:
                logger.add_rx_bytes(len(chunk))
                for line in decoder.feed(chunk):
                    logger.log_rx(line)
    except KeyboardInterrupt:
        logger.log_note("用户中断只读监听")
    finally:
        for line in decoder.flush():
            logger.log_rx(line)
        logger.write_summary()
    return logger.stats()


def run_cmd_session(
    ser,
    logger,
    commands,
    delay_before=0.5,
    wait=1.5,
    allow_run=False,
    stop_on_exit=False,
):
    """单次连接内依次发送多条 ASCII 命令并等待记录响应。"""
    prepared = validate_commands(commands, allow_run=allow_run)
    decoder = LineDecoder()
    sent_run = False

    def drain(duration):
        if duration <= 0:
            return
        deadline = time.monotonic() + duration
        while time.monotonic() < deadline:
            chunk = _read_chunk(ser)
            if chunk:
                logger.add_rx_bytes(len(chunk))
                for line in decoder.feed(chunk):
                    logger.log_rx(line)

    try:
        drain(delay_before)
        for canonical, payload in prepared:
            ser.write(payload)
            ser.flush()
            logger.log_tx(canonical)
            if is_run_command(canonical):
                sent_run = True
            drain(wait)
    except BaseException:
        if sent_run or stop_on_exit:
            _send_stop_best_effort(ser, logger)
        raise
    finally:
        for line in decoder.flush():
            logger.log_rx(line)
        logger.write_summary()
    return logger.stats()


def _shell_help_lines():
    return [
        "交互命令：",
        "  :note <文本>  记录现场观察备注到终端和日志（不发往串口）",
        "  :help         显示本帮助",
        "  :quit / :exit 退出会话并保存日志",
        "其余纯 ASCII 文本将附加换行符后直接发往串口。",
    ]


def run_shell_session(ser, logger, stop_on_exit=False):
    """交互式串口终端：后台持续收数并写日志，前台发送命令或备注。"""
    decoder = LineDecoder()
    stop_event = threading.Event()
    sent_run = False

    def reader_loop():
        while not stop_event.is_set():
            try:
                chunk = _read_chunk(ser)
            except Exception as exc:
                if not stop_event.is_set():
                    logger.log_note(f"串口读取异常: {type(exc).__name__}: {exc}")
                break
            if chunk:
                logger.add_rx_bytes(len(chunk))
                for line in decoder.feed(chunk):
                    logger.log_rx(line)

    reader = threading.Thread(target=reader_loop, name="at32-serial-rx", daemon=True)
    reader.start()
    logger.log_note("已进入交互模式，输入 :help 查看本地指令，输入 :quit 退出。")

    try:
        while True:
            try:
                raw_line = input()
            except EOFError:
                logger.log_note("收到 EOF，结束交互会话")
                break
            stripped = raw_line.strip()
            if not stripped:
                continue
            if stripped in (":quit", ":exit"):
                logger.log_note("用户退出交互会话")
                break
            if stripped == ":help":
                for help_line in _shell_help_lines():
                    print(help_line, flush=True)
                continue
            if stripped == ":note" or stripped.startswith(":note "):
                note_text = stripped[5:].strip()
                if note_text:
                    logger.log_note(note_text)
                else:
                    print("用法: :note <现场备注>", flush=True)
                continue
            try:
                payload = format_ascii_command(raw_line)
            except ValueError as exc:
                print(f"[本地拒绝] {exc}", file=sys.stderr, flush=True)
                continue
            canonical = payload.decode("ascii").rstrip("\n")
            ser.write(payload)
            ser.flush()
            logger.log_tx(canonical)
            if is_run_command(canonical):
                sent_run = True
    except BaseException:
        if sent_run or stop_on_exit:
            _send_stop_best_effort(ser, logger)
        raise
    finally:
        stop_event.set()
        reader.join(timeout=0.5)
        for line in decoder.flush():
            logger.log_rx(line)
        logger.write_summary()
    return logger.stats()


def cmd_ports(_args):
    ports = sorted(list_ports.comports(), key=lambda p: p.device)
    if not ports:
        print("未检测到可用串口。")
        return 0
    for item in ports:
        print(f"{item.device}\t{item.description}\t{item.hwid}")
    return 0


def _add_common_io_args(parser):
    parser.add_argument("--port", required=True, help="串口名称，例如 COM5 或 /dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD, help=f"波特率（默认 {DEFAULT_BAUD}）")
    parser.add_argument("--tag", default="session", help="日志文件名标签，例如 motor_test / i2c_diag")
    parser.add_argument("--note", action="append", default=[], help="写入日志头的现场备注（可多次指定）")
    parser.add_argument("--log-dir", default=str(DEFAULT_LOG_DIR), help="日志根目录（默认 serial_logs）")
    parser.add_argument("--out", help="直接指定日志文件路径（覆盖 --log-dir 与 --tag）")


def build_parser():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="subcommand", required=True)

    p_ports = sub.add_parser("ports", help="列出本机可用串口")
    p_ports.set_defaults(func=cmd_ports)

    p_cap = sub.add_parser("capture", help="只读监听串口并保存带时间戳日志")
    _add_common_io_args(p_cap)
    p_cap.add_argument(
        "--seconds",
        type=float,
        default=15.0,
        help="监听时长（秒，默认 15；设为 0 表示持续监听直至 Ctrl+C）",
    )

    p_cmd = sub.add_parser("cmd", help="单次连接内依次发送多条指令并记录响应")
    _add_common_io_args(p_cmd)
    p_cmd.add_argument("--send", action="append", required=True, help="待发送 ASCII 指令（可多次指定）")
    p_cmd.add_argument("--delay-before", type=float, default=0.5, help="首条指令前监听时长（秒，默认 0.5）")
    p_cmd.add_argument("--wait", type=float, default=1.5, help="每条指令后等待读取时长（秒，默认 1.5）")
    p_cmd.add_argument("--allow-run", action="store_true", help="显式允许发送电机 run/go/keep 指令")
    p_cmd.add_argument("--stop-on-exit", action="store_true", help="异常中断退出前强制补发 stop")

    p_shell = sub.add_parser("shell", help="交互式串口终端（支持 :note 备注与日志留档）")
    _add_common_io_args(p_shell)
    p_shell.add_argument("--stop-on-exit", action="store_true", help="异常中断退出前强制补发 stop")

    return parser


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.subcommand == "ports":
        return args.func(args)

    if args.subcommand == "capture" and args.seconds < 0:
        parser.error("--seconds 不能为负数。")
    if args.subcommand == "cmd":
        if args.delay_before < 0 or args.wait < 0:
            parser.error("--delay-before 与 --wait 不能为负数。")
        try:
            validate_commands(args.send, allow_run=args.allow_run)
        except ValueError as exc:
            print(str(exc), file=sys.stderr)
            return 2

    log_path = resolve_log_path(tag=args.tag, log_dir=args.log_dir, out=args.out)
    try:
        ser = open_serial_port(port=args.port, baud=args.baud)
    except Exception as exc:
        print(f"打开串口 {args.port} 失败: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 1

    try:
        with ser, SessionLogger(
            path=log_path,
            port=args.port,
            baud=args.baud,
            mode=args.subcommand,
            tag=args.tag,
            notes=args.note,
        ) as logger:
            if args.subcommand == "capture":
                run_capture(ser, logger, seconds=args.seconds)
            elif args.subcommand == "cmd":
                run_cmd_session(
                    ser,
                    logger,
                    commands=args.send,
                    delay_before=args.delay_before,
                    wait=args.wait,
                    allow_run=args.allow_run,
                    stop_on_exit=args.stop_on_exit,
                )
            elif args.subcommand == "shell":
                run_shell_session(ser, logger, stop_on_exit=args.stop_on_exit)
    except KeyboardInterrupt:
        return 130
    except Exception as exc:
        print(f"串口会话出错: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
