// Sandbox-only: builds a library, scans it through the real LibraryController, renders a page.
#include "media.hpp"
#include "PlayerController.hpp"
#include "SettingsController.hpp"
#include "VideoController.hpp"
#include "SeriesController.hpp"
#include "GlassController.hpp"
#include "OsMediaIntegration.hpp"
#include "PluginController.hpp"
#include "YouTubeController.hpp"
#include "support/FakeVideoBackend.hpp"
#include "Lyric/video/PlaybackStateStore.hpp"
#include <fstream>
#include <QPainter>
#include <QLinearGradient>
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
  // ---- video + series fixtures ----
  std::filesystem::remove_all("/tmp/ui_series"); std::filesystem::remove("/tmp/ui_series.ini"); std::filesystem::remove("/tmp/ui_video.sqlite3");
  auto mk=[&](const std::string& show,int s,std::initializer_list<int> eps,const char* ext){ auto dir=std::filesystem::path("/tmp/ui_series")/show/("Season "+std::to_string(s)); std::filesystem::create_directories(dir);
    for(int e:eps){ char n[160]; std::snprintf(n,sizeof n,"%s.S%02dE%02d.1080p.WEB-DL.%s",show.c_str(),s,e,ext); std::ofstream(dir/n)<<"x"; } };
  mk("Cosmic Drift",1,{1,2,4,5,6},"mkv"); mk("Cosmic Drift",2,{1,2,3},"mkv"); mk("Kitchen Nights",1,{1,2,3,4,5,6},"mp4"); mk("The Long Harbor",1,{1,2,3,4},"mkv");
  std::filesystem::create_directories("/tmp/ui_video_media"); std::ofstream("/tmp/ui_video_media/Lantier - The Midnight Drive.mkv")<<"x";
  { lyric::video::PlaybackStateStore st; st.open("/tmp/ui_video.sqlite3");
    lyric::video::PlaybackState a; a.path="/tmp/ui_series/Cosmic Drift/Season 1/Cosmic Drift.S01E02.1080p.WEB-DL.mkv"; a.positionSeconds=1260; a.durationSeconds=2700; st.save(a);
    lyric::video::PlaybackState b; b.path="/tmp/ui_series/Kitchen Nights/Season 1/Kitchen Nights.S01E03.1080p.WEB-DL.mp4"; b.positionSeconds=610; b.durationSeconds=1500; st.save(b); }
  auto fakeOwned=std::make_unique<lyric::testing::FakeVideoBackend>(); auto* fake=fakeOwned.get(); fake->durationOnLoad=10712; fake->info={3840,2160,23.976,true,"hevc"};
  fake->trackList={{1,"audio","Stereo","eng","aac",true,true,false},{2,"audio","Director's commentary","eng","ac3",false,false,false},{3,"sub","English","eng","ass",false,false,false},{4,"sub","Signs & songs","jpn","ass",false,false,true}};
  lyric::ui::VideoController video(std::move(fakeOwned)); video.setStateStore("/tmp/ui_video.sqlite3");
  lyric::ui::SeriesController series(&video,"/tmp/ui_series.ini");
  series.setProbe([](const std::string& p){ lyric::series::MediaInfo i; i.hasVideo=true; i.width=1920; i.height=1080; i.frameRate=23.976; i.hasAudio=true; i.audioChannels=6; i.audioCodec="eac3";
    if(p.find("Cosmic Drift.S01E02")!=std::string::npos){ i.width=1280; i.height=720; i.frameRate=29.97; i.audioChannels=2; } return std::optional<lyric::series::MediaInfo>(i); });
  lyric::ui::GlassController glass(22631);
  std::filesystem::remove_all("/tmp/ui_plugins"); std::filesystem::create_directories("/tmp/ui_plugins"); std::filesystem::remove("/tmp/ui_plugins.ini");
  std::filesystem::copy_file("/tmp/core/tp/tp.so","/tmp/ui_plugins/gain_filter.so"); std::filesystem::copy_file("/tmp/core/tp/tpbad.so","/tmp/ui_plugins/old_plugin.so");
  lyric::ui::PluginController plugins(&player,"/tmp/ui_plugins","/tmp/ui_plugins.ini");
  lyric::ui::OsMediaIntegration media(&player,&video,nullptr);
  qputenv("LYRIC_NO_YT_HELPER","1");
  lyric::ui::YouTubeController youtube(&player,&lib,&series,"/tmp/ui_youtube.ini","/tmp/yt_test/cache");  // shows the feed saved by the online checks
  QQmlApplicationEngine qml; qml.addImageProvider("cover",new lyric::ui::CoverImageProvider);
  qml.setInitialProperties({{"player",QVariant::fromValue(&player)},{"library",QVariant::fromValue(&lib)},{"settings",QVariant::fromValue(&settings)},{"video",QVariant::fromValue(&video)},{"series",QVariant::fromValue(&series)},{"glass",QVariant::fromValue(&glass)},{"media",QVariant::fromValue(&media)},{"plugins",QVariant::fromValue(&plugins)},{"youtube",QVariant::fromValue(&youtube)}});
  qml.load(QUrl("qrc:/qt/qml/Lyric/UI/Main.qml"));
  if(qml.rootObjects().isEmpty()){std::cerr<<"LOAD FAILED\n";return 2;}
  auto* win=qobject_cast<QQuickWindow*>(qml.rootObjects().first()); win->setMinimumSize(QSize(100,100)); win->resize(w,h);
  series.addFolderPath("/tmp/ui_series");
  QTimer::singleShot(1500,[&]{
    auto& db=lib.database();
    // some history: play counts and likes, two playlists
    int k=0; for(auto&p:all){ for(int i=0;i<(k%5);++i) db.recordPlay(p); if(k%4==1) db.setLiked(p,true); ++k; }
    auto a=db.createPlaylist("Chill & Focus"); auto b=db.createPlaylist("My Vibes"); auto c=db.createPlaylist("Workout");
    for(int i=0;i<6;++i) db.addToPlaylist(a,all[i]); for(int i=4;i<9;++i) db.addToPlaylist(b,all[i]); db.addToPlaylist(c,all[12]);
    lib.refresh();
    if(detail.startsWith("play")){ lib.playAlbum("Lofi Dreams","Chillhop Music",false); }
    if(detail=="playidle") settings.setIdleSeconds(2);
    if(detail=="seriesdetail"||detail=="series"){ series.waitForScan(); }
    if(detail=="seriesdetail"){ if(auto*sp=win->findChild<QObject*>("seriesPanel")) sp->setProperty("openShow","Cosmic Drift"); }
    if(detail=="video"){ video.attachSurface(1); video.open("/tmp/ui_video_media/Lantier - The Midnight Drive.mkv"); fake->advance(6137); }
    if(detail=="playshuffle"){ lib.playLibraryShuffled(); }
    if(detail!="video") win->setProperty("page",page);  // the video screen is opened by the controller itself
    if(page=="settings" && filter!="overview"){ if(auto*sp=win->findChild<QObject*>("settingsPage")) sp->setProperty("category",filter); }
    if(page=="library"){ if(auto*lp=win->findChild<QObject*>("libraryPage")) lp->setProperty("filter",filter); }
    if(!query.isEmpty()){ if(auto*tb=win->findChild<QObject*>("topBar")) tb->setProperty("searchText",query); }
    if(detail=="album") lib.openAlbum("Modal Soul","Nujabes");
    if(detail=="artist") lib.openArtist("Lantier");
    if(detail=="liked") lib.openPlaylist(-1);
    if(detail=="pickfolder") QMetaObject::invokeMethod(win,"addMusicFolder");
    if(detail=="playlist") lib.openPlaylist(lib.playlists()->get(1).value("id").toLongLong());
    QTimer::singleShot(detail.startsWith("play")?(detail=="playidle"?5500:3500):(detail=="video"||detail=="series"||detail=="seriesdetail")?2500:1300,[&]{
      QImage shot=win->grabWindow();
      if(detail=="video"){ // the controls live in a separate window: lay it over a stand-in picture
        QImage picture(shot.size(),QImage::Format_ARGB32); QPainter p(&picture); QLinearGradient g(0,0,0,picture.height()); g.setColorAt(0,QColor(40,38,52)); g.setColorAt(0.5,QColor(196,110,60)); g.setColorAt(1,QColor(18,16,22)); p.fillRect(picture.rect(),g);
        p.setBrush(QColor(255,214,150)); p.setPen(Qt::NoPen); p.drawEllipse(QPointF(picture.width()*0.55,picture.height()*0.42),22,22); p.setBrush(QColor(10,10,14)); p.drawEllipse(QPointF(picture.width()*0.2,picture.height()*0.55),90,110); p.drawRect(QRectF(picture.width()*0.08,picture.height()*0.62,picture.width()*0.25,picture.height()));
        std::cout<<"page="<<win->property("page").toString().toStdString()<<" videoActive="<<video.active()<<" windows="<<QGuiApplication::allWindows().size()<<"\n"; for(auto* w: QGuiApplication::allWindows()) std::cout<<"  win "<<w->metaObject()->className()<<" shown="<<w->property("shown").toString().toStdString()<<" surfaceRect="<<w->property("controlsShown").toString().toStdString()<<" vis="<<w->isVisible()<<" "<<w->width()<<"x"<<w->height()<<" @"<<w->x()<<","<<w->y()<<"\n";
        for(auto* w: QGuiApplication::allWindows()){ auto* qw=qobject_cast<QQuickWindow*>(w); if(qw&&qw!=win&&qw->isVisible()){ qw->setColor(Qt::black); QImage a=qw->grabWindow().convertToFormat(QImage::Format_ARGB32); qw->setColor(Qt::white); QImage b=qw->grabWindow().convertToFormat(QImage::Format_ARGB32); qw->setColor(Qt::transparent);
          QImage o(a.size(),QImage::Format_ARGB32); for(int y=0;y<a.height();++y) for(int x=0;x<a.width();++x){ QRgb pa=a.pixel(x,y), pb=b.pixel(x,y); int d=qGreen(pb)-qGreen(pa); double al=1.0-d/255.0; if(al<0.004){ o.setPixel(x,y,0); continue; } auto c=[&](int v){ return qBound(0,int(v/al+0.5),255); }; o.setPixel(x,y,qRgba(c(qRed(pa)),c(qGreen(pa)),c(qBlue(pa)),qBound(0,int(al*255+0.5),255))); }
          p.drawImage(QPoint(0,0),o); } }
        p.end(); shot=picture; }
      shot.save(out); std::cout<<"saved "<<out.toStdString()<<" tracks="<<lib.trackCount()<<" albums="<<lib.albums()->rowCount()<<" artists="<<lib.artists()->rowCount()<<" scanning="<<lib.scanning()<<" summary='"<<lib.lastScanSummary().toStdString()<<"'\n"; app.quit(); });
  });
  return app.exec();
}
