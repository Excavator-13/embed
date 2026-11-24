import contextlib
import csv
import io
import json
import math
import struct
import unittest
from unittest.mock import Mock, patch

import icar_lab as lab


def report(function, payload):
    body = bytes([len(payload) + 3, function]) + payload
    return b'\xff\xfb' + body + bytes([sum(body) & 255])


class SerialReports:
    def __init__(self, chunks):
        self.chunks = list(chunks)
        self.reset = False

    @property
    def in_waiting(self):
        return len(self.chunks[0]) if self.chunks else 0

    def read(self, size):
        return self.chunks.pop(0) if self.chunks else b''

    def reset_input_buffer(self):
        self.reset = True


class TelemetryTests(unittest.TestCase):
    def test_stop_retries_after_a_lost_command_and_continued_motion(self):
        send = Mock(side_effect=[OSError('temporary write failure')] + [None] * 9)
        snapshots = [{'encoders': [0, 0, 0, count]} for count in (10, 20, 30, 30)]
        with patch.object(lab, 'read_status', side_effect=snapshots), patch.object(lab.time, 'sleep'):
            result = lab.stop_motors(send, object(), wheel=4)
        self.assertEqual(result['encoders'][3], 30)
        self.assertEqual(send.call_count, 10)
        self.assertTrue(all(call.args == (0x10, [0, 0, 0, 0]) for call in send.call_args_list))

    def test_missing_stop_feedback_is_not_reported_as_stopped(self):
        send = Mock()
        with patch.object(lab, 'read_status', return_value={'battery_v': 10.3}), patch.object(lab.time, 'sleep'):
            with self.assertRaisesRegex(RuntimeError, '未确认停稳.*缺少编码器反馈'):
                lab.stop_motors(send, object(), wheel=4)
        self.assertEqual(send.call_count, 15)

    def test_stop_does_not_succeed_when_every_write_fails(self):
        send = Mock(side_effect=OSError('disconnected'))
        with patch.object(lab, 'read_status') as read, patch.object(lab.time, 'sleep'):
            with self.assertRaisesRegex(RuntimeError, '未确认停稳.*disconnected'):
                lab.stop_motors(send, object(), wheel=4)
        self.assertEqual(send.call_count, 15)
        read.assert_not_called()

    def test_encoder_frame_every_split_position_and_bad_checksum(self):
        payload = struct.pack('<4i', 10, -20, 2147483647, -2147483648)
        frame = report(0x0D, payload)
        for split in range(len(frame) + 1):
            with self.subTest(split=split):
                buffer = bytearray(frame[:split])
                result = list(lab.receive_frames(buffer))
                buffer.extend(frame[split:])
                result.extend(lab.receive_frames(buffer))
                self.assertEqual(result, [(0x0D, payload)])
        damaged = bytearray(frame)
        damaged[-1] ^= 1
        buffer = bytearray(b'noise') + damaged + frame
        self.assertEqual(list(lab.receive_frames(buffer)), [(0x0D, payload)])

    def test_status_uses_reported_voltage_and_signed_counts(self):
        serial_port = SerialReports([
            report(0x0A, struct.pack('<3hB', 100, -200, 300, 91))
            + report(0x0D, struct.pack('<4i', -1, 2, -3, 4)),
        ])
        with patch.object(lab.time, 'monotonic', side_effect=[0, 0, 0.7]):
            result = lab.read_status(serial_port)
        self.assertTrue(serial_port.reset)
        self.assertEqual(result['battery_v'], 9.1)
        self.assertEqual(result['encoders'], [-1, 2, -3, 4])
        self.assertEqual(result['reported_motion'], [0.1, -0.2, 0.3])

    def test_no_telemetry_is_an_error(self):
        with patch.object(lab.time, 'monotonic', side_effect=[0, 0.7]):
            with self.assertRaisesRegex(RuntimeError, '没有收到有效状态帧'):
                lab.read_status(SerialReports([]))

    def test_capture_wraparound_and_physical_units(self):
        serial_port = SerialReports([
            report(0x0D, struct.pack('<4i', *([count] * 4)))
            for count in (2147483647, -2147483648, -2147483647)
        ])
        output = io.StringIO()
        with patch.object(lab.time, 'monotonic', side_effect=[0, 0, 0.01, 0.25, 0.26, 0.6, 0.6, 1.1]):
            with contextlib.redirect_stdout(output):
                lab.capture(serial_port, 1, 10, 0.1)
        rows = list(csv.DictReader(io.StringIO(output.getvalue())))
        self.assertEqual(len(rows), 8)
        self.assertEqual(int(rows[0]['delta']), 1)
        self.assertAlmostEqual(float(rows[0]['rpm']), 24)
        self.assertAlmostEqual(float(rows[0]['counts_per_second']), 4)
        self.assertAlmostEqual(float(rows[-1]['signed_wheel_m']), 2 * math.pi * 0.1 / 10)
        self.assertEqual(lab.count_delta(2147483647, -2147483648), -1)

    def test_manual_calibration_measures_counts_per_wheel_turn(self):
        output = io.StringIO()
        with patch.object(lab, 'read_status', side_effect=[{'encoders': [100, 0, 0, 0]}, {'encoders': [400, 0, 0, 0]}]):
            with patch('builtins.input', return_value=''):
                with contextlib.redirect_stdout(output):
                    lab.calibrate(object(), 1, 3)
        result, _ = json.JSONDecoder().raw_decode(output.getvalue())
        self.assertEqual(result['counts_per_turn'], 100)

    def test_selected_channel_is_the_only_wheel_in_speed_csv(self):
        serial_port = SerialReports([
            report(0x0D, struct.pack('<4i', 100, 200, 300, 0)),
            report(0x0D, struct.pack('<4i', 100, 200, 300, 10)),
        ])
        output = io.StringIO()
        with patch.object(lab.time, 'monotonic', side_effect=[0, 0, 0.01, 0.25, 0.26, 1.1]):
            with contextlib.redirect_stdout(output):
                lab.capture(serial_port, 1, 100, None, wheel=4)
        rows = list(csv.DictReader(io.StringIO(output.getvalue())))
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]['motor'], '4')
        self.assertAlmostEqual(float(rows[0]['rpm']), 24)

    def test_wrong_channel_does_not_produce_a_calibration_value(self):
        result = lab.calibration_result([-103, 0, 0, 0], [-117, 0, 0, -7392], 1, 3)
        self.assertFalse(result['valid'])
        self.assertEqual(result['dominant_wheel'], 4)
        self.assertNotIn('counts_per_turn', result)

    def test_auto_detects_channel_four_and_scales_with_turns(self):
        for turns in (1, 3):
            result = lab.calibration_result([0, 0, 0, 100], [0, 0, 0, 100 - 2464 * turns], None, turns)
            self.assertTrue(result['valid'])
            self.assertEqual(result['wheel'], 4)
            self.assertEqual(result['counts_per_turn'], 2464)

    def test_tiny_or_multiple_channel_changes_are_not_valid_calibrations(self):
        for end in ([14, 0, 0, 0], [93, 0, 0, 0], [2464, 500, 0, 0]):
            with self.subTest(end=end):
                result = lab.calibration_result([0] * 4, end, None, 1)
                self.assertFalse(result['valid'])
                self.assertNotIn('counts_per_turn', result)


if __name__ == '__main__':
    unittest.main()
