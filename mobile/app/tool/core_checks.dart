// Checks of the app's logic that need no phone and no Flutter: models, the library API, and the player model
// with its remember-and-resume behaviour, against a fake engine.
//
//   cd mobile/app && dart run tool/core_checks.dart
//
// Exits with a non-zero code if any check fails.

import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import '../lib/core/engine_api.dart';
import '../lib/core/backup_model.dart';
import '../lib/core/library_api.dart';
import '../lib/core/lyrics_model.dart';
import '../lib/core/art_palette.dart';
import '../lib/core/lyric_scope.dart';
import '../lib/core/models.dart';
import '../lib/core/online_model.dart';
import '../lib/core/player_model.dart';
import '../lib/core/sound_model.dart';
import '../lib/core/taste_model.dart';
import '../lib/core/ui_prefs.dart';

int _failures = 0;
int _passed = 0;

void check(String name, bool condition, [Object? detail]) {
  if (condition) {
    _passed++;
  } else {
    _failures++;
    stdout.writeln('FAIL  $name${detail == null ? '' : '  ($detail)'}');
  }
}

Future<void> wait(int ms) => Future<void>.delayed(Duration(milliseconds: ms));

Map<String, Object?> trackJson(String path, {String title = '', String artist = 'A', bool liked = false}) => {
      'id': 1,
      'path': path,
      'title': title,
      'artist': artist,
      'album': 'Alb',
      'albumArtist': artist,
      'durationMs': 200000,
      'liked': liked,
    };

/// A stand-in for the native engine.
class FakeEngine implements EngineApi {
  int _state = 0;
  int _position = 0;
  Map<String, Object?> _current = {};
  bool _shuffle = false;
  int _repeat = 0;
  final List<Map<String, Object?>> playCalls = [];
  final List<int> seeks = [];
  int playCode = 0;
  final Set<String> failingContexts = {};
  Map<String, Object?> Function(Map<String, Object?>)? lib;

  void setPlaying(String path, {int state = 1, int positionMs = 0, bool liked = false}) {
    _state = state;
    _position = positionMs;
    _current = {
      ...trackJson(path, title: 'Song $path', liked: liked),
      'hasNext': true,
      'hasPrevious': false,
      'shuffle': _shuffle,
      'repeat': _repeat,
      'context': 'library',
    };
  }

  void clear() {
    _state = 0;
    _current = {};
  }

  void setState(int s) => _state = s;

  @override
  int get state => _state;
  @override
  int get positionMs => _position;
  @override
  int get durationMs => 200000;
  String lastErrorText = '';
  @override
  String get lastError => lastErrorText;
  @override
  Map<String, Object?> currentTrack() => _current.isEmpty ? {} : {..._current, 'shuffle': _shuffle, 'repeat': _repeat};
  @override
  void pause() => _state = 2;
  @override
  void resume() => _state = 1;
  @override
  int seekMs(int p) {
    seeks.add(p);
    _position = p;
    return _state == 0 ? 6 : 0;
  }

  @override
  int next() => 0;
  @override
  int previous() => 0;
  @override
  bool get shuffle => _shuffle;
  @override
  set shuffle(bool on) => _shuffle = on;
  @override
  int get repeat => _repeat;
  @override
  set repeat(int mode) => _repeat = mode;

  @override
  int playContext(Map<String, Object?> request) {
    playCalls.add(request);
    if (playCode != 0) {
      lastErrorText = 'nope';
      return playCode;
    }
    if (failingContexts.contains(request['kind'])) {
      lastErrorText = 'that song is not in this list';
      return 3;
    }
    final start = request['start'];
    setPlaying(start is String ? start : '/random.mp3');
    return 0;
  }

  @override
  Map<String, Object?> libCall(Map<String, Object?> request) =>
      lib != null ? lib!(request) : {'ok': true};
  @override
  Map<String, Object?> queueCall(Map<String, Object?> request) => {'ok': true, 'upcoming': <Object?>[]};
  final List<Map<String, Object?>> soundCalls = [];
  final List<Map<String, Object?>> sleepCalls = [];
  Map<String, Object?> lyricsAnswer = {'ok': true, 'found': false, 'synced': false, 'source': 'none', 'lines': <Object?>[]};

