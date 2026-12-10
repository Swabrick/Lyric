import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/online_model.dart';
import '../activity_sheet.dart';
import '../online_shelves.dart';
import '../theme.dart';
import '../widgets.dart';

/// Home: online music only, laid out like YouTube Music's feed: mood chips, then shelves (Quick picks, Listen
/// again, Mixed for you, new releases ...). There is no online source yet, so the page is the finished layout in
/// skeleton form, labelled "Coming soon". The music on this phone lives in Downloads, not here.
class HomeScreen extends StatefulWidget {
  const HomeScreen({super.key, required this.onOpenSettings});

  final VoidCallback onOpenSettings;

  @override
  State<HomeScreen> createState() => _HomeScreenState();
}

class _HomeScreenState extends State<HomeScreen> {
  static const OnlineSource _source = NoOnlineSource();
  String? _mood;

  String get _greeting {
    final hour = DateTime.now().hour;
    if (hour < 5) return 'Late night';
    if (hour < 12) return 'Good morning';
    if (hour < 18) return 'Good afternoon';
    return 'Good evening';
  }

  @override
  Widget build(BuildContext context) {
    final services = context.services;
    final name = services.prefs.userName;
    final shelves = _source.home(mood: _mood);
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
                  const Expanded(child: Text('L Y R I C', style: Tx.overline)),
                  StreamBuilder<bool>(
                    stream: services.player.privateChanges,
                    initialData: services.player.privateSession,
                    builder: (context, snap) => snap.data == true
                        ? Padding(
                            padding: const EdgeInsets.only(right: Tk.s),
                            child: Chip(
                              avatar: const Icon(Icons.visibility_off_outlined, size: 16, color: Tk.accent),
                              label: Text('Private session', style: Tx.label.copyWith(color: Tk.accent)),
                              backgroundColor: Tk.surface2,
                              side: const BorderSide(color: Tk.hairline),
                              visualDensity: VisualDensity.compact,
                            ),
                          )
                        : const SizedBox.shrink(),
                  ),
                  ActivityBell(),
                  IconButton(
                    tooltip: 'Settings',
                    icon: const Icon(Icons.settings_outlined, color: Tk.textSecondary),
                    onPressed: widget.onOpenSettings,
                  ),
                ],
              ),
            ),
          ),
        ),
        SliverToBoxAdapter(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, Tk.l),
            child: Text(
              name.isEmpty ? _greeting : '$_greeting, $name',
              style: Tx.display.copyWith(fontSize: 34, height: 1.15),
            ),
          ),
        ),
        SliverToBoxAdapter(
          child: SizedBox(
            height: 48,
            child: ListView(
              scrollDirection: Axis.horizontal,
              padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: Tk.xs),
              children: [
                for (final mood in onlineMoods) ...[
                  Segment(
                    label: mood,
                    selected: _mood == mood,
                    onTap: () => setState(() => _mood = _mood == mood ? null : mood),
                  ),
                  const SizedBox(width: Tk.s),
                ],
              ],
            ),
          ),
        ),
        const SliverToBoxAdapter(child: SizedBox(height: Tk.m)),
        const SliverToBoxAdapter(child: OnlineBanner()),
        SliverList.builder(
          itemCount: shelves.length,
          itemBuilder: (context, i) => OnlineShelfView(shelf: shelves[i]),
        ),
        const SliverToBoxAdapter(child: SizedBox(height: kShellInset)),
      ],
    );
  }
}
