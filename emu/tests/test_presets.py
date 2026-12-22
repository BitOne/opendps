"""Automated tests of the presets firmware, run on the emulator.

The expected voltages come from the requirements below, not from the firmware
source, and the output is measured on the emulated power stage: the voltage
the DAC and output switch programmed by the firmware would put on the terminals.
Run with: make test
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(__file__))
from dpsemu import Emulator, V_DAC_LSB_MV, shots_dir  # noqa: E402

BINARY = sys.argv.pop(1) if len(sys.argv) > 1 else "./dpsemu"

# (name, output mV, default current limit mA), in encoder order
PRESETS = [
    ("CHARGER", 12000, 3000),
    ("PINECIL", 17200, 3500),
    ("LIPO 1S", 4200, 2000),
    ("LIPO 2S", 8400, 2000),
    ("LIPO 3S", 12600, 2000),
    ("LIPO 4S", 16800, 2000),
    ("5V LOGIC", 5000, 1000),
    ("3.3V LOGIC", 3300, 500),
    ("CUSTOM", 5000, 500),
]
CUSTOM = len(PRESETS) - 1
PINECIL = 1
LIPO_3S = 4
LIPO_4S = 5
# The DPS is powered from a 19 V laptop supply: 17.27 V max out, so the
# Pinecil preset (12 V to 19 V) gives 17.2 V
PINECIL_MV = 17200
VIN_MV = 19000
# DPS3005 current DAC: 0.653 LSB per mA, ~1.5 mA per LSB
I_TOLERANCE_MA = 3


def pixels_in_rows(path, y0, y1, match):
    """Count pixels between rows y0 and y1 of a PPM screenshot matching match(r, g, b)"""
    with open(path, "rb") as f:
        data = f.read()
    px = data[data.index(b"255\n") + 4:]
    count = 0
    for y in range(y0, y1):
        for x in range(128):
            r, g, b = px[(y * 128 + x) * 3:(y * 128 + x) * 3 + 3]
            count += bool(match(r, g, b))
    return count


def pixels_in_box(path, x0, y0, x1, y1, match):
    """Count pixels in the box x0 <= x < x1, y0 <= y < y1 of a PPM screenshot matching match(r, g, b)"""
    with open(path, "rb") as f:
        data = f.read()
    px = data[data.index(b"255\n") + 4:]
    count = 0
    for y in range(y0, y1):
        for x in range(x0, x1):
            r, g, b = px[(y * 128 + x) * 3:(y * 128 + x) * 3 + 3]
            count += bool(match(r, g, b))
    return count


def white(r, g, b):
    return r > 230 and g > 230 and b > 230


def yellow(r, g, b):
    return r > 180 and g > 180 and b < 80


class PresetsTest(unittest.TestCase):
    def setUp(self):
        self.e = Emulator(BINARY)
        self.e.vin(VIN_MV)
        self.is_open = False

    def tearDown(self):
        self.e.close()
        self.e.proc.stdin.close()
        self.e.proc.stdout.close()

    def reboot(self):
        past = self.e.past
        self.e.close()
        self.e.proc.stdin.close()
        self.e.proc.stdout.close()
        self.e = Emulator(BINARY, past=past)
        self.e.vin(VIN_MV)
        self.is_open = False

    def select(self, idx):
        """On the grid, M1 goes to the first preset, then the encoder steps forward"""
        self.e.press("m1")
        self.e.press("right", idx)

    def open(self, idx):
        """Go back to the grid if a preset is open, then open preset idx with SET"""
        if self.is_open:
            self.e.press("sel")
        self.select(idx)
        self.e.press("sel")
        self.is_open = True

    def close(self):
        self.e.press("sel")
        self.is_open = False

    def on(self):
        self.e.press("on", settle=300)
        return self.e.state()

    def off(self):
        self.e.press("on", settle=300)
        self.assertOff()

    def assertOutput(self, target_mv, state=None):
        s = state or self.e.state()
        self.assertEqual(s["out"], 1, f"output should be on: {s}")
        self.assertLessEqual(abs(s["vout_mv"] - target_mv), V_DAC_LSB_MV,
                             f"expected {target_mv} mV at the terminals: {s}")
        return s

    def assertOff(self, state=None):
        s = state or self.e.state()
        self.assertEqual(s["out"], 0, f"output should be off: {s}")
        self.assertEqual(s["vout_mv"], 0, s)

    def assertLimit(self, ma, state=None):
        """The current limit programmed into the power stage (constant current)"""
        s = state or self.e.state()
        self.assertLessEqual(abs(s["ilimit_ma"] - ma), I_TOLERANCE_MA, f"expected a {ma} mA limit: {s}")
        return s

    def message_line(self, match):
        path = os.path.join(self.e.tmp, "msg.ppm")
        self.e.shot(path)
        return pixels_in_rows(path, 98, 113, match)

    def shot(self, name):
        if shots_dir():
            self.e.shot(os.path.join(shots_dir(), name + ".ppm"))

    # Every preset outputs its voltage

    def test_boots_with_output_off(self):
        self.assertOff()
        self.shot("boot")

    def test_each_preset_outputs_its_voltage(self):
        for idx, (name, mv, ma) in enumerate(PRESETS):
            with self.subTest(preset=name):
                self.open(idx)
                self.assertOff()
                s = self.assertOutput(mv, self.on())
                self.assertLimit(ma, s)
                self.shot("on_" + name.replace(" ", "_").replace(".", "_"))
                self.off()

    def test_m1_and_m2_shortcuts(self):
        self.e.press("right", 5)
        self.e.press("m1")
        self.e.press("sel")
        self.assertOutput(12000, self.on())
        self.e.press("m2", settle=300)
        self.assertOff()
        self.assertOutput(PINECIL_MV, self.on())

    def test_encoder_stops_at_both_ends(self):
        self.e.press("left", 3)
        self.e.press("sel")
        self.assertOutput(PRESETS[0][1], self.on())
        self.off()
        self.e.press("sel")
        self.e.press("right", len(PRESETS) + 5)
        self.e.press("sel")
        self.assertOutput(PRESETS[CUSTOM][1], self.on())

    # Grid and open preset

    def frame_pixels(self, idx, edge=0):
        """White pixels on the top edge of the frame of grid cell idx, or on its bottom edge with edge=33"""
        path = os.path.join(self.e.tmp, "grid.ppm")
        self.e.shot(path)
        x, y = 6 + (idx % 3) * 42, (idx // 3) * 33 + edge
        return pixels_in_box(path, x - 2, y, x + 33, y + 1, white)

    def test_overview_frames_the_selected_preset(self):
        self.assertGreater(self.frame_pixels(0), 30)
        self.assertGreater(self.frame_pixels(0, 33), 30, "the cell below does not erase the bottom edge")
        self.assertEqual(self.frame_pixels(LIPO_3S), 0)
        self.e.press("right", LIPO_3S)
        self.assertEqual(self.frame_pixels(0), 0)
        self.assertGreater(self.frame_pixels(LIPO_3S), 30)
        self.e.press("sel")
        self.assertEqual(self.frame_pixels(LIPO_3S), 0, "the preset screen replaces the overview")
        self.assertOutput(12600, self.on())
        self.off()
        self.assertEqual(self.frame_pixels(LIPO_3S), 0, "the preset stays open when the output goes off")
        self.e.press("sel")
        self.assertGreater(self.frame_pixels(LIPO_3S), 30, "back to the overview")
        self.assertGreater(self.frame_pixels(LIPO_3S, 33), 30, "the whole frame is back")
        self.shot("overview")

    def test_on_is_refused_on_the_grid(self):
        self.select(PINECIL)
        self.assertOff(self.on())
        self.assertGreater(self.message_line(yellow), 30, "PRESS SET FIRST message")
        self.shot("on_refused_on_grid")
        self.e.press("sel")
        self.assertOutput(PINECIL_MV, self.on())

    def test_sel_is_refused_while_on(self):
        self.open(PINECIL)
        self.on()
        self.e.press("sel", settle=300)
        self.assertOutput(PINECIL_MV)
        self.assertEqual(self.frame_pixels(PINECIL), 0, "still on the preset screen")
        self.assertGreater(self.message_line(yellow), 30, "TURN OFF FIRST message")
        self.off()
        self.e.press("sel")
        self.assertGreater(self.frame_pixels(PINECIL), 30, "back to the grid once off")

    def test_m1_m2_keep_the_preset_open(self):
        self.open(LIPO_3S)
        self.e.press("m2")
        self.assertEqual(self.frame_pixels(PINECIL), 0, "the preset screen stays")
        self.assertOutput(PINECIL_MV, self.on())

    def test_on_while_editing_then_off(self):
        """The sequence that reset the DPS: open a preset, edit, ON, OFF, back to the grid"""
        self.open(PINECIL)
        self.e.press("right", 1)
        self.assertLimit(3600, self.assertOutput(PINECIL_MV, self.on()))
        self.off()
        self.close()
        self.assertGreater(self.frame_pixels(PINECIL), 30)

    # Safety: nothing changes by accident while the output is on

    def test_encoder_is_ignored_while_output_on(self):
        self.open(PINECIL)
        self.on()
        self.e.press("right", 10)
        self.e.press("left", 15)
        self.e.wait(300)
        self.assertLimit(3500, self.assertOutput(PINECIL_MV))
        self.assertGreater(self.message_line(yellow), 30, "TURN OFF TO CHANGE message")
        self.shot("encoder_while_on")

    def test_encoder_press_is_ignored_while_output_on(self):
        self.open(PINECIL)
        self.on()
        self.e.press("press")
        self.e.press("right", 3)
        self.e.wait(300)
        self.assertLimit(3500, self.assertOutput(PINECIL_MV))

    def test_m1_m2_switch_output_off_before_changing_preset(self):
        self.open(PINECIL)
        self.on()
        self.e.press("m1", settle=300)
        self.assertOff()
        self.assertOutput(12000, self.on())
        self.e.press("m2", settle=300)
        self.assertOff()

    def test_fixed_preset_voltage_is_not_editable(self):
        """The encoder edits the current limit only, never the voltage of a fixed preset"""
        self.open(PINECIL)
        self.e.press("right", 3)
        self.e.press("press")
        self.e.press("right", 2)
        self.e.press("press")
        self.e.press("right", 1)
        self.assertOutput(PINECIL_MV, self.on())

    def test_refuses_preset_above_input_capability(self):
        self.e.vin(15000)                 # 15 V / 1.1 = 13.6 V max out
        self.open(LIPO_4S)                # 16.8 V
        self.assertOff(self.on())
        self.shot("input_too_low")
        self.open(LIPO_3S)                # 12.6 V is fine
        self.assertOutput(12600, self.on())
        self.off()
        self.e.vin(VIN_MV)
        self.open(LIPO_4S)
        self.assertOutput(16800, self.on())

    def test_pinecil_gives_as_much_as_the_input_allows(self):
        self.open(PINECIL)
        self.e.vin(24000)                 # 21.8 V max out: capped at 19 V
        self.assertOutput(19000, self.on())
        self.off()
        self.e.vin(16000)                 # 14.5 V max out
        self.assertOutput(14500, self.on())
        self.off()
        self.e.vin(13000)                 # 11.8 V max out: below the 12 V floor
        self.assertOff(self.on())
        self.shot("pinecil_input_too_low")

    def test_pinecil_voltage_stays_while_on(self):
        self.open(PINECIL)
        self.assertOutput(PINECIL_MV, self.on())
        self.e.vin(VIN_MV + 2000)
        self.e.wait(300)
        self.assertOutput(PINECIL_MV)
        self.off()
        self.assertOutput(19000, self.on())

    # Current limit

    def test_current_limit_edit_applies_and_keeps_voltage(self):
        self.open(PINECIL)                # the encoder edits the tenths of amps
        self.e.press("right", 2)          # 3.5 A -> 3.7 A
        self.shot("pinecil_limit_edited")
        self.assertLimit(3700, self.assertOutput(PINECIL_MV, self.on()))

    def test_current_limit_capped_at_model_maximum(self):
        self.open(0)
        self.e.press("right", 20)
        self.assertLimit(5000, self.on())

    def test_current_limits_are_per_preset(self):
        self.open(PINECIL)
        self.e.press("left", 5)           # Pinecil 3.0 A
        self.e.press("m1")
        self.e.press("right", 1)          # Charger 3.1 A
        self.assertLimit(3100, self.on())
        self.e.press("m2", settle=300)
        self.assertLimit(3000, self.on())

    def test_current_is_held_at_the_limit(self):
        self.open(PINECIL)
        self.on()
        self.e.load(10)                   # 1.72 A, under the 3.5 A limit
        s = self.assertOutput(PINECIL_MV)
        self.assertEqual(s["cc"], 0, s)
        self.assertAlmostEqual(s["iout_ma"], PINECIL_MV / 10, delta=5)
        self.assertEqual(self.message_line(yellow), 0)
        self.e.load(4)                    # 4.25 A wanted: held at 3.5 A, voltage drops
        s = self.e.state()
        self.assertEqual(s["out"], 1, f"output must stay on: {s}")
        self.assertEqual(s["cc"], 1, s)
        self.assertLessEqual(abs(s["iout_ma"] - 3500), I_TOLERANCE_MA, s)
        self.assertAlmostEqual(s["vout_mv"], 14000, delta=20)
        self.assertGreater(self.message_line(yellow), 30, "CURRENT LIMITED message")
        self.shot("current_limited")
        self.e.load(10)                   # load back under the limit
        s = self.assertOutput(PINECIL_MV)
        self.assertEqual(s["cc"], 0, s)
        self.assertEqual(self.message_line(yellow), 0)

    def test_lipo_simulation_short_circuit(self):
        """A short on the simulated 3S pack stays at the 2 A limit, output on"""
        self.open(LIPO_3S)
        self.on()
        self.e.load(0.05)
        s = self.e.state()
        self.assertEqual(s["out"], 1, s)
        self.assertLessEqual(abs(s["iout_ma"] - 2000), I_TOLERANCE_MA, s)
        self.assertLess(s["vout_mv"], 200, s)

    def test_lower_limit_after_limiting(self):
        self.open(PINECIL)
        self.on()
        self.e.load(2)                    # 8.5 A wanted: held at 3.5 A
        self.off()
        self.e.press("left", 10)          # 3.5 A -> 2.5 A
        self.on()
        s = self.e.state()
        self.assertEqual(s["out"], 1, s)
        self.assertLessEqual(abs(s["iout_ma"] - 2500), I_TOLERANCE_MA, s)
        self.assertAlmostEqual(s["vout_mv"], 5000, delta=20)

    def test_never_trips_off(self):
        """Over current protection is not armed, the limit is held instead"""
        self.open(0)
        self.on()
        self.e.load(0.1)
        self.e.wait(2000)
        s = self.e.state()
        self.assertEqual(s["out"], 1, s)
        self.assertLessEqual(abs(s["iout_ma"] - 3000), I_TOLERANCE_MA, s)

    # Custom preset

    def test_custom_voltage_and_limit_are_editable(self):
        self.open(CUSTOM)                 # the encoder edits the whole volts
        self.e.press("right", 3)          # 5 V -> 8 V
        self.e.press("press")             # tenths of volts
        self.e.press("right", 5)          # 8.5 V
        self.shot("custom_8v5")
        self.e.press("press", 2)          # hundredths, then whole amps
        self.e.press("right", 1)          # 0.5 A -> 1.5 A
        self.e.press("press", 4)          # tenths, hundredths, tens of volts, whole volts
        self.e.press("right", 1)          # 9.5 V
        self.assertLimit(1500, self.assertOutput(9500, self.on()))

    def test_custom_voltage_is_locked_while_on(self):
        self.open(CUSTOM)
        self.on()
        self.e.press("left", 2)
        self.e.wait(300)
        self.assertOutput(5000)

    # Flash

    def test_switching_on_another_preset_writes_no_flash(self):
        self.open(0)
        self.on()
        self.off()
        self.close()
        with open(self.e.past, "rb") as f:
            before = f.read()
        self.open(LIPO_3S)
        self.assertOutput(12600, self.on())
        self.off()
        self.open(PINECIL)
        self.assertOutput(PINECIL_MV, self.on())
        self.off()
        self.close()
        with open(self.e.past, "rb") as f:
            self.assertEqual(f.read(), before)

    def test_settings_survive_power_cycle(self):
        self.open(CUSTOM)
        self.e.press("right", 4)          # custom 9 V
        self.e.press("press", 4)          # tenths of amps
        self.e.press("right", 1)          # custom limit 0.6 A
        self.e.press("m2")
        self.e.press("left", 3)           # Pinecil 3.2 A
        self.close()
        self.reboot()
        self.assertOff()
        self.e.press("sel")
        self.assertOutput(12000, self.on())
        self.e.press("m2", settle=300)
        self.assertLimit(3200, self.assertOutput(PINECIL_MV, self.on()))
        self.off()
        self.is_open = True
        self.open(CUSTOM)
        self.assertLimit(600, self.assertOutput(9000, self.on()))


if __name__ == "__main__":
    unittest.main(verbosity=2)
