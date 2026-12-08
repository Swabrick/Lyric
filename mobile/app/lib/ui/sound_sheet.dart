import 'package:flutter/material.dart';

import '../app/services.dart';
import '../core/sound_model.dart';
import 'sheets.dart';
import 'theme.dart';
import 'widgets.dart';

/// Equalizer, loudness balance, headphone crossfeed, crossfade and mono audio.
Future<void> showSoundSheet(BuildContext context) =>
    showLyricSheet<void>(context, builder: (_) => const _SoundSheet());

class _SoundSheet extends StatelessWidget {
  const _SoundSheet();

  @override
  Widget build(BuildContext context) {
    final model = context.services.sound;
    return SafeArea(
      child: SizedBox(
        height: MediaQuery.sizeOf(context).height * 0.86,
        child: StreamBuilder<SoundSettings>(
          stream: model.changes,
          initialData: model.settings,
          builder: (context, snap) {
            final s = snap.data ?? model.settings;
            return ListView(
              padding: const EdgeInsets.only(bottom: Tk.xxl),
              children: [
                const SheetHandle(),
                const Padding(
                  padding: EdgeInsets.fromLTRB(Tk.margin, 0, Tk.margin, Tk.s),
                  child: Text('Sound', style: Tx.titleL),
                ),
                _SectionLabel('Equalizer', trailing: s.presetName),
                SizedBox(
                  height: 54,
                  child: ListView(
                    scrollDirection: Axis.horizontal,
                    padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: Tk.s),
                    children: [
                      for (final p in eqPresets) ...[
                        Segment(
                          label: p.name,
                          selected: s.presetName == p.name,
                          onTap: () => model.setPreset(p),
                        ),
                        const SizedBox(width: Tk.s),
                      ],
                      if (s.presetName == 'Custom') Segment(label: 'Custom', selected: true, onTap: () {}),
                    ],
                  ),
                ),
                _EqBands(settings: s, model: model),
                _SectionLabel('Loudness balance'),
                _Choice(
                  labels: [for (final m in loudnessModes) loudnessLabel(m)],
                  selected: loudnessModes.indexOf(s.loudness),
                  onSelect: (i) => model.update(s.copyWith(loudness: loudnessModes[i])),
                ),
                _Hint(loudnessHint(s.loudness)),
                _SectionLabel('Headphone crossfeed'),
                _Choice(
                  labels: crossfeedLabels,
                  selected: s.crossfeed,
                  onSelect: (i) => model.update(s.copyWith(crossfeed: i)),
                ),
                const _Hint('Blends a little of each side into the other, so music on headphones sounds less '
                    'like it is inside your head. Leave it off on speakers.'),
                _SectionLabel(
                  'Crossfade',
                  trailing: s.crossfadeSeconds < 0.5 ? 'Off' : '${s.crossfadeSeconds.toStringAsFixed(1)} s',
                ),
                _Slider(
                  value: s.crossfadeSeconds,
                  min: 0,
                  max: 12,
                  divisions: 24,
                  onChanged: (v) => model.update(s.copyWith(crossfadeSeconds: v)),
                ),
                _Hint(s.crossfadeSeconds < 0.5
                    ? 'Off: songs follow each other with no gap.'
                    : 'Songs overlap for this long as one ends and the next begins.'),
                _SectionLabel('Accessibility'),
                SwitchListTile(
                  value: s.mono,
                  onChanged: (v) => model.update(s.copyWith(mono: v)),
                  activeThumbColor: Tk.onAccent,
                  activeTrackColor: Tk.accent,
                  title: const Text('Mono audio', style: Tx.body),
                  subtitle: const Text('Plays the same sound in both ears.', style: Tx.meta),
                  contentPadding: const EdgeInsets.symmetric(horizontal: Tk.margin),
                ),
              ],
            );
          },
        ),
      ),
    );
  }
}

class _SectionLabel extends StatelessWidget {
  const _SectionLabel(this.title, {this.trailing});

  final String title;
  final String? trailing;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.xl, Tk.margin, Tk.s),
      child: Row(
        children: [
          Expanded(child: Text(title.toUpperCase(), style: Tx.overline)),
          if (trailing != null) Text(trailing!, style: Tx.meta.copyWith(color: Tk.accent)),
        ],
      ),
    );
  }
}

class _Hint extends StatelessWidget {
  const _Hint(this.text);

  final String text;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, 0),
      child: Text(text, style: Tx.meta),
    );
  }
}

class _Choice extends StatelessWidget {
  const _Choice({required this.labels, required this.selected, required this.onSelect});

  final List<String> labels;
  final int selected;
  final ValueChanged<int> onSelect;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
      child: Wrap(
        spacing: Tk.s,
        runSpacing: Tk.s,
        children: [
          for (var i = 0; i < labels.length; i++)
            Segment(label: labels[i], selected: i == selected, onTap: () => onSelect(i)),
        ],
      ),
    );
  }
}

class _Slider extends StatelessWidget {
  const _Slider({required this.value, required this.min, required this.max, required this.onChanged, this.divisions});

  final double value;
  final double min;
  final double max;
  final int? divisions;
  final ValueChanged<double> onChanged;

  @override
  Widget build(BuildContext context) {
    return SliderTheme(
      data: SliderTheme.of(context).copyWith(
        trackHeight: 3.5,
        activeTrackColor: Tk.accent,
        inactiveTrackColor: Tk.seekRail,
        thumbColor: Tk.accent,
        overlayColor: const Color(0x22EBECF4),
        thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 8),
        inactiveTickMarkColor: Colors.transparent,
        activeTickMarkColor: Colors.transparent,
      ),
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: Tk.m),
        child: Slider(value: value.clamp(min, max), min: min, max: max, divisions: divisions, onChanged: onChanged),
      ),
    );
  }
}

/// Ten vertical sliders, one per band, with the gain above each.
class _EqBands extends StatelessWidget {
  const _EqBands({required this.settings, required this.model});

  final SoundSettings settings;
  final SoundModel model;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: Tk.s),
      child: Row(
        children: [
          for (var i = 0; i < 10; i++)
            Expanded(
              child: Column(
                children: [
                  Text(
                    settings.eq[i].abs() < 0.05 ? '0' : settings.eq[i].toStringAsFixed(settings.eq[i] % 1 == 0 ? 0 : 1),
                    style: Tx.label.copyWith(fontSize: 11, fontFeatures: Tx.tabular),
                  ),
                  SizedBox(
                    height: 150,
                    child: RotatedBox(
                      quarterTurns: 3,
                      child: SliderTheme(
                        data: SliderTheme.of(context).copyWith(
                          trackHeight: 3,
                          activeTrackColor: Tk.accent,
                          inactiveTrackColor: Tk.seekRail,
                          thumbColor: Tk.accent,
                          overlayShape: SliderComponentShape.noOverlay,
                          thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 7),
                        ),
                        child: Slider(
                          value: settings.eq[i],
                          min: -eqMaxGainDb,
                          max: eqMaxGainDb,
                          onChanged: (v) => model.setBand(i, (v * 2).round() / 2),
                        ),
                      ),
                    ),
                  ),
                  Text(eqBandLabels[i], style: Tx.label.copyWith(fontSize: 11)),
                ],
              ),
            ),
        ],
      ),
    );
  }
}
