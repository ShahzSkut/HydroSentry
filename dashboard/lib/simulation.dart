// Scripted story for rehearsing the pitch without the board. It prints lines
// in the same format as the firmware, so they go through the same parser.
// The screen shows a SIMULATION badge while this runs.

import 'dart:async';
import 'dart:math';

import 'config.dart';

class _Step {
  const _Step(this.levelCm, this.score, {this.loud = false});
  final double? levelCm; // null = sensor has no reading
  final double score;
  final bool loud;
}

// One step = one firmware reading (2 s). About 70 s per loop.
const _script = <_Step>[
  // Calm river.
  _Step(25, 0.02), _Step(25, 0.01), _Step(26, 0.03), _Step(25, 0.02),
  // Heavy rain upstream: water rises fast and crosses the danger line.
  _Step(30, 0.05), _Step(38, 0.08), _Step(47, 0.10), _Step(56, 0.12),
  _Step(63, 0.10), _Step(66, 0.08), _Step(66, 0.06),
  // Water goes back down; siren stops once it is clear.
  _Step(58, 0.04), _Step(48, 0.03), _Step(38, 0.02), _Step(30, 0.02),
  _Step(27, 0.01), _Step(26, 0.02),
  // Flash flood roar upstream before the water arrives: the AI hears it.
  _Step(27, 0.93, loud: true), _Step(27, 0.96, loud: true),
  _Step(28, 0.98, loud: true), _Step(28, 0.97, loud: true),
  _Step(29, 0.95, loud: true),
  // Roar stops.
  _Step(29, 0.10), _Step(28, 0.04), _Step(27, 0.03), _Step(26, 0.02),
  _Step(25, 0.02), _Step(25, 0.01),
];

class DemoFeed {
  DemoFeed(this.onLine);

  final void Function(String line) onLine;
  final _random = Random();
  Timer? _timer;
  int _index = 0;
  int _streak = 0;
  bool _siren = false;
  DateTime? _sirenOnAt;
  double? _prevLevel;

  bool get running => _timer != null;

  void start() {
    stop();
    _index = 0;
    _streak = 0;
    _siren = false;
    _prevLevel = null;
    _emit();
    _timer = Timer.periodic(const Duration(seconds: 2), (_) => _emit());
  }

  void stop() {
    _timer?.cancel();
    _timer = null;
  }

  // Mirrors evaluateSafety() in integration_test.ino.
  void _emit() {
    final step = _script[_index];
    _index = (_index + 1) % _script.length;

    final score = (step.score + (_random.nextDouble() - 0.5) * 0.02).clamp(0.0, 1.0);
    final peak = step.loud
        ? 15000 + _random.nextInt(5000)
        : 700 + _random.nextInt(900);
    final abnormal = score >= aiThreshold;
    _streak = abnormal ? min(_streak + 1, aiConfirmCount) : 0;

    final level = step.levelCm;
    final rise = (level != null && _prevLevel != null) ? (level - _prevLevel!) / 2 : 0.0;
    _prevLevel = level;

    final critical = level != null && level >= dangerLevelCm;
    final fastRise = rise >= fastRiseCmPerS;
    if (critical || fastRise || _streak >= aiConfirmCount) {
      if (!_siren) _sirenOnAt = DateTime.now();
      _siren = true;
    } else {
      final clear = level != null && level < dangerLevelCm - 3;
      final minOn = _sirenOnAt != null &&
          DateTime.now().difference(_sirenOnAt!) >= const Duration(seconds: 5);
      if (_siren && clear && _streak == 0 && minOn) _siren = false;
    }
    final state = _siren ? 'WARNING' : (abnormal ? 'ADVISORY' : 'NORMAL');
    final sirenText = _siren ? 'ON' : 'OFF';

    if (level == null) {
      onLine('h=--- (no sensor) | AI_valid=YES | AI_score=${score.toStringAsFixed(3)} '
          '| mic_peak=$peak | state=$state | siren=$sirenText');
      return;
    }
    final dist = sensorHeightCm - level;
    onLine('dist=${dist.toStringAsFixed(1)}cm | h=${(level / 100).toStringAsFixed(2)}m '
        '| rise=${(rise / 100).toStringAsFixed(3)}m/s | AI_valid=YES '
        '| AI_score=${score.toStringAsFixed(3)} | AI_streak=$_streak | mic_peak=$peak '
        '| state=$state | siren=$sirenText');
  }
}
