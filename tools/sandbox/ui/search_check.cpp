// Sandbox-only: the search box narrows the screen you are on, Home lists the folders, Discover has suggestions.
// Drives the real Main.qml and LibraryController without pixel coordinates.
#include "media.hpp"
#include "PlayerController.hpp"
#include "LibraryController.hpp"
#include "CoverImageProvider.hpp"
#include "support/RecordingSink.hpp"
#include "support/FakeVideoBackend.hpp"
#include "VideoController.hpp"
#include "SeriesController.hpp"
#include <fstream>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTest>
#include <QUrl>
#include <iostream>
#include <map>
static int failures=0;
#define CHECK(c,msg) do{ if(!(c)){ ++failures; std::cout<<"FAIL line "<<__LINE__<<": "<<msg<<"  ["#c"]\n"; } else std::cout<<"ok   "<<msg<<"\n"; }while(0)
struct Alb{const char*artist;const char*album;int year;std::vector<const char*> titles;};
int main(int argc,char**argv){
  qputenv("QT_QPA_PLATFORM","offscreen"); qputenv("QT_QUICK_BACKEND","software");
  QGuiApplication app(argc,argv);
  std::vector<Alb> albums={
   {"Chillhop Music","Lofi Dreams",2023,{"lofi beats","Rainy Window","Soft Static"}},
   {"Idealism","The Midnight",2022,{"Midnight Lofi","Night Walk"}},
   {"Nujabes","Modal Soul",2005,{"Better Days (Lofi)","Feather","Reflection Eternal"}},
   {"Jinsang","Late Night Thoughts",2021,{"Affection","Solitude"}},
   {"Lofi Girl","Study Session",2020,{"Lofi Study","Cozy Desk","Warm Tea"}},
   {"Lantier","Ocean Eyes",2022,{"Ocean Eyes","The Midnight Drive","Tides"}}};
  std::filesystem::remove_all("/tmp/sc_media");
  int n=0;
  for(auto&a:albums){int t=1; for(auto*title:a.titles){ TrackSpec s{(std::string("0")+std::to_string(t)+" "+title+".wav"),title,a.artist,a.album,a.year,300.0+20*(n++),20.0,QColor(70,110,140),QColor(200,130,110),QColor(40,30,50),""};
    makeTrack(std::filesystem::path("/tmp/sc_media")/a.artist/a.album,s); ++t;}}
  auto sink=std::make_unique<lyric::testing::RecordingSink>(96);
  lyric::ui::PlayerController player(std::make_unique<lyric::core::AudioEngine>(std::move(sink)));
  lyric::ui::LibraryController lib(&player,":memory:");
  lib.addFolder(QUrl::fromLocalFile("/tmp/sc_media"));
  QQmlApplicationEngine qml; qml.addImageProvider("cover",new lyric::ui::CoverImageProvider);
  qml.setInitialProperties({{"player",QVariant::fromValue(&player)},{"library",QVariant::fromValue(&lib)}});
  qml.load(QUrl("qrc:/qt/qml/Lyric/UI/Main.qml"));
  if(qml.rootObjects().isEmpty()){std::cout<<"LOAD FAILED\n";return 2;}
  auto* win=qobject_cast<QQuickWindow*>(qml.rootObjects().first()); win->resize(1217,694);
  auto until=[&](auto pred,int ms=8000){ for(int t=0;t<ms;t+=20){ if(pred()) return true; QTest::qWait(20);} return false; };
  auto page=[&]{return win->property("page").toString();};
  auto go=[&](const char* p){ QMetaObject::invokeMethod(win,"navigate",Q_ARG(QVariant,QString(p))); QTest::qWait(150); };
  auto* topBar=win->findChild<QObject*>("topBar");
  auto* home=win->findChild<QObject*>("homePage");
  auto say=[&](const QString& t){ topBar->setProperty("searchText",t); QTest::qWait(200); };
  CHECK(topBar&&home,"found the top bar and the Home page");
  CHECK(until([&]{return lib.hasMusic()&&!lib.scanning();},15000),"library scanned");
  QTest::qWait(300);

  // ---- Home lists the folders ----
  const auto locations=lib.musicLocations();
  CHECK(locations.size()==1,"one music folder on Home");
  const auto items=locations.value(0).toMap().value("items").toList();
  CHECK(items.size()==6,"its six sub-folders (one per artist) are listed");
  CHECK(locations.value(0).toMap().value("kind").toString()=="music","kind is music");
  go("home");
  CHECK(home->property("sections").toList().size()==1,"Home shows the folder as a section");
  say("nuja");
  CHECK(home->property("sections").toList().size()==1 && home->property("sections").toList().value(0).toMap().value("items").toList().size()==1,"search on Home narrows the folders to the match");
  say("zzzz");
  CHECK(home->property("sections").toList().isEmpty(),"no match: no sections");
  say("");
  home->setProperty("filter","movies");
  CHECK(home->property("sections").toList().isEmpty(),"the Movies chip hides music folders");
  home->setProperty("filter","all");

  // ---- Opening and playing a folder ----
  lib.openFolder(items.value(2).toMap().value("path").toString(), true);
  CHECK(lib.detailKind()=="folder","openFolder opens a folder detail");
  CHECK(lib.detailTracks()->rowCount()>=1,"the folder lists its songs");
  const int folderSongs=lib.detailTracks()->rowCount();
  say("zzzz");
  CHECK(lib.detailTracks()->rowCount()==0,"search inside the folder narrows its songs");
  say("");
  CHECK(lib.detailTracks()->rowCount()==folderSongs,"clearing restores them");
  lib.playDetail(false);
  CHECK(until([&]{return player.hasTrack()&&player.queue()->rowCount()==folderSongs;}),"Play plays the whole folder");
  lib.closeDetail();

  // ---- Search stays on the screen it was typed on ----
  go("library");
  const int albumsAll=lib.albums()->rowCount();
  win->findChild<QObject*>("libraryPage")->setProperty("filter","albums");
  say("lofi");
  CHECK(page()=="library","typing keeps you on the Library");
  CHECK(lib.albums()->rowCount()>=1 && lib.albums()->rowCount()<albumsAll,"Albums tab shows only matching albums");
  CHECK(win->property("searchHint").toString().contains("album",Qt::CaseInsensitive),"the hint in the box says what it searches (albums)");
  win->findChild<QObject*>("libraryPage")->setProperty("filter","songs");
  QTest::qWait(200);
  CHECK(lib.songs()->rowCount()>=2 && lib.songs()->rowCount()<lib.songs()->unfilteredCount(),"Songs tab shows only matching songs");

  // ---- A new screen starts unfiltered ----
  go("discover");
  CHECK(topBar->property("searchText").toString().isEmpty(),"the box is cleared when you change screen");
  CHECK(lib.songs()->rowCount()==lib.songs()->unfilteredCount() && lib.albums()->rowCount()==albumsAll,"no filter is left behind");

  // ---- Discover ----
  CHECK(lib.suggestions()->rowCount()==8,"Discover suggests eight songs");
  std::map<QString,int> perArtist; for(int i=0;i<lib.suggestions()->rowCount();++i) ++perArtist[lib.suggestions()->get(i).value("artist").toString()];
  bool capped=true; for(auto&kv:perArtist) if(kv.second>2) capped=false;
  CHECK(capped,"at most two suggestions per artist");
  CHECK(win->property("searchHint").toString().contains("Search songs")&&!win->property("searchHint").toString().contains("YouTube"),"on Discover the box searches online music (and says nothing about YouTube)");
  say("nuja");
  CHECK(lib.artists()->rowCount()==lib.artists()->unfilteredCount(),"your own artists are not narrowed on Discover (it is online now)");
  say("");

  // ---- Playlists: the sidebar keeps every playlist while the grid is filtered ----
  const qint64 a=lib.createPlaylist("Road Trip"); const qint64 b=lib.createPlaylist("Gym");
  Q_UNUSED(a); Q_UNUSED(b);
  QTest::qWait(300);
  go("playlists");
  const int allLists=lib.playlists()->rowCount();
  say("gym");
  CHECK(lib.playlistGrid()->rowCount()==1,"the Playlists grid shows only the match");
  CHECK(lib.playlists()->rowCount()==allLists,"the sidebar list still has every playlist");
  say("");

  // ---- Home lists video folders: series and movies ----
  {
    std::filesystem::remove_all("/tmp/sc_video");
    for(const char* f: {"/tmp/sc_video/Show.A.S01E01.mkv","/tmp/sc_video/Show.A.S01E02.mkv","/tmp/sc_video/Movies/Big.Movie.2020.mkv","/tmp/sc_video/Other/The_Film.mp4"}){
      std::filesystem::create_directories(std::filesystem::path(f).parent_path()); std::ofstream(f)<<"x"; }
    auto f=std::make_unique<lyric::testing::FakeVideoBackend>();
    lyric::ui::VideoController video(std::move(f)); video.attachSurface(1);
    std::filesystem::remove("/tmp/sc_series.ini");
    lyric::ui::SeriesController series(&video,"/tmp/sc_series.ini");
    series.setProbe([](const std::string&){ lyric::series::MediaInfo i; i.hasVideo=true; i.width=1920; i.height=1080; i.frameRate=24; return std::optional<lyric::series::MediaInfo>(i); });
    series.addFolderPath("/tmp/sc_video"); series.waitForScan(); QTest::qWait(200);
    const auto vl=series.videoLocations();
    CHECK(vl.size()==1,"one video folder is listed");
    const auto vitems=vl.value(0).toMap().value("items").toList();
    int shows=0,movies=0; QStringList movieTitles;
    for(const auto& it: vitems){ const auto m=it.toMap(); if(m.value("kind")=="show") ++shows; if(m.value("kind")=="movie"){ ++movies; movieTitles<<m.value("title").toString(); } }
    CHECK(shows==1,"the series is listed as a show");
    CHECK(movies==2,"files without season/episode numbers are listed as movies");
    CHECK(movieTitles.contains("Big Movie 2020") && movieTitles.contains("The Film"),"movie titles are tidied (dots and underscores become spaces)");
    CHECK(vl.value(0).toMap().value("kind").toString()=="video","kind is video");
    // The Home page shows them too.
    win->setProperty("series",QVariant::fromValue(&series));
    QTest::qWait(200);
    go("home"); home->setProperty("filter","movies");
    CHECK(home->property("sections").toList().size()>=1,"the Movies chip lists the video folder");
    auto firstItems=[&]{ const auto sec=home->property("sections").toList(); int c=0; for(const auto& s2: sec) for(const auto& it: s2.toMap().value("items").toList()) { Q_UNUSED(it); ++c; } return c; };
    CHECK(firstItems()==2,"only the two movies, not the series or music");
    home->setProperty("filter","series");
    CHECK(firstItems()==1,"the Series chip shows only the series");
    home->setProperty("filter","music");
    CHECK(firstItems()==6,"the Music chip shows only the six music folders");
    home->setProperty("filter","all");
    CHECK(firstItems()==9,"All shows everything (6 music folders + 1 series + 2 movies)");
    // Playing a movie from its card.
    QVariantMap movieItem; movieItem["kind"]="movie"; movieItem["path"]="/tmp/sc_video/Movies/Big.Movie.2020.mkv";
    QMetaObject::invokeMethod(home,"playItem",Q_ARG(QVariant,QVariant(movieItem)));
    CHECK(until([&]{return video.active();},3000),"a movie card plays the movie");
    win->setProperty("series",QVariant());
  }

  std::cout<<(failures? "FAILURES: ":"ALL OK, failures=")<<failures<<"\n";
  return failures?1:0;
}
