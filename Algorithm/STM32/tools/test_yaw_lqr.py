import io
import unittest

from yaw_lqr import identify, read_trace, solve


class TestYaw(unittest.TestCase):
    def setUp(self):
        # Exact synthetic plant, 20 ms clock with rollover.
        self.trace = []
        rate = 0.0
        for i, command in enumerate(([0]*5 + [10]*9 + [-8]*7)*5):
            self.trace.append(((0xffffff00 + i*20) & 0xffffffff, command, rate))
            rate = 0.8*rate + 0.4*command

    def test_input(self):
        expected = [(20, 11.1, -5.11)]
        self.assertEqual(read_trace(io.StringIO("T,0\nY,20,1110,-511\n")), expected)
        self.assertEqual(read_trace(io.StringIO("tick_ms,yaw_pct,rate_dps\n20,11.1,-5.11")), expected)

    def test_fit(self):
        dt, a, b, rmse = identify(self.trace, 1)
        self.assertAlmostEqual(dt, 0.02)
        self.assertAlmostEqual(a, 0.8)
        self.assertAlmostEqual(b, 0.4)
        self.assertLess(rmse, 1e-12)
        k0, k1, poles = solve(dt, a, b, 2, 0.3, 1)
        # Independent dense finite-horizon recursion with 20,000 steps.
        self.assertAlmostEqual(k0, 1.31648841)
        self.assertAlmostEqual(k1, 0.26685828)
        self.assertAlmostEqual(poles[0], 0.96233339)
        self.assertAlmostEqual(poles[1], 0.72039139)

    def test_bad_data(self):
        with self.assertRaises(ValueError):
            identify(self.trace[:5], 1)  # unexcited
        with self.assertRaises(ValueError):
            identify(self.trace[::2], 1)  # missing samples
        with self.assertRaises(ValueError):
            identify([(t, u, -rate) for t, u, rate in self.trace], 1)
        with self.assertRaises(ValueError):
            solve(0.02, 0.8, 0.4, 1, 1, 0)


if __name__ == "__main__":
    unittest.main()
