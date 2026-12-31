"""Four-wheel gesture controller for GESTURE4 V2.0. Defaults to camera-only rehearsal."""
import argparse
from contextlib import ExitStack
import math
import time

DIRECTIONS = ("forward", "backward", "left", "right")
VERSION = "GESTURE4 V2.0"
MAX_GAP = 0.20
HOLD = 0.5
KEEP = 0.09


def classify(hands, handedness=None):
    """Use 3D joint angles; require a tucked thumb for four to distinguish an open hand."""
    if not hands or len(hands) != 1:
        return "unknown"
    p = [(q.x, q.y, q.z) for q in hands[0].landmark]
    if len(p) != 21 or not all(math.isfinite(v) for point in p for v in point):
        return "unknown"
    width = math.dist(p[5], p[17])
    if width < 1e-5:
        return "unknown"
    fingers = []
    for base in (5, 9, 13, 17):
        root, joint, _, tip = p[base:base + 4]
        a, b = math.dist(root, joint), math.dist(joint, tip)
        if min(a, b) < 1e-5:
            return "unknown"
        cosine = (a*a + b*b - math.dist(root, tip)**2) / (2*a*b)
        reach = (math.dist(p[0], tip) - math.dist(p[0], joint)) / width
        if cosine < -0.8 and reach > 0.12:
            fingers.append(True)
        elif cosine > -0.3 and reach < 0:
            fingers.append(False)
        else:
            return "transition"
    n = sum(fingers)
    if n == 0:
        return "fist"
    if not all(fingers[:n]):
        return "unknown"
    if n == 3:
        return "unknown"
    if n == 4:
        span = math.dist(p[4], p[17]) / width
        if span > 1.25:
            return "open"
        if span >= 0.85 or math.dist(p[4], p[5]) > width:
            return "unknown"
        if not handedness or len(handedness) != 1 or not handedness[0].classification:
            return "unknown"
        side = handedness[0].classification[0]
        if not 0.85 <= side.score <= 1.0:
            return "unknown"
        return {"Left": "left", "Right": "right"}.get(side.label, "unknown")
    return DIRECTIONS[n - 1]


class Gesture:
    """One movement per fist. A direction change always stops before rearming."""
    def __init__(self):
        self.last = self.since = self.sent = self.start = 0.0
        self.pose = "unknown"
        self.armed = False
        self.motion = None

    def update(self, pose, now):
        if now - self.last > MAX_GAP:
            pose = "unknown"
        self.last = now
        if pose != self.pose:
            self.pose, self.since = pose, now
        stable = now - self.since
        if self.motion:
            if pose != self.motion or now - self.start >= 1.0:
                self.motion = None
                return "stop"
            if now - self.sent >= KEEP and now - self.start < 0.90:
                self.sent = now
                return "keep " + self.motion
            return None
        if pose in ("open", "unknown") or (pose == "transition" and stable > MAX_GAP):
            self.armed = False
        elif stable >= HOLD:
            if pose == "fist":
                self.armed = True
            elif self.armed and pose in DIRECTIONS:
                self.armed = False
                self.motion = pose
                self.start = self.sent = now
                return "go " + pose
        return None


