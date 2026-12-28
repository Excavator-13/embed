import contextlib
import io
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import at32_serial as tool


class FakeSerial:
    def __init__(self, chunks=None, interrupt_after_write_count=None):
        self.chunks = list(chunks or [])
        self.writes = []
        self.flushed = 0
        self.closed = False
        self.interrupt_after_write_count = interrupt_after_write_count

    @property
    def in_waiting(self):
        if self.chunks and isinstance(self.chunks[0], bytes):
            return len(self.chunks[0])
        return 0

    def read(self, _size):
        if self.interrupt_after_write_count is not None and len(self.writes) >= self.interrupt_after_write_count:
            raise KeyboardInterrupt
        if self.chunks:
            return self.chunks.pop(0)
        return b""

    def write(self, data):
        self.writes.append(data)
        return len(data)

    def flush(self):
        self.flushed += 1

    def close(self):
        self.closed = True


class RecordingSerial:
    def __init__(self):
        self.events = []
        self.port = None
        self.baudrate = None
        self.bytesize = None
        self.parity = None
        self.stopbits = None
        self.timeout = None
        self.write_timeout = None
        self.xonxoff = None
        self.rtscts = None
        self.dsrdtr = None
        self._dtr = None
        self._rts = None
        self.exclusive_set = False

    @property
    def dtr(self):
        return self._dtr

    @dtr.setter
    def dtr(self, value):
        self._dtr = value
        self.events.append(("dtr", value))

    @property
    def rts(self):
        return self._rts

    @rts.setter
    def rts(self, value):
        self._rts = value
        self.events.append(("rts", value))

    @property
    def exclusive(self):
        return self.exclusive_set

    @exclusive.setter
    def exclusive(self, value):
        self.exclusive_set = True
        self.events.append(("exclusive", value))

    def open(self):
        self.events.append(("open", True))


class At32SerialTests(unittest.TestCase):
    def test_format_ascii_command(self):
        self.assertEqual(tool.format_ascii_command("  lock  "), b"lock\n")
        self.assertEqual(tool.format_ascii_command("run 4 20 1000"), b"run 4 20 1000\n")
        with self.assertRaises(ValueError):
            tool.format_ascii_command("   ")
        with self.assertRaises(ValueError):
            tool.format_ascii_command("lock\x07")
        with self.assertRaises(ValueError):
            tool.format_ascii_command("锁车")

    def test_line_decoder_split_crlf_invalid_utf8_and_flush(self):
        decoder = tool.LineDecoder()
        self.assertEqual(decoder.feed(b"\xff\xfeBO"), [])
        self.assertEqual(decoder.feed(b"OT\r\nOK"), [r"\xff\xfeBOOT"])
        self.assertEqual(decoder.feed(b"\nTAIL"), ["OK"])
        self.assertEqual(decoder.flush(), ["TAIL"])
        self.assertEqual(decoder.flush(), [])

    def test_open_serial_port_windows_no_exclusive_and_lowers_dtr_rts_before_open(self):
        fake = RecordingSerial()
        with patch.object(tool.serial, "Serial", return_value=fake), patch.object(tool.os, "name", "nt"):
            result = tool.open_serial_port("COM5", baud=115200)
        self.assertIs(result, fake)
        self.assertEqual(fake.events, [("dtr", False), ("rts", False), ("open", True)])
        self.assertFalse(fake.exclusive_set)

    def test_open_serial_port_posix_sets_exclusive(self):
        fake = RecordingSerial()
        with patch.object(tool.serial, "Serial", return_value=fake), patch.object(tool.os, "name", "posix"):
            tool.open_serial_port("/dev/ttyUSB0", baud=115200)
        self.assertEqual(
            fake.events,
            [("dtr", False), ("rts", False), ("exclusive", True), ("open", True)],
        )

    def test_cmd_refuses_run_without_allow_run(self):
        fake = FakeSerial()
        with tempfile.TemporaryDirectory() as tmp:
            log_path = Path(tmp) / "motor.log"
            with tool.SessionLogger(log_path, "COM5", 115200, "cmd", "motor") as logger:
                with self.assertRaisesRegex(ValueError, "--allow-run"):
                    tool.run_cmd_session(
                        fake,
                        logger,
                        commands=["run 4 20 1000"],
                        delay_before=0,
                        wait=0,
                        allow_run=False,
                    )
            self.assertEqual(fake.writes, [])

    def test_cmd_allows_run_and_logs_tx_rx_summary(self):
        fake = FakeSerial(chunks=[b"Calibration set\r\n", b"MOTOR RUN wheel=4 pwm=20 duration_ms=1000\r\n"])
        buf = io.StringIO()
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(buf):
            log_path = Path(tmp) / "motor.log"
            with tool.SessionLogger(log_path, "COM5", 115200, "cmd", "motor", notes=["悬空四轮"]) as logger:
                stats = tool.run_cmd_session(
                    fake,
                    logger,
                    commands=["cal 4 6002 3", "run 4 20 1000"],
                    delay_before=0,
                    wait=0.01,
                    allow_run=True,
                )
            text = log_path.read_text(encoding="utf-8")
        self.assertEqual(fake.writes, [b"cal 4 6002 3\n", b"run 4 20 1000\n"])
        self.assertEqual(stats["tx_commands"], 2)
        self.assertGreaterEqual(stats["rx_lines"], 2)
        self.assertIn("# note: 悬空四轮", text)
        self.assertIn("] TX cal 4 6002 3", text)
        self.assertIn("] TX run 4 20 1000", text)
        self.assertIn("] RX Calibration set", text)
        self.assertIn("] RX MOTOR RUN wheel=4 pwm=20 duration_ms=1000", text)
        self.assertIn("# summary rx_bytes=", text)

    def test_cmd_sends_stop_on_interrupt_after_run(self):
        fake = FakeSerial(interrupt_after_write_count=1)
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()):
            log_path = Path(tmp) / "motor_int.log"
            with tool.SessionLogger(log_path, "COM5", 115200, "cmd", "motor") as logger:
                with self.assertRaises(KeyboardInterrupt):
                    tool.run_cmd_session(
                        fake,
                        logger,
                        commands=["run 4 20 1000"],
                        delay_before=0,
                        wait=0.1,
                        allow_run=True,
                    )
        self.assertEqual(fake.writes, [b"run 4 20 1000\n", b"stop\n"])

    def test_cmd_does_not_send_stop_on_interrupt_for_anti_theft(self):
        fake = FakeSerial(interrupt_after_write_count=1)
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()):
            log_path = Path(tmp) / "guard_int.log"
            with tool.SessionLogger(log_path, "COM5", 115200, "cmd", "anti_theft") as logger:
                with self.assertRaises(KeyboardInterrupt):
                    tool.run_cmd_session(
                        fake,
                        logger,
                        commands=["lock", "status", "unlock"],
                        delay_before=0,
                        wait=0.1,
                        allow_run=False,
                    )
        self.assertEqual(fake.writes, [b"lock\n"])


if __name__ == "__main__":
    unittest.main()
