/// One line of lyrics. [timeMs] is -1 when the lyrics are not time-synced.
class LyricLine {
  const LyricLine(this.timeMs, this.text);
  final int timeMs;
  final String text;
}

class LyricsData {
  const LyricsData({required this.found, required this.synced, required this.source, required this.lines});

  factory LyricsData.fromJson(Map<String, Object?> j) {
    final raw = j['lines'];
    final lines = <LyricLine>[];
    if (raw is List) {
      for (final item in raw) {
        if (item is Map) {
          lines.add(LyricLine((item['t'] as num?)?.toInt() ?? -1, item['text'] is String ? item['text']! as String : ''));
        }
      }
    }
    return LyricsData(
      found: j['found'] == true && lines.isNotEmpty,
      synced: j['synced'] == true,
      source: j['source'] is String ? j['source']! as String : 'none',
      lines: lines,
    );
  }

  static const none = LyricsData(found: false, synced: false, source: 'none', lines: []);

  final bool found;
  final bool synced;

  /// "tags" (inside the song file), "file" (a .lrc beside it) or "none".
  final String source;
  final List<LyricLine> lines;

  /// The line to highlight at [positionMs]: the last one that has started. -1 before the first line, and always -1
  /// for lyrics that are not synced.
  int indexAt(int positionMs) {
    if (!synced || lines.isEmpty) return -1;
    var lo = 0;
    var hi = lines.length - 1;
    var answer = -1;
    while (lo <= hi) {
      final mid = (lo + hi) >> 1;
      if (lines[mid].timeMs <= positionMs) {
        answer = mid;
        lo = mid + 1;
      } else {
        hi = mid - 1;
      }
    }
    return answer;
  }

  String get sourceLabel => switch (source) {
        'tags' => 'From the song file',
        'file' => 'From a lyrics file next to the song',
        _ => '',
      };
}

/// The sleep timer as the player shows it.
class SleepInfo {
  const SleepInfo({this.active = false, this.endOfSong = false, this.remainingSeconds = 0});

  factory SleepInfo.fromJson(Map<String, Object?> j) => SleepInfo(
        active: j['active'] == true,
        endOfSong: j['endOfSong'] == true,
        remainingSeconds: (j['remainingSeconds'] as num?)?.toInt() ?? 0,
      );

  final bool active;
  final bool endOfSong;
  final int remainingSeconds;

  /// "End of song", "42 min", "50 s".
  String get label {
    if (!active) return 'Off';
    if (endOfSong) return 'End of song';
    return formatSleepRemaining(remainingSeconds);
  }
}

String formatSleepRemaining(int seconds) {
  if (seconds <= 0) return '0 s';
  if (seconds < 60) return '$seconds s';
  final minutes = (seconds + 59) ~/ 60;
  if (minutes < 60) return '$minutes min';
  final h = minutes ~/ 60;
  final m = minutes % 60;
  return m == 0 ? '$h h' : '$h h $m min';
}
