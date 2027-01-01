import 'dart:async';

import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import 'panels.dart';
import 'serial_link.dart';
import 'simulation.dart';
import 'telemetry.dart';
import 'theme.dart';

/// The whole screen is laid out on a fixed 1600 x 900 canvas and scaled to
/// fit, so it looks the same on a laptop, a monitor or a projector.
const _canvas = Size(1600, 900);

class DashboardPage extends StatefulWidget {
  const DashboardPage({super.key});

  @override
  State<DashboardPage> createState() => _DashboardPageState();
}

class _DashboardPageState extends State<DashboardPage> {
  final model = DashboardModel();
  late final SerialLink serial;
  late final DemoFeed simulation;
  Timer? _clock;

  @override
  void initState() {
    super.initState();
    serial = SerialLink(
      onLine: model.ingestLine,
      onConnected: () =>
          model.setLink(LinkStatus.connected, source: Source.serial),
      onLost: (reason, {required willRetry}) => model.setLink(
        willRetry ? LinkStatus.reconnecting : LinkStatus.disconnected,
        message: willRetry ? '$reason. Reconnecting...' : reason,
      ),
    );
    simulation = DemoFeed(model.ingestLine);
    _clock = Timer.periodic(const Duration(seconds: 1), (_) => model.tick());
  }

  @override
  void dispose() {
    _clock?.cancel();
    simulation.stop();
    unawaited(serial.disconnect());
    model.dispose();
    super.dispose();
  }

  Future<void> _toggleSerial() async {
    if (serial.isOpen || model.link == LinkStatus.reconnecting) {
      await serial.disconnect();
      model.setLink(LinkStatus.disconnected, source: Source.none);
      return;
    }
    simulation.stop();
    model.clear();
    model.setLink(LinkStatus.connecting, source: Source.serial);
    try {
      await serial.connect();
    } on StateError catch (e) {
      model.setLink(LinkStatus.disconnected, source: Source.none, message: e.message);
    } catch (_) {
      // The user closed Chrome's port picker without choosing.
      model.setLink(LinkStatus.disconnected, source: Source.none);
    }
  }

  Future<void> _toggleSimulation() async {
    if (simulation.running) {
      simulation.stop();
      model.clear();
      model.setLink(LinkStatus.disconnected, source: Source.none);
      return;
    }
    await serial.disconnect();
    model.clear();
    model.setLink(LinkStatus.connected, source: Source.simulation);
    simulation.start();
  }

  @override
  Widget build(BuildContext context) {
    return CallbackShortcuts(
      bindings: {
        const SingleActivator(LogicalKeyboardKey.keyC): _toggleSerial,
        const SingleActivator(LogicalKeyboardKey.keyS): _toggleSimulation,
      },
      child: Focus(
        autofocus: true,
        child: Scaffold(
          body: Center(
            child: FittedBox(
              child: SizedBox.fromSize(
                size: _canvas,
                child: ListenableBuilder(
                  listenable: model,
                  builder: (context, _) => _Layout(
                    model: model,
                    onSerial: _toggleSerial,
                    onSimulation: _toggleSimulation,
                  ),
                ),
              ),
            ),
          ),
        ),
      ),
    );
  }
}

class _Layout extends StatelessWidget {
  const _Layout({
    required this.model,
    required this.onSerial,
    required this.onSimulation,
  });

  final DashboardModel model;
  final VoidCallback onSerial;
  final VoidCallback onSimulation;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.all(28),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          _Header(model: model, onSerial: onSerial, onSimulation: onSimulation),
          const SizedBox(height: 20),
          SizedBox(height: 190, child: StatusBanner(model: model)),
          const SizedBox(height: 20),
          Expanded(
            child: Row(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                Expanded(flex: 4, child: WaterPanel(model: model)),
                const SizedBox(width: 20),
                Expanded(flex: 5, child: AiPanel(model: model)),
                const SizedBox(width: 20),
                Expanded(flex: 4, child: RulesPanel(model: model)),
              ],
            ),
          ),
          const SizedBox(height: 20),
          SizedBox(height: 92, child: TimelinePanel(model: model)),
        ],
      ),
    );
  }
}

class _Header extends StatelessWidget {
  const _Header({
    required this.model,
    required this.onSerial,
    required this.onSimulation,
  });

  final DashboardModel model;
  final VoidCallback onSerial;
  final VoidCallback onSimulation;

