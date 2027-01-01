# First integration bench test

Run the raw mic diagnostic first, then the model-only sketch. Rewire the mic
for the integration sketch as noted below before running the combined test:

1. `firmware/i2s_audio_capture/i2s_audio_capture/i2s_audio_capture.ino`: raw mic signal check, no AI library required.
2. `firmware/model_mic_test/model_mic_test.ino`: mic + AI model only.
3. `firmware/integration_test/integration_test.ino`: ultrasonic + mic + AI + siren.

Arduino IDE settings: board **ESP32S3 Dev Module**, Serial Monitor **115200**.
For raw mic test output on the board's USB port, set **Tools → USB CDC On Boot
→ Enabled**.

## Wiring

| Part | ESP32-S3 pin | Notes |
|---|---|---|
| INMP441 SD | GPIO4 | |
| INMP441 L/R | GPIO5 | code holds it LOW = left channel |
| INMP441 WS | GPIO6 | |
| INMP441 SCK | GPIO7 | |
| INMP441 VDD / GND | 3.3 V / GND | **not 5 V** |
| JSN-SR04T TX/ECHO | GPIO10 | sensor in auto mode (pings by itself), no TRIG wire; through a divider/level shifter if ECHO is 5 V |
| Siren MOSFET gate | GPIO9 | 10 kOhm gate-to-ground; siren on its own 12 V supply |
| Status LED | GPIO16 | fast blink = `SENSOR_FAULT`, slow blink = `ADVISORY` (not used for the water `WARNING`) |

Connect all grounds together (ESP32, sensor, MOSFET, 12 V supply).

## Step 1: raw mic test

Upload `i2s_audio_capture`. At 115200 baud, `peak` and `rms` should rise when
you clap or speak near the mic and fall when the room is quiet. If the values
stay at zero or do not react, check the mic's 3.3 V/GND and SD/WS/SCK wires.

## Step 2: model + mic test

The `HydroSentry_inferencing` library (the Edge Impulse model) must be installed
in Arduino IDE: **Sketch → Include Library → Add .ZIP Library** and pick
`ai-model/model_output/ei-hydrosentry-arduino-1.0.2-impulse-#2.zip`. The first
AI upload is slow (several minutes) because the library is large.

Upload `model_mic_test`. About once a second you should see:

```
peak=812 | dsp=45ms nn=12ms | abnormal_water=0.05 ambient_noise=0.80 normal_river=0.15
```

| Check | Pass if | Result |
|---|---|---|
| Model runs | lines keep printing, no reboot | |
| Mic alive | `peak` rises when you clap/talk, falls when quiet | |
| Quiet room | `ambient_noise` is highest | |
| Play a river clip (phone speaker) | `normal_river` is highest | |
| Play an abnormal-water clip | `abnormal_water` above 0.70 | |
| Speed | write down `dsp` and `nn` times | |

If `peak` stays near 0, check the mic wiring. If `peak` is always near 32767
(too loud) or very small, change `AUDIO_SHIFT` in `audio_ai.cpp`: a bigger
number is quieter, a smaller one is louder.

## Step 3: full integration test

Before uploading, move the mic wires to the integration-test pins in the
wiring table. The integration sketch keeps GPIO5/6 for the ultrasonic sensor.

Upload `integration_test`. Every 2 seconds you should see:

```
dist=120.0cm | h=-0.20m | rise=0.000m/s | AI_valid=YES | debris=0.02 | rain=0.05 | mic_peak=640 | state=NORMAL | siren=OFF
```

`dist` is the distance to the target. `h` is the water height, worked out as
1.00 m minus the distance (bench setting), so it can be negative on a desk.
Siren turns on when the target is **40 cm or closer** (`h` at least 0.60 m),
or when the target comes closer fast. It turns off again once the target is
further than 43 cm. Only the water level turns on this long siren.

The AI only gives **short beeps** (3 x 0.5 s, `SIREN_BEEP`, `state=ADVISORY`):
when it has heard **debris AND rain** (each scoring 0.70 or more) within the
last 15 s. It beeps again at most every 10 s while that lasts, and never
while the long siren is on. This needs a model with `debris` and `rain`
labels; with the old model it prints `AUDIO_AI: model needs both debris and
rain labels` and runs on water level only.

The sensor only reads 22-185 cm. Anything else (or readings that jump around
by more than 10 cm) counts as a bad reading; 5 bad readings in a row =
`SENSOR_FAULT`. So keep something within 1.85 m in front of it.

| # | Test | What to do | Pass if | Result |
|---|---|---|---|---|
| 1 | Normal | point sensor at a wall 1-1.8 m away, quiet room | `state=NORMAL`, `siren=OFF` | |
| 2 | Water alarm | bring a board to 40 cm or closer | `SIREN_ON`, siren sounds | |
| 3 | Siren clears | move board away again | siren stays on at least 5 s, then `SIREN_OFF` | |
| 4 | AI advisory | sensor on the far wall, play a rain clip then a debris (falling rocks) clip, within 15 s | `SIREN_BEEP`, short beeps, `state=ADVISORY`, no `SIREN_ON` | |
| 4b | One sound only | play only rain (or only debris) for 30 s | no beeps | |
| 5 | No false alarm | play river, talking or ambient clip for 30 s | no siren, no beeps | |
| 6 | Echo fault | unplug ECHO | `SENSOR_FAULT`, LED blinks, no siren because of it | |
| 7 | Siren load | run siren on 12 V for 30 s | board does not reboot (no `RESET_REASON=BROWNOUT`) | |
| 8 | Mic unplugged | unplug SD wire | `AI_valid=NO`, water alarm (test 2) still works | |

Note: the AI beeps also work while the ultrasonic sensor has no valid echo.

**Demo mode (simulation only):** type `d` in the Serial Monitor and press
Enter. It prints `DEMO_ON: simulated debris + rain (not the AI)`, goes to
`ADVISORY` and beeps (again every 10 s). Type `d` again to stop: `DEMO_OFF`,
and it is back to `NORMAL` at the next reading. Use it only as a backup in a
live demo, and say that it is simulated.

**Steady-rain rule:** rain only counts when at least 3 of the last 5 AI
windows (about 5 s) score rain 0.70 or more, so a single window of mic hiss
is ignored. Change `AUDIO_AI_RAIN_WINDOWS` / `AUDIO_AI_RAIN_MIN_WINDOWS` in
`audio_ai.h`. `mic_rms` (average loudness) is printed for reference only.

Take a Serial Monitor screenshot or short phone video for each test.

## Things to write down

- Any reboots and the `RESET_REASON` printed after them
- Wrong AI guesses (which sound, what it said)
- How long from the sound starting to `SIREN_ON` or `SIREN_BEEP`
- Any noisy or jumping `h` values
