import 'package:flutter/material.dart';

import '../mini_player.dart';
import '../nav.dart';
import '../theme.dart';
import 'collection_screen.dart';
import 'discover_screen.dart';
import 'home_screen.dart';
import 'library_screen.dart';
import 'settings_screen.dart';

/// The four tabs, the mini player above them, and everything that is pushed over them.
class ShellScreen extends StatefulWidget {
  const ShellScreen({super.key});

  @override
  State<ShellScreen> createState() => _ShellScreenState();
}

class _ShellScreenState extends State<ShellScreen> {
  int _index = 0;
  final GlobalKey<DiscoverScreenState> _discoverKey = GlobalKey<DiscoverScreenState>();

  void _select(int i) {
    if (i == _index) {
      // A second tap on Discover puts the cursor in the search field.
      if (i == 1) _discoverKey.currentState?.focusSearch();
      return;
    }
    setState(() => _index = i);
  }

  void _openSettings() => pushScreen<void>(context, const SettingsScreen());

  @override
  Widget build(BuildContext context) {
    return PopScope(
      canPop: _index == 0,
      onPopInvokedWithResult: (didPop, result) {
        if (!didPop) setState(() => _index = 0);
      },
      child: Scaffold(
        body: IndexedStack(
          index: _index,
          children: [
            HomeScreen(onOpenSettings: _openSettings),
            DiscoverScreen(key: _discoverKey),
            LibraryScreen(onSearch: () => _select(1), onOpenSettings: _openSettings),
            const CollectionScreen(kind: CollectionKind.liked, title: 'Liked songs', embedded: true),
          ],
        ),
        bottomNavigationBar: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            const Padding(
              padding: EdgeInsets.fromLTRB(Tk.m, Tk.xs, Tk.m, Tk.s),
              child: MiniPlayer(),
            ),
            _TabBar(index: _index, onSelect: _select),
          ],
        ),
      ),
    );
  }
}

class _TabBar extends StatelessWidget {
  const _TabBar({required this.index, required this.onSelect});

  final int index;
  final ValueChanged<int> onSelect;

  static const _items = <(IconData, IconData, String)>[
    (Icons.home_outlined, Icons.home_rounded, 'Home'),
    (Icons.explore_outlined, Icons.explore_rounded, 'Discover'),
    (Icons.library_music_outlined, Icons.library_music_rounded, 'Library'),
    (Icons.favorite_border_rounded, Icons.favorite_rounded, 'Liked'),
  ];

  @override
  Widget build(BuildContext context) {
    return DecoratedBox(
      decoration: const BoxDecoration(
        color: Tk.bg,
        border: Border(top: BorderSide(color: Tk.hairline)),
      ),
      child: SafeArea(
        top: false,
        child: SizedBox(
          height: 64,
          child: Row(
            children: [
              for (var i = 0; i < _items.length; i++)
                Expanded(
                  child: InkResponse(
                    onTap: () => onSelect(i),
                    radius: 36,
                    child: Semantics(
                      selected: i == index,
                      button: true,
                      label: _items[i].$3,
                      child: Column(
                        mainAxisAlignment: MainAxisAlignment.center,
                        children: [
                          Icon(
                            i == index ? _items[i].$2 : _items[i].$1,
                            size: 26,
                            color: i == index ? Tk.accent : Tk.textTertiary,
                          ),
                          const SizedBox(height: 3),
                          Text(
                            _items[i].$3,
                            style: Tx.label.copyWith(
                              fontSize: 11,
                              color: i == index ? Tk.accent : Tk.textTertiary,
                              fontWeight: i == index ? FontWeight.w600 : FontWeight.w400,
                            ),
                          ),
                        ],
                      ),
                    ),
                  ),
                ),
            ],
          ),
        ),
      ),
    );
  }
}
