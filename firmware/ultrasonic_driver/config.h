#pragma once

#include <stdint.h>

// ---------------------------------------------------------------------------
// Feature switches. Change them here, then re-upload.
// ---------------------------------------------------------------------------
#ifndef SIMULATE_SENSOR
#define SIMULATE_SENSOR 0          // 1 = fake a surge instead of reading the sensor
#endif
#ifndef SIREN_ENABLED
#define SIREN_ENABLED 1            // 0 = keep the campsite siren silent on the bench (lights still work)
#endif
#ifndef ENABLE_AUDIO_AI
#define ENABLE_AUDIO_AI 0          // audio model not integrated yet
#endif
#ifndef ENABLE_BATTERY_MONITOR
#define ENABLE_BATTERY_MONITOR 0   // turn on once the divider is wired
#endif

// ---------------------------------------------------------------------------
// Timing
// ---------------------------------------------------------------------------
constexpr uint32_t READ_INTERVAL_MS  = 2000;  // one water-level reading every 2 s
constexpr uint8_t  PINGS_PER_READING = 5;     // median of 5 pings rejects splashes
constexpr uint32_t PING_GAP_MS       = 20;    // auto mode: the sensor sets its own ping rate
constexpr uint32_t ECHO_TIMEOUT_US   = 200000;// auto mode: wait up to 200 ms for the next pulse
constexpr uint32_t RATE_WINDOW_MS    = 120000;// rise rate fitted over the last 2 min

// ---------------------------------------------------------------------------
// Sensor geometry - MEASURE THESE ON SITE
// ---------------------------------------------------------------------------
// Vertical distance from the sensor face down to the reference point
// (e.g. the riverbed or a marked gauge zero). Water level = this - distance.
constexpr float SENSOR_HEIGHT_CM = 300.0f;
// Air temperature at the sensor sets the speed of sound (~0.18% per degree,
// so a 10 C error is ~5 cm at 3 m). Typical Malaysian riverside air ~27 C.
constexpr float AIR_TEMP_C = 27.0f;
// JSN-SR04T blind zone and the range that read reliably on the bench.
constexpr float MIN_VALID_DISTANCE_CM = 22.0f;
constexpr float MAX_VALID_DISTANCE_CM = 185.0f;
// A reading needs at least this many good pings out of PINGS_PER_READING.
constexpr uint8_t MIN_GOOD_PINGS = 3;
// Good pings further apart than this = unstable reading, thrown away.
constexpr float MAX_SPREAD_CM = 10.0f;
// Moving average over this many readings, after the median. Smooths ripples
// but adds lag: 3 readings x 2 s = the level trails a real rise by ~2 s.
// Keep it small - a Warning must not be delayed. 1 = no smoothing.
constexpr uint8_t MOVING_AVERAGE_READINGS = 3;

// ---------------------------------------------------------------------------
// Alarm thresholds - PLACEHOLDERS. Set from site measurements and testing.
// ---------------------------------------------------------------------------
constexpr float    ADVISORY_LEVEL_CM          = 80.0f;
constexpr float    DANGER_LEVEL_CM            = 110.0f;
constexpr float    ADVISORY_RATE_CM_PER_MIN   = 3.0f;
constexpr float    WARNING_RATE_CM_PER_MIN    = 6.0f;
constexpr uint8_t  CONFIRM_FAST_READINGS      = 3;   // fast rise must repeat before Warning
constexpr uint8_t  FAULT_AFTER_BAD_READINGS   = 5;   // ~10 s of bad data = Sensor Fault
constexpr float    CLEAR_MARGIN_CM            = 10.0f;
constexpr uint32_t CLEAR_HOLD_MS              = 15UL * 60UL * 1000UL; // calm for 15 min to stand down

// ---------------------------------------------------------------------------
// Siren patterns (campsite node)
// ---------------------------------------------------------------------------
constexpr bool     SIREN_ACTIVE_HIGH        = true;   // HIGH on the gate = siren on
constexpr uint32_t SIREN_ON_MS              = 30000;  // Warning: 30 s on...
constexpr uint32_t SIREN_OFF_MS             = 10000;  // ...10 s off, repeating
constexpr uint32_t FAULT_CHIRP_MS           = 200;
constexpr uint32_t FAULT_CHIRP_INTERVAL_MS  = 10UL * 60UL * 1000UL;

// Battery divider: volts at the battery = ADC volts * this ratio.
constexpr float BATTERY_DIVIDER_RATIO = 5.0f; // e.g. 40k / 10k divider for a 12.8 V pack

// ---------------------------------------------------------------------------
// LoRa link between the upstream node and the campsite node.
// Both boards must use the same radio settings or they will not hear each other.
// ---------------------------------------------------------------------------
// Malaysia uses the AS923 band (919-924 MHz). Buy SX1276/RFM95-type modules for
// this band - 433 MHz or 868 MHz modules will not work here.
constexpr long     LORA_FREQUENCY_HZ    = 923200000;
constexpr int      LORA_SPREADING_FACTOR = 9;      // higher = longer range, slower (7-12)
constexpr long     LORA_BANDWIDTH_HZ    = 125000;
constexpr int      LORA_CODING_RATE_4_X = 5;       // 4/5
constexpr int      LORA_TX_POWER_DBM    = 14;      // keep within the local power limit
constexpr int      LORA_SYNC_WORD       = 0x12;    // private LoRa networks

constexpr uint8_t  NODE_ID_UPSTREAM     = 1;
constexpr uint32_t HEARTBEAT_MS         = 30000;   // send status every 30 s when calm...
constexpr uint32_t HEARTBEAT_ALERT_MS   = 10000;   // ...every 10 s during Advisory/Warning/Fault
                                                   // (and at once whenever the state changes)

// ---------------------------------------------------------------------------
// Campsite node
// ---------------------------------------------------------------------------
// No valid message for this long = link lost (offline light + chirp).
// About 3 missed heartbeats, so one lost packet never raises the alarm.
constexpr uint32_t LINK_TIMEOUT_MS      = 95000;
constexpr uint32_t ACK_MUTE_MS          = 5UL * 60UL * 1000UL; // ack button mutes the siren for 5 min
constexpr uint32_t BUTTON_DEBOUNCE_MS   = 50;
constexpr bool     STROBE_ACTIVE_HIGH   = true;
