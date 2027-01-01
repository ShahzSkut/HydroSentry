// Turns the firmware's Serial lines into readings the dashboard can draw.
//
// The two line formats come from evaluateSafety() in integration_test.ino:
//   dist=52.5cm | h=0.48m | rise=0.000m/s | AI_valid=YES | AI_score=0.980 |
//     AI_streak=1 | mic_peak=20196 | state=NORMAL | siren=OFF
//   h=--- (no sensor) | AI_valid=YES | AI_score=0.980 | mic_peak=20196 |
//     state=NORMAL | siren=OFF

import 'package:material_ui/material_ui.dart';

import 'config.dart';

enum AlarmState { normal, advisory, warning, sensorFault, unknown }

AlarmState parseState(String text) => switch (text.trim()) {
  'NORMAL' => AlarmState.normal,
  'ADVISORY' => AlarmState.advisory,
  'WARNING' => AlarmState.warning,
  'SENSOR_FAULT' => AlarmState.sensorFault,
  _ => AlarmState.unknown,
};

class Reading {
  const Reading({
    required this.at,
    required this.levelCm,
    required this.distanceCm,
    required this.riseCmPerS,
    required this.aiValid,
    required this.aiScore,
    required this.aiStreak,
    required this.micPeak,
    required this.state,
    required this.sirenOn,
  });

  final DateTime at;

  /// Water level in cm, or null when the ultrasonic reading was missing.
  final double? levelCm;
  final double? distanceCm;
  final double? riseCmPerS;
  final bool aiValid;

  /// Abnormal-water score 0..1, or null when the AI had no fresh result.
  final double? aiScore;
  final int? aiStreak;
  final int? micPeak;
  final AlarmState state;
  final bool sirenOn;

  bool get hasLevel => levelCm != null;
  bool get aiAbnormal => aiValid && aiScore != null && aiScore! >= aiThreshold;
}

final _leadingNumber = RegExp(r'^-?\d+(\.\d+)?');

double? _number(String? text) {
  if (text == null) return null;
  final match = _leadingNumber.firstMatch(text.trim());
  if (match == null) return null; // "nan", "---"
  final value = double.tryParse(match.group(0)!);
  return (value == null || !value.isFinite) ? null : value;
}

/// Returns a [Reading] for a status line, or null for any other line.
Reading? parseReading(String line, DateTime at) {
  if (!line.contains('state=')) return null;
  final fields = <String, String>{};
  for (final part in line.split('|')) {
    final eq = part.indexOf('=');
    if (eq <= 0) continue;
    fields[part.substring(0, eq).trim()] = part.substring(eq + 1).trim();
  }
  if (!fields.containsKey('state')) return null;

  final levelM = _number(fields['h']);
  final riseMps = _number(fields['rise']);
  final streak = _number(fields['AI_streak']);
  final peak = _number(fields['mic_peak']);
  return Reading(
    at: at,
    levelCm: levelM == null ? null : levelM * 100,
    distanceCm: _number(fields['dist']),
    riseCmPerS: riseMps == null ? null : riseMps * 100,
    aiValid: fields['AI_valid'] == 'YES',
    aiScore: _number(fields['AI_score']),
    aiStreak: streak?.round(),
    micPeak: peak?.round(),
    state: parseState(fields['state'] ?? ''),
    sirenOn: fields['siren'] == 'ON',
  );
}

enum Source { none, serial, simulation }

enum LinkStatus { disconnected, connecting, connected, reconnecting }

class DeviceEvent {
  const DeviceEvent(this.at, this.text);
  final DateTime at;
  final String text;
}

/// Everything the screen shows. Fed one Serial line at a time.
class DashboardModel extends ChangeNotifier {
  final List<Reading> history = [];
  final List<DeviceEvent> events = [];
  Reading? latest;
  double? lastKnownLevelCm;
  DateTime? lastLineAt;
  Source source = Source.none;
  LinkStatus link = LinkStatus.disconnected;
  String? message;

  bool get stale =>
      lastLineAt == null || DateTime.now().difference(lastLineAt!) > staleAfter;

  void ingestLine(String raw, {DateTime? at}) {
    final line = raw.trim();
    if (line.isEmpty) return;
    final now = at ?? DateTime.now();
    lastLineAt = now;

    final reading = parseReading(line, now);
    if (reading != null) {
      latest = reading;
      if (reading.hasLevel) lastKnownLevelCm = reading.levelCm;
      history.add(reading);
      if (history.length > historyLength) history.removeAt(0);
    } else if (line == 'SENSOR_FAULT' ||
        line == 'SENSOR_RECOVERED' ||
        line.startsWith('RESET_REASON') ||
        line.startsWith('AUDIO_AI')) {
      events.insert(0, DeviceEvent(now, line));
      if (events.length > 5) events.removeLast();
    }
    notifyListeners();
  }

  void setLink(LinkStatus status, {Source? source, String? message}) {
    link = status;
    if (source != null) this.source = source;
    this.message = message;
    notifyListeners();
  }

  void clear() {
    history.clear();
    events.clear();
    latest = null;
    lastKnownLevelCm = null;
    lastLineAt = null;
    notifyListeners();
  }

  /// Called by a timer so "waiting for device" appears when lines stop.
  void tick() => notifyListeners();
}
