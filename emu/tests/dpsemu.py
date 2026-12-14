"""Driver for the OpenDPS emulator's scripted stdin interface (see emu/dpsemul.c).

The emulator runs the real firmware UI and power control code. Its power stage
model turns the DAC registers and the output enable pin the firmware programs
into the voltage that would appear on the output terminals, using the model's
factory calibration, so tests check what comes out, not what the UI shows.
"""
import os
import subprocess
import tempfile

# DPS3005 voltage DAC: 0.0761 LSB per mV, so one LSB is ~13.1 mV
V_DAC_LSB_MV = 1 / 0.0761


class Emulator:
    def __init__(self, binary, past=None):
        self.tmp = tempfile.mkdtemp(prefix="dpsemu-")
        self.past = past or os.path.join(self.tmp, "past.bin")
        self.proc = subprocess.Popen([binary, "-p", self.past, "-w"], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, text=True, bufsize=1)
        self.wait(500)  # boot and first UI ticks

    def cmd(self, line):
        self.proc.stdin.write(line + "\n")
        self.proc.stdin.flush()
        state = None
        while True:
            out = self.proc.stdout.readline()
            if not out:
                raise RuntimeError(f"emulator exited during '{line}'")
            out = out.strip()
            if out.startswith("STATE "):
                state = {k: int(v) for k, v in (kv.split("=") for kv in out[6:].split())}
            elif out == "OK":
                return state
            elif out.startswith("ERR"):
                raise RuntimeError(f"'{line}': {out}")

    def press(self, button, times=1, long=False, settle=50):
        for _ in range(times):
            self.cmd(f"{button} long" if long else button)
        self.wait(settle)

    def wait(self, ms):
        self.cmd(f"wait {ms}")

    def state(self):
        return self.cmd("state")

    def vin(self, mv):
        self.cmd(f"vin {mv}")
        self.wait(300)

    def load(self, ohm):
        self.cmd(f"load {ohm}")
        self.wait(300)

    def shot(self, path):
        self.cmd(f"shot {path}")

    def close(self):
        if self.proc.poll() is None:
            self.proc.stdin.write("quit\n")
            self.proc.stdin.flush()
            self.proc.wait(5)


def shots_dir():
    d = os.environ.get("SHOTS_DIR")
    if d:
        os.makedirs(d, exist_ok=True)
    return d
