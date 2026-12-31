"""Link real Python gesture and serial logic to drive.c with fake motor I/O."""
import ctypes as c
import sys
from unittest.mock import patch

from gesture_drive import DIRECTIONS, Gesture, Link


class Board:
    def __init__(self, library):
        self.state = c.create_string_buffer(64)
        self.ms = 0
        self.library = library
        self.library.drive_command.restype = c.c_char_p
        self.library.drive_command.argtypes = [
            c.c_void_p, c.c_char_p, c.c_uint32, c.c_uint32, c.c_bool
        ]

    def reset_input_buffer(self):
        self.reply = b""

    def write(self, data):
        self.reply = self.library.drive_command(self.state, data.strip(), self.ms, 1000, True)
        return len(data)

    def readline(self):
        return self.reply + b"\r\n"


def simulate(library, direction):
    peer = Board(library)
    link = Link(peer)
    trigger = Gesture()
    with patch("time.sleep"), patch("time.monotonic", side_effect=lambda: peer.ms / 1000):
        link.connect()
        events = []
        for peer.ms in range(1000, 3500, 50):
            command = trigger.update("fist" if peer.ms < 1700 else direction, peer.ms / 1000)
            if command:
                events.append((peer.ms, command))
                link.execute(command, peer.ms / 1000)
        assert events[0] == (2200, "go " + direction)
        assert events[-1] == (3200, "stop")
        assert all(cmd == "keep " + direction for _, cmd in events[1:-1])
        assert all(0 < b[0] - a[0] < 300 for a, b in zip(events, events[1:]))
        assert library.motor_state() != 0  # MOTOR_RUNNING
        print("PASS", direction)


if __name__ == "__main__":
    for name in DIRECTIONS:
        simulate(c.CDLL(sys.argv[1]), name)