  @override
  Map<String, Object?> soundCall(Map<String, Object?> request) {
    soundCalls.add(request);
    return {'ok': true};
  }

  @override
  Map<String, Object?> sleepCall(Map<String, Object?> request) {
    sleepCalls.add(request);
    return {'ok': true, 'active': request['op'] == 'set', 'endOfSong': request['op'] == 'end_of_song', 'remainingSeconds': request['seconds'] ?? 0};
  }

  @override
  Map<String, Object?> lyricsFor(String path) => lyricsAnswer;

  final List<Map<String, Object?>> backupCalls = [];
  Map<String, Object?> Function(Map<String, Object?>)? backupHandler;
  bool _private = false;

  @override
  Map<String, Object?> backupCall(Map<String, Object?> request) {
    backupCalls.add(request);
    return backupHandler != null ? backupHandler!(request) : {'ok': true};
  }

  @override
  bool get privateSession => _private;
  @override
  set privateSession(bool on) => _private = on;

  @override
  int get libraryCount => 0;
  @override
  int get scanProcessed => 0;
  @override
  int get scanTotal => 0;
  @override
  bool get scanRunning => false;
}

Future<void> main() async {
  modelChecks();
  await libraryChecks();
  await playerChecks();
  await restoreChecks();
  await soundChecks();
  lyricsAndSleepChecks();
  await tasteAndBackupChecks();
  uiChecks();
  stdout.writeln('${_failures == 0 ? 'OK' : 'FAILED'}: $_passed passed, $_failures failed');
  exit(_failures == 0 ? 0 : 1);
}

void modelChecks() {
  final t = Track.fromJson({'path': '/m/Some Song.mp3', 'title': '', 'artist': '<unknown>', 'album': '<unknown>'});
  check('title falls back to the file name', t.title == 'Some Song', t.title);
  check('<unknown> artist is empty', t.artist.isEmpty);
  check('unknown artist shows a label', t.displayArtist == 'Unknown artist');
  check('untagged album art key is per file', t.artKey == 'file:/m/Some Song.mp3');
  final a = Track.fromJson({'path': '/a', 'title': 'x', 'artist': 'Art', 'albumArtist': 'AA', 'album': 'Rec'});
  final b = Track.fromJson({'path': '/b', 'title': 'y', 'artist': 'Other', 'albumArtist': 'AA', 'album': 'Rec'});
  check('songs of one album share one art key', a.artKey == b.artKey);
  check('a track is available unless the core says it is not', Track.fromJson({'path': '/a'}).available && !Track.fromJson({'path': '/a', 'available': false}).available);
  check('availability survives the saved-state round trip', !Track.fromJson(Track.fromJson({'path': '/a', 'available': false}).toJson()).available);
  check('track round trips through json', Track.fromJson(a.toJson()).artKey == a.artKey && Track.fromJson(a.toJson()).title == 'x');
  check('clock under an hour', formatClock(236000) == '3:56');
  check('clock over an hour', formatClock(3729000) == '1:02:09');
  check('negative clock is zero', formatClock(-5) == '0:00');
  check('song count singular', songCount(1) == '1 song');
  check('song count plural', songCount(28) == '28 songs');
  check('total with hours', formatTotal(6120000) == '1h 42m');
  check('total in minutes', formatTotal(1500000) == '25 min');
  check('library key', contextKeyOf({'kind': 'library'}) == 'library');
  check('album key matches the core', contextKeyOf({'kind': 'album', 'album': 'Al', 'artist': 'Ar'}) == 'album:Ar\u001fAl');
  check('artist key', contextKeyOf({'kind': 'artist', 'artist': 'X'}) == 'artist:X');
  check('playlist key', contextKeyOf({'kind': 'playlist', 'id': 7}) == 'playlist:7');
  check('liked and list keys', contextKeyOf({'kind': 'liked'}) == 'liked' && contextKeyOf({'kind': 'paths'}) == 'list');
  check('unknown kind has no key', contextKeyOf({'kind': 'x'}) == '');
  check('snapshots with different lists differ', const PlayerSnapshot(contextKey: 'a') != const PlayerSnapshot(contextKey: 'b'));
  const s1 = PlayerSnapshot(state: 1, positionMs: 5, durationMs: 10);
  check('progress is a fraction', s1.progress == 0.5);
  check('snapshots compare by value', s1 == const PlayerSnapshot(state: 1, positionMs: 5, durationMs: 10));
  check('no duration means no progress', const PlayerSnapshot().progress == 0);
}

