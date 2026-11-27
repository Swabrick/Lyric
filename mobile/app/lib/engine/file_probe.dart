import 'dart:io';

/// Tries to open a file from inside the app and describes what happened.
String describeFile(String path) {
  try {
    final file = File(path);
    if (!file.existsSync()) {
      return 'File check: does not exist';
    }
    final handle = file.openSync();
    try {
      final head = handle.readSync(3);
      final hex = head.map((b) => b.toRadixString(16).padLeft(2, '0')).join(' ');
      return 'File check: readable, ${file.lengthSync()} bytes, starts with $hex';
    } finally {
      handle.closeSync();
    }
  } catch (e) {
    return 'File check FAILED: $e';
  }
}
