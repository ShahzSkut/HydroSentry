# HydroSentry: Bench Test Findings and Pitch Demo Plan

Notes to come back to. Written 1 Jan 2027, after the integration test
(`integration serial monitor.txt`).

---

## Part 1: What went wrong in the bench test

### Problem 1: Loud water sounds mostly stay NORMAL

| Cause | What's happening | Confirmed? |
|---|---|---|
| **A. "3 in a row" is too strict** | The AI must say "abnormal" 3 times in a row. One low score resets the count to 0. The AI's score jumps around a lot (0.996 → 0.000 → 0.980), so 3 in a row is rare. The code also checks only every 2 s and throws away the AI result made in between. | Yes, in code and log |
| **B. ADVISORY lasts one reading** | ADVISORY only shows on the exact reading where the score is high. The next low score turns it back to NORMAL. | Yes, in code |
| **C. Phone speaker sounds different** | Phone speakers have almost no bass, and the model was trained on field recordings. | A guess, not proven. The model still gave some phone sounds 0.98+ |

### Problem 2: After the siren stops, the sound doesn't trigger it again

| Cause | What's happening | Confirmed? |
|---|---|---|
| **D. A missing water reading switches off the AI check** | When the ultrasonic reading is missing (`h=---`), the code skips the AI completely. Holding the phone near the mic also puts it in front of the ultrasonic sensor's blind spot, so the reading goes missing. | Yes. The log shows `h=--- | AI_score=0.980 | state=NORMAL` |

---

## Part 2: Fix 1, the most important one

**The sensor can't see closer than about 22 cm.** That's its blind spot.

Right now, if water rises into the blind spot, the code treats it as a
**missing reading**, as if the sensor were broken. So in a real flood:

1. The water rises, and the readings look fine.
2. The water passes the danger level, and the siren turns on. ✅
3. The water keeps rising into the blind spot (under 22 cm).
4. The readings now count as "missing", so the alarm logic stops updating.
5. After about 10 s, the system says **SENSOR_FAULT** instead of **DANGER**. ❌

**Fix 1:** if the water was already high and the readings then disappear,
assume the water got too close and **keep the siren on**.

> In the blind spot the sensor often sends *no echo at all*, which looks the
> same as a broken wire. That's why the fix uses the last good reading
> ("it was already high") rather than just checking "under 22 cm".

**Trade-off:** something blocking the sensor, like a leaf or a spider, could
cause a false alarm. For a flood siren, a false alarm is safer than a missed
one.

---

## Part 3: All suggested fixes

| # | Fix | Effect | Trade-off |
|---|---|---|---|
| 1 | If the water was high and the readings go missing, treat it as danger | Closes the safety gap | Possible false alarm if the sensor is blocked |
| 2 | Keep checking the AI when the water reading is missing | The AI still works while the sensor is blocked | None really |
| 3 | Trigger on "2 of the last 3 abnormal" and use every AI result | One bad score no longer resets everything | Slightly more AI false alarms |
| 4 | Hold ADVISORY for about 10 s after the last abnormal sound | A steadier state that's easier to read | 10 s is a guess (6–15 s is fine) |
| 5 | Record phone or speaker sounds through the INMP441 and add them to Edge Impulse | The model learns how the real mic sounds | Takes recording time |

⚠️ Fixes 1–4 change safety decisions. **Check with Shahizz first.**

---

## Part 4: Showing the judges (without the Serial Monitor)

The judges need to see three things at a glance:
**how high the water is, what the AI hears, and what the system decided.**

### Option A: Live dashboard on the laptop or projector (recommended)

✅ **Built.** See `dashboard/README.md`. Double-click `dashboard/start_dashboard.bat`,
press F11, then click **Connect device**. It has a **Simulation** button for
rehearsing or as a backup.

A web page in Chrome that reads the ESP32's USB output (Chrome's Web
Serial feature) and turns it into:

- a big **water tank graphic** that fills as the water rises
- an **"AI hears" meter** (0–100% abnormal sound)
- a big coloured **status banner**: 🟢 NORMAL / 🟡 ADVISORY / 🔴 WARNING / ⚫ SENSOR FAULT
- a **siren icon** that flashes when the siren is on

Why it's the best option:
- **No firmware changes.** It reads the same lines the Serial Monitor already shows.
- It looks like a real monitoring product, not a debugging screen.
- It works on a projector, so everyone in the room can see it.

### Option B: Lights on the device itself

Three LEDs (green, yellow, red) that copy the state. It's cheap, the judges
can see it from across the table, and it still works if the laptop dies.
It needs 3 free pins plus a small firmware change.

### Option C: Small OLED screen on the device (0.96" SSD1306)

It shows the water level and state right on the box. It looks polished,
but it needs 2 pins, a library and more code. Only worth it if there's time.

**Best combination:** Option A for the audience and the siren for drama.
Add Option B if there's time, as a backup.

---

## Part 5: Live demo script (about 2 minutes)

| Step | You do | Judges see |
|---|---|---|
| 1 | "The river is calm." | 🟢 NORMAL, low water, low AI meter |
| 2 | Slowly lower a flat board (or a tub lid) toward the sensor | The tank fills up and the siren goes off at the danger level 🔴 |
| 3 | Lift it away | The siren stops after its minimum on-time, and the state goes back to 🟢 |
| 4 | "But floods can arrive fast, before the water reaches us. So we also *listen*." Play the flood sound on a **Bluetooth speaker** | The AI meter jumps, 🟡 ADVISORY, then 🔴 WARNING |
| 5 | "We even found and fixed a safety bug in testing." Explain Fix 1 in one sentence | This shows engineering maturity. Judges love it |

### Demo tips
- **Use a Bluetooth speaker, not a phone.** It has more bass, sounds closer to the training data, and gives more reliable AI results.
- **Keep the speaker about 50 cm or more from the ultrasonic sensor**, off to the side, so it doesn't block the sensor (Cause D).
- **Use a flat board for the water**, held straight. An angled object bounces the echo away.
- **Record a backup video** of a successful run in case the live demo misbehaves.
- **Rehearse with Fixes 1–4 applied.** Without them, the AI part of the demo is unreliable.

---

## To-do

- [ ] Get Shahizz's OK on Fixes 1–4
- [ ] Apply the fixes and re-run the bench test with Serial Monitor timestamps on
- [ ] Record speaker sounds through the INMP441 for Edge Impulse (Fix 5)
- [ ] Build the live dashboard (Option A)
- [ ] Rehearse the demo and record a backup video
