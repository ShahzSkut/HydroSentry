# Ultrasonic sensor bench test

Sketch: `firmware/ultrasonic_driver/ultrasonic_driver.ino`. Only the JSN-SR04T
sensor on the ESP32-S3: no mic, no AI, no radio, no siren.

## What you need

- ESP32-S3-N16R8 board on its screw-terminal adapter
- JSN-SR04T sensor (control board + waterproof probe on its cable)
- Jumper wires
- 1 kOhm and 2 kOhm resistors (for the ECHO divider, see below)
- Tape measure
- A bucket of water, a wall or a flat board as a target
- Optional: LED + 220-330 Ohm resistor on GPIO16 (blinks on sensor fault)

## Wiring

| JSN-SR04T pin | ESP32-S3 pin | Notes |
|---|---|---|
| VCC | 5Vin | most JSN-SR04T boards need 5 V |
| GND | GND | |
| TRIG | GPIO1 | |
| ECHO | GPIO2 | **through the divider below** |
| (status LED) | GPIO16 | optional, with a series resistor to GND |

The ECHO pin outputs 5 V when the sensor runs on 5 V. ESP32-S3 pins only take
3.3 V, so a direct wire can damage the board. Use a divider:

```
ECHO ──[1 kOhm]──┬── GPIO2
                 │
              [2 kOhm]
                 │
                GND
```

The mic can stay connected; this sketch does not use pins 4, 5, 6 or 7.

## Arduino IDE settings

Same as the mic test:

| Setting | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| Port | COM8 |
| USB CDC On Boot | Enabled |
| Flash Size | 16MB (128Mb) |
| PSRAM | OPI PSRAM |
| Serial Monitor | 115200 baud |

No extra libraries are needed. This sketch uploads much faster than the AI ones.

## What you should see

At start-up:

```
# HydroSentry ultrasonic driver (JSN-SR04T)
# TRIG GPIO1, ECHO GPIO2 (ECHO through a divider if the sensor outputs 5 V)
# 5 pings per reading, median needs 3 good, moving average over 3 readings
# valid range 25-400 cm, sensor height 300 cm
t_ms,good_pings,median_cm,average_cm,level_cm,air_temp_c
```

Then every 2 seconds, 5 ping lines and one result line:

```
# ping 0: echo 5780 us, 100.3 cm, ok
...
14000,5,100.2,100.4,199.6,27.0
```

| Column | Meaning |
|---|---|
| `good_pings` | how many of the 5 pings worked (want 5, at least 3) |
| `median_cm` | distance from the sensor to the target in this reading |
| `average_cm` | smoothed distance over the last 3 readings |
| `level_cm` | water level = 300 cm minus the distance (assumes the sensor is 3 m above the riverbed) |
| `air_temp_c` | temperature used for the speed of sound |

Ping status words: `ok`, `no_echo` (nothing came back), `too_close` (under
25 cm), `too_far` (over 400 cm).

## Tests

| # | Test | What to do | Pass if | Result |
|---|---|---|---|---|
| 1 | Starts | upload, open Serial Monitor | header prints, readings every 2 s, no reboot | |
| 2 | Accuracy | point at a wall at 50, 100 and 200 cm (tape measure) | `median_cm` within about 2 cm each time | |
| 3 | Steady | leave it pointing at the wall for 1 minute | `median_cm` changes by less than 1 cm | |
| 4 | Water | hold it 50-100 cm above a bucket of water | `good_pings` 4-5, distance matches the tape | |
| 5 | Moving | slowly move a board closer | distance drops smoothly, `average_cm` lags a few seconds | |
| 6 | Blind zone | put the board under 25 cm away | pings show `too_close` | |
| 7 | Fault | unplug the ECHO wire | `no_echo`, then `SENSOR_FAULT` after about 10 s, LED blinks | |
| 8 | Recovery | plug ECHO back in | `SENSOR_RECOVERED`, LED stops | |
| 9 | Temperature | type `35` + Enter, then `27` + Enter | `# air temperature ...` line; distance shifts slightly | |

Take a Serial Monitor screenshot for each test. To save the data, copy the
lines starting with a number into a `.csv` file and open it in Excel.

## If something is wrong

| What you see | Likely cause |
|---|---|
| every ping `no_echo` | ECHO/TRIG swapped or loose, sensor not on 5 V, divider wired wrong |
| distances jump around | target too small or angled; probe cable loose at the control board |
| always about 20-25 cm or `too_close` | probe facing something very close, or water on the probe face |
| nothing printed | USB CDC On Boot not Enabled, or wrong COM port |
| board reboots | sensor drawing too much from USB; try another cable or port |
