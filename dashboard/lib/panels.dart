import 'dart:math' as math;

import 'package:material_ui/material_ui.dart';

import 'config.dart';
import 'telemetry.dart';
import 'theme.dart';

/// A rounded card with a small heading.
class Panel extends StatelessWidget {
  const Panel({super.key, required this.icon, required this.title, required this.child});
  final IconData icon;
  final String title;
  final Widget child;

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.all(24),
      decoration: BoxDecoration(
        color: Palette.panel,
        borderRadius: BorderRadius.circular(20),
        border: Border.all(color: Palette.panelBorder),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Icon(icon, size: 22, color: Palette.water),
              const SizedBox(width: 10),
              Text(
                title,
                style: const TextStyle(
                  fontSize: 16,
                  fontWeight: FontWeight.w900,
                  letterSpacing: 2,
                  color: Palette.muted,
                ),
              ),
            ],
          ),
          const SizedBox(height: 16),
          Expanded(child: child),
        ],
      ),
    );
  }
}

/// Live reading, or null when the board has gone quiet.
Reading? _fresh(DashboardModel m) => m.stale ? null : m.latest;

// ---------------------------------------------------------------------------
// Water level

class WaterPanel extends StatelessWidget {
  const WaterPanel({super.key, required this.model});
  final DashboardModel model;

  @override
  Widget build(BuildContext context) {
    final r = _fresh(model);
    final level = r?.levelCm;
    final missing = r != null && level == null;
    final shownLevel = level ?? (missing ? model.lastKnownLevelCm : null);

    return Panel(
      icon: Icons.waves_rounded,
      title: 'RIVER LEVEL',
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          SizedBox(
            width: 140,
            child: WaterTank(levelCm: shownLevel, missing: missing),
          ),
          const SizedBox(width: 24),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                _BigNumber(
                  value: level == null ? '--' : level.toStringAsFixed(0),
                  unit: 'cm',
                  color: level != null && level >= dangerLevelCm
                      ? Palette.warning
                      : Palette.text,
                ),
                const SizedBox(height: 4),
                Text(
                  'Danger line: ${dangerLevelCm.toStringAsFixed(0)} cm',
                  style: const TextStyle(fontSize: 18, color: Palette.muted),
                ),
                const SizedBox(height: 18),
                if (missing)
                  _Note(
                    color: Palette.fault,
                    text: 'No reading. The water may be too close for the sensor '
                        '(closer than ${blindSpotCm.toStringAsFixed(0)} cm), or the '
                        'sensor is blocked.'
                        '${model.lastKnownLevelCm == null ? '' : '\nLast reading: '
                            '${model.lastKnownLevelCm!.toStringAsFixed(0)} cm'}',
                  )
                else if (r != null)
                  _Trend(riseCmPerS: r.riseCmPerS ?? 0),
                const Spacer(),
                if (r?.distanceCm != null)
                  Text(
                    'Sensor to water: ${r!.distanceCm!.toStringAsFixed(1)} cm',
                    style: const TextStyle(fontSize: 15, color: Palette.muted),
                  ),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

class _Trend extends StatelessWidget {
  const _Trend({required this.riseCmPerS});
  final double riseCmPerS;

  @override
  Widget build(BuildContext context) {
    final (icon, label, color) = riseCmPerS >= fastRiseCmPerS
        ? (Icons.keyboard_double_arrow_up_rounded, 'Rising fast', Palette.warning)
        : riseCmPerS > 0.5
        ? (Icons.north_rounded, 'Rising', Palette.advisory)
        : riseCmPerS < -0.5
        ? (Icons.south_rounded, 'Falling', Palette.normal)
        : (Icons.east_rounded, 'Steady', Palette.muted);
    final sign = riseCmPerS > 0 ? '+' : '';
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 10),
      decoration: BoxDecoration(
        color: color.withValues(alpha: 0.14),
        borderRadius: BorderRadius.circular(14),
      ),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: [
          Icon(icon, color: color, size: 26),
          const SizedBox(width: 8),
          Text(
            label,
            style: TextStyle(fontSize: 20, fontWeight: FontWeight.w700, color: color),
          ),
          const SizedBox(width: 10),
          Text(
            '$sign${riseCmPerS.toStringAsFixed(1)} cm/s',
            style: const TextStyle(fontSize: 16, color: Palette.muted),
          ),
        ],
      ),
    );
  }
}

/// Animated tank with the danger line and the sensor's blind spot marked.
class WaterTank extends StatefulWidget {
  const WaterTank({super.key, required this.levelCm, required this.missing});
  final double? levelCm;
  final bool missing;

