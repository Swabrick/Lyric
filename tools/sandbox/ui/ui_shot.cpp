// Sandbox-only: builds a library, scans it through the real LibraryController, renders a page.
#include "media.hpp"
#include "PlayerController.hpp"
#include "SettingsController.hpp"
#include "LibraryController.hpp"
#include "CoverImageProvider.hpp"
#include "support/RecordingSink.hpp"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <iostream>
struct Alb{const char*artist;const char*album;int year;QColor a,b,c;std::vector<const char*> titles;};
int main(int argc,char**argv){
  if(!getenv("LYRIC_GL")){ qputenv("QT_QPA_PLATFORM","offscreen"); qputenv("QT_QUICK_BACKEND","software"); }
  QGuiApplication app(argc,argv);
  const QString out=argc>1?argv[1]:"/tmp/lib.png"; const QString page=argc>2?argv[2]:"library"; const QString filter=argc>3?argv[3]:"overview";
  const QString query=argc>4?argv[4]:""; const QString detail=argc>5?argv[5]:""; const int w=argc>6?atoi(argv[6]):1217, h=argc>7?atoi(argv[7]):694;
  std::vector<Alb> albums={
   {"Chillhop Music","Lofi Dreams",2023,QColor(70,110,140),QColor(200,130,110),QColor(40,30,50),{"lofi beats","Rainy Window","Soft Static"}},
   {"Idealism","The Midnight",2022,QColor(60,50,80),QColor(190,110,100),QColor(30,22,34),{"Midnight Lofi","Night Walk"}},
   {"Nujabes","Modal Soul",2005,QColor(90,70,70),QColor(170,120,100),QColor(36,28,28),{"Better Days (Lofi)","Feather","Reflection Eternal"}},
   {"Jinsang","Late Night Thoughts",2021,QColor(50,60,90),QColor(130,110,150),QColor(24,24,38),{"Affection","Solitude"}},
   {"Lofi Girl","Study Session",2020,QColor(110,80,60),QColor(220,170,120),QColor(50,36,30),{"Lofi Study","Cozy Desk","Warm Tea"}},
   {"Lantier","Ocean Eyes",2022,QColor(30,70,100),QColor(90,150,190),QColor(14,24,36),{"Ocean Eyes","The Midnight Drive","Tides"}},
   {"Chill Vibes","Late Night Thoughts",2019,QColor(60,70,60),QColor(140,150,110),QColor(26,30,24),{"Lost in Thought","Calm Hours"}},
   {"Urban Lo-Fi Beats","City Lights",2024,QColor(90,60,40),QColor(230,150,80),QColor(40,26,20),{"Better Days","Neon Rain"}}};
  std::filesystem::remove_all("/tmp/lib_media");
  std::vector<std::string> all; int n=0;
  for(auto&a:albums){int t=1; for(auto*title:a.titles){ TrackSpec s{(std::string("0")+std::to_string(t)+" "+title+".wav"),title,a.artist,a.album,a.year,300.0+20*(n++),40.0,a.a,a.b,a.c,""};
    all.push_back(makeTrack(std::filesystem::path("/tmp/lib_media")/a.artist/a.album,s)); ++t;}}
  auto sink=std::make_unique<lyric::testing::RecordingSink>(96);
  lyric::ui::PlayerController player(std::make_unique<lyric::core::AudioEngine>(std::move(sink)));
  lyric::ui::LibraryController lib(&player,":memory:");
  std::filesystem::remove("/tmp/ui_settings.ini");
  lyric::ui::SettingsController settings(&player,"/tmp/ui_settings.ini");
  settings.setProfileName("Booker");
  lib.addFolder(QUrl::fromLocalFile("/tmp/lib_media"));
  QQmlApplicationEngine qml; qml.addImageProvider("cover",new lyric::ui::CoverImageProvider);
  qml.setInitialProperties({{"player",QVariant::fromValue(&player)},{"library",QVariant::fromValue(&lib)},{"settings",QVariant::fromValue(&settings)}});
  qml.load(QUrl("qrc:/qt/qml/Lyric/UI/Main.qml"));
  if(qml.rootObjects().isEmpty()){std::cerr<<"LOAD FAILED\n";return 2;}
  auto* win=qobject_cast<QQuickWindow*>(qml.rootObjects().first()); win->setMinimumSize(QSize(100,100)); win->resize(w,h);
  QTimer::singleShot(1500,[&]{
    auto& db=lib.database();
    // some history: play counts and likes, two playlists
    int k=0; for(auto&p:all){ for(int i=0;i<(k%5);++i) db.recordPlay(p); if(k%4==1) db.setLiked(p,true); ++k; }
    auto a=db.createPlaylist("Chill & Focus"); auto b=db.createPlaylist("My Vibes"); auto c=db.createPlaylist("Workout");
    for(int i=0;i<6;++i) db.addToPlaylist(a,all[i]); for(int i=4;i<9;++i) db.addToPlaylist(b,all[i]); db.addToPlaylist(c,all[12]);
    lib.refresh();
    if(detail.startsWith("play")){ lib.playAlbum("Lofi Dreams","Chillhop Music",false); }
    if(detail=="playidle") settings.setIdleSeconds(2);
    if(detail=="playshuffle"){ lib.playLibraryShuffled(); }
    win->setProperty("page",page);
    if(page=="library"){ if(auto*lp=win->findChild<QObject*>("libraryPage")) lp->setProperty("filter",filter); }
    if(!query.isEmpty()){ if(auto*tb=win->findChild<QObject*>("topBar")) tb->setProperty("searchText",query); }
    if(detail=="album") lib.openAlbum("Modal Soul","Nujabes");
    if(detail=="artist") lib.openArtist("Lantier");
    if(detail=="liked") lib.openPlaylist(-1);
    if(detail=="pickfolder") QMetaObject::invokeMethod(win,"addMusicFolder");
    if(detail=="playlist") lib.openPlaylist(lib.playlists()->get(1).value("id").toLongLong());
    QTimer::singleShot(detail.startsWith("play")?(detail=="playidle"?5500:3500):1300,[&]{ win->grabWindow().save(out); std::cout<<"saved "<<out.toStdString()<<" tracks="<<lib.trackCount()<<" albums="<<lib.albums()->rowCount()<<" artists="<<lib.artists()->rowCount()<<" scanning="<<lib.scanning()<<" summary='"<<lib.lastScanSummary().toStdString()<<"'\n"; app.quit(); });
  });
  return app.exec();
}