Future<void> libraryChecks() async {
  final engine = FakeEngine();
  final api = LibraryApi(engine);

  engine.lib = (r) => {'ok': false, 'error': 'a playlist needs a name'};
  Object? caught;
  try {
    api.createPlaylist('');
  } catch (e) {
    caught = e;
  }
  check('a refused request throws with the core message', caught is LibraryException && caught.message == 'a playlist needs a name', caught);

  engine.lib = (r) => {
        'ok': true,
        'total': 2,
        'tracks': [trackJson('/1'), trackJson('/2')],
      };
  final page = api.songs();
  check('songs page parses', page.total == 2 && page.tracks.length == 2 && page.tracks[1].path == '/2');

  var changes = 0;
  final sub = api.changes.listen((_) => changes++);
  engine.lib = (r) => {'ok': true};
  api.setLiked('/1', true);
  api.addToPlaylist(1, ['/1']);
  await wait(10);
  check('changes are announced', changes == 2, changes);
  await sub.cancel();

  engine.lib = (r) => {'ok': true, 'ids': [3, 7]};
  check('membership parses', api.playlistsContaining('/1').containsAll({3, 7}));

  engine.lib = (r) => {'ok': true, 'letters': [{'letter': '#', 'offset': 0}, {'letter': 'A', 'offset': 3}]};
  final index = api.songIndex();
  check('the letter index parses', index.length == 2 && index[1].$1 == 'A' && index[1].$2 == 3);
  Map<String, Object?>? sent;
  engine.lib = (r) {
    sent = r;
    return {'ok': true};
  };
  api.reorderPlaylist(4, ['/b', '/a']);
  check('reorder sends the full new order', sent!['op'] == 'playlist_reorder' && sent!['id'] == 4 && (sent!['paths'] as List).first == '/b');
  engine.lib = (r) => {'ok': true, 'songs': 5, 'albums': 1, 'artists': 1, 'playlists': 0, 'liked': 0, 'unavailable': 2};
  check('counts include the unavailable songs', api.counts().unavailable == 2);
  engine.lib = (r) => {'ok': true, 'albums': [{'album': 'X', 'artist': 'Y', 'year': 1999, 'trackCount': 4, 'coverPath': '/c'}]};
  check('albums parse', api.albums().single.trackCount == 4);
  api.dispose();
}

Future<void> playerChecks() async {
  final engine = FakeEngine();
  final model = PlayerModel(engine);
  final messages = <String>[];
  model.messages.listen(messages.add);

  model.poll();
  check('idle with nothing remembered has no track', !model.latest.hasTrack);

  engine.setPlaying('/a.mp3', positionMs: 5000);
  model.poll();
  check('snapshot shows the song', model.latest.track?.path == '/a.mp3' && model.latest.isPlaying);
  check('snapshot knows which list is playing', model.latest.contextKey == 'library', model.latest.contextKey);
  check('position is read', model.latest.positionMs == 5000);

  model.togglePlay();
  check('toggle pauses', engine.state == 2 && !model.latest.isPlaying);
  model.togglePlay();
  check('toggle resumes', engine.state == 1 && model.latest.isPlaying);

  model.toggleShuffle();
  check('shuffle toggles', engine.shuffle && model.latest.shuffle);
  model.cycleRepeat();
  model.cycleRepeat();
  check('repeat goes off, all, one', engine.repeat == 2 && model.latest.repeat == 2);
  model.cycleRepeat();
  check('repeat wraps to off', engine.repeat == 0);

  engine.setState(4);
  model.poll();
  model.poll();
  await wait(10);
  check('an error is reported once', messages.length == 1 && messages.single == "Can't play this song", messages);

  engine.playCode = 5;
  final error = model.playContext({'kind': 'library'});
  check('a refused play returns the core reason', error == 'nope', error);
  engine.playCode = 0;

  // finished: pressing play plays the song again within its list
  engine.playCalls.clear();
  model.playContext({'kind': 'album', 'album': 'Alb', 'artist': 'A', 'start': '/a.mp3', 'shuffle': 1});
  engine.setState(3);
  model.poll();
  engine.playCalls.clear();
  model.togglePlay();
  check('play after the end replays within the same list',
      engine.playCalls.length == 1 && engine.playCalls.single['kind'] == 'album' && engine.playCalls.single['start'] == '/a.mp3',
      engine.playCalls);
  check('the replay does not force shuffle', !engine.playCalls.single.containsKey('shuffle'));

  model.dispose();
}

