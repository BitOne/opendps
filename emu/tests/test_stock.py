"""Emulator self test: unmodified upstream OpenDPS must behave correctly on it.

If these fail on a pristine OpenDPS tree, the emulator is at fault, not OpenDPS.
Run with: make test-stock FW_DIR=<path to upstream opendps/opendps>
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(__file__))
from dpsemu import Emulator, V_DAC_LSB_MV, shots_dir  # noqa: E402

BINARY = sys.argv.pop(1) if len(sys.argv) > 1 else "./dpsemu-stock"


class StockOpenDPS(unittest.TestCase):
    def setUp(self):
        self.e = Emulator(BINARY)

    def tearDown(self):
        self.e.close()
        self.e.proc.stdout.close()
        self.e.proc.stdin.close()

    def assertVout(self, target_mv):
        s = self.e.state()
        self.assertEqual(s["out"], 1, s)
        self.assertLessEqual(abs(s["vout_mv"] - target_mv), V_DAC_LSB_MV, s)
        return s

    def set_cv_voltage(self, volts):
        """CV screen: SEL focuses the voltage on the 1 V digit"""
        self.e.press("sel")
        self.e.press("right", volts)
        self.e.press("sel")

    def set_cv_current_limit(self, amps):
        """SEL focuses the voltage, M2 moves the focus to the current (1 A digit)"""
        self.e.press("sel")
        self.e.press("m2")
        self.e.press("right", amps)
        self.e.press("sel")

    def test_boots_with_output_off(self):
        s = self.e.state()
        self.assertEqual(s["out"], 0)
        self.assertEqual(s["vout_mv"], 0)

    def test_cv_outputs_the_set_voltage(self):
        self.set_cv_voltage(5)
        self.e.press("on", settle=300)
        self.assertVout(5000)
        if shots_dir():
            self.e.shot(os.path.join(shots_dir(), "stock_cv_5v_on.ppm"))

    def test_cv_voltage_change_while_on(self):
        self.set_cv_voltage(5)
        self.e.press("on", settle=300)
        self.e.press("sel")
        self.e.press("right", 7)
        self.e.wait(300)
        self.assertVout(12000)

    def test_off_switches_output_off(self):
        self.set_cv_voltage(5)
        self.e.press("on", settle=300)
        self.e.press("on", settle=300)
        s = self.e.state()
        self.assertEqual(s["out"], 0)
        self.assertEqual(s["vout_mv"], 0)

    def test_cv_measures_the_load_current(self):
        self.set_cv_voltage(5)
        self.set_cv_current_limit(3)
        self.e.press("on", settle=300)
        self.e.load(10)
        s = self.e.state()
        self.assertEqual(s["out"], 1, s)
        self.assertAlmostEqual(s["iout_ma"], 500, delta=5)
        self.assertEqual(s["ocp_ma"], 3000)

    def test_cv_over_current_protection_trips(self):
        self.set_cv_voltage(5)
        self.set_cv_current_limit(3)
        self.e.press("on", settle=300)
        self.e.load(1)                  # 5 A demanded
        s = self.e.state()
        self.assertEqual(s["out"], 0, s)
        self.assertEqual(s["vout_mv"], 0, s)

    def test_cc_mode_limits_current(self):
        self.e.press("rightset", settle=300)   # CV -> CC screen
        self.e.press("sel")                    # focus the voltage limit (10 V digit)
        self.e.press("right", 1)               # 10 V
        self.e.press("m2")                     # focus the current (1 A digit)
        self.e.press("right", 1)               # 1 A
        self.e.press("sel")
        self.e.load(2)
        self.e.press("on", settle=300)
        s = self.e.state()
        self.assertEqual(s["out"], 1, s)
        self.assertEqual(s["cc"], 1, s)                     # 10 V on 2 ohm would be 5 A
        self.assertAlmostEqual(s["iout_ma"], 1000, delta=5)
        self.assertAlmostEqual(s["vout_mv"], 2000, delta=10)

    def test_display_shows_the_ui(self):
        """The framebuffer must contain the voltage digits drawn by tft.c"""
        path = os.path.join(self.e.tmp, "boot.ppm")
        self.e.shot(path)
        with open(path, "rb") as f:
            data = f.read()
        pixels = data[data.index(b"255\n") + 4:]
        lit = sum(1 for i in range(0, len(pixels), 3) if pixels[i:i + 3] != b"\0\0\0")
        self.assertGreater(lit, 500)


if __name__ == "__main__":
    unittest.main(verbosity=2)
