"""Offline rehearsal of tools/road_guard_test.py against a fake plugin.

The fake follows the plugin's marker, request, status and event-file protocol
with a crude car model. It exercises the runner's sequencing and reporting; it
proves nothing about the title or the plugin's own guard.
"""
import os
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import road_guard_test as runner  # noqa: E402

HEADER = ("id,tick_ms,event,reason,from,to,engaged,wanted,state,rate,native_duration_s,native_elapsed_s,"
          "simulation_s,wall_ms,request_ms,matched,adjusted,cut_steps,predicted_rpm,redline_rpm,gate,min_gate,"
          "clutch,clutch_target,engine_rpm,shaft_rpm,shaft_valid,cut,stationary,idle_rpm,speed_mps,from_ratio,"
          "to_ratio,peak_rpm,peak_shaft_rpm,pedal").split(",")
RATIOS = [-2.8, 2.76, 1.56, 1.0]
PER_MPS = 87.2  # engine rpm per (m/s x gear ratio), from the recorded road trace
REDLINE, IDLE = 5250.0, 650.0


class FakePlugin(threading.Thread):
    def __init__(self, data, broken_guard=False, broken_pedal=False, broken_cap=False):
        super().__init__(daemon=True)
        self.data, self.broken, self.broken_pedal, self.broken_cap = data, broken_guard, broken_pedal, broken_cap
        self.pedal, self.pedal_until, self.hook, self.pedal_steps = 0.0, 0.0, False, 0
        self.stop_flag = False
        self.speed = 0.0
        self.gear = self.wanted = 1
        self.shift_at = 0.0
        self.coupling_from = 0.0
        self.target_speed = 0.0
        self.active = False
        self.ai = False
        self.seq = 0
        self.events = 0
        self.settle = None
        self.writes = 0
        self.pressed_at = None

    def shaft(self):
        return self.speed * PER_MPS * RATIOS[self.gear]

    def coupling(self, now):
        stock = 0.0 if self.shaft() < 700.0 else min(1.0, 0.3 + (now - self.coupling_from) * 2.5)
        if self.pedal and not self.broken_pedal:
            # The reference's clutch pedal: full below a quarter of travel, open above seven eighths.
            return min(stock, max(0.0, min(1.0, (0.875 - self.pedal) / 0.625)))
        return stock

    def engine(self, now):
        if self.coupling(now) >= 0.95:
            turning = max(IDLE, self.shaft())
        else:
            # A free engine follows the driver's throttle, not the wheels.
            turning = REDLINE * 0.98 if self.pedal >= 1.0 and self.target_speed > self.speed else IDLE
        return turning if self.broken_cap else min(turning, REDLINE)

    def event(self, kind, reason, frm, to, now, peak=0.0, predicted=0.0):
        self.events += 1
        c = self.coupling(now)
        cut = c <= 0.0
        row = dict.fromkeys(HEADER, 0)
        row.update(id=self.events, event=kind, reason=reason, state=1, engaged=self.gear, wanted=self.wanted,
                   redline_rpm=REDLINE, predicted_rpm=round(predicted, 1), gate=0 if cut else 1, clutch=round(c, 3), engine_rpm=round(self.engine(now), 2),
                   shaft_rpm=round(self.shaft(), 2), shaft_valid=1, cut=int(cut), stationary=int(self.speed <= 0.5),
                   idle_rpm=IDLE, speed_mps=round(self.speed, 3), from_ratio=RATIOS[frm],
                   to_ratio=RATIOS[to] if 0 <= to < 4 else 0, peak_rpm=round(peak, 1), peak_shaft_rpm=0, pedal=self.pedal)
        row["from"], row["to"] = frm, to
        path = os.path.join(self.data, "shift-events-fake.csv")
        new = not os.path.exists(path)
        with open(path, "a", newline="") as f:
            if new:
                f.write(",".join(HEADER) + "\n")
            f.write(",".join(str(row[k]) for k in HEADER) + "\n")
        return row

    def request(self, delta, now):
        frm, to = self.gear, self.gear + delta
        if self.gear != self.wanted:
            self.event("rejected", "shift-in-progress", frm, to, now)
            return
        if not 1 <= to <= 3:
            self.event("rejected", "gear-boundary", frm, to, now)
            return
        reason, predicted = "upshift", 0.0
        if delta < 0:
            reason = runner.DOWN
            turning = self.shaft() or self.engine(now)
            predicted = turning * RATIOS[to] / RATIOS[frm]
            if self.broken and predicted > REDLINE:
                self.event("rejected", "downshift-blocked-overrev", frm, to, now, predicted=predicted)
                return
        self.event("request", reason, frm, to, now, predicted=predicted)
        self.wanted = to
        self.shift_at = now + 0.2
        self.writes += 1

    def status(self, now, road, ai):
        step = RATIOS[self.gear - 1] / RATIOS[self.gear] if self.gear > 1 else 0
        c = self.coupling(now)
        fields = dict(token="fake", pid=1, installed=int(self.active), active=int(self.active), fault=0,
                      road=int(road), road_ended=0, ai_drive=int(ai), traffic_off=int(road), traffic_capped=int(road), nearby_vehicles=1, nearby_moving=0, limit_writes=self.writes,
                      limit_restores=self.writes, restore_conflicts=0, timing_conflicts=0, engaged=self.gear,
                      wanted=self.wanted, first=1, settled=int(self.gear == self.wanted), rpm=self.engine(now),
                      redline=REDLINE, clutch_fraction=c, clutch_gate=0 if c <= 0 else 1, torque_cut=int(c <= 0),
                      speed_mps=self.speed, step_down=step, sequence=self.seq, vehicle_lo="aa", vehicle_hi="bb",
                      reason="x", pedal=self.pedal, clutch_hook=int(self.hook), pedal_steps=self.pedal_steps)
        tmp = os.path.join(self.data, "manual-status.tmp")
        with open(tmp, "w") as f:
            f.write("".join("%s=%s\n" % kv for kv in fields.items()))
        try:
            os.replace(tmp, os.path.join(self.data, "manual-status.txt"))
        except OSError:
            pass

    def run(self):
        marker = os.path.join(self.data, runner.MARKER)
        last = time.monotonic()
        next_status = 0.0
        self.status(last, False, False)
        while not self.stop_flag:
            time.sleep(0.02)
            now = time.monotonic()
            dt, last = now - last, now
            present = os.path.exists(marker)
            if present and not self.active:
                self.pressed_at = self.pressed_at or now + 0.5  # the driver's F7
                if now >= self.pressed_at:
                    self.active = True
            if not present and self.active:
                self.active, self.target_speed, self.ai = False, 0.0, False
                next_status = 0.0
            if self.active:
                try:
                    with open(os.path.join(self.data, "manual-request.txt")) as f:
                        token, seq, action = f.read().split()[:3]
                    if int(seq) > self.seq:
                        self.seq = int(seq)
                        if action in ("up", "down"):
                            self.request(1 if action == "up" else -1, now)
                        elif action.startswith("drive-"):
                            self.ai = True
                            self.target_speed = 40.0 if action == "drive-fast" else 10.0
                        elif action == "coast":
                            self.target_speed, self.ai = 0.0, True
                        elif action in ("clutch-in", "clutch-half"):
                            self.pedal = 1.0 if action == "clutch-in" else 0.625
                            self.pedal_until, self.hook = now + 15.0, True
                        elif action == "clutch-out":
                            self.pedal = 0.0
                except (OSError, ValueError):
                    pass
            if self.pedal and (now > self.pedal_until or not self.active):
                self.pedal = 0.0
            if not self.active:
                self.hook = False
            if self.pedal:
                self.pedal_steps += 1
            if self.gear != self.wanted and now >= self.shift_at:
                down = self.wanted < self.gear
                frm, self.gear = self.gear, self.wanted
                self.coupling_from = now
                self.event("complete", "downshift" if down else "upshift", frm, self.gear, now)
                if down:
                    self.settle = (now + 1.0, frm)
            if self.settle and now >= self.settle[0]:
                self.event("settled", "downshift", self.settle[1], self.gear, now, peak=self.engine(now))
                self.settle = None
            if self.target_speed > self.speed and self.pedal < 1.0:
                if self.shaft() < REDLINE - 100:
                    self.speed += dt * 6.0
            elif self.speed > 0:
                self.speed = max(0.0, self.speed - dt * 2.5)
            if now >= next_status:
                next_status = now + 0.2
                if present or self.active or next_status:
                    self.status(now, present and self.active, self.ai)


