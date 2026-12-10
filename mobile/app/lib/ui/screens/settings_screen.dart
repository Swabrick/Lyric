import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/models.dart';
import '../../dev/spike_screen.dart';
import '../extras.dart';
import '../mini_player.dart';
import '../nav.dart';
import '../sheets.dart';
import '../sleep_sheet.dart';
import '../sound_sheet.dart';
import '../theme.dart';
import '../widgets.dart';
import 'add_music_screen.dart';
import 'backup_screen.dart';
import 'taste_screen.dart';

/// The nine groups of settings (document 1, F-21), opened from the main list.
enum _Group {
  library(Icons.library_music_outlined, 'Library', 'Music from this phone, backup'),
  sound(Icons.tune_rounded, 'Sound', 'Equalizer, loudness, crossfeed, crossfade'),
  playback(Icons.play_circle_outline_rounded, 'Playback', 'Sleep timer, transitions'),
  online(Icons.cloud_download_outlined, 'Online and offline', 'Downloads, Wi-Fi, offline mode'),
  privacy(Icons.shield_outlined, 'Privacy and learning', 'What Lyric learns, and how to clear it'),
  appearance(Icons.palette_outlined, 'Appearance', 'Theme and motion'),
  notifications(Icons.notifications_none_rounded, 'Notifications and lock screen', 'Controls outside the app'),
  account(Icons.account_circle_outlined, 'Account and sync', 'Sign in, back up, devices'),
  about(Icons.info_outline_rounded, 'About and support', 'Lyric, licences, help');

  const _Group(this.icon, this.title, this.subtitle);

  final IconData icon;
  final String title;
  final String subtitle;
}

class SettingsScreen extends StatelessWidget {
  const SettingsScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final prefs = context.services.prefs;
    return DetailScaffold(
      child: Scaffold(
        appBar: AppBar(title: const Text('Settings', style: Tx.titleM)),
        body: StreamBuilder<void>(
          stream: prefs.changes,
          builder: (context, _) {
            final name = prefs.userName;
            return ListView(
              padding: const EdgeInsets.only(bottom: kDetailInset),
              children: [
                // Profile (S-22): a name, kept on the phone. A picture needs a photo picker: coming soon.
                ListTile(
                  contentPadding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: Tk.s),
                  leading: Container(
                    width: 52,
                    height: 52,
                    alignment: Alignment.center,
                    decoration: const BoxDecoration(
                      shape: BoxShape.circle,
                      gradient: LinearGradient(begin: Alignment.topLeft, end: Alignment.bottomRight, colors: [Tk.blueMid, Tk.greenMid]),
                    ),
                    child: Text(name.isEmpty ? 'L' : name.characters.first.toUpperCase(), style: Tx.titleM),
                  ),
                  title: Text(name.isEmpty ? 'Add your name' : name, style: Tx.titleM),
                  subtitle: const Text('Kept on this phone only', style: Tx.meta),
                  trailing: const Icon(Icons.edit_outlined, color: Tk.textTertiary),
                  onTap: () async {
                    final value = await showNameDialog(context, title: 'Your name', initial: name);
                    if (value != null) prefs.userName = value;
                  },
                ),
                for (final g in _Group.values)
                  ListTile(
                    leading: Icon(g.icon, color: Tk.textSecondary),
                    title: Text(g.title, style: Tx.body),
                    subtitle: Text(g.subtitle, style: Tx.meta),
                    trailing: const Icon(Icons.chevron_right_rounded, color: Tk.textTertiary),
                    onTap: () => pushScreen<void>(context, _GroupScreen(group: g)),
                  ),
              ],
            );
          },
        ),
      ),
    );
  }
}

class _GroupScreen extends StatefulWidget {
  const _GroupScreen({required this.group});

  final _Group group;

  @override
  State<_GroupScreen> createState() => _GroupScreenState();
}

class _GroupScreenState extends State<_GroupScreen> with LibraryReloading<_GroupScreen> {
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

