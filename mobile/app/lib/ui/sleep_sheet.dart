import 'dart:async';

import 'package:flutter/material.dart';

import '../app/services.dart';
import '../core/lyrics_model.dart';
import 'sheets.dart';
import 'theme.dart';
import 'widgets.dart';

/// The sleep timer: pick a time (or the end of the song), see what is left, add time, or switch it off.
Future<void> showSleepSheet(BuildContext context) =>
    showLyricSheet<void>(context, builder: (_) => const _SleepSheet());

class _SleepSheet extends StatefulWidget {
  const _SleepSheet();

  @override
  State<_SleepSheet> createState() => _SleepSheetState();
}

class _SleepSheetState extends State<_SleepSheet> {
  SleepInfo _info = const SleepInfo();
  Timer? _tick;
  bool _started = false;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (!_started) {
      _started = true;
      _refresh();
      _tick = Timer.periodic(const Duration(seconds: 1), (_) => _refresh());
    }
  }

  @override
  void dispose() {
    _tick?.cancel();
    super.dispose();
  }

  void _refresh() {
    if (!mounted) return;
    setState(() => _info = context.services.player.sleepInfo());
  }

  void _set(int minutes) {
    final info = context.services.player.setSleepTimer(minutes);
    setState(() => _info = info);
    Navigator.of(context).pop();
    showToast(context, 'Sleep timer: ${formatSleepRemaining(minutes * 60)}');
  }

  @override
  Widget build(BuildContext context) {
    final player = context.services.player;
    return SafeArea(
      child: SingleChildScrollView(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const SheetHandle(),
            const Padding(
              padding: EdgeInsets.fromLTRB(Tk.margin, 0, Tk.margin, Tk.s),
              child: Text('Sleep timer', style: Tx.titleL),
            ),
            if (_info.active) ...[
              Padding(
                padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, Tk.m),
                child: Text(
                  _info.endOfSong
                      ? 'Stops when this song ends'
                      : 'Stops in ${formatSleepRemaining(_info.remainingSeconds)}',
                  style: Tx.bodyL.copyWith(color: Tk.accent),
                ),
              ),
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
                child: Row(
                  children: [
                    PillButton(
                      label: '+15 min',
                      icon: Icons.add_rounded,
                      onTap: () => setState(() => _info = player.extendSleep(15)),
                    ),
                    const SizedBox(width: Tk.m),
                    PillButton(
                      label: 'Turn off',
                      filled: false,
                      onTap: () {
                        setState(() => _info = player.cancelSleep());
                        Navigator.of(context).pop();
                        showToast(context, 'Sleep timer is off');
                      },
                    ),
                  ],
                ),
              ),
              const Padding(
                padding: EdgeInsets.fromLTRB(Tk.margin, Tk.xl, Tk.margin, Tk.xs),
                child: Text('CHANGE', style: Tx.overline),
              ),
            ] else
              const Padding(
                padding: EdgeInsets.fromLTRB(Tk.margin, 0, Tk.margin, Tk.m),
                child: Text(
                  'The music fades out over the last 20 seconds, then pauses. It works even if you close the app.',
                  style: Tx.meta,
                ),
              ),
            for (final minutes in const [15, 30, 45, 60, 90])
              SheetAction(
                icon: Icons.bedtime_outlined,
                label: formatSleepRemaining(minutes * 60),
                onTap: () => _set(minutes),
              ),
            SheetAction(
              icon: Icons.music_note_rounded,
              label: 'End of this song',
              onTap: () {
                setState(() => _info = player.sleepAtEndOfSong());
                Navigator.of(context).pop();
                showToast(context, 'Will stop when this song ends');
              },
            ),
            const SizedBox(height: Tk.m),
          ],
        ),
      ),
    );
  }
}