  @override
  Widget build(BuildContext context) {
    final now = DateTime.now();
    String two(int n) => n.toString().padLeft(2, '0');
    final serialBusy = model.source == Source.serial &&
        model.link != LinkStatus.disconnected;

    return SizedBox(
      height: 60,
      child: Row(
        children: [
          Container(
            width: 52,
            height: 52,
            decoration: BoxDecoration(
              shape: BoxShape.circle,
              gradient: const LinearGradient(
                colors: [Palette.water, Palette.waterDeep],
                begin: Alignment.topLeft,
                end: Alignment.bottomRight,
              ),
            ),
            child: const Icon(Icons.water_drop_rounded, color: Colors.white, size: 30),
          ),
          const SizedBox(width: 16),
          const Column(
            mainAxisAlignment: MainAxisAlignment.center,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(
                'HydroSentry',
                style: TextStyle(fontSize: 30, fontWeight: FontWeight.w900, color: Palette.text),
              ),
              Text(
                'Flood early-warning station',
                style: TextStyle(fontSize: 16, color: Palette.muted),
              ),
            ],
          ),
          const SizedBox(width: 28),
          _SourceChip(model: model),
          const SizedBox(width: 16),
          if (model.message != null)
            Expanded(
              child: Text(
                model.message!,
                maxLines: 2,
                overflow: TextOverflow.ellipsis,
                style: const TextStyle(fontSize: 15, color: Palette.advisory),
              ),
            )
          else
            const Spacer(),
          const SizedBox(width: 16),
          _HeaderButton(
            icon: serialBusy ? Icons.usb_off_rounded : Icons.usb_rounded,
            label: serialBusy ? 'Disconnect' : 'Connect device',
            filled: !serialBusy,
            onPressed: SerialLink.isSupported ? onSerial : null,
          ),
          const SizedBox(width: 10),
          _HeaderButton(
            icon: model.source == Source.simulation
                ? Icons.stop_rounded
                : Icons.play_arrow_rounded,
            label: model.source == Source.simulation ? 'Stop simulation' : 'Simulation',
            filled: false,
            onPressed: onSimulation,
          ),
          const SizedBox(width: 24),
          Text(
            '${two(now.hour)}:${two(now.minute)}:${two(now.second)}',
            style: const TextStyle(
              fontSize: 26,
              fontWeight: FontWeight.w500,
              color: Palette.muted,
              fontFeatures: [FontFeature.tabularFigures()],
            ),
          ),
        ],
      ),
    );
  }
}

class _HeaderButton extends StatelessWidget {
  const _HeaderButton({
    required this.icon,
    required this.label,
    required this.filled,
    required this.onPressed,
  });

  final IconData icon;
  final String label;
  final bool filled;
  final VoidCallback? onPressed;

  @override
  Widget build(BuildContext context) {
    final style = ButtonStyle(
      padding: const WidgetStatePropertyAll(EdgeInsets.symmetric(horizontal: 18, vertical: 16)),
      textStyle: const WidgetStatePropertyAll(TextStyle(fontSize: 15, fontWeight: FontWeight.w700)),
    );
    final child = Row(
      mainAxisSize: MainAxisSize.min,
      children: [Icon(icon, size: 20), const SizedBox(width: 8), Text(label)],
    );
    return filled
        ? FilledButton(onPressed: onPressed, style: style, child: child)
        : OutlinedButton(onPressed: onPressed, style: style, child: child);
  }
}

class _SourceChip extends StatelessWidget {
  const _SourceChip({required this.model});
  final DashboardModel model;

  @override
  Widget build(BuildContext context) {
    final (color, text) = switch ((model.source, model.link)) {
      (Source.simulation, _) => (Palette.advisory, 'SIMULATION'),
      (Source.serial, LinkStatus.connected) when model.stale => (Palette.advisory, 'NO DATA'),
      (Source.serial, LinkStatus.connected) => (Palette.normal, 'LIVE'),
      (Source.serial, LinkStatus.connecting) => (Palette.muted, 'CONNECTING'),
      (Source.serial, LinkStatus.reconnecting) => (Palette.advisory, 'RECONNECTING'),
      _ => (Palette.idle, 'OFFLINE'),
    };
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 8),
      decoration: BoxDecoration(
        color: color.withValues(alpha: 0.14),
        borderRadius: BorderRadius.circular(40),
        border: Border.all(color: color.withValues(alpha: 0.5)),
      ),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: [
          PulsingDot(color: color, active: text == 'LIVE' || text == 'SIMULATION'),
          const SizedBox(width: 10),
          Text(
            text,
            style: TextStyle(
              fontSize: 15,
              fontWeight: FontWeight.w900,
              letterSpacing: 1.5,
              color: color,
            ),
          ),
        ],
      ),
    );
  }
}

