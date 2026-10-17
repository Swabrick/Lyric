// Sandbox-only: drives the real library screens with simulated mouse/keyboard input.
#include "media.hpp"
#include "PlayerController.hpp"
#include "LibraryController.hpp"
#include "CoverImageProvider.hpp"
#include "support/RecordingSink.hpp"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QtTest/QtTest>
#include <iostream>
static int failures=0;
#define CHECK(c,m) do{ if(!(c)){std::cout<<"FAIL: "<<m<<"\n";++failures;} else std::cout<<"ok:   "<<m<<"\n"; }while(0)
int main(int argc,char**argv){
  qputenv("QT_QPA_PLATFORM","offscreen"); qputenv("QT_QUICK_BACKEND","software");
  QGuiApplication app(argc,argv);
  std::filesystem::remove_all("/tmp/lib_media2");
  struct A{const char*artist;const char*album;int year;std::vector<const char*> titles;};
  std::vector<A> albums={{"Nujabes","Modal Soul",2005,{"Feather","Reflection Eternal","Better Days (Lofi)"}},{"Lantier","Ocean Eyes",2022,{"Ocean Eyes","Tides"}},{"Chillhop Music","Lofi Dreams",2023,{"lofi beats","Rainy Window"}}};
  int n=0; for(auto&a:albums){int t=1;for(auto*title:a.titles){TrackSpec s{"0"+std::to_string(t)+" "+title+".wav",title,a.artist,a.album,a.year,300.0+25*(n++),30.0,QColor(60+20*n,90,120),QColor(200,130,110),QColor(30,24,36),""};makeTrack(std::filesystem::path("/tmp/lib_media2")/a.artist/a.album,s);++t;}}
  auto sink=std::make_unique<lyric::testing::RecordingSink>(96);
  lyric::ui::PlayerController player(std::make_unique<lyric::core::AudioEngine>(std::move(sink)));
  lyric::ui::LibraryController lib(&player,":memory:");
  QQmlApplicationEngine qml; qml.addImageProvider("cover",new lyric::ui::CoverImageProvider);
  qml.setInitialProperties({{"player",QVariant::fromValue(&player)},{"library",QVariant::fromValue(&lib)}});
  qml.load(QUrl("qrc:/qt/qml/Lyric/UI/Main.qml"));
  if(qml.rootObjects().isEmpty()){std::cout<<"LOAD FAILED\n";return 2;}
  auto* win=qobject_cast<QQuickWindow*>(qml.rootObjects().first()); win->resize(1217,694);
  auto page=[&]{return win->property("page").toString();};
  auto click=[&](int x,int y){QTest::mouseClick(win,Qt::LeftButton,{},QPoint(x,y)); QTest::qWait(140);};
  auto rclick=[&](int x,int y){QTest::mouseClick(win,Qt::RightButton,{},QPoint(x,y)); QTest::qWait(140);};
  auto until=[&](auto pred,int ms=8000){ for(int t=0;t<ms;t+=20){ if(pred()) return true; QTest::qWait(20);} return false; };
  auto type=[&](const std::string& s){ for(char c: s) QTest::keyClick(win,c); QTest::qWait(250); };
  QTest::qWait(300);

  // ---- Empty library, then adding a folder ----
  click(97,178); CHECK(page()=="library","go to Library");
  CHECK(!lib.hasMusic(),"library starts empty");
  lib.addFolder(QUrl::fromLocalFile("/tmp/lib_media2"));
  CHECK(until([&]{return lib.hasMusic()&&!lib.scanning();},15000),"adding a folder scans it in the background");
  CHECK(lib.trackCount()==7 && lib.albums()->rowCount()==3 && lib.artists()->rowCount()==3,"7 songs, 3 albums, 3 artists found");
  CHECK(lib.lastScanSummary().contains("Added"),"scan summary reported");

  // ---- Albums tab -> open an album -> play it ----
  click(363,142);   // Albums chip
  QTest::qWait(300);
  click(292,236);   // first album card (most recently added first: Lofi Dreams)
  CHECK(until([&]{return lib.detailKind()=="album";}),"clicking an album opens its page");
  CHECK(lib.detailTracks()->rowCount()==2 || lib.detailTracks()->rowCount()==3,"album page lists its songs");
  const QString openedAlbum=lib.detailTitle();
  click(434,265);   // Play
  CHECK(until([&]{return player.hasTrack()&&player.state()=="playing";}),"Play on the album page starts playback");
  CHECK(until([&]{return player.album()==openedAlbum;}),"it is that album that plays");
  CHECK(until([&]{return player.queue()->rowCount()==lib.detailTracks()->rowCount();}),"the whole album is queued");
  click(247,115);   // back arrow
  CHECK(until([&]{return lib.detailKind().isEmpty();}),"back arrow closes the album page");

  // ---- Play counts feed 'Recently Played' ----
  CHECK(until([&]{return lib.recentlyPlayed()->rowCount()>=1;},4000),"playing a song records it in Recently Played");

  // ---- Search ----
  click(450,31); type("lofi");
  CHECK(page()=="search","typing in the search box opens Search");
  CHECK(until([&]{return lib.searchSongs()->rowCount()>=2;}),"search finds the matching songs");
  CHECK(lib.searchAlbums()->rowCount()>=1,"albums matching are found too (\"Lofi Dreams\")");
  QTest::keyClick(win,Qt::Key_Return); QTest::qWait(150);
  CHECK(lib.recentSearches()->rowCount()==1,"pressing Enter saves the search in Recent Searches");
  click(345,234);   // first song row
  CHECK(until([&]{return player.title().toLower().contains("lofi");},6000),"clicking a result plays it");

  // ---- Context menu: like a song ----
  const int likedBefore=lib.likedCount();
  rclick(345,234);
  if(getenv("SHOT")) win->grabWindow().save("/tmp/menu.png");
  click(345+100, 234+91);   // 'Add to Liked Songs' is the third item
  CHECK(until([&]{return lib.likedCount()==likedBefore+1;},3000),"right-click menu -> Add to Liked Songs");

  // ---- Heart on the player card ----
  click(97,90); CHECK(page()=="home","go Home");
  QTest::qWait(300);
  const bool wasLiked=lib.currentLiked();
  click(598,289);
  CHECK(until([&]{return lib.currentLiked()!=wasLiked;},3000),"heart button toggles the playing song's like");

  // ---- New playlist from the sidebar '+' ----
  click(177,281); QTest::qWait(250);
  type("Road Trip"); QTest::keyClick(win,Qt::Key_Return); QTest::qWait(250);
  CHECK(until([&]{ for(int i=0;i<lib.playlists()->rowCount();++i) if(lib.playlists()->get(i).value("title").toString()=="Road Trip") return true; return false;}),"the sidebar '+' prompt creates a playlist");
  CHECK(page()=="playlists" && lib.detailKind()=="playlist","and opens it");

  // ---- Add a song to that playlist via the menu ----
  click(97,178); click(532,142);  QTest::qWait(300);   // Library -> Songs
  const int plBefore=lib.database().playlists().back().trackCount;
  rclick(330,190);   // a song row; menu opens; playlists are listed after the header
  QTest::qWait(200);
  // items: Play, Add to queue, Like, [header], Chill..., Road Trip, New playlist: Road Trip is the 5th item below the header
  click(330+100, 190 + 6 + 34*3 + 28 + 17);
  CHECK(until([&]{return lib.database().playlists().back().trackCount==plBefore+1;},3000),"menu -> Add to playlist adds the song");

  // ---- Settings: remove the folder ----
  click(97,655); CHECK(page()=="settings","go to Settings");
  CHECK(lib.folders().size()==1,"Settings lists the library folder");
  lib.removeFolder(lib.folders().first());
  CHECK(until([&]{return !lib.hasMusic();}),"removing the folder empties the library");

  std::cout<<(failures?"FAILURES: ":"ALL PASSED: ")<<failures<<" failure(s)\n";
  return failures?1:0;
}
