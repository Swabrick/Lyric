// Sandbox-only: drives the real Home screen + PlayerController + engine with simulated input.
#include "media.hpp"
#include "PlayerController.hpp"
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
  auto files=makeAlbum("/tmp/np_media");
  auto sink=std::make_unique<lyric::testing::RecordingSink>(96);
  lyric::ui::PlayerController player(std::make_unique<lyric::core::AudioEngine>(std::move(sink)));
  QQmlApplicationEngine qml; qml.addImageProvider("cover",new lyric::ui::CoverImageProvider);
  qml.setInitialProperties({{"player",QVariant::fromValue(&player)}});
  qml.load(QUrl("qrc:/qt/qml/Lyric/UI/Main.qml"));
  if(qml.rootObjects().isEmpty()){std::cout<<"LOAD FAILED\n";return 2;}
  auto* win=qobject_cast<QQuickWindow*>(qml.rootObjects().first()); win->resize(1217,694);
  auto click=[&](int x,int y){QTest::mouseClick(win,Qt::LeftButton,{},QPoint(x,y)); QTest::qWait(120);};
  auto until=[&](auto pred,int ms=8000){ for(int t=0;t<ms;t+=20){ if(pred()) return true; QTest::qWait(20);} return false; };
  QList<QUrl> urls; for(auto&f:files) urls<<QUrl::fromLocalFile(QString::fromStdString(f));

  // Nothing playing yet.
  QTest::qWait(300);
  CHECK(!player.hasTrack() && player.state()=="idle","starts idle with no track");

  // Non-audio input gives a visible notice, not silence.
  QDir().mkpath("/tmp/np_media/junk"); QFile("/tmp/np_media/junk/readme.txt").open(QIODevice::WriteOnly);
  player.playFiles({QUrl::fromLocalFile("/tmp/np_media/junk/readme.txt")});
  CHECK(player.notice().contains("No playable"),"non-audio file -> notice shown");
  player.clearNotice();

  player.playFiles(urls);
  CHECK(until([&]{return player.hasTrack()&&player.state()=="playing";}),"playFiles starts playback");
  CHECK(player.title()=="Synthwave Rising" && player.artist()=="Modern & Sleek Design" && player.album()=="Lantier" && player.year()==2024,"tags shown");
  CHECK(until([&]{return player.queue()->rowCount()==5;}),"queue shows playing + 4 upcoming");
  CHECK(player.hasPalette() && player.palette().size()>=2,"palette extracted from cover art");
  CHECK(player.coverUrl().toString().startsWith("image://cover/"),"cover url set");
  CHECK(until([&]{return player.lyrics()->hasLyrics()&&player.lyrics()->synced();}),"synced lyrics loaded from .lrc");
  CHECK(until([&]{return player.lyricIndex()==1;},6000),"lyric highlight follows playback (line 2 at 3 s)");
  CHECK(until([&]{return player.analysisState()=="ready";},15000),"analysis (tempo/key/energy) finishes");

  // Play / pause by clicking the big button (centre ~ 726,289).
  click(726,289); CHECK(until([&]{return player.state()=="paused";}),"click pause -> paused");
  double frozen=player.position(); QTest::qWait(400);
  CHECK(std::abs(player.position()-frozen)<0.01,"position frozen while paused");
  click(726,289); CHECK(until([&]{return player.state()=="playing";}),"click play -> playing");

  // Seek: click the progress line half-way (x 571..897 at y 349).
  click(734,349);
  CHECK(until([&]{return std::abs(player.position()-20.0)<2.0;},4000),"clicking the progress bar seeks to ~half");
  QTest::keyClick(win,Qt::Key_Right); QTest::qWait(200);
  CHECK(until([&]{return player.position()>24.0;},3000),"Right arrow seeks +5 s");

  // Volume: click a third of the way along the slider (x 804..902 at y 653).
  click(838,653); CHECK(std::abs(player.volume()-0.35)<0.08,"volume slider sets volume (~0.35)");
  QTest::keyClick(win,Qt::Key_Up); QTest::qWait(60);
  CHECK(player.volume()>0.38,"Up arrow raises volume");

  // Space toggles (search box is not focused).
  QTest::keyClick(win,Qt::Key_Space); CHECK(until([&]{return player.state()=="paused";}),"Space pauses");
  QTest::keyClick(win,Qt::Key_Space); CHECK(until([&]{return player.state()=="playing";}),"Space resumes");

  // Next / previous.
  click(797,289);
  CHECK(until([&]{return player.title()=="Midnight Drive";}),"next -> Midnight Drive");
  CHECK(until([&]{return player.queue()->rowCount()-player.queue()->currentRow()==4;}),"playing + upcoming shrinks to 4 (the played song stays above)");
  click(654,289);   // previous within 3 s of the start goes back
  CHECK(until([&]{return player.title()=="Synthwave Rising";},6000),"previous (early in track) goes back");
  CHECK(until([&]{return player.queue()->rowCount()-player.queue()->currentRow()==5;}),"playing + upcoming is [Synthwave, Midnight, Better, Lost, Ocean] again");
  QTest::qWait(3500);
  click(654,289);   // after >3 s previous just restarts
  CHECK(until([&]{return player.position()<1.0 && player.title()=="Synthwave Rising";},3000),"previous (after 3 s) restarts the track");

  // Click a queue row: third row (Better Days) at y ~ 410.
  click(1070,410);
  CHECK(until([&]{return player.title()=="Better Days";},6000),"clicking a queue row plays it");
  CHECK(until([&]{return player.queue()->rowCount()-player.queue()->currentRow()==3;}),"queue is now [Better, Lost, Ocean]");

  // Late enqueue.
  player.enqueueFiles({urls[0]});
  CHECK(until([&]{return player.queue()->rowCount()-player.queue()->currentRow()==4;}),"enqueueFiles appends to the queue");

  // Ctrl+Right skips; end of queue finishes.
  for(int i=0;i<4;i++){ QTest::keyClick(win,Qt::Key_Right,Qt::ControlModifier); QTest::qWait(250);} 
  CHECK(until([&]{return player.state()=="finished"||player.state()=="idle";},6000),"skipping past the last track finishes playback");

  std::cout<<(failures?"FAILURES: ":"ALL PASSED: ")<<failures<<" failure(s)\n";
  return failures?1:0;
}
