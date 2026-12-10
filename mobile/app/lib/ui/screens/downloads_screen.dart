import 'dart:io';

import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/models.dart';
import '../../core/lyric_scope.dart';
import '../activity_sheet.dart';
import '../extras.dart';
import '../nav.dart';
import '../theme.dart';
import '../widgets.dart';
import 'add_music_screen.dart';
import 'library_screen.dart';

enum _Part { manager, albums, artists, songs, folders }

/// Downloads (S-33, S-27): where Lyric's downloads are controlled, and where the music found on this phone is kept in
/// order. The phone's music only appears after the user asked Lyric to look for it (Settings, Library); it is then
/// listed here by album, artist, song and folder, next to the download controls, without mixing into Library.
class DownloadsScreen extends StatefulWidget {
  const DownloadsScreen({super.key, required this.onOpenSettings});

  final VoidCallback onOpenSettings;

  @override
  State<DownloadsScreen> createState() => _DownloadsScreenState();
}

class _DownloadsScreenState extends State<DownloadsScreen> {
  _Part _part = _Part.manager;

  @override
  Widget build(BuildContext context) {
    return SafeArea(
      bottom: false,
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.m, Tk.s, 0),
            child: Row(
              children: [
                const Expanded(child: Text('Downloads', style: Tx.titleL)),
                const ActivityBell(),
                IconButton(
                  tooltip: 'Settings',
                  icon: const Icon(Icons.settings_outlined, color: Tk.textSecondary),
                  onPressed: widget.onOpenSettings,
                ),
              ],
            ),
          ),
          SizedBox(
            height: 56,
            child: ListView(
              scrollDirection: Axis.horizontal,
              padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: Tk.m),
              children: [
                for (final p in _Part.values) ...[
                  Segment(
                    label: switch (p) {
                      _Part.manager => 'Manager',
                      _Part.albums => 'Albums',
                      _Part.artists => 'Artists',
                      _Part.songs => 'Songs',
                      _Part.folders => 'Folders',
                    },
                    selected: _part == p,
                    onTap: () => setState(() => _part = p),
                  ),
                  const SizedBox(width: Tk.s),
                ],
              ],
            ),
          ),
          Expanded(
            child: switch (_part) {
              _Part.manager => const _ManagerTab(),
              _Part.albums => const _PhoneMusic(child: AlbumsTab(scope: ScopeKind.device)),
              _Part.artists => const _PhoneMusic(child: ArtistsTab(scope: ScopeKind.device)),
              _Part.songs => const _PhoneMusic(child: SongsTab(scope: ScopeKind.device)),
              _Part.folders => const ComingSoonPanel(
                  icon: Icons.folder_open_rounded,
                  title: 'Folders',
                  message: 'See your music the way it is arranged on the phone, folder by folder.',
                ),
            },
          ),
        ],
      ),
    );
  }
}

/// Shows the phone's music lists only after the user opted in; before that, a clear way to do it.
class _PhoneMusic extends StatelessWidget {
  const _PhoneMusic({required this.child});

  final Widget child;

  @override
  Widget build(BuildContext context) {
    final prefs = context.services.prefs;
    return StreamBuilder<void>(
      stream: prefs.changes,
      builder: (context, _) {
        if (prefs.localMusic == true) return child;
        return EmptyState(
          icon: Icons.phone_android_rounded,
          title: 'Music from this phone',
          message: 'Lyric only looks for music on the phone when you ask it to. Add it once and it is organised here.',
          actionLabel: 'Add music from this phone',
          onAction: () => pushScreen<void>(context, const AddMusicScreen()),
        );
      },
    );
  }
}

class _ManagerTab extends StatefulWidget {
  const _ManagerTab();

  @override
  State<_ManagerTab> createState() => _ManagerTabState();
}

class _ManagerTabState extends State<_ManagerTab> with LibraryReloading<_ManagerTab> {
  LibraryCounts? _counts;
  int _lyricSongs = 0;

  @override
  void reload() {
    try {
      final library = context.services.library;
      final scope = context.services.scope;
      final counts = library.counts();
      // Lyric's own folder only exists once something is downloaded; until then there is nothing to count.
      final lyric = !Directory(scope.root).existsSync()
          ? 0
          : library.songs(offset: 0, limit: 1000000).tracks.where((t) => scope.owns(t.path)).length;
      setState(() {
        _counts = counts;
        _lyricSongs = lyric;
      });
    } on LibraryException {
      // The numbers are decoration here.
    }
  }