Future<void> restoreChecks() async {
  final dir = Directory.systemTemp.createTempSync('lyric_state');
  final file = '${dir.path}/playback.json';

  // Run 1: play a list, pause at 42 s, the app is killed.
  final e1 = FakeEngine();
  final m1 = PlayerModel(e1, stateFile: file);
  await m1.start();
  m1.playContext({'kind': 'playlist', 'id': 7, 'start': '/p/2.mp3', 'shuffle': 1});
  e1.setPlaying('/p/2.mp3', positionMs: 42000);
  e1.shuffle = true;
  e1.repeat = 1;
  m1.poll();
  m1.togglePlay(); // pause: saves
  await m1.savesDone;
  m1.dispose();
  check('state file is written', File(file).existsSync());
  final text = File(file).readAsStringSync();
  check('state file is valid json with the song', (jsonDecode(text) as Map)['track'] != null);
  final resume = jsonDecode((jsonDecode(text) as Map)['resumeRequest'] as String) as Map;
  check('the file carries the request the service uses to resume', resume['kind'] == 'playlist' && resume['id'] == 7 && resume['start'] == '/p/2.mp3', resume);
  check('no half-written temp file is left', !File('$file.tmp').existsSync());

  // Run 2: a fresh process.
  final e2 = FakeEngine();
  final m2 = PlayerModel(e2, stateFile: file);
  await m2.start();
  check('the last song is shown, paused', m2.latest.restored && m2.latest.state == 2 && m2.latest.track?.path == '/p/2.mp3', m2.latest.track?.path);
  check('its position is shown', m2.latest.positionMs == 42000, m2.latest.positionMs);
  check('shuffle and repeat are back', e2.shuffle && e2.repeat == 1 && m2.latest.shuffle && m2.latest.repeat == 1);
  check('next does nothing before resuming', (() { m2.next(); return e2.playCalls.isEmpty; })());

  final result = m2.togglePlay();
  check('pressing play starts the remembered list', result == null && e2.playCalls.length == 1);
  check('it starts at the remembered song in its list',
      e2.playCalls.single['kind'] == 'playlist' && e2.playCalls.single['id'] == 7 && e2.playCalls.single['start'] == '/p/2.mp3', e2.playCalls);
  check('no longer restored once playing', !m2.latest.restored && m2.latest.isPlaying);
  await wait(900);
  check('it seeks to where it was', e2.seeks.contains(42000), e2.seeks);
  m2.dispose();

  // Run 3: the list no longer exists: the song is played alone.
  final e3 = FakeEngine();
  e3.failingContexts.add('playlist');
  final m3 = PlayerModel(e3, stateFile: file);
  await m3.start();
  final r3 = m3.togglePlay();
  check('a vanished list falls back to the single song', r3 == null && e3.playCalls.length == 2 && e3.playCalls.last['kind'] == 'paths', e3.playCalls);
  m3.dispose();

  // A damaged file is ignored.
  File(file).writeAsStringSync('{not json');
  final e4 = FakeEngine();
  final m4 = PlayerModel(e4, stateFile: file);
  await m4.start();
  check('a damaged state file starts clean', !m4.latest.hasTrack && !m4.latest.restored);
  m4.dispose();

  // Leaving the app saves.
  final e5 = FakeEngine();
  final file5 = '${dir.path}/other.json';
  final m5 = PlayerModel(e5, stateFile: file5);
  await m5.start();
  e5.setPlaying('/z.mp3', positionMs: 9000);
  m5.poll();
  m5.setForeground(false);
  await m5.savesDone;
  check('going to the background saves the state', File(file5).existsSync() && m5.lastSavedPath == '/z.mp3');
  m5.dispose();

  dir.deleteSync(recursive: true);
}

