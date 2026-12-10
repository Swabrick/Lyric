import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../library/device_library.dart';
import '../extras.dart';
import '../mini_player.dart';
import '../theme.dart';
import '../widgets.dart';
import 'music_access.dart';

/// Add music from this phone (S-14, S-15, S-17). Lyric never looks for music on its own: this is where the user asks
/// it to. The rationale comes before the system permission prompt, progress is shown while it reads, and the
/// songs end up in Downloads (organised), not in Library.
class AddMusicScreen extends StatelessWidget {
  const AddMusicScreen({super.key});

  Future<void> _start(BuildContext context) async {
    final services = context.services;
    final scanner = services.scanner;
    final ok = await showDialog<bool>(
      context: context,
      builder: (dialogContext) => AlertDialog(
        title: const Text('Allow Lyric to read your music?', style: Tx.titleM),
        content: const Text(
          'Lyric reads the song files, their names and cover pictures on this phone, so it can list and play them. '
          'Your files stay where they are, are never uploaded, and nothing is tracked.',
          style: Tx.bodyL,
        ),
        actions: [
          TextButton(onPressed: () => Navigator.of(dialogContext).pop(false), child: const Text('Not now')),
          TextButton(onPressed: () => Navigator.of(dialogContext).pop(true), child: const Text('Continue')),
        ],
      ),
    );
    if (ok != true) return;
    services.prefs.localMusic = true;
    final access = await scanner.requestAccess();
    if (access == AudioAccess.granted) await scanner.scan();
  }

  @override
  Widget build(BuildContext context) {
    final services = context.services;
    final prefs = services.prefs;
    return DetailScaffold(
      child: Scaffold(
        appBar: AppBar(title: const Text('Add music', style: Tx.titleM)),
        body: StreamBuilder<void>(
          stream: prefs.changes,
          builder: (context, _) {
            final on = prefs.localMusic == true;
            return ListView(
              padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.m, Tk.margin, kDetailInset),
              children: [
                Text(
                  on
                      ? 'Lyric is set to look for music on this phone. It is listed in Downloads, organised by album, artist and song.'
                      : 'Most of your music comes through Lyric itself. If you also have songs stored on this phone, ask Lyric to '
                          'find them. They are kept apart from Lyric\u2019s own music and listed in Downloads.',
                  style: Tx.bodyL,
                ),
                const SizedBox(height: Tk.xl),
                if (on)
                  const MusicAccessPanel()
                else
                  Align(
                    alignment: Alignment.centerLeft,
                    child: PillButton(
                      label: 'Look for music on this phone',
                      icon: Icons.library_music_rounded,
                      onTap: () => _start(context),
                    ),
                  ),
                const SizedBox(height: Tk.xxl),
                const Text('OTHER WAYS', style: Tx.overline),
                const SizedBox(height: Tk.s),
                const ComingSoonTile(icon: Icons.folder_open_rounded, title: 'Choose folders', subtitle: 'Pick exactly where your music lives'),
                const ComingSoonTile(icon: Icons.file_open_rounded, title: 'Import files', subtitle: 'Copy songs into Lyric\u2019s folder'),
                if (on) ...[
                  const SizedBox(height: Tk.xxl),
                  Align(
                    alignment: Alignment.centerLeft,
                    child: TextButton.icon(
                      onPressed: () async {
                        final confirmed = await showDialog<bool>(
                          context: context,
                          builder: (dialogContext) => AlertDialog(
                            title: const Text('Stop looking for music?', style: Tx.titleM),
                            content: const Text(
                              'Lyric stops scanning this phone. Songs already found stay in the list until you remove them.',
                              style: Tx.bodyL,
                            ),
                            actions: [
                              TextButton(onPressed: () => Navigator.of(dialogContext).pop(false), child: const Text('Cancel')),
                              TextButton(onPressed: () => Navigator.of(dialogContext).pop(true), child: const Text('Stop')),
                            ],
                          ),
                        );
                        if (confirmed == true) prefs.localMusic = false;
                      },
                      icon: const Icon(Icons.stop_circle_outlined, color: Tk.textSecondary),
                      label: Text('Stop looking for music', style: Tx.body.copyWith(color: Tk.textSecondary)),
                    ),
                  ),
                ],
              ],
            );
          },
        ),
      ),
    );
  }
}