  @override
  Widget build(BuildContext context) {
    final prefs = context.services.prefs;
    final counts = _counts;
    final phoneSongs = counts == null ? 0 : (counts.songs - _lyricSongs).clamp(0, 1 << 30);
    return StreamBuilder<void>(
      stream: prefs.changes,
      builder: (context, _) {
        return ListView(
          padding: const EdgeInsets.only(bottom: kShellInset),
          children: [
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
              child: Container(
                padding: const EdgeInsets.all(Tk.xl),
                decoration: BoxDecoration(
                  borderRadius: BorderRadius.circular(22),
                  border: Border.all(color: Tk.hairline),
                  gradient: const LinearGradient(
                    begin: Alignment.topLeft,
                    end: Alignment.bottomRight,
                    colors: [Tk.greenMid, Tk.blueDeep],
                  ),
                ),
                child: Row(
                  children: [
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          const Text('STORAGE', style: Tx.overline),
                          const SizedBox(height: Tk.s),
                          Text('${songCount(_lyricSongs)} from Lyric', style: Tx.titleM),
                          const SizedBox(height: 2),
                          Text(
                            prefs.localMusic == true ? '${songCount(phoneSongs)} from this phone' : 'Music from this phone: not added',
                            style: Tx.meta.copyWith(color: Tk.textPrimary.withValues(alpha: 0.75)),
                          ),
                        ],
                      ),
                    ),
                    const Icon(Icons.download_for_offline_rounded, size: 40, color: Tk.textPrimary),
                  ],
                ),
              ),
            ),
            const SectionHeader('Download manager'),
            ListTile(
              leading: const Icon(Icons.downloading_rounded, color: Tk.textTertiary),
              title: Text('Queue', style: Tx.body.copyWith(color: Tk.textSecondary)),
              subtitle: const Text('Nothing is downloading', style: Tx.meta),
              trailing: const ComingSoonPill(compact: true),
              onTap: () => showComingSoon(context, 'Downloads from online'),
            ),
            SwitchListTile(
              value: prefs.wifiOnlyDownloads,
              onChanged: (v) => prefs.wifiOnlyDownloads = v,
              activeThumbColor: Tk.onAccent,
              activeTrackColor: Tk.accent,
              secondary: const Icon(Icons.wifi_rounded, color: Tk.textSecondary),
              title: const Text('Download on Wi-Fi only', style: Tx.body),
              subtitle: const Text('Saved now, used when downloads arrive', style: Tx.meta),
            ),
            const ComingSoonTile(icon: Icons.pause_circle_outline_rounded, title: 'Pause all downloads'),
            const ComingSoonTile(icon: Icons.storage_rounded, title: 'Free up space', subtitle: 'Remove downloads you no longer play'),
            const SectionHeader('Downloaded by Lyric'),
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
              child: Text(
                _lyricSongs == 0
                    ? 'Music you download from online is kept in Lyric\u2019s own folder and shows up in Library, so it is always easy to find.'
                    : '${songCount(_lyricSongs)} in Lyric\u2019s folder. They are in Library.',
                style: Tx.bodyL.copyWith(fontSize: 15),
              ),
            ),
            const SectionHeader('From this phone'),
            if (prefs.localMusic == true) ...[
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
                child: Text(
                  '${songCount(phoneSongs)} found. Open Albums, Artists or Songs above to play them.',
                  style: Tx.bodyL.copyWith(fontSize: 15),
                ),
              ),
              const SizedBox(height: Tk.m),
              ListTile(
                leading: const Icon(Icons.sync_rounded, color: Tk.textSecondary),
                title: const Text('Look for new music', style: Tx.body),
                subtitle: const Text('Scan the phone again', style: Tx.meta),
                onTap: () => pushScreen<void>(context, const AddMusicScreen()),
              ),
            ] else
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
                child: Align(
                  alignment: Alignment.centerLeft,
                  child: PillButton(
                    label: 'Add music from this phone',
                    icon: Icons.library_music_rounded,
                    onTap: () => pushScreen<void>(context, const AddMusicScreen()),
                  ),
                ),
              ),
          ],
        );
      },
    );
  }
}
