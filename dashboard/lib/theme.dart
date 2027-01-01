import 'package:material_ui/material_ui.dart';

import 'telemetry.dart';

abstract final class Palette {
  static const background = Color(0xFF0A1020);
  static const panel = Color(0xFF111A2E);
  static const panelBorder = Color(0xFF1E2A44);
  static const track = Color(0xFF1A2540);
  static const text = Color(0xFFF1F5F9);
  static const muted = Color(0xFF8A99B8);
  static const water = Color(0xFF38BDF8);
  static const waterDeep = Color(0xFF0369A1);

  static const normal = Color(0xFF22C55E);
  static const advisory = Color(0xFFF59E0B);
  static const warning = Color(0xFFEF4444);
  static const fault = Color(0xFFA78BFA);
  static const idle = Color(0xFF64748B);
}

/// How each alarm state is shown to the audience.
class StateLook {
  const StateLook(this.color, this.icon, this.title, this.subtitle);
  final Color color;
  final IconData icon;
  final String title;
  final String subtitle;
}

StateLook lookFor(AlarmState state) => switch (state) {
  AlarmState.normal => const StateLook(
    Palette.normal,
    Icons.check_circle_rounded,
    'ALL CLEAR',
    'Water level and river sound are normal.',
  ),
  AlarmState.advisory => const StateLook(
    Palette.advisory,
    Icons.hearing_rounded,
    'WATCH',
    'Unusual water sound detected. Checking whether it continues.',
  ),
  AlarmState.warning => const StateLook(
    Palette.warning,
    Icons.campaign_rounded,
    'FLOOD WARNING',
    'Siren sounding. Move to higher ground now.',
  ),
  AlarmState.sensorFault => const StateLook(
    Palette.fault,
    Icons.sensors_off_rounded,
    'SENSOR CHECK',
    'The water sensor has had no reading for 10 seconds.',
  ),
  AlarmState.unknown => const StateLook(
    Palette.idle,
    Icons.help_outline_rounded,
    'UNKNOWN',
    'The device sent a state this dashboard does not know.',
  ),
};

Color colorFor(AlarmState state) => lookFor(state).color;
