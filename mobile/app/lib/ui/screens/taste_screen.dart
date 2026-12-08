import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/taste_model.dart';
import '../mini_player.dart';
import '../theme.dart';
import '../widgets.dart';

/// What was left out of suggestions, with a way to bring each back.
class TasteScreen extends StatefulWidget {
  const TasteScreen({super.key});

  @override
  State<TasteScreen> createState() => _TasteScreenState();
}

class _TasteScreenState extends State<TasteScreen> with LibraryReloading<TasteScreen> {
  List<TasteItem> _items = const [];
  bool _loaded = false;

  @override
  void reload() {
    try {
      setState(() {
        _items = context.services.library.tasteExclusions();
        _loaded = true;
      });
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  IconData _icon(String kind) => switch (kind) {
        'artist' => Icons.person_rounded,
        'album' => Icons.album_rounded,
        _ => Icons.music_note_rounded,
      };

  @override
  Widget build(BuildContext context) {
    return DetailScaffold(
      child: Scaffold(
        appBar: AppBar(title: const Text('Left out of suggestions', style: Tx.titleM)),
        body: _loaded && _items.isEmpty
            ? const EmptyState(
                icon: Icons.visibility_outlined,
                title: 'Nothing is left out',
                message: 'Use "Not interested" or "Snooze" in a song\'s menu to keep something out of Quick picks.',
              )
            : ListView(
                padding: const EdgeInsets.only(bottom: kDetailInset),
                children: [
                  const Padding(
                    padding: EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, Tk.m),
                    child: Text(
                      'These stay in your library, your playlists and your likes. They are only kept out of what Lyric suggests.',
                      style: Tx.meta,
                    ),
                  ),
                  for (final item in _items)
                    ListTile(
                      key: ValueKey('${item.kind}-${item.subject}'),
                      leading: Container(
                        width: 44,
                        height: 44,
                        decoration: BoxDecoration(color: Tk.surface2, borderRadius: BorderRadius.circular(10)),
                        child: Icon(_icon(item.kind), color: Tk.textSecondary),
                      ),
                      title: Text(item.title, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.body),
                      subtitle: Text(
                        item.subtitle.isEmpty ? '${item.kindLabel} · ${item.modeLabel}' : '${item.subtitle} · ${item.modeLabel}',
                        maxLines: 1,
                        overflow: TextOverflow.ellipsis,
                        style: Tx.meta,
                      ),
                      trailing: TextButton(
                        onPressed: () => context.services.library.includeAgain(item),
                        child: Text('Include again', style: Tx.meta.copyWith(color: Tk.accent)),
                      ),
                    ),
                ],
              ),
      ),
    );
  }
}
