import importlib.util
import pathlib
import sys
import unittest

path=pathlib.Path(__file__).resolve().parents[1]/"tools"/"benchmark.py"
spec=importlib.util.spec_from_file_location("benchmark",path)
b=importlib.util.module_from_spec(spec)
sys.modules[spec.name]=b
spec.loader.exec_module(b)

def sample(t,kmh,session="1",vehicle=("1","2","3")):
    return b.Sample(t,kmh,session,vehicle)

class BenchmarkTests(unittest.TestCase):
    def test_acceleration_interpolation(self):
        rows=[sample(i/10,i*2) for i in range(52)]
        x=b.benchmark(b.window(rows,0,5.1),"accel",0.5,100)
        self.assertAlmostEqual(x["duration_s"],4.975,places=7)
        self.assertAlmostEqual(x["estimated_path_distance_m"],(100.5/2)/3.6*4.975,places=7)
    def test_braking_interpolation(self):
        rows=[sample(i/10,102-i*2) for i in range(52)]
        x=b.benchmark(b.window(rows,0,5.1),"brake",0.5,100)
        self.assertAlmostEqual(x["duration_s"],4.975,places=7)
    def test_reject_gap(self):
        with self.assertRaisesRegex(ValueError,"discontinuity"):
            b.window([sample(0,0),sample(.1,10),sample(1,20)],0,1)
    def test_reject_vehicle_or_session_change(self):
        for rows in ([sample(0,0),sample(.1,1,"2"),sample(.2,2,"2")],
                     [sample(0,0),sample(.1,1,vehicle=("1","4","3")),sample(.2,2)]):
            with self.assertRaisesRegex(ValueError,"transition"):
                b.window(rows,0,1)
    def test_reject_reversal(self):
        rows=[sample(i/10,s) for i,s in enumerate([0,5,20,10,40,101])]
        with self.assertRaisesRegex(ValueError,"reversed"):
            b.benchmark(rows,"accel")
    def test_incomplete_trial(self):
        with self.assertRaisesRegex(ValueError,"threshold"):
            b.benchmark([sample(0,0),sample(.1,10),sample(.2,20)],"accel")
    def test_peak_not_top_speed(self):
        x=b.benchmark([sample(0,15),sample(.1,20),sample(.2,18)],"peak")
        self.assertEqual(x["peak_speed_kmh"],20)
        self.assertIn("not proven top speed",x["metric"])

if __name__=="__main__":
    unittest.main()