  Widget _note(String text) => Padding(
        padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, 0),
        child: Text(text, style: Tx.meta),
      );

  Widget _link(IconData icon, String title, String subtitle, VoidCallback onTap) => ListTile(
        leading: Icon(icon, color: Tk.textSecondary),
        title: Text(title, style: Tx.body),
        subtitle: Text(subtitle, style: Tx.meta),
        trailing: const Icon(Icons.chevron_right_rounded, color: Tk.textTertiary),
        onTap: onTap,
      );

  List<Widget> _items(BuildContext context) {
    final services = context.services;
    final prefs = services.prefs;
    final counts = _counts;
    switch (widget.group) {
      case _Group.library:
        return [
          _label('Music from this phone'),
          _link(
            Icons.phone_android_rounded,
            prefs.localMusic == true ? 'Music from this phone: on' : 'Add music from this phone',
            prefs.localMusic == true ? 'Scan again or stop looking' : 'Lyric only looks when you ask it to',
            () => pushScreen<void>(context, const AddMusicScreen()),
          ),
          if (counts != null)
            _note('${songCount(counts.songs)} · ${counts.albums} albums · ${counts.artists} artists · ${counts.playlists} playlists'),
          if (counts != null && counts.unavailable > 0)
            _note(
              '${songCount(counts.unavailable)} not on this phone right now. They stay in your lists, dimmed, with their likes '
              'and playlists, and play again when the files are back.',
            ),
          _label('Lyric\u2019s own folder'),
          _note('Music Lyric downloads is kept in its own folder and shown in Library, so it stays organised.'),
          const ComingSoonTile(icon: Icons.visibility_off_outlined, title: 'Hide explicit songs'),
          const ComingSoonTile(icon: Icons.folder_special_outlined, title: 'Playlist folders'),
          _label('Your data'),
          _link(Icons.inventory_2_outlined, 'Backup and restore', 'Keep your likes, playlists and settings safe',
              () => pushScreen<void>(context, const BackupScreen())),
        ];
      case _Group.sound:
        return [
          _label('Sound'),
          _link(Icons.tune_rounded, 'Sound controls', 'Equalizer, loudness, crossfeed, crossfade', () => showSoundSheet(context)),
          const ComingSoonTile(icon: Icons.equalizer_rounded, title: 'Parametric equalizer', subtitle: 'Bands, filter types, headphone profiles'),
          const ComingSoonTile(icon: Icons.surround_sound_rounded, title: 'Spatial audio', subtitle: 'Music, Wide, Immersive'),
          const ComingSoonTile(icon: Icons.high_quality_rounded, title: 'Hi-fi path', subtitle: 'Quality display, resampler, dither, USB audio'),
          const ComingSoonTile(icon: Icons.speaker_rounded, title: 'Speaker protection'),
          const ComingSoonTile(icon: Icons.bug_report_outlined, title: 'Sound diagnostics', subtitle: 'Dropouts and clip guard'),
        ];
      case _Group.playback:
        return [
          _label('Playback'),
          _note('Songs play gapless, and keep playing with the screen off.'),
          _link(Icons.timer_outlined, 'Sleep timer', 'Stop playing after a while, with a gentle fade', () => showSleepSheet(context)),
          const ComingSoonTile(icon: Icons.auto_awesome_rounded, title: 'Smart transitions', subtitle: 'Beat-matched mixing between songs'),
          const ComingSoonTile(icon: Icons.all_inclusive_rounded, title: 'Autoplay', subtitle: 'Keep going with related songs'),
          const ComingSoonTile(icon: Icons.graphic_eq_rounded, title: 'Skip silence'),
        ];
      case _Group.online:
        return [
          _label('Downloads'),
          SwitchListTile(
            value: prefs.wifiOnlyDownloads,
            onChanged: (v) => setState(() => prefs.wifiOnlyDownloads = v),
            activeThumbColor: Tk.onAccent,
            activeTrackColor: Tk.accent,
            secondary: const Icon(Icons.wifi_rounded, color: Tk.textSecondary),
            title: const Text('Download on Wi-Fi only', style: Tx.body),
            subtitle: const Text('Saved now, used when downloads arrive', style: Tx.meta),
          ),
          SwitchListTile(
            value: prefs.autoDownloadOnWifi,
            onChanged: (v) => setState(() => prefs.autoDownloadOnWifi = v),
            activeThumbColor: Tk.onAccent,
            activeTrackColor: Tk.accent,
            secondary: const Icon(Icons.cloud_sync_outlined, color: Tk.textSecondary),
            title: const Text('Download new music automatically', style: Tx.body),
            subtitle: const Text('Saved now, used when downloads arrive', style: Tx.meta),
          ),
          const ComingSoonTile(icon: Icons.airplanemode_active_rounded, title: 'Offline mode', subtitle: 'Only show what is on this phone'),
          const ComingSoonTile(icon: Icons.sd_storage_outlined, title: 'Download quality'),
          _label('Connect'),
          const ComingSoonTile(icon: Icons.devices_rounded, title: 'Lyric Connect', subtitle: 'Control and move playback between devices'),
        ];
      case _Group.privacy:
        return [
          _label('Privacy and learning'),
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
          _link(Icons.block_flipped, 'Left out of suggestions', 'See them and include them again',
              () => pushScreen<void>(context, const TasteScreen())),
          ListTile(
            leading: const Icon(Icons.history_toggle_off_rounded, color: Tk.textSecondary),
            title: const Text('Forget what Lyric learned', style: Tx.body),
            subtitle: const Text('Clears play counts and "recently played". Likes and playlists stay.', style: Tx.meta),
            onTap: () async {
              final confirmed = await showDialog<bool>(
                context: context,
                builder: (dialogContext) => AlertDialog(
                  title: const Text('Forget what Lyric learned?', style: Tx.titleM),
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
          const ComingSoonTile(icon: Icons.query_stats_rounded, title: 'Share anonymous usage', subtitle: 'Off. Nothing is measured by default'),
          _note('Lyric has no ads, no trackers and no analytics. Your files are never uploaded.'),
        ];
      case _Group.appearance:
        return [
          _label('Appearance'),
          _note('Lyric is dark. A light theme is planned.'),
          const ComingSoonTile(icon: Icons.light_mode_outlined, title: 'Light theme'),
          SwitchListTile(
            value: prefs.motionCover,
            onChanged: (v) => setState(() => prefs.motionCover = v),
            activeThumbColor: Tk.onAccent,
            activeTrackColor: Tk.accent,
            secondary: const Icon(Icons.motion_photos_on_outlined, color: Tk.textSecondary),
            title: const Text('Motion cover', style: Tx.body),
            subtitle: const Text('Saved now; moving covers arrive in a later release', style: Tx.meta),
          ),
          const ComingSoonTile(icon: Icons.translate_rounded, title: 'Language'),
          _note('Animations follow your phone\u2019s Reduce Motion setting.'),
        ];
      case _Group.notifications:
        return [
          _label('Notifications and lock screen'),
          _note('The notification and the lock screen show the cover, the title and the controls (previous, play and pause, next).'),
          const ComingSoonTile(icon: Icons.notifications_active_outlined, title: 'Scan and download alerts'),
          const ComingSoonTile(icon: Icons.widgets_outlined, title: 'Widgets'),
          const ComingSoonTile(icon: Icons.directions_car_outlined, title: 'CarPlay and Android Auto'),
        ];
      case _Group.account:
        return [
          const Padding(
            padding: EdgeInsets.fromLTRB(Tk.margin, Tk.l, Tk.margin, 0),
            child: Text(
              'Lyric works fully without an account. Signing in will keep your playlists, likes and settings in step across phones.',
              style: Tx.bodyL,
            ),
          ),
          const SizedBox(height: Tk.l),
          const ComingSoonTile(icon: Icons.login_rounded, title: 'Sign in'),
          const ComingSoonTile(icon: Icons.sync_rounded, title: 'Sync playlists and likes'),
          const ComingSoonTile(icon: Icons.psychology_outlined, title: 'Back up what Lyric learned'),
          const ComingSoonTile(icon: Icons.devices_other_rounded, title: 'Your devices'),
          const ComingSoonTile(icon: Icons.download_rounded, title: 'Export my data'),
          const ComingSoonTile(icon: Icons.delete_outline_rounded, title: 'Delete account'),
        ];
      case _Group.about:
        return [
          _label('About'),
          const Padding(
            padding: EdgeInsets.symmetric(horizontal: Tk.margin),
            child: Text(
              'Lyric plays your music your way: gapless, loudness-balanced, with lyrics that follow along. Your files are '
              'never uploaded, nothing is tracked, and there are no ads.',
              style: Tx.bodyL,
            ),
          ),
          const SizedBox(height: Tk.l),
          _note('Library file: ${services.engine.libraryCount} songs indexed'),
          const ComingSoonTile(icon: Icons.description_outlined, title: 'Open-source licences'),
          const ComingSoonTile(icon: Icons.help_outline_rounded, title: 'Help and support'),
          _label('Developer'),
          _link(Icons.science_outlined, 'Engine tests', 'The first playback test screens', () => pushScreen<void>(context, const SpikeScreen())),
        ];
    }
  }

  @override
  Widget build(BuildContext context) {
    return DetailScaffold(
      child: Scaffold(
        appBar: AppBar(title: Text(widget.group.title, style: Tx.titleM)),
        body: StreamBuilder<void>(
          stream: context.services.prefs.changes,
          builder: (context, _) => ListView(
            padding: const EdgeInsets.only(bottom: kDetailInset),
            children: _items(context),
          ),
        ),
      ),
    );
  }
}
