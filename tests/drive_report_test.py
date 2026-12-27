"""python tests/drive_report_test.py - the report against a made-up car."""
import io
import math
import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "tools"))
import drive_report as d  # noqa: E402

HEADER = ("tick_ms,model,speed_mps,engine_rpm,redline_rpm,throttle,wheel_rad_s,wheel_radius_m,"
          "gear,shifting,manual,own_gearing,final_drive,gear_ratios\n")


def row(tick, mph, rpm, throttle, gear=1, own=1, final=3.0):
    return f"{tick},ab,{mph / d.MPH},{rpm},6000,{throttle},1,0.33,{gear},0,0,{own},{final},2.0;1.0\n"


def rows_of(text):
    with tempfile.TemporaryDirectory() as folder:
        path = pathlib.Path(folder) / "drive-test.csv"
        path.write_text(HEADER + text)
        return d.read(path)


class Report(unittest.TestCase):
    def test_graph_figure(self):
        # 6000 rpm = 628.32 rad/s; x 0.33 m / (2.0 x 3.0) = 34.56 m/s = 77.3 mph.
        first = rows_of(row(0, 0, 900, 1))[0]
        self.assertAlmostEqual(d.graph_speed(first, 1), 628.3185 * 0.33 / 6 * d.MPH, places=2)

    def test_launch_and_speed_per_rev(self):
        # 10 mph a second from rest, 100 rpm per mph, for 7 s.
        text = "".join(row(t * 100, t, max(900, t * 100), 1) for t in range(71))
        rows = rows_of(text)
        self.assertAlmostEqual(d.launches(rows, 30), 3.0 - 0.1, delta=0.11)
        self.assertAlmostEqual(d.launches(rows, 60), 6.0 - 0.1, delta=0.11)
        # 100 rpm per mph is 60 mph at 6000.
        self.assertAlmostEqual(d.per_rev(rows, 1), 60, delta=0.5)
        mph, _, gaining = d.top_speed(rows)
        self.assertAlmostEqual(mph, 70, delta=0.1)
        self.assertTrue(gaining)

    def test_levelled_off(self):
        text = "".join(row(t * 100, min(t, 50), 3000, 1) for t in range(90))
        self.assertFalse(d.top_speed(rows_of(text))[2])

    def test_lifting_ends_a_launch(self):
        text = "".join(row(t * 100, t, 2000, 0 if 5 <= t < 20 else 1) for t in range(40))
        self.assertIsNone(d.launches(rows_of(text), 30))

    def test_setups_are_kept_apart(self):
        text = row(0, 20, 2000, 1) + row(100, 21, 2100, 1) + row(200, 22, 2000, 1, own=0, final=4.0)
        out = d.report(rows_of(text))
        self.assertIn("the car's own gearing: final 3.000", out)
        self.assertIn("your gearing: final 4.000", out)

    def test_wheelspin(self):
        # The test row's wheel speed is 1 rad/s; give it what a 0.33 m wheel
        # turning twice as fast as the road would.
        rows = rows_of("".join(row(t * 100, 30, 3000, 1) for t in range(10)))
        for r in rows:
            r["wheel"] = 2 * r["speed"] / r["radius"]
        self.assertTrue(d.spinning(rows, 1))
        for r in rows:
            r["wheel"] = r["speed"] / r["radius"]
        self.assertFalse(d.spinning(rows, 1))

    def test_rev_limit(self):
        rows = rows_of("".join(row(t * 100, t, 6000, 1) for t in range(40)))
        self.assertIn("the gearing's limit", d.report(rows))

    def test_half_written_line(self):
        self.assertEqual(len(rows_of(row(0, 20, 2000, 1) + "100,ab,3")), 1)
        self.assertEqual(d.report([]), "Nothing recorded yet.")


if __name__ == "__main__":
    unittest.main()