  @override
  State<WaterTank> createState() => _WaterTankState();
}

class _WaterTankState extends State<WaterTank> with SingleTickerProviderStateMixin {
  late final AnimationController _wave = AnimationController(
    vsync: this,
    duration: const Duration(seconds: 3),
  )..repeat();

  @override
  void dispose() {
    _wave.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final target = ((widget.levelCm ?? 0) / sensorHeightCm).clamp(0.0, 1.0);
    return TweenAnimationBuilder<double>(
      tween: Tween(end: target),
      duration: const Duration(milliseconds: 1200),
      curve: Curves.easeInOutCubic,
      builder: (context, fill, _) => AnimatedBuilder(
        animation: _wave,
        builder: (context, _) => CustomPaint(
          painter: _TankPainter(
            fill: widget.levelCm == null ? 0 : fill,
            phase: _wave.value,
            dimmed: widget.missing,
          ),
        ),
      ),
    );
  }
}

class _TankPainter extends CustomPainter {
  _TankPainter({required this.fill, required this.phase, required this.dimmed});
  final double fill;
  final double phase;
  final bool dimmed;

  @override
  void paint(Canvas canvas, Size size) {
    final body = RRect.fromRectAndRadius(Offset.zero & size, const Radius.circular(18));
    canvas.drawRRect(body, Paint()..color = Palette.track);
    canvas.save();
    canvas.clipRRect(body);

    // Blind spot: the top part of the tank the sensor cannot measure.
    final blindH = size.height * blindSpotCm / sensorHeightCm;
    final hatch = Paint()
      ..color = Palette.fault.withValues(alpha: 0.18)
      ..strokeWidth = 2;
    for (var x = -blindH; x < size.width; x += 12) {
      canvas.drawLine(Offset(x, blindH), Offset(x + blindH, 0), hatch);
    }

    // Water with a gentle wave on top.
    final danger = fill >= dangerLevelCm / sensorHeightCm;
    final top = size.height * (1 - fill);
    final path = Path()..moveTo(0, size.height);
    for (var x = 0.0; x <= size.width; x += 4) {
      final y = top + math.sin((x / size.width + phase) * 2 * math.pi) * 4;
      path.lineTo(x, fill <= 0 ? size.height : y);
    }
    path
      ..lineTo(size.width, size.height)
      ..close();
    final alpha = dimmed ? 0.35 : 1.0;
    canvas.drawPath(
      path,
      Paint()
        ..shader = LinearGradient(
          begin: Alignment.topCenter,
          end: Alignment.bottomCenter,
          colors: [
            (danger ? const Color(0xFF60A5FA) : Palette.water).withValues(alpha: alpha),
            Palette.waterDeep.withValues(alpha: alpha),
          ],
        ).createShader(Offset.zero & size),
    );
    canvas.restore();

    // Danger line.
    final dangerY = size.height * (1 - dangerLevelCm / sensorHeightCm);
    final dash = Paint()
      ..color = Palette.warning
      ..strokeWidth = 3;
    for (var x = 0.0; x < size.width; x += 14) {
      canvas.drawLine(Offset(x, dangerY), Offset(math.min(x + 8, size.width), dangerY), dash);
    }
    _label(canvas, 'DANGER', Offset(8, dangerY - 22), Palette.warning);
    _label(canvas, 'BLIND SPOT', Offset(8, 8), Palette.fault);

    canvas.drawRRect(
      body,
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeWidth = 2
        ..color = Palette.panelBorder,
    );
  }

  void _label(Canvas canvas, String text, Offset at, Color color) {
    final tp = TextPainter(
      text: TextSpan(
        text: text,
        style: TextStyle(
          fontFamily: 'HydroSans',
          fontSize: 13,
          fontWeight: FontWeight.w900,
          letterSpacing: 1,
          color: color,
        ),
      ),
      textDirection: TextDirection.ltr,
    )..layout();
    // Dark pill behind the text so it stays readable over the water.
    canvas.drawRRect(
      RRect.fromRectAndRadius(
        Rect.fromLTWH(at.dx - 4, at.dy - 2, tp.width + 8, tp.height + 4),
        const Radius.circular(4),
      ),
      Paint()..color = Palette.background.withValues(alpha: 0.8),
    );
    tp.paint(canvas, at);
  }

  @override
  bool shouldRepaint(_TankPainter old) =>
      old.fill != fill || old.phase != phase || old.dimmed != dimmed;
}

