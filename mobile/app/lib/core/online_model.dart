/// The layout of the online Home and Discover (Explore) feeds, modelled on YouTube Music's: a row of mood chips on
/// Home, then shelves ("Quick picks", "Listen again", "Mixed for you" ...), and an Explore tab with New releases,
/// Charts and Moods and genres.
///
/// There is no online source behind it yet (the decision D-01 is parked until the whole app is built), so every shelf
/// is a skeleton and every tap says "Coming soon". The shapes below are what a source will fill later: the screens
/// already render a [OnlineShelf] of [OnlineItem]s, whatever produced them.
library;

/// What a tile in a shelf looks like.
enum ShelfStyle {
  /// Square covers in a row (albums, mixes, playlists).
  covers,

  /// Rows of songs, two or three columns at a time (Quick picks, Listen again).
  songRows,

  /// Round pictures (artists).
  artists,

  /// Wide coloured tiles with a name (moods and genres).
  tiles,
}

class OnlineItem {
  const OnlineItem({required this.title, this.subtitle = '', this.artUrl = '', this.id = ''});

  final String title;
  final String subtitle;

  /// Empty while there is no source: the tile draws its blue or green placeholder.
  final String artUrl;
  final String id;
}

class OnlineShelf {
  const OnlineShelf({required this.id, required this.title, required this.style, this.items = const [], this.skeletonCount = 6});

  final String id;
  final String title;
  final ShelfStyle style;

  /// Empty until a source supplies items; the shelf then shows [skeletonCount] placeholders.
  final List<OnlineItem> items;
  final int skeletonCount;

  bool get isEmpty => items.isEmpty;
}

/// Where the online feed comes from. The default has nothing, so the UI says so honestly.
abstract class OnlineSource {
  const OnlineSource();

  /// False while no source is connected.
  bool get available;

  /// Home shelves for a mood chip (null = the plain Home feed).
  List<OnlineShelf> home({String? mood});

  List<OnlineShelf> explore();
}

class NoOnlineSource extends OnlineSource {
  const NoOnlineSource();

  @override
  bool get available => false;

  @override
  List<OnlineShelf> home({String? mood}) => onlineHomeShelves;

  @override
  List<OnlineShelf> explore() => onlineExploreShelves;
}

/// The mood chips along the top of Home (the order YouTube Music uses).
const List<String> onlineMoods = [
  'Relax',
  'Energise',
  'Workout',
  'Commute',
  'Focus',
  'Party',
  'Romance',
  'Feel good',
  'Sad',
  'Sleep',
];

const List<OnlineShelf> onlineHomeShelves = [
  OnlineShelf(id: 'quick', title: 'Quick picks', style: ShelfStyle.songRows, skeletonCount: 9),
  OnlineShelf(id: 'again', title: 'Listen again', style: ShelfStyle.covers),
  OnlineShelf(id: 'mixed', title: 'Mixed for you', style: ShelfStyle.covers),
  OnlineShelf(id: 'albums', title: 'Albums for you', style: ShelfStyle.covers),
  OnlineShelf(id: 'artists', title: 'Similar to your artists', style: ShelfStyle.artists),
  OnlineShelf(id: 'forgotten', title: 'Forgotten favourites', style: ShelfStyle.covers),
  OnlineShelf(id: 'new', title: 'New releases', style: ShelfStyle.covers),
  OnlineShelf(id: 'trending', title: 'Trending', style: ShelfStyle.songRows, skeletonCount: 9),
];

/// Explore: the three doors at the top, then carousels, as in YouTube Music.
const List<String> onlineExploreDoors = ['New releases', 'Charts', 'Moods and genres'];

const List<OnlineShelf> onlineExploreShelves = [
  OnlineShelf(id: 'albums-singles', title: 'New albums and singles', style: ShelfStyle.covers),
  OnlineShelf(id: 'charts', title: 'Charts', style: ShelfStyle.songRows, skeletonCount: 9),
  OnlineShelf(id: 'moods-genres', title: 'Moods and genres', style: ShelfStyle.tiles, skeletonCount: 12),
  OnlineShelf(id: 'top-songs', title: 'Top songs', style: ShelfStyle.songRows, skeletonCount: 9),
  OnlineShelf(id: 'videos', title: 'New music videos', style: ShelfStyle.covers),
];

/// The names on the Moods and genres tiles.
const List<String> onlineGenreNames = [
  'Pop',
  'Hip-hop',
  'Afrobeats',
  'Gospel',
  'R&B',
  'Rock',
  'Reggae',
  'Dance',
  'Jazz',
  'Classical',
  'Country',
  'Chill',
];

/// A hue (degrees) for tile number [i]: only blues and greens, in a fixed rotation, so tiles never turn brown.
double coolHue(int i) {
  const hues = <double>[205, 160, 220, 175, 195, 150, 230, 185, 212, 165, 200, 155];
  return hues[i.abs() % hues.length];
}
