import unittest
from types import SimpleNamespace
from unittest.mock import patch

from gesture_motor import classify, Trigger, Motor, RUN, STOP


def hand(extended):
    points = [(0, 0)] * 5
    for i in range(4):
        points.extend([(i, 4), (i, 6), (i, 7), (i, 9) if i in extended else (i, 5)])
    return SimpleNamespace(landmark=[SimpleNamespace(x=x, y=y, z=0) for x, y in points])


class GestureTest(unittest.TestCase):
    def test_landmarks(self):
        self.assertEqual(classify([hand([])]), "fist")
        self.assertEqual(classify([hand([0])]), "index")
        for invalid in (None, [], [hand([1])], [hand([0, 1])], [hand([]), hand([0])]):
            self.assertEqual(classify(invalid), "unknown")

    def play(self, *poses):
        trigger = Trigger()
        return [cmd for i, pose in enumerate(poses)
                if (cmd := trigger.update(pose, i / 8))]

    def test_no_arm_or_short_hold(self):
        self.assertEqual(self.play(*(["index"] * 20)), [])
        self.assertEqual(self.play(*(["fist"] * 5 + ["index"] * 4)), [])

    def test_one_shot_and_stop(self):
        for end in ("unknown", "fist", "transition"):
            poses = ["fist"] * 5 + ["transition"] + ["index"] * 15 + [end] + ["index"] * 8
            self.assertEqual(self.play(*poses), [RUN, STOP])

    def test_rearm(self):
        self.assertEqual(self.play(*((["fist"] * 5 + ["index"] * 5) * 2)), [RUN, STOP, RUN])

    def test_stale_frame_disarms(self):
        t = Trigger()
        for i in range(5):
            t.update("fist", i / 8)
        self.assertTrue(t.armed)
        t.update("index", 1.0)
        self.assertFalse(t.armed)


class Port:
    def __init__(self):
        self.writes = []
        self.lines = []

    def reset_input_buffer(self):
        self.lines.clear()

    def write(self, data):
        self.writes.append(data)
        if data == b"stop\n":
            self.lines.append(b"MOTOR STOPPED (command)\r\n")
        return len(data)

    @property
    def in_waiting(self):
        return len(self.lines)

    def readline(self):
        return self.lines.pop(0)


class ProtocolTest(unittest.TestCase):
    def test_timed_stop(self):
        port = Port()
        motor = Motor(port)
        motor.stop()
        motor.run()
        port.lines.extend([b"M4 count=0", b"MOTOR RUN wheel=4 pwm=65 duration_ms=1000",
                           b"MOTOR STOPPED (timed) source=tmr6"])
        motor.poll()
        self.assertIsNone(motor.deadline)
        self.assertEqual(port.writes, [b"stop\n", b"run 4 65 1000\n"])

    def test_full_second_pulse(self):
        for port in (None, Port()):
            motor = Motor(port)
            with patch("gesture_motor.time.monotonic", return_value=10) as clock:
                motor.run()
                clock.return_value = 10.95
                motor.poll()
                self.assertIsNotNone(motor.deadline)
                clock.return_value = 11.05
                motor.poll()
                if port is None:
                    self.assertIsNone(motor.deadline)
                else:
                    self.assertAlmostEqual(motor.deadline, 11.3)

    def test_refusal_and_timeout(self):
        for reply in (b"Motor refused", b"MOTOR STOPPED (timed) source=tmr6", b"M4 count=0"):
            port = Port()
            motor = Motor(port)
            motor.run()
            port.lines.append(reply)
            with patch("gesture_motor.time.monotonic", return_value=motor.deadline + 1):
                with self.assertRaises(RuntimeError):
                    motor.poll()
            motor.stop()
            self.assertEqual(port.writes[-1], b"stop\n")