// ---------------------------------------------------------------------------
// AI sound

class AiPanel extends StatelessWidget {
  const AiPanel({super.key, required this.model});
  final DashboardModel model;

  @override
  Widget build(BuildContext context) {
    final r = _fresh(model);
    final score = (r != null && r.aiValid) ? r.aiScore : null;
    final abnormal = score != null && score >= aiThreshold;
    final color = abnormal ? Palette.advisory : Palette.normal;
    final peak = r?.micPeak ?? 0;

    return Panel(
      icon: Icons.graphic_eq_rounded,
      title: 'AI LISTENING',
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Row(
            crossAxisAlignment: CrossAxisAlignment.center,
            children: [
              _BigNumber(
                value: score == null ? '--' : (score * 100).toStringAsFixed(0),
                unit: '%',
                color: score == null ? Palette.muted : color,
              ),
              const SizedBox(width: 20),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    const Text(
                      'chance the sound is a flood',
                      style: TextStyle(fontSize: 18, color: Palette.muted),
                    ),
                    const SizedBox(height: 4),
                    Text(
                      score == null
                          ? 'Waiting for a sound sample'
                          : abnormal
                          ? 'Abnormal water sound'
                          : 'Normal river sound',
                      style: TextStyle(
                        fontSize: 24,
                        fontWeight: FontWeight.w700,
                        color: score == null ? Palette.muted : color,
                      ),
                    ),
                  ],
                ),
              ),
            ],
          ),
          const SizedBox(height: 14),
          _ScoreBar(score: score),
          const SizedBox(height: 18),
          const Text(
            'LAST 2 MINUTES',
            style: TextStyle(fontSize: 13, fontWeight: FontWeight.w900, letterSpacing: 1.5, color: Palette.muted),
          ),
          const SizedBox(height: 6),
          Expanded(
            child: CustomPaint(
              painter: _ScoreHistoryPainter(
                [for (final h in model.history) h.aiValid ? h.aiScore : null],
              ),
            ),
          ),
          const SizedBox(height: 14),
          Row(
            children: [
              const Icon(Icons.mic_rounded, size: 20, color: Palette.muted),
              const SizedBox(width: 8),
              const Text('Microphone', style: TextStyle(fontSize: 15, color: Palette.muted)),
              const SizedBox(width: 14),
              Expanded(
                child: _Bar(
                  // Square root so quiet sounds still move the bar.
                  value: math.sqrt((peak / 32767).clamp(0.0, 1.0)),
                  color: Palette.water,
                  height: 10,
                ),
              ),
            ],
          ),
        ],
      ),
    );
  }
}

class _ScoreBar extends StatelessWidget {
  const _ScoreBar({required this.score});
  final double? score;

