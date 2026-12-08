import 'package:flutter/material.dart';

import '../../app/scanner.dart';
import '../../app/services.dart';
import '../../library/device_library.dart';
import '../theme.dart';
import '../widgets.dart';

/// Asks for access to the phone's music, scans it, and shows the progress. Used on Home while the library is
/// empty, and in Settings.
class MusicAccessPanel extends StatelessWidget {
  const MusicAccessPanel({super.key});

  @override
  Widget build(BuildContext context) {
    final scanner = context.services.scanner;
    return StreamBuilder<ScanState>(
      stream: scanner.stream,
      initialData: scanner.state,
      builder: (context, snap) {
        final s = snap.data ?? const ScanState();
        return Container(
          width: double.infinity,
          padding: const EdgeInsets.all(Tk.xl),
          decoration: BoxDecoration(
            color: Tk.surface1,
            borderRadius: BorderRadius.circular(20),
            border: Border.all(color: Tk.hairline),
          ),
          child: _content(context, scanner, s),
        );
      },
    );
  }

  Widget _content(BuildContext context, LibraryScanner scanner, ScanState s) {
    if (s.running) {
      final progress = s.progress;
      return Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          const Text('Reading your music', style: Tx.titleM),
          const SizedBox(height: Tk.s),
          Text(
            s.total > 0 ? '${s.processed} of ${s.total} songs' : 'Looking for songs on this phone…',
            style: Tx.meta,
          ),
          const SizedBox(height: Tk.l),
          ClipRRect(
            borderRadius: BorderRadius.circular(4),
            child: LinearProgressIndicator(
              value: progress,
              minHeight: 4,
              backgroundColor: Tk.track,
              color: Tk.accent,
            ),
          ),
          const SizedBox(height: Tk.s),
          const Text('You can keep using the app while this runs.', style: Tx.meta),
        ],
      );
    }

    switch (s.access) {
      case AudioAccess.granted:
        final last = s.last;
        return Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const Row(
              children: [
                Icon(Icons.check_circle_rounded, color: Tk.success, size: 22),
                SizedBox(width: Tk.s),
                Text('Music access is on', style: Tx.titleM),
              ],
            ),
            const SizedBox(height: Tk.s),
            Text(
              last == null
                  ? 'Lyric reads the songs on this phone. Nothing leaves your device.'
                  : '${last.listed} songs found · ${last.added} new · ${last.updated} updated',
              style: Tx.meta,
            ),
            if (s.error != null) ...[
              const SizedBox(height: Tk.s),
              Text(s.error!, style: Tx.meta.copyWith(color: Tk.error)),
            ],
            const SizedBox(height: Tk.l),
            PillButton(label: 'Scan now', icon: Icons.sync_rounded, filled: false, onTap: scanner.scan),
          ],
        );
      case AudioAccess.denied:
        return _ask(
          context,
          title: 'Add your music',
          message: 'Lyric plays the songs already on your phone. It needs permission to read them. '
              'Your files are never uploaded and nothing is tracked.',
          label: 'Allow access to music',
          onTap: () async {
            final access = await scanner.requestAccess();
            if (access == AudioAccess.granted) await scanner.scan();
          },
        );
      case AudioAccess.blocked:
        return _ask(
          context,
          title: 'Music access is turned off',
          message: 'Turn on "Music and audio" for Lyric in the phone settings, then come back.',
          label: 'Open settings',
          onTap: scanner.openAppSettings,
        );
    }
  }

  Widget _ask(BuildContext context,
      {required String title, required String message, required String label, required VoidCallback onTap}) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        Text(title, style: Tx.titleM),
        const SizedBox(height: Tk.s),
        Text(message, style: Tx.bodyL.copyWith(fontSize: 15)),
        const SizedBox(height: Tk.xl),
        PillButton(label: label, icon: Icons.library_music_rounded, onTap: onTap),
      ],
    );
  }
}
