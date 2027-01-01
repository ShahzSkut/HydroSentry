# HydroSentry Live Dashboard

A full-screen page for the pitch. It shows the ESP32's water level, the AI's sound
score and the alarm state, read live over the USB cable. It works with **no internet**.

## Show it on the monitor

1. Plug the ESP32 (running `firmware/integration_test`) into the laptop.
2. **Close the Arduino Serial Monitor.** Only one program can use the USB port.
3. Double-click **`start_dashboard.bat`**. A Chrome window opens.
4. Drag the window onto the monitor and press **F11** for full screen.
5. Click **Connect device** and pick the ESP32's port (usually "USB JTAG/serial"
   or a COM port).

If the ESP32 resets or the cable wiggles, the page reconnects on its own.

## Rehearse without the board

Click **Simulation**. It plays a scripted story: calm river, then water rising
past the danger line (siren), then clearing, then a flood roar that the AI hears
(WATCH, then FLOOD WARNING). A yellow **SIMULATION** badge stays on screen so
nobody mistakes it for live data. Use it as a backup if the hardware fails on
the day. Tell the judges it is a simulation.

Keyboard shortcuts (click the page once first): **C** connect or disconnect,
**S** start or stop the simulation.

## What the screen shows

| Area | Meaning |
|---|---|
| Big banner | What the system decided: ALL CLEAR / WATCH / FLOOD WARNING / SENSOR CHECK, and the siren |
| River level | Animated tank with the danger line and the sensor's blind spot |
| AI listening | How sure the AI is that the sound is a flood, with the 70% alarm line and the last 2 minutes |
| What sounds the siren | The three rules. Each one lights up red when it is true |
| Status bar | Colour of every reading over the last 2 minutes |

The dashboard only **displays** what the firmware decided. It makes no safety
decisions itself.

## After changing code or firmware numbers

- If firmware thresholds change (danger level, AI threshold, "3 in a row"),
  update `lib/config.dart` to match.
- Rebuild with **`build_dashboard.bat`**.
- Run the tests with `flutter test`. They check the parser against the saved log
  `../integration serial monitor.txt`.