  @override
  Widget build(BuildContext context) {
    final abnormal = score != null && score! >= aiThreshold;
    return LayoutBuilder(
      builder: (context, c) => SizedBox(
        height: 44,
        child: Stack(
          clipBehavior: Clip.none,
          children: [
            Positioned(
              left: 0,
              right: 0,
              top: 0,
              child: _Bar(
                value: score ?? 0,
                color: abnormal ? Palette.advisory : Palette.normal,
                height: 20,
              ),
            ),
            Positioned(
              left: c.maxWidth * aiThreshold - 2,
              top: -4,
              child: Container(width: 4, height: 28, color: Palette.text),
            ),
            Positioned(
              left: c.maxWidth * aiThreshold - 60,
              width: 120,
              top: 26,
              child: Text(
                'alarm line ${(aiThreshold * 100).toStringAsFixed(0)}%',
                textAlign: TextAlign.center,
                style: const TextStyle(fontSize: 13, color: Palette.text),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _ScoreHistoryPainter extends CustomPainter {
  _ScoreHistoryPainter(this.scores);
  final List<double?> scores;

  @override
  void paint(Canvas canvas, Size size) {
    canvas.drawRRect(
      RRect.fromRectAndRadius(Offset.zero & size, const Radius.circular(12)),
      Paint()..color = Palette.track,
    );
    final thresholdY = size.height * (1 - aiThreshold);
    final dash = Paint()
      ..color = Palette.text.withValues(alpha: 0.5)
      ..strokeWidth = 1.5;
    for (var x = 0.0; x < size.width; x += 10) {
      canvas.drawLine(Offset(x, thresholdY), Offset(x + 5, thresholdY), dash);
    }

    // One bar per reading, newest on the right.
    final slot = size.width / historyLength;
    final offset = historyLength - scores.length;
    for (var i = 0; i < scores.length; i++) {
      final s = scores[i];
      if (s == null) continue;
      final h = math.max(2.0, size.height * s);
      final x = (offset + i) * slot;
      canvas.drawRRect(
        RRect.fromRectAndRadius(
          Rect.fromLTWH(x + 1, size.height - h, slot - 2, h),
          const Radius.circular(2),
        ),
        Paint()..color = s >= aiThreshold ? Palette.advisory : Palette.normal.withValues(alpha: 0.7),
      );
    }
  }

  @override
  bool shouldRepaint(_ScoreHistoryPainter old) => true;
}

// ---------------------------------------------------------------------------
// Decision rules

class RulesPanel extends StatelessWidget {
  const RulesPanel({super.key, required this.model});
  final DashboardModel model;

  @override
  Widget build(BuildContext context) {
    final r = _fresh(model);
    final level = r?.levelCm;
    final streak = r?.aiStreak ?? 0;

    return Panel(
      icon: Icons.rule_rounded,
      title: 'WHAT SOUNDS THE SIREN',
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          _Rule(
            icon: Icons.height_rounded,
            title: 'Water above danger line',
            detail: 'Level ${dangerLevelCm.toStringAsFixed(0)} cm or more',
            lit: level != null && level >= dangerLevelCm,
            unknown: r == null || level == null,
          ),
          const SizedBox(height: 14),
          _Rule(
            icon: Icons.trending_up_rounded,
            title: 'Water rising fast',
            detail: 'Faster than ${fastRiseCmPerS.toStringAsFixed(0)} cm per second',
            lit: (r?.riseCmPerS ?? 0) >= fastRiseCmPerS,
            unknown: r == null || level == null,
          ),
          const SizedBox(height: 14),
          _Rule(
            icon: Icons.hearing_rounded,
            title: 'Flood sound confirmed',
            detail: '$aiConfirmCount abnormal sounds in a row',
            lit: streak >= aiConfirmCount,
            unknown: r == null,
            trailing: Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                for (var i = 0; i < aiConfirmCount; i++)
                  Container(
                    margin: const EdgeInsets.only(left: 6),
                    width: 16,
                    height: 16,
                    decoration: BoxDecoration(
                      shape: BoxShape.circle,
                      color: i < streak ? Palette.advisory : Palette.track,
                      border: Border.all(color: Palette.advisory.withValues(alpha: 0.6)),
                    ),
                  ),
              ],
            ),
          ),
          const Spacer(),
          const Text(
            'Any one of these turns the siren on. It stays on until the water '
            'is back below the line.',
            style: TextStyle(fontSize: 16, height: 1.35, color: Palette.muted),
          ),
        ],
      ),
    );
  }
}

class _Rule extends StatelessWidget {
  const _Rule({
    required this.icon,
    required this.title,
    required this.detail,
    required this.lit,
    required this.unknown,
    this.trailing,
  });

  final IconData icon;
  final String title;
  final String detail;
  final bool lit;
  final bool unknown;
  final Widget? trailing;

  @override
  Widget build(BuildContext context) {
    final color = lit ? Palette.warning : Palette.idle;
    return AnimatedContainer(
      duration: const Duration(milliseconds: 300),
      padding: const EdgeInsets.all(14),
      decoration: BoxDecoration(
        color: lit ? Palette.warning.withValues(alpha: 0.16) : Palette.track,
        borderRadius: BorderRadius.circular(16),
        border: Border.all(color: lit ? Palette.warning : Colors.transparent, width: 2),
      ),
      child: Row(
        children: [
          Container(
            width: 46,
            height: 46,
            decoration: BoxDecoration(
              shape: BoxShape.circle,
              color: lit ? Palette.warning : Palette.panel,
            ),
            child: Icon(icon, size: 26, color: lit ? Colors.white : color),
          ),
          const SizedBox(width: 14),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  title,
                  style: TextStyle(
                    fontSize: 19,
                    fontWeight: FontWeight.w700,
                    color: lit ? Palette.text : Palette.text.withValues(alpha: 0.85),
                  ),
                ),
                const SizedBox(height: 2),
                Text(
                  unknown ? 'No reading right now' : detail,
                  style: const TextStyle(fontSize: 14, color: Palette.muted),
                ),
              ],
            ),
          ),
          ?trailing,
        ],
      ),
    );
  }
}

// ---------------------------------------------------------------------------
// State timeline

class TimelinePanel extends StatelessWidget {
  const TimelinePanel({super.key, required this.model});
  final DashboardModel model;

