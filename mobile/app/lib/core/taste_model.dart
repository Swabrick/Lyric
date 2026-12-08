/// Something the user told Lyric to leave out of suggestions.
class TasteItem {
  const TasteItem({
    required this.kind,
    required this.subject,
    required this.mode,
    required this.until,
    required this.title,
    required this.subtitle,
  });

  factory TasteItem.fromJson(Map<String, Object?> j) => TasteItem(
        kind: j['kind'] is String ? j['kind']! as String : '',
        subject: j['subject'] is String ? j['subject']! as String : '',
        mode: j['mode'] is String ? j['mode']! as String : 'exclude',
        until: (j['until'] as num?)?.toInt() ?? 0,
        title: j['title'] is String ? j['title']! as String : '',
        subtitle: j['subtitle'] is String ? j['subtitle']! as String : '',
      );

  /// "song", "album" or "artist".
  final String kind;
  final String subject;

  /// "exclude", "snooze" or "not_interested".
  final String mode;

  /// When a snooze ends (seconds since 1970); 0 when it does not end.
  final int until;
  final String title;
  final String subtitle;

  static const _months = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];

  /// "Left out", "Not interested", "Snoozed until 6 Jan".
  String get modeLabel {
    switch (mode) {
      case 'snooze':
        if (until <= 0) return 'Snoozed';
        final d = DateTime.fromMillisecondsSinceEpoch(until * 1000);
        return 'Snoozed until ${d.day} ${_months[d.month - 1]}';
      case 'not_interested':
        return 'Not interested';
      default:
        return 'Left out of suggestions';
    }
  }

  String get kindLabel => switch (kind) {
        'song' => 'Song',
        'album' => 'Album',
        'artist' => 'Artist',
        _ => kind,
      };
}
