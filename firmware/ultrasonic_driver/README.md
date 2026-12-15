# Ultrasonic driver (JSN-SR04T)

Reads the water distance with a JSN-SR04T waterproof ultrasonic sensor on an ESP32-S3, converts it to water level, and smooths it.

## What it does, every 2 seconds

1. **Ping** the sensor 5 times: 20 us trigger pulse, then time the echo (`jsn_sr04t.cpp`). Pings are at least 60 ms apart so old echoes die out.
2. **Reject bad pings**: no echo (timed out), too close (inside the 25 cm blind zone) or too far (over 450 cm). A bad ping is never turned into a made-up distance.
3. **Convert** echo time to distance: `distance = echo time x speed of sound / 2`. The speed of sound is corrected for air temperature (`level_math.cpp`).
4. **Median** of the good pings, which throws away splashes. At least 3 of the 5 must be good.
5. **Moving average** over the last 3 readings to take out ripples (`moving_average.cpp`).
6. **Water level** = sensor height - distance.
7. **Print** each ping and one CSV line: `t_ms,good_pings,median_cm,average_cm,level_cm,air_temp_c`

## Files

| File | What it is |
| --- | --- |
| `ultrasonic_driver.ino` | The sketch: setup, loop, serial output |
| `jsn_sr04t.h/.cpp` | The driver: trigger, echo timing, range checks, median of several pings |
| `level_math.h/.cpp` | Echo time to distance, speed of sound vs temperature, distance to level, median |
| `moving_average.h/.cpp` | Moving-average filter |
| `config.h` | Numbers to tune: sensor height, air temperature, valid range, pings per reading |
| `pins_upstream.h`, `pins_shared.h` | Pin map (TRIG GPIO5, ECHO GPIO6) |

## Run it

1. Arduino IDE: install **esp32 by Espressif Systems** (Boards Manager).
2. File -> Open -> `ultrasonic_driver.ino`. Board: **ESP32S3 Dev Module**.
3. Wire TRIG to GPIO5 and ECHO to GPIO6. **ESP32-S3 pins are not 5 V tolerant**: if ECHO outputs 5 V, put a voltage divider (e.g. 1k / 2k) on it.
4. Upload, then open the Serial Monitor at **115200** baud.
5. Type an air temperature such as `31.5` + Enter to change the speed-of-sound correction.

## Check over a bucket of water

- Readings match a tape measure within ~1 cm.
- Nothing reads under 25 cm (the blind zone).
- Pulling the ECHO wire gives `no_echo`, not a fake distance.

Before field use, measure `SENSOR_HEIGHT_CM` (sensor face to your zero mark) and set it in `config.h`.

## Tested without hardware

- 12 laptop tests with a fake sensor: trigger pulse length, ping spacing, echo timeout, no echo, blind zone, out of range, temperature correction, median rejecting splashes.
- The level maths and moving average have their own laptop tests.
- Ran in the Wokwi simulator with an HC-SR04 (pinged the same way as the JSN-SR04T).
