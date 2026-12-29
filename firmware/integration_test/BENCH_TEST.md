# First integration bench test

Two sketches, in this order:

1. `firmware/model_mic_test/model_mic_test.ino`: mic + AI model only.
2. `firmware/integration_test/integration_test.ino`: ultrasonic + mic + AI + siren.

The `HydroSentry_inferencing` library (the Edge Impulse model) must be installed
in Arduino IDE first: **Sketch → Include Library → Add .ZIP Library** and pick
`ai-model/model_output/ei-hydrosentry-arduino-1.0.2-impulse-#2.zip`.

Arduino IDE settings: board **ESP32S3 Dev Module**, Serial Monitor **115200**.
The first upload is slow (several minutes) because the AI library is large.

## Wiring

| Part | ESP32-S3 pin | Notes |
|---|---|---|
| INMP441 SD | GPIO4 | |
| INMP441 L/R | GPIO5 | code holds it LOW = left channel |
| INMP441 WS | GPIO6 | |
| INMP441 SCK | GPIO7 | |
| INMP441 VDD / GND | 3.3 V / GND | **not 5 V** |
| JSN-SR04T TRIG | GPIO1 | |
| JSN-SR04T ECHO | GPIO2 | through a divider/level shifter if ECHO is 5 V |
| Siren MOSFET gate | GPIO14 | 10 kOhm gate-to-ground; siren on its own 12 V supply |
| Status LED | GPIO16 | |

Connect all grounds together (ESP32, sensor, MOSFET, 12 V supply).

## Step 1: model + mic test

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

## Step 2: full integration test

Upload `integration_test`. Every 2 seconds you should see:

```
h=0.30m | rise=0.000m/s | AI_valid=YES | AI_score=0.040 | AI_streak=0 | mic_peak=640 | state=NORMAL | siren=OFF
```

`h` is the water height. The sensor is assumed to be 3.00 m above the riverbed,
so on a desk the reading is 3.00 m minus the distance to the target.
Siren turns on when `h` is at least 0.80 m, which means a target closer
than **2.20 m**, or when the water rises fast, or when the AI flags
`abnormal_water` 3 times in a row.

| # | Test | What to do | Pass if | Result |
|---|---|---|---|---|
| 1 | Normal | point sensor at a wall or ceiling 2.3–3.5 m away, quiet room | `state=NORMAL`, `siren=OFF` | |
| 2 | Water alarm | bring a board within about 2 m | `SIREN_ON`, siren sounds | |
| 3 | Siren clears | move board away again | siren stays on at least 5 s, then `SIREN_OFF` | |
| 4 | AI alarm | sensor still on the far wall, play abnormal-water clip for 5+ s | `AI_streak` reaches 3, `SIREN_ON` | |
| 5 | No false alarm | play river or ambient clip for 30 s | siren stays off | |
| 6 | Echo fault | unplug ECHO | `SENSOR_FAULT`, LED blinks, no siren because of it | |
| 7 | Siren load | run siren on 12 V for 30 s | board does not reboot (no `RESET_REASON=BROWNOUT`) | |
| 8 | Mic unplugged | unplug SD wire | `AI_valid=NO`, water alarm (test 2) still works | |

Note: the AI is only used while the ultrasonic sensor has a valid echo. If it
sees nothing (more than 4 m away, or ECHO unplugged) the AI result is ignored.

Take a Serial Monitor screenshot or short phone video for each test.

## Things to write down

- Any reboots and the `RESET_REASON` printed after them
- Wrong AI guesses (which sound, what it said)
- How long from the sound starting to `SIREN_ON`
- Any noisy or jumping `h` values