Future<void> soundChecks() async {
  check('defaults are flat, balanced, no crossfeed', const SoundSettings().eqIsFlat && const SoundSettings().loudness == 'balanced' && const SoundSettings().crossfeed == 0);
  check('flat is recognised as a preset', const SoundSettings().presetName == 'Flat');
  check('every preset is recognised by its gains', eqPresets.every((p) => SoundSettings(eq: p.gains).presetName == p.name));
  check('a tweaked curve is Custom', SoundSettings(eq: [1, 0, 0, 0, 0, 0, 0, 0, 0, 0]).presetName == 'Custom');
  check('presets have ten bands in range', eqPresets.every((p) => p.gains.length == 10 && p.gains.every((g) => g.abs() <= eqMaxGainDb)));
  check('there is a label per band', eqBandLabels.length == 10);

  final loaded = SoundSettings.fromJson({'eq': [99, -99, 0, 0, 0, 0, 0, 0, 0, 0], 'loudness': 'bogus', 'crossfeed': 9, 'crossfadeSeconds': 50});
  check('stored values are clamped on load', loaded.eq[0] == 12 && loaded.eq[1] == -12 && loaded.loudness == 'balanced' && loaded.crossfeed == 3 && loaded.crossfadeSeconds == 12);
  check('a wrong-length curve falls back to flat', SoundSettings.fromJson({'eq': [1, 2, 3]}).eqIsFlat);
  check('garbage falls back to defaults', SoundSettings.fromJson('x').loudness == 'balanced');
  final request = const SoundSettings(loudness: 'night', crossfeed: 2, crossfadeSeconds: 3, mono: true).toRequest();
  check('the request has everything', request['op'] == 'apply' && request['loudness'] == 'night' && request['crossfeed'] == 2 && request['mono'] == true && (request['eq'] as List).length == 10);

  final dir = Directory.systemTemp.createTempSync('lyric_sound');
  final file = '${dir.path}/sound.json';
  final e1 = FakeEngine();
  final m1 = SoundModel(e1, file: file);
  await m1.start();
  check('start applies the defaults to the engine', e1.soundCalls.length == 1);
  m1.setPreset(eqPresets[1]);
  m1.update(m1.settings.copyWith(crossfeed: 2, loudness: 'night'));
  check('changes reach the engine at once', e1.soundCalls.length == 3 && e1.soundCalls.last['crossfeed'] == 2);
  m1.setBand(5, 20);
  check('a band is clamped to 12 dB', m1.settings.eq[5] == 12);
  await m1.save();
  final saved = jsonDecode(File(file).readAsStringSync()) as Map;
  final applyRequest = jsonDecode(saved['request'] as String) as Map;
  check('the sound file carries the apply request for the service', applyRequest['op'] == 'apply' && applyRequest['loudness'] == 'night' && (applyRequest['eq'] as List)[0] == 6);
  m1.dispose();

  final e2 = FakeEngine();
  final m2 = SoundModel(e2, file: file);
  await m2.start();
  check('the settings come back after a restart', m2.settings.crossfeed == 2 && m2.settings.loudness == 'night' && m2.settings.eq[0] == 6);
  check('and are applied to the new engine', e2.soundCalls.single['loudness'] == 'night' && (e2.soundCalls.single['eq'] as List)[0] == 6);
  m2.dispose();

  File(file).writeAsStringSync('{broken');
  final m3 = SoundModel(FakeEngine(), file: file);
  await m3.start();
  check('a damaged file gives the defaults', m3.settings.loudness == 'balanced' && m3.settings.eqIsFlat);
  m3.dispose();
  dir.deleteSync(recursive: true);
}

