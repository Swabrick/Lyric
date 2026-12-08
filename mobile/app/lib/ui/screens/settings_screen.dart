import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/models.dart';
import '../../dev/spike_screen.dart';
import '../mini_player.dart';
import '../sound_sheet.dart';
import 'backup_screen.dart';
import 'taste_screen.dart';
import '../nav.dart';
import '../theme.dart';
import '../widgets.dart';
import 'music_access.dart';

class SettingsScreen extends StatefulWidget {
  const SettingsScreen({super.key});

  @override
  State<SettingsScreen> createState() => _SettingsScreenState();
}

class _SettingsScreenState extends State<SettingsScreen> with LibraryReloading<SettingsScreen> {
  LibraryCounts? _counts;

  @override
  void reload() {
    try {
      setState(() => _counts = context.services.library.counts());
    } on LibraryException {
      // The counts are decoration here.
    }
  }

  Widget _label(String text) => Padding(
        padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.xxl, Tk.margin, Tk.m),
        child: Text(text.toUpperCase(), style: Tx.overline),
      );

  @override
  Widget build(BuildContext context) {
    final counts = _counts;
    final services = context.services;
    return DetailScaffold(
      child: Scaffold(
        appBar: AppBar(title: const Text('Settings', style: Tx.titleM)),
        body: ListView(
          padding: const EdgeInsets.only(bottom: kDetailInset),
          children: [
            _label('Music'),
            const Padding(padding: EdgeInsets.symmetric(horizontal: Tk.margin), child: MusicAccessPanel()),
            if (counts != null)
              Padding(
                padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.l, Tk.margin, 0),
                child: Text(
                  '${songCount(counts.songs)} · ${counts.albums} albums · ${counts.artists} artists · '
                  '${counts.playlists} playlists',
                  style: Tx.meta,
                ),
              ),
            if (counts != null && counts.unavailable > 0)
              Padding(
                padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, 0),
                child: Text(
                  '${songCount(counts.unavailable)} not on this phone right now. They stay in your lists, dimmed, '
                  'with their likes and playlists, and play again when the files are back.',
                  style: Tx.meta,
                ),
              ),
            _label('Playback'),
            ListTile(
              leading: const Icon(Icons.tune_rounded, color: Tk.textSecondary),
              title: const Text('Sound', style: Tx.body),
              subtitle: const Text('Equalizer, loudness, crossfeed, crossfade', style: Tx.meta),
              trailing: const Icon(Icons.chevron_right_rounded, color: Tk.textTertiary),
              onTap: () => showSoundSheet(context),
            ),
            _label('Privacy and suggestions'),
            StreamBuilder<bool>(
              stream: services.player.privateChanges,
              initialData: services.player.privateSession,
              builder: (context, snap) => SwitchListTile(
                value: snap.data ?? false,
                onChanged: (v) => services.player.privateSession = v,
                activeThumbColor: Tk.onAccent,
                activeTrackColor: Tk.accent,
                secondary: const Icon(Icons.visibility_off_outlined, color: Tk.textSecondary),
                title: const Text('Private session', style: Tx.body),
                subtitle: const Text('Nothing you play is learned from until you close the app.', style: Tx.meta),
              ),
            ),
            ListTile(
              leading: const Icon(Icons.block_flipped, color: Tk.textSecondary),
              title: const Text('Left out of suggestions', style: Tx.body),
              subtitle: const Text('See them and include them again', style: Tx.meta),
              trailing: const Icon(Icons.chevron_right_rounded, color: Tk.textTertiary),
              onTap: () => pushScreen<void>(context, const TasteScreen()),
            ),
            ListTile(
              leading: const Icon(Icons.history_toggle_off_rounded, color: Tk.textSecondary),
              title: const Text('Forget what Lyric learned', style: Tx.body),
              subtitle: const Text('Clears play counts and "recently played". Likes and playlists stay.', style: Tx.meta),
              onTap: () async {
                final confirmed = await showDialog<bool>(
                  context: context,
                  builder: (dialogContext) => AlertDialog(
                    title: Text('Forget what Lyric learned?', style: Tx.titleM),
                    content: const Text(
                      'Play counts and "recently played" go back to empty. Your likes, playlists and songs are not touched.',
                      style: Tx.bodyL,
                    ),
                    actions: [
                      TextButton(onPressed: () => Navigator.of(dialogContext).pop(false), child: const Text('Cancel')),
                      TextButton(
                        onPressed: () => Navigator.of(dialogContext).pop(true),
                        child: const Text('Forget', style: TextStyle(color: Tk.error)),
                      ),
                    ],
                  ),
                );
                if (confirmed == true && context.mounted) {
                  services.library.clearListeningHistory();
                  showToast(context, 'Forgotten');
                }
              },
            ),
            _label('Your data'),
            ListTile(
              leading: const Icon(Icons.inventory_2_outlined, color: Tk.textSecondary),
              title: const Text('Backup and restore', style: Tx.body),
              subtitle: const Text('Keep your likes, playlists and settings safe', style: Tx.meta),
              trailing: const Icon(Icons.chevron_right_rounded, color: Tk.textTertiary),
              onTap: () => pushScreen<void>(context, const BackupScreen()),
            ),
            _label('Developer'),
            ListTile(
              leading: const Icon(Icons.science_outlined, color: Tk.textSecondary),
              title: const Text('Engine tests', style: Tx.body),
              subtitle: const Text('The first playback test screens', style: Tx.meta),
              trailing: const Icon(Icons.chevron_right_rounded, color: Tk.textTertiary),
              onTap: () => pushScreen<void>(context, const SpikeScreen()),
            ),
            _label('About'),
            const Padding(
              padding: EdgeInsets.symmetric(horizontal: Tk.margin),
              child: Text(
                'Lyric plays the music already on your phone. Your files are never uploaded, nothing is tracked, '
                'and there are no ads.',
                style: Tx.bodyL,
              ),
            ),
            const SizedBox(height: Tk.l),
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
              child: Text('Library file: ${services.engine.libraryCount} songs indexed', style: Tx.meta),
            ),
          ],
        ),
      ),
    );
  }
}