def rehearse(broken, broken_pedal, broken_cap):
    with tempfile.TemporaryDirectory() as data, tempfile.TemporaryDirectory() as out:
        open(os.path.join(data, "enable-manual-writes"), "w").close()
        fake = FakePlugin(data, broken, broken_pedal, broken_cap)
        fake.start()
        time.sleep(0.3)
        code = runner.main(["--data", data, "--out", out, "--simulated", "--wait-minutes", "0.2",
                            "--run-seconds", "150"])
        assert not os.path.exists(os.path.join(data, runner.CLUTCH_MARKER)), "clutch marker left behind"
        fake.stop_flag = True
        fake.join()
        assert not os.path.exists(os.path.join(data, runner.MARKER)), "marker left behind"
        assert not os.path.exists(os.path.join(data, "manual-request.txt")), "request left behind"
        return code


if __name__ == "__main__":
    broken = "--broken-guard" in sys.argv
    broken_pedal = "--broken-pedal" in sys.argv
    broken_cap = "--broken-cap" in sys.argv
    result = rehearse(broken, broken_pedal, broken_cap)
    print("rehearsal exit code", result)
    # A sound plugin must pass; a refused downshift, a pedal that does nothing
    # or revs over the limit must be caught.
    sys.exit(0 if result == (1 if broken or broken_pedal or broken_cap else 0) else 1)
