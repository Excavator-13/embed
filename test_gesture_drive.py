import unittest
from types import SimpleNamespace
from unittest.mock import patch

import at32_serial
from gesture_drive import DIRECTIONS, Gesture, Link, classify


def hand(raised, thumb=2):
    points = [(0, 0)] * 4 + [(thumb, 4)]
    for i in range(4):
        points.extend([(i, 4), (i, 6), (i, 7), (i, 9) if i in raised else (i, 5)])
    return SimpleNamespace(landmark=[SimpleNamespace(x=x, y=y, z=0) for x, y in points])


class Gestures(unittest.TestCase):
    def test_poses(self):
        for n, pose in enumerate(("fist", "forward", "backward", "unknown")):
            self.assertEqual(classify([hand(range(n))]), pose)
        self.assertEqual(classify([hand(range(4), -2)]), "open")
        for hands in ([], [hand([1])], [hand([]), hand([0])], [hand(range(4), 0)]):
            self.assertEqual(classify(hands), "unknown")

    def test_four_uses_handedness_and_open_stops(self):
        def side(label, score):
            return [SimpleNamespace(classification=[SimpleNamespace(label=label, score=score)])]
        four = [hand(range(4))]
        for label in ("Left", "Right"):
            info = side(label, 0.96)
            self.assertEqual(classify(four, info), label.lower())
            self.assertEqual(classify([hand(range(4), -2)], info), "open")
            self.assertEqual(classify([hand(range(3))], info), "unknown")
            self.assertEqual(classify([hand(range(4), 0)], info), "unknown")
        for info in (None, [], side("Left", 0.84), side("Other", 0.9),
                     side("Left", float("nan")), side("Left", 0.92) * 2):
            self.assertEqual(classify(four, info), "unknown")

    def test_switched_hand_stops(self):
        seq = ["fist"] * 10 + ["left"] * 9 + ["right"] * 15
        self.assertEqual(self.play(seq), ["go left", "stop"])

    def play(self, frames):
        g = Gesture()
        return [cmd for i, frame in enumerate(frames)
                if (cmd := g.update(frame, 1 + i / 16))]

    def test_all_directions(self):
        for direction in DIRECTIONS:
            commands = self.play(["fist"]*10 + ["transition"] + [direction]*60)
            self.assertEqual(commands, ["go "+direction] + ["keep "+direction]*7 + ["stop"])

    def test_lock(self):
        for poses in (["forward"]*16, ["fist"]*8 + ["right"]*16,
                      ["fist"]*9 + ["unknown"] + ["left"]*16):
            self.assertEqual(self.play(poses), [])

    def test_immediate_stop(self):
        for end in ("unknown", "transition", "open", "fist", "right"):
            seq = ["fist"]*10 + ["forward"]*9 + [end] + ["right"]*15
            self.assertEqual(self.play(seq), ["go forward", "stop"])

    def test_frame_gap(self):
        g = Gesture()
        for i, pose in enumerate(["fist"]*10 + ["forward"]*9):
            g.update(pose, 1 + i/16)
        self.assertEqual(g.update("forward", 3.0), "stop")

    def test_serial_guard(self):
        for cmd in ("go forward", "keep left", "run 1 40 500"):
            with self.assertRaises(ValueError):
                at32_serial.validate_commands(["arm", cmd])


class FakeSerial:
    def __init__(self, replies):
        self.replies = list(replies)
        self.writes = []

    def write(self, data):
        self.writes.append(data)
        return len(data)

    def readline(self):
        return (self.replies.pop(0) + "\r\n").encode()

    def reset_input_buffer(self):
        pass


class Protocol(unittest.TestCase):
    @patch("gesture_drive.time.sleep")
    @patch("gesture_drive.time.monotonic", return_value=2.0)
    def test_exchange(self, *_):
        port = FakeSerial(["STOP command", "ENC 0 0 0 0", "GESTURE4 V2.0 idle",
                           "ARMED", "RUN", "KEEP", "STOP tmr6", "STOP command"])
        link = Link(port)
        link.connect()
        link.execute("go left", 1.95)
        link.execute("keep left", 2)
        link.stop()
        self.assertEqual(port.writes, [b"stop\n", b"status\n", b"arm\n",
                                       b"go left\n", b"keep left\n", b"stop\n"])

    @patch("gesture_drive.time.sleep")
    def test_wrong_version_and_stale_frame(self, *_):
        for reply in ("MOTOR STOPPED (command)", "GESTURE4 V2.0 settling", "ERR stopped"):
            port = FakeSerial(["STOP command", reply])
            with self.assertRaises(RuntimeError):
                Link(port).connect()
            self.assertEqual(port.writes, [b"stop\n", b"status\n"])
        port = FakeSerial(["ARMED"])
        with self.assertRaises(RuntimeError):
            Link(port).execute("go forward", -1)
        self.assertEqual(port.writes, [b"arm\n"])