/// The big coloured strip across the top: what the system decided, in words.
class StatusBanner extends StatefulWidget {
  const StatusBanner({super.key, required this.model});
  final DashboardModel model;

  @override
  State<StatusBanner> createState() => _StatusBannerState();
}

class _StatusBannerState extends State<StatusBanner> with SingleTickerProviderStateMixin {
  late final AnimationController _pulse = AnimationController(
    vsync: this,
    duration: const Duration(milliseconds: 900),
  )..repeat(reverse: true);

  @override
  void dispose() {
    _pulse.dispose();
    super.dispose();
  }

  StateLook _look() {
    final m = widget.model;
    if (m.source == Source.none) {
      return const StateLook(
        Palette.idle,
        Icons.usb_rounded,
        'NOT CONNECTED',
        'Plug HydroSentry into USB and press "Connect device".',
      );
    }
    if (m.latest == null || m.stale) {
      return const StateLook(
        Palette.idle,
        Icons.hourglass_top_rounded,
        'WAITING FOR DEVICE',
        'No data from HydroSentry yet. Check the USB cable.',
      );
    }
    return lookFor(m.latest!.state);
  }

  @override
  Widget build(BuildContext context) {
    final look = _look();
    final reading = widget.model.stale ? null : widget.model.latest;
    final siren = reading?.sirenOn ?? false;
    final alarm = reading?.state == AlarmState.warning;

    return AnimatedBuilder(
      animation: _pulse,
      builder: (context, _) {
        final glow = alarm ? _pulse.value : 0.0;
        return AnimatedContainer(
          duration: const Duration(milliseconds: 400),
          padding: const EdgeInsets.symmetric(horizontal: 36),
          decoration: BoxDecoration(
            borderRadius: BorderRadius.circular(24),
            gradient: LinearGradient(
              colors: [
                look.color.withValues(alpha: 0.30 + 0.20 * glow),
                look.color.withValues(alpha: 0.10),
              ],
            ),
            border: Border.all(color: look.color.withValues(alpha: 0.7), width: 2),
            boxShadow: [
              if (alarm)
                BoxShadow(
                  color: look.color.withValues(alpha: 0.45 * glow),
                  blurRadius: 40,
                  spreadRadius: 2,
                ),
            ],
          ),
          child: Row(
            children: [
              Icon(look.icon, size: 104, color: look.color),
              const SizedBox(width: 32),
              Expanded(
                child: Column(
                  mainAxisAlignment: MainAxisAlignment.center,
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      look.title,
                      style: TextStyle(
                        fontSize: 76,
                        height: 1.0,
                        fontWeight: FontWeight.w900,
                        letterSpacing: 2,
                        color: look.color,
                      ),
                    ),
                    const SizedBox(height: 12),
                    Text(
                      look.subtitle,
                      style: const TextStyle(fontSize: 24, color: Palette.text),
                    ),
                  ],
                ),
              ),
              _SirenBadge(on: siren, pulse: _pulse.value),
            ],
          ),
        );
      },
    );
  }
}

class _SirenBadge extends StatelessWidget {
  const _SirenBadge({required this.on, required this.pulse});
  final bool on;
  final double pulse;

  @override
  Widget build(BuildContext context) {
    final color = on ? Palette.warning : Palette.idle;
    return Column(
      mainAxisAlignment: MainAxisAlignment.center,
      children: [
        Container(
          width: 108,
          height: 108,
          decoration: BoxDecoration(
            shape: BoxShape.circle,
            color: color.withValues(alpha: on ? 0.25 + 0.35 * pulse : 0.12),
            border: Border.all(color: color, width: 3),
            boxShadow: [
              if (on)
                BoxShadow(
                  color: color.withValues(alpha: 0.6 * pulse),
                  blurRadius: 30,
                  spreadRadius: 6 * pulse,
                ),
            ],
          ),
          child: Icon(
            on ? Icons.volume_up_rounded : Icons.volume_off_rounded,
            size: 56,
            color: on ? Colors.white : color,
          ),
        ),
        const SizedBox(height: 10),
        Text(
          on ? 'SIREN ON' : 'SIREN OFF',
          style: TextStyle(
            fontSize: 18,
            fontWeight: FontWeight.w900,
            letterSpacing: 1.5,
            color: on ? Palette.warning : Palette.muted,
          ),
        ),
      ],
    );
  }
}
