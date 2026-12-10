import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../nav.dart';
import '../theme.dart';
import '../widgets.dart';
import 'add_music_screen.dart';

/// Welcome (S-01): shown once, on the very first launch, before anything is asked of the user. It says what Lyric is
/// and how music gets in, and offers the one optional step (looking for music on the phone). Nothing is requested here.
class WelcomeScreen extends StatelessWidget {
  const WelcomeScreen({super.key});

  void _finish(BuildContext context, {required bool addMusic}) {
    final services = context.services;
    services.prefs.welcomeSeen = true;
    final navigator = Navigator.of(context);
    navigator.pop();
    if (addMusic) pushScreen<void>(navigator.context, const AddMusicScreen());
  }

  @override
  Widget build(BuildContext context) {
    return PopScope(
      canPop: false,
      child: Scaffold(
        backgroundColor: Tk.bg,
        body: Container(
          decoration: const BoxDecoration(
            gradient: LinearGradient(
              begin: Alignment.topCenter,
              end: Alignment.bottomCenter,
              colors: [Tk.blueDeep, Tk.bg],
              stops: [0, 0.7],
            ),
          ),
          child: SafeArea(
            child: Padding(
              padding: const EdgeInsets.fromLTRB(Tk.xxl, Tk.xxxl, Tk.xxl, Tk.xl),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  const Spacer(),
                  const Text('L Y R I C', style: Tx.overline),
                  const SizedBox(height: Tk.l),
                  Text('Your sound,\nrefined.', style: Tx.display.copyWith(fontSize: 44, height: 1.1)),
                  const SizedBox(height: Tk.xl),
                  const _Point(icon: Icons.public_rounded, text: 'Discover music online, in Home and Discover.'),
                  const _Point(icon: Icons.library_music_rounded, text: 'Keep your music in Lyric\u2019s own library.'),
                  const _Point(icon: Icons.shield_outlined, text: 'No ads. No tracking. Your files stay yours.'),
                  const Spacer(),
                  SizedBox(
                    width: double.infinity,
                    child: PillButton(label: 'Get started', onTap: () => _finish(context, addMusic: false)),
                  ),
                  const SizedBox(height: Tk.m),
                  SizedBox(
                    width: double.infinity,
                    child: PillButton(
                      label: 'Add music from this phone',
                      icon: Icons.phone_android_rounded,
                      filled: false,
                      onTap: () => _finish(context, addMusic: true),
                    ),
                  ),
                ],
              ),
            ),
          ),
        ),
      ),
    );
  }
}

class _Point extends StatelessWidget {
  const _Point({required this.icon, required this.text});

  final IconData icon;
  final String text;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.only(bottom: Tk.l),
      child: Row(
        children: [
          Icon(icon, color: Tk.info, size: 22),
          const SizedBox(width: Tk.m),
          Expanded(child: Text(text, style: Tx.bodyL.copyWith(fontSize: 15))),
        ],
      ),
    );
  }
}
