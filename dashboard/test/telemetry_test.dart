import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:hydrosentry_dashboard/telemetry.dart';

void main() {
  final at = DateTime(2027);

  test('parses a full reading from the integration test', () {
    final r = parseReading(
      'dist=52.5cm | h=0.48m | rise=0.000m/s | AI_valid=YES | AI_score=0.980 '
      '| AI_streak=3 | mic_peak=20196 | state=WARNING | siren=ON',
      at,
    )!;
    expect(r.distanceCm, 52.5);
    expect(r.levelCm, closeTo(48, 1e-9));
    expect(r.riseCmPerS, 0);
    expect(r.aiScore, 0.98);
    expect(r.aiAbnormal, isTrue);
    expect(r.aiStreak, 3);
    expect(r.micPeak, 20196);
    expect(r.state, AlarmState.warning);
    expect(r.sirenOn, isTrue);
  });

  test('parses a missing-sensor line', () {
    final r = parseReading(
      'h=--- (no sensor) | AI_valid=YES | AI_score=0.957 | mic_peak=8635 '
      '| state=SENSOR_FAULT | siren=OFF',
      at,
    )!;
    expect(r.hasLevel, isFalse);
    expect(r.distanceCm, isNull);
    expect(r.aiScore, 0.957);
    expect(r.state, AlarmState.sensorFault);
    expect(r.sirenOn, isFalse);
  });

  test('treats nan AI score as no score', () {
    final r = parseReading(
      'dist=70.0cm | h=0.30m | rise=0.000m/s | AI_valid=NO | AI_score=nan '
      '| AI_streak=0 | mic_peak=0 | state=NORMAL | siren=OFF',
      at,
    )!;
    expect(r.aiScore, isNull);
    expect(r.aiAbnormal, isFalse);
  });

  test('ignores other lines and keeps device events', () {
    final model = DashboardModel();
    model.ingestLine('RESET_REASON=POWERON (1)');
    model.ingestLine('SENSOR_FAULT');
    model.ingestLine('some other debug text');
    expect(model.latest, isNull);
    expect(model.events.map((e) => e.text), ['SENSOR_FAULT', 'RESET_REASON=POWERON (1)']);
  });

  test('parses every status line in the saved Serial log', () {
    final log = File('../integration serial monitor.txt');
    if (!log.existsSync()) return markTestSkipped('log file not found');
    final lines = log.readAsLinesSync().where((l) => l.contains('state='));
    expect(lines, isNotEmpty);
    for (final l in lines) {
      final r = parseReading(l, at);
      expect(r, isNotNull, reason: l);
      expect(r!.state, isNot(AlarmState.unknown), reason: l);
    }
  });
}
