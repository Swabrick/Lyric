import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/backup_model.dart';
import '../mini_player.dart';
import '../theme.dart';
import '../widgets.dart';

/// Backups of the library (likes, playlists, play counts, what was left out of suggestions) and the sound settings.
/// No music is ever copied: only the information about it.
class BackupScreen extends StatefulWidget {
  const BackupScreen({super.key});

  @override
  State<BackupScreen> createState() => _BackupScreenState();
}

class _BackupScreenState extends State<BackupScreen> {
  List<BackupEntry> _entries = const [];
  bool _busy = false;
  bool _started = false;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (!_started) {
      _started = true;
      _reload();
    }
  }

  Future<void> _reload() async {
    final list = await context.services.backup.list();
    if (mounted) setState(() => _entries = list);
  }

  String _date(DateTime d) => '${d.day}/${d.month}/${d.year} ${two(d.hour)}:${two(d.minute)}';

  Future<void> _create() async {
    setState(() => _busy = true);
    try {
      final s = await context.services.backup.create();
      if (!mounted) return;
      showToast(context, 'Backed up ${songCountText(s.songs)} and ${s.playlists} playlists');
    } on BackupException catch (e) {
      if (mounted) showToast(context, e.message);
    } finally {
      if (mounted) setState(() => _busy = false);
      await _reload();
    }
  }

  String songCountText(int n) => n == 1 ? '1 song' : '$n songs';

  Future<void> _restore(BackupEntry entry) async {
    final services = context.services;
    BackupSummary summary;
    try {
      summary = await services.backup.inspect(entry.path);
    } on BackupException catch (e) {
      if (mounted) showToast(context, e.message);
      return;
    }
    if (!mounted) return;
    final when = summary.created;
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (dialogContext) => AlertDialog(
        title: Text('Restore this backup?', style: Tx.titleM),
        content: Text(
          'It holds ${songCountText(summary.songs)}, ${summary.playlists} playlists and ${summary.liked} liked songs'
          '${when == null ? '' : ', saved ${_date(when)}'}.\n\n'
          'Your library as it is now is saved first, so you can undo this. Songs whose files are not on this phone '
          'will show as "Not on this device".',
          style: Tx.bodyL.copyWith(fontSize: 15),
        ),
        actions: [
          TextButton(onPressed: () => Navigator.of(dialogContext).pop(false), child: const Text('Cancel')),
          TextButton(onPressed: () => Navigator.of(dialogContext).pop(true), child: const Text('Restore')),
        ],
      ),
    );
    if (confirmed != true || !mounted) return;
    setState(() => _busy = true);
    try {
      await services.backup.restore(entry.path);
      // A restored library may name files that moved or are gone: look at the phone again.
      services.scanner.scanIfAllowed();
      if (mounted) showToast(context, 'Restored. Checking your music…');
    } on BackupException catch (e) {
      if (mounted) showToast(context, e.message);
    } finally {
      if (mounted) setState(() => _busy = false);
      await _reload();
    }
  }

  Future<void> _delete(BackupEntry entry) async {
    await context.services.backup.delete(entry.path);
    await _reload();
  }

  @override
  Widget build(BuildContext context) {
    final services = context.services;
    return DetailScaffold(
      child: Scaffold(
        appBar: AppBar(title: const Text('Backup and restore', style: Tx.titleM)),
        body: ListView(
          padding: const EdgeInsets.only(bottom: kDetailInset),
          children: [
            const Padding(
              padding: EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, Tk.l),
              child: Text(
                'A backup keeps your likes, playlists, play counts, what you left out of suggestions and your sound '
                'settings. It does not copy any music.',
                style: Tx.bodyL,
              ),
            ),
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
              child: Align(
                alignment: Alignment.centerLeft,
                child: PillButton(
                  label: _busy ? 'Working…' : 'Back up now',
                  icon: Icons.cloud_upload_outlined,
                  onTap: _busy ? null : _create,
                ),
              ),
            ),
            Padding(
              padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.l, Tk.margin, 0),
              child: Text(
                'Backups are kept in this folder, which you can open with a file manager or copy over USB to keep them '
                'safe elsewhere:\n${services.backup.directory}',
                style: Tx.meta,
              ),
            ),
            const Padding(
              padding: EdgeInsets.fromLTRB(Tk.margin, Tk.xxl, Tk.margin, Tk.s),
              child: Text('YOUR BACKUPS', style: Tx.overline),
            ),
            if (_entries.isEmpty)
              const Padding(
                padding: EdgeInsets.symmetric(horizontal: Tk.margin),
                child: Text('None yet.', style: Tx.meta),
              ),
            for (final e in _entries)
              ListTile(
                key: ValueKey(e.path),
                leading: const Icon(Icons.inventory_2_outlined, color: Tk.textSecondary),
                title: Text(e.name, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.body.copyWith(fontSize: 14)),
                subtitle: Text('${_date(e.modified)} · ${formatBytes(e.bytes)}', style: Tx.meta),
                trailing: PopupMenuButton<String>(
                  icon: const Icon(Icons.more_vert_rounded, color: Tk.textTertiary),
                  color: Tk.surface3,
                  onSelected: (v) => v == 'restore' ? _restore(e) : _delete(e),
                  itemBuilder: (context) => const [
                    PopupMenuItem<String>(value: 'restore', child: Text('Restore')),
                    PopupMenuItem<String>(value: 'delete', child: Text('Delete')),
                  ],
                ),
              ),
          ],
        ),
      ),
    );
  }
}
