# OpenDPS Emulator

Runs the real OpenDPS firmware (UI, power control, settings storage) on a PC.
The display is emulated pixel for pixel and the power stage is modelled from
what the firmware programs: the two DAC registers and the output enable pin,
converted with the model's factory calibration. Tests therefore check the
voltage that would appear on the output terminals, not what the UI claims.

```
make                 # ./dpsemu: DPS3005 with the presets firmware
make test            # presets tests, then the stock tests below
make stock           # ./dpsemu-stock: the CV and CC functions
make test-stock FW_DIR=<unmodified opendps/opendps tree>
                     # emulator self test against stock OpenDPS
./dpsemu -u          # interactive: real time, UDP comms on port 5005 for dpsctl
```

The build needs a 32 bit capable gcc (`gcc-multilib`).

## Scripted interface

The emulator reads one command per line on stdin and answers `OK` (or
`ERR ...`). A command runs only once the firmware has handled every event of
the previous one. By default time is virtual and only advances with `wait`,
so runs are deterministic. With `-u` time follows the real clock, `wait`
returns at once and dpsctl can connect at the same time:

```
% dpsctl -d 127.0.0.1 -F
Selected OpenDPS supports the cv and cc functions.
```

| Command | Effect |
|---|---|
| `m1`, `m2`, `m1m2`, `sel`, `on`, `press`, `left`, `right` [`long`] | Button, encoder press or turn |
| `leftset`, `rightset` | Encoder turned while pressed |
| `wait <ms>` | Run the firmware for that much virtual time |
| `vin <mV>` | Input supply voltage (default 32000) |
| `load <ohm>` | Resistive load on the output, 0 = open |
| `state` | `STATE out= vout_mv= iout_ma= ilimit_ma= cc= ocp_ma= vin_mv= dac_v= dac_i= t=` |
| `shot <file.ppm>` | Save the display |
| `quit` | Exit |

`tests/dpsemu.py` wraps this for Python tests. Set `SHOTS_DIR` to keep the
screenshots the tests take.
