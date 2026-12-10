import 'package:flutter/material.dart';

import '../app/scanner.dart';
import '../app/services.dart';
import '../core/library_api.dart';
import '../core/models.dart';
import 'extras.dart';
import 'sheets.dart';
import 'theme.dart';
import 'widgets.dart';

/// The bell in the page headers. A dot shows while a scan is running or after one that found something to report.
class ActivityBell extends StatelessWidget {
  const ActivityBell({super.key});

  @override
  Widget build(BuildContext context) {
    final scanner = context.services.scanner;
    return StreamBuilder<ScanState>(
      stream: scanner.stream,
      initialData: scanner.state,
      builder: (context, snap) {
        final s = snap.data ?? const ScanState();
        final dot = s.running || s.error != null;
        return IconButton(
          tooltip: dot ? 'Activity, something new' : 'Activity',
          onPressed: () => showActivitySheet(context),
          icon: Stack(
            clipBehavior: Clip.none,
            children: [
              const Icon(Icons.notifications_none_rounded, color: Tk.textSecondary),
              if (dot)
                Positioned(
                  right: -1,
                  top: -1,
                  child: Container(
                    width: 9,
                    height: 9,
                    decoration: const BoxDecoration(color: Tk.info, shape: BoxShape.circle),
                  ),
                ),
            ],
          ),
        );
      },
    );
  }
}

/// What has happened lately: scans of the phone and songs that went missing. New-release alerts will join when
/// online music does.
Future<void> showActivitySheet(BuildContext context) {
  return showLyricSheet<void>(
    context,
    builder: (sheetContext) {
      final services = sheetContext.services;
      LibraryCounts? counts;
      try {
        counts = services.library.counts();
      } on LibraryException {
        counts = null;
      }
      final scan = services.scanner.state;
      final last = scan.last;
      return SafeArea(
        child: SingleChildScrollView(
          child: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              const SheetHandle(),
              const Padding(
                padding: EdgeInsets.fromLTRB(Tk.margin, 0, Tk.margin, Tk.s),
                child: Text('Activity', style: Tx.titleL),
              ),
              if (scan.running)
                ListTile(
                  leading: const SizedBox(
                    width: 24,
                    height: 24,
                    child: CircularProgressIndicator(strokeWidth: 2, color: Tk.accent),
                  ),
                  title: const Text('Reading music on this phone', style: Tx.body),
                  subtitle: Text(scan.total > 0 ? '${scan.processed} of ${scan.total} songs' : 'Looking for songs', style: Tx.meta),
                )
              else if (last != null)
                ListTile(
                  leading: const Icon(Icons.check_circle_rounded, color: Tk.success),
                  title: const Text('Scan finished', style: Tx.body),
                  subtitle: Text('${last.listed} songs found · ${last.added} new · ${last.updated} updated', style: Tx.meta),
                ),
              if (scan.error != null)
                ListTile(
                  leading: const Icon(Icons.error_outline_rounded, color: Tk.error),
                  title: const Text('The last scan did not finish', style: Tx.body),
                  subtitle: Text(scan.error!, style: Tx.meta),
                ),
              if (counts != null && counts.unavailable > 0)
                ListTile(
                  leading: const Icon(Icons.cloud_off_rounded, color: Tk.textSecondary),
                  title: const Text('Some songs are not on this phone', style: Tx.body),
                  subtitle: Text('${songCount(counts.unavailable)} will play again when their files are back', style: Tx.meta),
                ),
              if (!scan.running && last == null && scan.error == null && (counts == null || counts.unavailable == 0))
                const Padding(
                  padding: EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, Tk.l),
                  child: Text('Nothing new. Scans and problems with your files show up here.', style: Tx.meta),
                ),
              const ComingSoonTile(
                icon: Icons.new_releases_outlined,
                title: 'New releases from your artists',
                subtitle: 'Alerts arrive with online music',
              ),
              const SizedBox(height: Tk.l),
            ],
          ),
        ),
      );
    },
  );
}