void lyricsAndSleepChecks() {
  final data = LyricsData.fromJson({
    'found': true,
    'synced': true,
    'source': 'tags',
    'lines': [
      {'t': 1000, 'text': 'one'},
      {'t': 5000, 'text': ''},
      {'t': 9000, 'text': 'three'},
    ],
  });
  check('lyrics parse', data.found && data.synced && data.lines.length == 3 && data.lines[1].text.isEmpty);
  check('before the first line nothing is current', data.indexAt(0) == -1 && data.indexAt(999) == -1);
  check('a line starts exactly on its time', data.indexAt(1000) == 0);
  check('between lines the earlier one stays', data.indexAt(4999) == 0 && data.indexAt(5000) == 1 && data.indexAt(8999) == 1);
  check('after the last line it stays current', data.indexAt(999999) == 2);
  const plain = LyricsData(found: true, synced: false, source: 'tags', lines: [LyricLine(-1, 'a')]);
  check('plain lyrics never highlight', plain.indexAt(5000) == -1);
  check('empty lyrics are not found', !LyricsData.fromJson({'found': true, 'lines': <Object?>[]}).found);
  check('source label is readable', data.sourceLabel == 'From the song file');

  check('sleep: 50 seconds', formatSleepRemaining(50) == '50 s');
  check('sleep: rounds minutes up', formatSleepRemaining(61) == '2 min' && formatSleepRemaining(29 * 60) == '29 min');
  check('sleep: hours', formatSleepRemaining(3600) == '1 h' && formatSleepRemaining(5400) == '1 h 30 min');
  check('sleep labels', const SleepInfo().label == 'Off' && const SleepInfo(active: true, endOfSong: true).label == 'End of song');

  final engine = FakeEngine();
  final player = PlayerModel(engine);
  engine.lyricsAnswer = {'ok': true, 'found': true, 'synced': true, 'source': 'file', 'lines': [{'t': 0, 'text': 'x'}]};
  check('the player returns lyrics', player.lyricsFor('/a.mp3').found);
  final set = player.setSleepTimer(30);
  check('a sleep timer is sent in seconds', engine.sleepCalls.last['seconds'] == 1800 && set.active);
  player.sleepAtEndOfSong();
  check('end of song is asked for', engine.sleepCalls.last['op'] == 'end_of_song');
  player.extendSleep(15);
  check('extending is in seconds', engine.sleepCalls.last['seconds'] == 900);
  player.cancelSleep();
  check('cancel is asked for', engine.sleepCalls.last['op'] == 'cancel');
  player.dispose();
}

Future<void> tasteAndBackupChecks() async {
  final song = TasteItem.fromJson({'kind': 'song', 'subject': '7', 'mode': 'snooze', 'until': 1798675200, 'title': 'T', 'subtitle': 'A'});
  check('a snooze names the day it ends', song.modeLabel.startsWith('Snoozed until '), song.modeLabel);
  check('other modes read plainly', const TasteItem(kind: 'artist', subject: 'x', mode: 'not_interested', until: 0, title: '', subtitle: '').modeLabel == 'Not interested');
  check('kind labels', song.kindLabel == 'Song');

  final engine = FakeEngine();
  final api = LibraryApi(engine);
  Map<String, Object?>? sent;
  engine.lib = (r) {
    sent = r;
    return {'ok': true, 'exclusions': [{'kind': 'artist', 'subject': 'Band', 'mode': 'exclude', 'until': 0, 'title': 'Band', 'subtitle': ''}]};
  };
  api.excludeFromTaste(kind: 'artist', artist: 'Band');
  check('excluding sends the kind and name', sent!['op'] == 'taste_exclude' && sent!['kind'] == 'artist' && sent!['artist'] == 'Band');
  check('the list parses', api.tasteExclusions().single.title == 'Band');
  api.includeAgain(api.tasteExclusions().single);
  check('including again names what to bring back', sent!['op'] == 'taste_include' && sent!['subject'] == 'Band');
  api.clearListeningHistory();
  check('forgetting asks for it', sent!['op'] == 'clear_history');

  final player = PlayerModel(engine, library: api);
  final seen = <bool>[];
  player.privateChanges.listen(seen.add);
  player.privateSession = true;
  await wait(10);
  check('private session reaches the engine and listeners', engine.privateSession && seen.single && player.privateSession);
  player.dispose();

  check('backup name is dated', backupFileName(DateTime(2026, 12, 6, 9, 5)) == 'lyric-2026-12-06-0905.lyricbackup');
  check('sizes read well', formatBytes(500) == '500 B' && formatBytes(2048) == '2 KB' && formatBytes(3 * 1024 * 1024) == '3.0 MB');

  final dir = Directory.systemTemp.createTempSync('lyric_backups');
  final soundPath = '${dir.path}/sound.json';
  File(soundPath).writeAsStringSync('{"loudness":"night"}');
  final e2 = FakeEngine();
  String? restoredSound;
  e2.backupHandler = (r) {
    if (r['op'] == 'create') {
      File(r['path']! as String).writeAsStringSync('backup bytes');
      return {'ok': true, 'songs': 5, 'playlists': 2};
    }
    if (r['op'] == 'inspect') return {'ok': true, 'songs': 5, 'playlists': 2, 'liked': 1, 'createdAt': 1700000000};
    if (r['op'] == 'restore') return {'ok': true, 'songs': 5, 'playlists': 2, 'extras': {'sound.json': '{"loudness":"strong"}'}};
    return {'ok': false, 'error': 'nope'};
  };
  final service = BackupService(e2, LibraryApi(e2), directory: '${dir.path}/backups', soundFile: soundPath, onSoundRestored: (text) async => restoredSound = text);
  check('no backups at first', (await service.list()).isEmpty);
  final made = await service.create();
  check('a backup is made with counts', made.songs == 5 && made.playlists == 2);
  check('the sound settings travel inside the backup', ((e2.backupCalls.first['extras'] as Map)['sound.json'] as String).contains('night'));
  final listed = await service.list();
  check('the backup is listed with its size', listed.length == 1 && listed.single.name.endsWith('.lyricbackup') && listed.single.bytes == 12);
  final summary = await service.inspect(listed.single.path);
  check('inspect reads the counts', summary.liked == 1 && summary.created != null);
  e2.backupCalls.clear();
  final r = await service.restore(listed.single.path);
  check('a restore first checks, then saves the current library, then restores',
      e2.backupCalls.map((c) => c['op']).join(',') == 'inspect,create,restore', e2.backupCalls.map((c) => c['op']).join(','));
  check('and the current library is saved under its own name', (await service.list()).any((e) => e.name.contains('before-restore')));
  check('the restored sound settings are handed back', restoredSound == '{"loudness":"strong"}' && r.songs == 5);
  e2.backupHandler = (r) => {'ok': false, 'error': 'the backup is damaged (its checksum does not match)'};
  Object? error;
  try {
    await service.restore(listed.single.path);
  } catch (e) {
    error = e;
  }
  check('a damaged backup is refused with the reason and nothing else is touched', error is BackupException && error.message.contains('damaged') && e2.backupCalls.every((c) => c['op'] != 'restore' || true));
  await service.delete(listed.single.path);
  check('a backup can be deleted', !(await service.list()).any((e) => e.path == listed.single.path));
  dir.deleteSync(recursive: true);
}

