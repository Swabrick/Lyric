import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../mini_player.dart';
import '../nav.dart';
import '../theme.dart';
import 'discover_screen.dart';
import 'downloads_screen.dart';
import 'home_screen.dart';
import 'library_screen.dart';
import 'settings_screen.dart';
import 'welcome_screen.dart';

/// The four tabs, and over them one floating dock: the mini player resting on the tab bar. The pages run behind the
/// dock (the bar is about 90 percent see-through and has no line on top), so the page can be seen through it.
class ShellScreen extends StatefulWidget {
  const ShellScreen({super.key});

  @override
  State<ShellScreen> createState() => _ShellScreenState();
}

class _ShellScreenState extends State<ShellScreen> {
  int _index = 0;

  @override
  void initState() {
    super.initState();
    // First launch only: a phone that already had music (or a person who has been through it) never sees it.
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted) return;
      final prefs = context.services.prefs;
      if (!prefs.welcomeSeen && prefs.localMusic == null) {
        pushScreen<void>(context, const WelcomeScreen());
      }
    });
  }

  void _select(int i) {
    if (i == _index) {
      // A second tap on Discover goes straight to search.
      if (i == 1) openSearch(context);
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
        body: Stack(
          children: [
            Positioned.fill(
              child: IndexedStack(
                index: _index,
                children: [
                  HomeScreen(onOpenSettings: _openSettings),
                  DiscoverScreen(onOpenSettings: _openSettings),
                  LibraryScreen(onSearch: () => openSearch(context), onOpenSettings: _openSettings),
                  DownloadsScreen(onOpenSettings: _openSettings),
                ],
              ),
            ),
            Positioned(
              left: 0,
              right: 0,
              bottom: 0,
              child: _Dock(index: _index, onSelect: _select),
            ),
          ],
        ),
      ),
    );
  }
}

/// The mini player and the tab bar as one unit. The mini player's rounded island is the only solid part: everything
/// around it is clear, so the page shows through. A faint gradient behind the tab labels keeps them readable over
/// bright covers without turning the bar into a block.
class _Dock extends StatelessWidget {
  const _Dock({required this.index, required this.onSelect});

  final int index;
  final ValueChanged<int> onSelect;

  @override
  Widget build(BuildContext context) {
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        // Clear all around: only the island itself is solid.
        const Padding(
          padding: EdgeInsets.fromLTRB(Tk.m, 0, Tk.m, 0),
          child: MiniPlayer(),
        ),
        // The scrim starts at nothing at the top edge (so no line shows) and deepens a little towards the bottom.
        DecoratedBox(
          decoration: const BoxDecoration(
            gradient: LinearGradient(
              begin: Alignment.topCenter,
              end: Alignment.bottomCenter,
              colors: [Color(0x00000000), Tk.dockScrim],
            ),
          ),
          child: _TabBar(index: index, onSelect: onSelect),
        ),
      ],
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
    (Icons.download_for_offline_outlined, Icons.download_for_offline_rounded, 'Downloads'),
  ];

  @override
  Widget build(BuildContext context) {
    // No border, no solid fill: only a tint of about 10 percent, so the edge above the bar is invisible.
    return ColoredBox(
      color: Tk.dockFill,
      child: SafeArea(
        top: false,
        child: SizedBox(
          height: Tk.tabBarHeight,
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
                            color: i == index ? Tk.accent : Tk.textSecondary,
                          ),
                          const SizedBox(height: 3),
                          Text(
                            _items[i].$3,
                            style: Tx.label.copyWith(
                              fontSize: 11,
                              color: i == index ? Tk.accent : Tk.textSecondary,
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
