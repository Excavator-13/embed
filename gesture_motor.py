"""Camera → MediaPipe Hands → one bounded M4 pulse. Dry run by default."""
import argparse
import math
import time
from contextlib import ExitStack

PWM = 65
DURATION_MS = 1000
ACK_GRACE = 0.3
RUN = f"run 4 {PWM} {DURATION_MS}"
RUN_ACK = f"MOTOR RUN wheel=4 pwm={PWM} duration_ms={DURATION_MS}".encode("ascii")
STOP = "stop"
HOLD = 0.5
MAX_GAP = 0.25


def classify(hands):
    """Use 3D world landmarks so bending tests don't depend on camera roll."""
    if not hands or len(hands) != 1:
        return "unknown"
    points = [(p.x, p.y, p.z) for p in hands[0].landmark]
    if len(points) != 21 or not all(math.isfinite(x) for p in points for x in p):
        return "unknown"
    states = []
    # Thumb position is unconstrained. Reject ambiguous bends in the other fingers.
    for base in (5, 9, 13, 17):
        root, joint, _, tip = points[base:base + 4]
        a, b = math.dist(root, joint), math.dist(joint, tip)
        if min(a, b) < 1e-5:
            return "unknown"
        cosine = (a*a + b*b - math.dist(root, tip)**2) / (2*a*b)
        reach = math.dist(points[0], tip) - math.dist(points[0], joint)
        if cosine < -0.8 and reach > 0:
            states.append(True)
        elif cosine > -0.3 and reach < 0:
            states.append(False)
        elif base == 5:
            states.append(None)
        else:
            return "unknown"
    if states == [None, False, False, False]:
        return "transition"
    if states == [False] * 4:
        return "fist"
    return "index" if states == [True, False, False, False] else "unknown"


class Trigger:
    def __init__(self):
        self.last = None
        self.pose = "unknown"
        self.since = 0
        self.armed = False
        self.active = False

    def update(self, pose, now):
        if self.last is not None and now - self.last > MAX_GAP:
            pose = "unknown"
        self.last = now
        if pose != self.pose:
            self.pose, self.since = pose, now
        if pose == "unknown" or (pose == "transition" and now - self.since > MAX_GAP):
            self.armed = False
        if self.active and pose != "index":
            self.active = False
            return STOP
        if now - self.since >= HOLD:
            if pose == "fist":
                self.armed = True
            elif pose == "index" and self.armed:
                self.armed, self.active = False, True
                return RUN
        return None


class Motor:
    def __init__(self, port=None):
        self.port = port
        self.deadline = None
        self.started = False

    def send(self, command):
        if self.port is None:
            print("DRY", command, flush=True)
            return
        payload = (command + "\n").encode("ascii")
        if self.port.write(payload) != len(payload):
            raise OSError("串口写入不完整")
        print("TX", command, flush=True)

    def stop(self):
        self.send(STOP)
        self.deadline = None
        if self.port is None:
            return
        end = time.monotonic() + 0.8
        while time.monotonic() < end:
            if self.port.readline().strip() == b"MOTOR STOPPED (command)":
                print("RX MOTOR STOPPED (command)", flush=True)
                return
        raise RuntimeError("未收到停车回执，请立即断电检查")

    def run(self):
        if self.deadline is not None:
            raise RuntimeError("上一动作未确认结束")
        if self.port is not None:
            self.port.reset_input_buffer()
        self.started = False
        self.deadline = time.monotonic() + DURATION_MS / 1000 + ACK_GRACE
        self.send(RUN)

    def poll(self):
        if self.deadline is None:
            return
        if self.port is None:
            if time.monotonic() >= self.deadline - ACK_GRACE:
                self.deadline = None
                print("DRY timed stop", flush=True)
            return
        # The board also streams encoder lines. Only accept this pulse's replies.
        for _ in range(64):
            if not self.port.in_waiting:
                break
            line = self.port.readline().strip()
            if line == RUN_ACK:
                self.started = True
                print("RX", line.decode(), flush=True)
            elif line == b"MOTOR STOPPED (timed) source=tmr6" and self.started:
                self.deadline = None
                print("RX", line.decode(), flush=True)
                return
            elif line.startswith((b"M1 ", b"M2 ", b"M3 ", b"M4 ")):
                print("RX", line.decode("ascii", "replace"), flush=True)
            elif line.startswith((b"MOTOR", b"Motor", b"Invalid", b"RX error")):
                raise RuntimeError("电机回执异常: %r" % line)
        if time.monotonic() >= self.deadline:
            raise RuntimeError("未确认 M4 启动及 TMR6 停车")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="仅加载模型并推理空白帧")
    parser.add_argument("--camera", type=int, default=0)
    parser.add_argument("--port", help="底盘 USART1，例如 /dev/myserial 或 COM5")
    parser.add_argument("--allow-run", action="store_true", help="确认断开充电器、四轮悬空、电压 ≥10.2 V")
    parser.add_argument("--once", action="store_true", help="一次运行结束或提前停车后退出")
    parser.add_argument("--preview", action="store_true", help="显示画面，按 q 退出")
    args = parser.parse_args()
    if args.check and (args.port or args.allow_run):
        parser.error("--check 不使用串口")
    if bool(args.port) != args.allow_run:
        parser.error("实车需同时指定 --port 和 --allow-run，预演请省略两者")

    import cv2
    import mediapipe as mp
    with ExitStack() as stack:
        hands = stack.enter_context(mp.solutions.hands.Hands(
            max_num_hands=2, model_complexity=0,
            min_detection_confidence=0.75, min_tracking_confidence=0.7))
        if args.check:
            import numpy as np
            result = hands.process(np.zeros((480, 640, 3), dtype=np.uint8))
            if classify(result.multi_hand_world_landmarks) != "unknown":
                raise RuntimeError("空白帧被误识别")
            print("Hands OK", mp.__version__, "OpenCV", cv2.__version__)
            return
        camera = cv2.VideoCapture(args.camera)
        stack.callback(camera.release)
        if not camera.isOpened():
            raise RuntimeError("无法打开摄像头")
        camera.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        if args.preview:
            stack.callback(cv2.destroyAllWindows)
        port = None
        if args.allow_run:
            from at32_serial import open_serial_port
            port = stack.enter_context(open_serial_port(args.port, timeout=0.03, write_timeout=0.1))
        motor = Motor(port)
        stack.callback(motor.stop)
        if port is not None:
            port.reset_input_buffer()
        motor.stop()
        trigger = Trigger()
        fired = False
        previous = None
        while True:
            start = time.monotonic()
            ok, frame = camera.read()
            if not ok:
                raise RuntimeError("摄像头读取失败")
            result = hands.process(cv2.cvtColor(frame, cv2.COLOR_BGR2RGB))
            pose = classify(result.multi_hand_world_landmarks)
            now = time.monotonic()
            if now - start > MAX_GAP:
                pose = "unknown"
            command = trigger.update(pose, now)
            if command == STOP:
                motor.stop()
            elif command == RUN:
                motor.run()
                fired = True
            motor.poll()
            if motor.deadline is None:
                trigger.active = False
                if fired and args.once:
                    break
            label = trigger.pose + (" ARMED" if trigger.armed else " LOCKED")
            if label != previous:
                print(label, flush=True)
                previous = label
            if args.preview:
                cv2.putText(frame, label, (12, 36), cv2.FONT_HERSHEY_SIMPLEX, 0.8, (0, 230, 0), 2)
                cv2.imshow("M4 gesture", frame)
                if cv2.waitKey(1) & 0xff == ord("q"):
                    break


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
