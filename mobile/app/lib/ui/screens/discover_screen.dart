import 'package:flutter/material.dart';

import '../../core/online_model.dart';
import '../extras.dart';
import '../nav.dart';
import '../online_shelves.dart';
import '../theme.dart';
import '../widgets.dart';

/// Discover: online exploration, as YouTube Music's Explore tab: three doors (New releases, Charts, Moods and
/// genres) and carousels below them. The search field opens the full-screen search. Like Home, it is the finished
/// layout in skeleton form until an online source exists.
class DiscoverScreen extends StatelessWidget {
  const DiscoverScreen({super.key, required this.onOpenSettings});

  final VoidCallback onOpenSettings;

  static const OnlineSource _source = NoOnlineSource();

  static const _doorIcons = <IconData>[Icons.new_releases_outlined, Icons.insert_chart_outlined_rounded, Icons.mood_rounded];

  @override
  Widget build(BuildContext context) {
    final shelves = _source.explore();
    return CustomScrollView(
      physics: const AlwaysScrollableScrollPhysics(),
      slivers: [
        SliverToBoxAdapter(
          child: SafeArea(
            bottom: false,
            child: Padding(
              padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.m, Tk.s, 0),
              child: Row(
                children: [
                  const Expanded(child: Text('Discover', style: Tx.titleL)),
                  IconButton(
                    tooltip: 'Settings',
                    icon: const Icon(Icons.settings_outlined, color: Tk.textSecondary),
                    onPressed: onOpenSettings,
                  ),
                ],
              ),
            ),
          ),
        ),
        SliverToBoxAdapter(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.m, Tk.margin, Tk.l),
            child: Semantics(
              button: true,
              label: 'Search',
              child: Material(
                color: Tk.surface2,
                borderRadius: BorderRadius.circular(28),
                child: InkWell(
                  borderRadius: BorderRadius.circular(28),
                  onTap: () => openSearch(context),
                  child: const SizedBox(
                    height: 52,
                    child: Row(
                      children: [
                        SizedBox(width: Tk.l),
                        Icon(Icons.search_rounded, color: Tk.textTertiary),
                        SizedBox(width: Tk.m),
                        Text('Songs, albums, artists', style: TextStyle(color: Tk.textTertiary, fontSize: 16)),
                      ],
                    ),
                  ),
                ),
              ),
            ),
          ),
        ),
        SliverToBoxAdapter(
          child: Padding(
            padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
            child: Row(
              children: [
                for (var i = 0; i < onlineExploreDoors.length; i++) ...[
                  Expanded(
                    child: _Door(
                      icon: _doorIcons[i],
                      label: onlineExploreDoors[i],
                      onTap: () => showComingSoon(context, onlineExploreDoors[i]),
                    ),
                  ),
                  if (i < onlineExploreDoors.length - 1) const SizedBox(width: Tk.s),
                ],
              ],
            ),
          ),
        ),
        const SliverToBoxAdapter(child: SizedBox(height: Tk.l)),
        const SliverToBoxAdapter(child: OnlineBanner(compact: true)),
        SliverList.builder(
          itemCount: shelves.length,
          itemBuilder: (context, i) => OnlineShelfView(shelf: shelves[i]),
        ),
        const SliverToBoxAdapter(child: SizedBox(height: kShellInset)),
      ],
    );
  }
}

class _Door extends StatelessWidget {
  const _Door({required this.icon, required this.label, required this.onTap});

  final IconData icon;
  final String label;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return Material(
      color: Tk.surface2,
      borderRadius: BorderRadius.circular(16),
      child: InkWell(
        borderRadius: BorderRadius.circular(16),
        onTap: onTap,
        child: Padding(
          padding: const EdgeInsets.symmetric(vertical: Tk.m, horizontal: Tk.xs),
          child: Column(
            children: [
              Icon(icon, color: Tk.info, size: 26),
              const SizedBox(height: Tk.xs),
              Text(label, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.label.copyWith(color: Tk.textPrimary)),
            ],
          ),
        ),
      ),
    );
  }
}