  @override
  Widget build(BuildContext context) {
    final states = [for (final h in model.history) h.state];
    final empty = historyLength - states.length;
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 24, vertical: 16),
      decoration: BoxDecoration(
        color: Palette.panel,
        borderRadius: BorderRadius.circular(20),
        border: Border.all(color: Palette.panelBorder),
      ),
      child: Row(
        children: [
          const SizedBox(
            width: 150,
            child: Text(
              'STATUS\nLAST 2 MINUTES',
              style: TextStyle(fontSize: 14, height: 1.3, fontWeight: FontWeight.w900, letterSpacing: 1.5, color: Palette.muted),
            ),
          ),
          Expanded(
            child: Row(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                for (var i = 0; i < historyLength; i++)
                  Expanded(
                    child: Container(
                      margin: const EdgeInsets.symmetric(horizontal: 1.5),
                      decoration: BoxDecoration(
                        borderRadius: BorderRadius.circular(4),
                        color: i < empty ? Palette.track : colorFor(states[i - empty]),
                      ),
                    ),
                  ),
              ],
            ),
          ),
          const SizedBox(width: 24),
          for (final s in [AlarmState.normal, AlarmState.advisory, AlarmState.warning, AlarmState.sensorFault])
            Padding(
              padding: const EdgeInsets.only(left: 14),
              child: Row(
                children: [
                  Container(
                    width: 14,
                    height: 14,
                    decoration: BoxDecoration(color: colorFor(s), borderRadius: BorderRadius.circular(3)),
                  ),
                  const SizedBox(width: 6),
                  Text(lookFor(s).title, style: const TextStyle(fontSize: 13, color: Palette.muted)),
                ],
              ),
            ),
        ],
      ),
    );
  }
}

// ---------------------------------------------------------------------------
// Small pieces

class _BigNumber extends StatelessWidget {
  const _BigNumber({required this.value, required this.unit, required this.color});
  final String value;
  final String unit;
  final Color color;

  @override
  Widget build(BuildContext context) {
    return Text.rich(
      TextSpan(
        children: [
          TextSpan(
            text: value,
            style: TextStyle(fontSize: 80, height: 1.0, fontWeight: FontWeight.w900, color: color),
          ),
          TextSpan(
            text: ' $unit',
            style: const TextStyle(fontSize: 28, fontWeight: FontWeight.w500, color: Palette.muted),
          ),
        ],
      ),
    );
  }
}

class _Note extends StatelessWidget {
  const _Note({required this.color, required this.text});
  final Color color;
  final String text;

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.all(12),
      decoration: BoxDecoration(
        color: color.withValues(alpha: 0.14),
        borderRadius: BorderRadius.circular(12),
        border: Border.all(color: color.withValues(alpha: 0.5)),
      ),
      child: Text(text, style: TextStyle(fontSize: 15, height: 1.35, color: color)),
    );
  }
}

class _Bar extends StatelessWidget {
  const _Bar({required this.value, required this.color, required this.height});
  final double value;
  final Color color;
  final double height;

  @override
  Widget build(BuildContext context) {
    return ClipRRect(
      borderRadius: BorderRadius.circular(height / 2),
      child: SizedBox(
        height: height,
        child: Stack(
          children: [
            const Positioned.fill(child: ColoredBox(color: Palette.track)),
            TweenAnimationBuilder<double>(
              tween: Tween(end: value.clamp(0.0, 1.0)),
              duration: const Duration(milliseconds: 500),
              builder: (context, v, _) => FractionallySizedBox(
                widthFactor: v,
                heightFactor: 1,
                child: ColoredBox(color: color),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class PulsingDot extends StatefulWidget {
  const PulsingDot({super.key, required this.color, required this.active});
  final Color color;
  final bool active;

  @override
  State<PulsingDot> createState() => _PulsingDotState();
}

class _PulsingDotState extends State<PulsingDot> with SingleTickerProviderStateMixin {
  late final AnimationController _c = AnimationController(
    vsync: this,
    duration: const Duration(milliseconds: 1000),
  )..repeat(reverse: true);

  @override
  void dispose() {
    _c.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return AnimatedBuilder(
      animation: _c,
      builder: (context, _) => Container(
        width: 12,
        height: 12,
        decoration: BoxDecoration(
          shape: BoxShape.circle,
          color: widget.color.withValues(alpha: widget.active ? 0.4 + 0.6 * _c.value : 0.6),
        ),
      ),
    );
  }
}