class Link:
    def __init__(self, port):
        self.port = port

    def request(self, command, expected, timeout=0.14):
        data = (command + "\n").encode("ascii")
        if self.port.write(data) != len(data):
            raise OSError("incomplete serial write")
        print("TX", command, flush=True)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            raw = self.port.readline()
            if not raw:
                continue
            line = raw.decode("ascii").strip()
            print("RX", line, flush=True)
            if line.startswith("ENC "):
                continue
            if line == expected:
                return
            if command == "stop" and line.startswith("STOP "):
                continue
            raise RuntimeError("unexpected reply: " + line)
        raise RuntimeError("timeout waiting for " + expected)

    def stop(self):
        self.request("stop", "STOP command", 0.4)

    def connect(self):
        self.port.reset_input_buffer()
        self.stop()
        time.sleep(0.6)
        self.request("status", VERSION + " idle")

    def telemetry(self):
        # Drain idle frames too, so old encoder reports cannot delay a future ACK.
        for _ in range(8):
            if not self.port.in_waiting:
                return
            line = self.port.readline().decode("ascii").strip()
            if line.startswith("ENC "):
                continue
            if line in ("STOP tmr6", "STOP limit"):
                print("RX", line, flush=True)
                return line
            raise RuntimeError("unexpected telemetry: " + line)

    def execute(self, command, frame_time):
        if command.startswith("go "):
            self.request("arm", "ARMED")
            if time.monotonic() - frame_time >= MAX_GAP:
                raise RuntimeError("stale gesture")
            self.request(command, "RUN")
        elif command.startswith("keep "):
            self.request(command, "KEEP")
        else:
            self.stop()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--camera", type=int, default=0)
    parser.add_argument("--preview", action="store_true")
    parser.add_argument("--port", help="GESTURE4 USART1 only, e.g. /dev/myserial")
    parser.add_argument("--probe", action="store_true", help="仅发送 stop、status 并检查版本及静止状态")
    parser.add_argument("--allow-run", action="store_true", help="已拔充电器、悬空四轮、电表至少 10.2 V")
    parser.add_argument("--once", action="store_true", help="一个动作后退出")
    args = parser.parse_args()
    if args.probe:
        if not args.port or args.allow_run:
            parser.error("--probe 需要 --port，且不得与 --allow-run 同用")
        from at32_serial import open_serial_port
        with open_serial_port(args.port, timeout=0.02, write_timeout=0.08) as port:
            Link(port).connect()
        return
    if bool(args.port) != args.allow_run:
        parser.error("实车需同时指定 --port 和 --allow-run，预演省略两者")

    import cv2
    import mediapipe as mp
    with ExitStack() as stack:
        camera = cv2.VideoCapture(args.camera)
        stack.callback(camera.release)
        if not camera.isOpened():
            raise RuntimeError("camera unavailable")
        camera.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        hands = stack.enter_context(mp.solutions.hands.Hands(
            max_num_hands=2, model_complexity=0,
            min_detection_confidence=0.75, min_tracking_confidence=0.7))
        if args.preview:
            stack.callback(cv2.destroyAllWindows)
        link = None
        if args.allow_run:
            from at32_serial import open_serial_port
            port = stack.enter_context(open_serial_port(args.port, timeout=0.02, write_timeout=0.08))
            link = Link(port)
            stack.callback(link.stop)
            link.connect()
        gesture = Gesture()
        previous = None
        while True:
            start = time.monotonic()
            ok, frame = camera.read()
            if not ok:
                raise RuntimeError("camera read failed")
            # MediaPipe Hands labels assume a mirrored selfie image.
            frame = cv2.flip(frame, 1)
            result = hands.process(cv2.cvtColor(frame, cv2.COLOR_BGR2RGB))
            pose = classify(result.multi_hand_world_landmarks, result.multi_handedness)
            now = time.monotonic()
            if link and link.telemetry():
                gesture.motion = None
                gesture.armed = False
                if args.once:
                    break
                continue
            command = gesture.update(pose if now - start < MAX_GAP else "unknown", now)
            if command:
                if link:
                    link.execute(command, start)
                else:
                    print("DRY", command, flush=True)
                if args.once and command == "stop":
                    break
            label = gesture.pose + (" RUN" if gesture.motion else " ARMED" if gesture.armed else " LOCKED")
            if label != previous:
                print(label, flush=True)
                previous = label
            if args.preview:
                cv2.putText(frame, label, (12, 36), cv2.FONT_HERSHEY_SIMPLEX, 0.8, (0, 230, 0), 2)
                cv2.imshow("Gesture4", frame)
                if cv2.waitKey(1) & 0xff == ord("q"):
                    break


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