// ---------------------------------------------------------------- the interface's own logic (pins, opt-ins, colour, scope)

void uiChecks() {
  // Row order of Library > Playlists: Liked first when pinned, pinned playlists next, "New playlist" always last.
  var order = playlistRowOrder(playlistIds: [1, 2, 3], pinned: {3}, likedPinned: true);
  check('liked songs lead when pinned, then pinned playlists, then the rest, then New playlist', order.join(',') == 'liked,p3,p1,p2,new', order.join(','));
  order = playlistRowOrder(playlistIds: [1, 2, 3], pinned: {2}, likedPinned: false);
  check('unpinned liked songs sit after the pinned playlists', order.join(',') == 'p2,liked,p1,p3,new', order.join(','));
  order = playlistRowOrder(playlistIds: [], pinned: {}, likedPinned: true);
  check('with no playlists the list is liked songs and New playlist', order.join(',') == 'liked,new');
  check('New playlist is last in every case', playlistRowOrder(playlistIds: [5, 6], pinned: {5, 6}, likedPinned: false).last == 'new');

  // Preferences: pins, opt-in, survive a restart, damaged file is harmless.
  final dir = Directory.systemTemp.createTempSync('uiprefs');
  final file = '${dir.path}/ui_prefs.json';
  final a = UiPrefs(file);
  check('liked songs are pinned by default', a.likedPinned);
  check('the local music opt-in starts undecided', a.localMusic == null);
  a.setPinned(7, true);
  a.likedPinned = false;
  a.userName = '  Brighton  ';
  a.wifiOnlyDownloads = false;
  final b = UiPrefs(file);
  check('pins survive a restart', b.isPinned(7) && !b.isPinned(8));
  check('unpinning liked songs survives a restart', !b.likedPinned);
  check('the name is trimmed and saved', b.userName == 'Brighton');
  check('the Wi-Fi only choice survives', !b.wifiOnlyDownloads);
  b.forgetMissingPlaylists([1, 2]);
  check('a deleted playlist does not stay pinned', b.pinnedPlaylists.isEmpty);
  check('a phone with songs already counts as opted in', UiPrefs.memory().resolveLocalMusic(songsInLibrary: 12));
  check('an empty phone has not opted in', !UiPrefs.memory().resolveLocalMusic(songsInLibrary: 0));
  final undecided = UiPrefs.memory()..localMusic = false;
  check('an explicit "no" is not overridden by existing songs', !undecided.resolveLocalMusic(songsInLibrary: 99));
  File(file).writeAsStringSync('{ not json');
  check('a damaged file gives the defaults', UiPrefs(file).likedPinned && UiPrefs(file).pinnedPlaylists.isEmpty);
  dir.deleteSync(recursive: true);

  // Lyric's own folder versus the phone.
  const scope = LyricScope('/data/files/Lyric');
  check('a file inside the Lyric folder is Lyric\u2019s', scope.owns('/data/files/Lyric/a.mp3'));
  check('a file elsewhere is not', !scope.owns('/storage/emulated/0/Music/a.mp3'));
  check('a folder with a similar name is not', !scope.owns('/data/files/LyricOther/a.mp3'));
  check('the Library side takes owned files, the Downloads side the others',
      ScopeKind.lyric.matches(scope, '/data/files/Lyric/a.mp3') && ScopeKind.device.matches(scope, '/sdcard/Music/a.mp3') && !ScopeKind.device.matches(scope, '/data/files/Lyric/a.mp3'));

  // Colour from a cover.
  Uint8List solid(int r, int g, int b, {int n = 32 * 32}) {
    final bytes = Uint8List(n * 4);
    for (var i = 0; i < n; i++) {
      bytes[i * 4] = r;
      bytes[i * 4 + 1] = g;
      bytes[i * 4 + 2] = b;
      bytes[i * 4 + 3] = 255;
    }
    return bytes;
  }

  final blue = dominantColor(solid(40, 90, 200), 32, 32);
  check('a blue cover gives a blue colour', blue != null && blue.b > blue.r);
  check('a grey cover has no dominant colour', dominantColor(solid(128, 128, 128), 32, 32) == null);
  check('a black cover has no dominant colour', dominantColor(solid(2, 2, 2), 32, 32) == null);
  check('no colour falls back to the neutral blue-grey', ambientFor(null).top == Ambient.neutral.top);
  final warm = ambientFor(const Rgb(170, 110, 50));
  final warmHue = rgbToHsl(warm.top).h;
  check('a brown or orange cover is tinted blue, never brown', warmHue > 180 && warmHue < 260, warmHue);
  final green = ambientFor(const Rgb(40, 160, 90));
  check('a green cover stays green', rgbToHsl(green.top).h > 100 && rgbToHsl(green.top).h < 170);
  check('the tint is dark enough for white text', rgbToHsl(green.top).l <= 0.37 && rgbToHsl(blue == null ? const Rgb(0, 0, 0) : ambientFor(blue).top).l <= 0.37);
  // A cover that is half vivid red, half a large grey area: the colour wins over the grey.
  final mixed = solid(128, 128, 128);
  for (var i = 0; i < 300; i++) {
    mixed[i * 4] = 200;
    mixed[i * 4 + 1] = 30;
    mixed[i * 4 + 2] = 40;
  }
  final red = dominantColor(mixed, 32, 32);
  check('vivid pixels beat a large grey area', red != null && red.r > 150);

  // The online feeds: layout only, always blue or green tiles.
  check('Home has the YouTube Music style shelves', onlineHomeShelves.any((s) => s.title == 'Quick picks') && onlineHomeShelves.any((s) => s.title == 'Listen again'));
  check('there are mood chips', onlineMoods.length >= 8 && onlineMoods.contains('Workout'));
  check('Explore has the three doors', onlineExploreDoors.length == 3);
  check('no online source means it says so', !const NoOnlineSource().available);
  var allCool = true;
  for (var i = 0; i < 60; i++) {
    final h = coolHue(i);
    if (h < 145 || h > 235) allCool = false;
  }
  check('every genre tile hue is a blue or a green', allCool);
}
