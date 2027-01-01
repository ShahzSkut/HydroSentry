// Reads the ESP32's USB Serial output in Chrome or Edge (Web Serial API).
// Only one program can hold the port, so close the Arduino Serial Monitor first.

import 'dart:async';
import 'dart:convert';
import 'dart:js_interop';
import 'dart:js_interop_unsafe';

import 'config.dart';

extension type _Serial._(JSObject _) implements JSObject {
  external JSPromise<_SerialPort> requestPort();
  external JSPromise<JSArray<_SerialPort>> getPorts();
}

extension type _SerialPort._(JSObject _) implements JSObject {
  external JSPromise<JSAny?> open(_SerialOptions options);
  external JSPromise<JSAny?> close();
  external _ReadableStream? get readable;
}

extension type _SerialOptions._(JSObject _) implements JSObject {
  external factory _SerialOptions({int baudRate});
}

extension type _ReadableStream._(JSObject _) implements JSObject {
  external _Reader getReader();
}

extension type _Reader._(JSObject _) implements JSObject {
  external JSPromise<_ReadResult> read();
  external JSPromise<JSAny?> cancel();
  external void releaseLock();
}

extension type _ReadResult._(JSObject _) implements JSObject {
  external bool get done;
  external JSUint8Array? get value;
}

_Serial? get _serialApi {
  final nav = globalContext.getProperty<JSObject>('navigator'.toJS);
  if (!nav.hasProperty('serial'.toJS).toDart) return null;
  return nav.getProperty<_Serial>('serial'.toJS);
}

class SerialLink {
  SerialLink({
    required this.onLine,
    required this.onConnected,
    required this.onLost,
  });

  final void Function(String line) onLine;
  final void Function() onConnected;

  /// Called when the board is unplugged or resets. [willRetry] is true while
  /// the link is trying to reopen the same port on its own.
  final void Function(String reason, {required bool willRetry}) onLost;

  _SerialPort? _port;
  _Reader? _reader;
  Future<void>? _loopDone;
  Timer? _retry;
  bool _wanted = false;

  static bool get isSupported => _serialApi != null;

  bool get isOpen => _port != null;

  /// Must be called from a click or key press: Chrome shows its port picker.
  Future<void> connect() async {
    final api = _serialApi;
    if (api == null) {
      throw StateError('This browser has no Web Serial. Use Chrome or Edge.');
    }
    final port = await api.requestPort().toDart;
    _wanted = true;
    await _open(port);
  }

  Future<void> disconnect() async {
    _wanted = false;
    _retry?.cancel();
    try {
      await _reader?.cancel().toDart;
    } catch (_) {}
    await _loopDone;
  }

  Future<void> _open(_SerialPort port) async {
    try {
      await port.open(_SerialOptions(baudRate: baudRate)).toDart;
    } catch (_) {
      throw StateError(
        'Could not open the port. Close the Arduino Serial Monitor '
        '(only one program can use the port) and try again.',
      );
    }
    _port = port;
    _retry?.cancel();
    onConnected();
    _loopDone = _readLoop(port);
  }

  Future<void> _readLoop(_SerialPort port) async {
    final stream = port.readable;
    if (stream == null) return;
    final reader = stream.getReader();
    _reader = reader;
    final buffer = <int>[];
    var reason = 'Device disconnected';
    try {
      while (true) {
        final result = await reader.read().toDart;
        if (result.done) break;
        final bytes = result.value?.toDart;
        if (bytes == null) continue;
        for (final b in bytes) {
          if (b == 0x0A) {
            onLine(utf8.decode(buffer, allowMalformed: true));
            buffer.clear();
          } else if (buffer.length < 1024) {
            buffer.add(b);
          }
        }
      }
    } catch (_) {
      reason = 'USB connection lost';
    } finally {
      reader.releaseLock();
      _reader = null;
    }
    // The port can only close after the reader has let go of it.
    try {
      await port.close().toDart;
    } catch (_) {}
    _port = null;
    if (_wanted) {
      onLost(reason, willRetry: true);
      _startRetry();
    }
  }

  // The ESP32 drops off USB when it resets; reopen it as soon as it is back.
  // getPorts() only returns ports the user already picked, so no prompt.
  void _startRetry() {
    _retry?.cancel();
    _retry = Timer.periodic(const Duration(seconds: 2), (_) async {
      final api = _serialApi;
      if (api == null || !_wanted || _port != null) return;
      final ports = (await api.getPorts().toDart).toDart;
      if (ports.isEmpty) return;
      try {
        await _open(ports.first);
      } catch (_) {
        // Still busy or not back yet; try again on the next tick.
      }
    });
  }
}
