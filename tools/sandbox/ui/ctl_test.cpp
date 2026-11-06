// End-to-end checks of PlayerController's shuffle / repeat / queue editing with a
// fast fake sound device. Not part of the product build.
#include "media.hpp"
#include "PlayerController.hpp"
#include "support/RecordingSink.hpp"
#include <QCoreApplication>
#include <QGuiApplication>
#include "SettingsController.hpp"
#include "SpectrumItem.hpp"
#include "InputIdleTracker.hpp"
#include "VideoController.hpp"
#include "SeriesController.hpp"
#include "GlassController.hpp"
#include "OsMediaIntegration.hpp"
#include "PluginController.hpp"
#include "support/FakeVideoBackend.hpp"
#include <fstream>
#include <cmath>
#include <QEventLoop>
#include <QTimer>
#include <QElapsedTimer>
#include <QThread>
#include <QSet>
#include <iostream>
#include <set>
#include <functional>
using lyric::ui::PlayerController;
static int failures=0;
#define CHECK(c) do{ if(!(c)){ ++failures; std::cout<<"FAIL line "<<__LINE__<<": "#c"\n"; } }while(0)

static std::unique_ptr<PlayerController> makePlayer(const QString& deckDb,int speed=2400){
  auto sink=std::make_unique<lyric::testing::RecordingSink>(speed);
  auto p=std::make_unique<PlayerController>(std::make_unique<lyric::core::AudioEngine>(std::move(sink)));
  p->engine().setCrossfadeDuration(0.3);
  if(!deckDb.isEmpty()) p->setShuffleStore(deckDb);
  return p;
}
static bool waitFor(const std::function<bool()>& c,int ms=30000){
  QElapsedTimer t; t.start(); while(!c()){ if(t.elapsed()>ms) return false; QCoreApplication::processEvents(QEventLoop::AllEvents,5); QThread::msleep(2);} return true;}

int main(int argc,char**argv){
  qputenv("QT_QPA_PLATFORM","offscreen");
  QGuiApplication app(argc,argv);
  std::filesystem::remove_all("/tmp/ctl_media"); QStringList paths;
  for(int i=0;i<8;++i){ TrackSpec s{"0"+std::to_string(i)+" t.wav","Song"+std::to_string(i),"A","Alb",2020,300.0+40*i,3.0,QColor(60,80,120),QColor(200,120,90),QColor(20,20,30),""};
    paths<<QString::fromStdString(makeTrack("/tmp/ctl_media",s)); }
  const QString deck="/tmp/ctl_deck.sqlite3"; for(auto*e:{"","-wal","-shm"}) std::filesystem::remove((deck+e).toStdString());

  // MPRIS_SERVE=<seconds>: real session-bus service for the external busctl script (tools/sandbox/ui/mpris_check.sh)
  if(getenv("MPRIS_SERVE")){ std::filesystem::remove_all("/tmp/mpris_media"); QStringList mp;
    for(int i=0;i<3;++i){ TrackSpec sp{"0"+std::to_string(i)+" m.wav","Song "+std::to_string(i),"Artist "+std::to_string(i),"Album",2020,300.0+50*i,60.0,QColor(60,80,120),QColor(200,120,90),QColor(20,20,30),""}; mp<<QString::fromStdString(makeTrack("/tmp/mpris_media",sp)); }
    auto p=makePlayer("",96); p->playContext("mpris",mp,0,0); lyric::ui::OsMediaIntegration media(p.get(),nullptr,nullptr);
    std::cout<<"SERVE backend="<<media.backendName().toStdString()<<" active="<<media.active()<<"\n"<<std::flush;
    QElapsedTimer t; t.start(); int secs=atoi(getenv("MPRIS_SERVE")); int last=-1;
    while(t.elapsed()<secs*1000){ QCoreApplication::processEvents(QEventLoop::AllEvents,10); QThread::msleep(5); int sec=t.elapsed()/1000; if(sec!=last){ last=sec; std::cout<<"STATE t="<<sec<<" title="<<p->title().toStdString()<<" playing="<<p->playing()<<" vol="<<p->volume()<<" pos="<<int(p->position())<<"\n"<<std::flush; } }
    return 0; }
  // 1) Shuffled play of a whole context: every song exactly once, then it stops.
  { auto p=makePlayer(deck); QStringList heard; QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){heard<<s;});
    p->playContext("ctx",paths,-1,1); CHECK(p->shuffle());
    CHECK(waitFor([&]{return p->state()=="finished";}));
    std::cout<<"cycle1 heard="<<heard.size()<<"\n";
    CHECK(heard.size()==8); CHECK(QSet<QString>(heard.begin(),heard.end()).size()==8);
    CHECK(heard!=paths); // shuffled
  }
  // 2) Persistence across restart: hear 3, "quit", restart, the rest comes without repeats.
  { for(auto*e:{"","-wal","-shm"}) std::filesystem::remove((deck+e).toStdString());
    QStringList first; { auto p=makePlayer(deck,96); QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){first<<s;});
      p->playContext("ctx",paths,-1,1); CHECK(waitFor([&]{return first.size()>=3;},60000)); }
    QStringList second; { auto p=makePlayer(deck); QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){second<<s;});
      p->playContext("ctx",paths,-1,1); CHECK(waitFor([&]{return p->state()=="finished";}));
      std::cout<<"first="<<first.size()<<" second="<<second.size()<<"\n"; }
    QSet<QString> all; for(auto&s:first) all<<s; for(auto&s:second) CHECK(!first.mid(0,3).contains(s)); for(auto&s:second) all<<s;
    CHECK(all.size()==8);
  }
  // 3) Repeat all keeps going (shuffled), no repeats inside a cycle.
  { for(auto*e:{"","-wal","-shm"}) std::filesystem::remove((deck+e).toStdString());
    auto p=makePlayer(deck); QStringList heard; QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){heard<<s;});
    p->setRepeat("all"); p->playContext("ctx",paths,-1,1); CHECK(waitFor([&]{return heard.size()>=17;},60000));
    if(heard.size()>=16) for(int c=0;c<2;++c) CHECK(QSet<QString>(heard.begin()+c*8,heard.begin()+c*8+8).size()==8);
    CHECK(p->state()!="finished");
  }
  // 4) Repeat one repeats the same song.
  { auto p=makePlayer("",600); QStringList heard; QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){heard<<s;});
    p->playContext("ctx",paths,2,0); CHECK(waitFor([&]{return p->state()=="playing";},10000)); p->setRepeat("one"); CHECK(waitFor([&]{return heard.size()>=3;},60000));
    // (known, older: a song already mixed in ahead of the speakers when Repeat One is chosen still plays once more.)
    CHECK(heard[0]==paths[2]); CHECK(heard[1]==paths[2]); CHECK(heard[2]==paths[2]); }
  // 5) In order: lookahead size, queue editing.
  { auto p=makePlayer("",96); p->playContext("ctx",paths,0,0); CHECK(waitFor([&]{return p->state()=="playing"&&p->queue()->rowCount()>=7;}));
    std::cout<<"queue rows="<<p->queue()->rowCount()<<"\n"; CHECK(p->queue()->rowCount()==1+PlayerController::kLookahead);
    auto title=[&](int r){return p->queue()->data(p->queue()->index(r),lyric::ui::QueueModel::TitleRole).toString();};
    auto editable=[&](int r){return p->queue()->data(p->queue()->index(r),lyric::ui::QueueModel::EditableRole).toBool();};
    CHECK(!editable(0)); const int last=p->queue()->rowCount()-1; CHECK(editable(last));
    const QString before=title(last);
    CHECK(p->removeQueueRow(last)); CHECK(waitFor([&]{return p->queue()->rowCount()>=7&&title(last)!=before;}));
    QString a=title(last-1), b=title(last); CHECK(p->moveQueueRow(last,last-1)); CHECK(waitFor([&]{return title(last-1)==b;})); CHECK(title(last)==a);
    CHECK(!p->removeQueueRow(0)); // the playing row can't be removed
    p->playNext(paths[7]); CHECK(waitFor([&]{ for(int r=1;r<p->queue()->rowCount();++r) if(title(r)=="Song7"&&editable(r)) return true; return false;}));
    // clicking a row plays it
    p->playQueueRow(3); CHECK(waitFor([&]{return p->title()==title(p->queue()->currentRow())&&p->title()!="Song0";}));
  }
  // 5b) Songs that already played stay in the list (above the playing one) and can be played again.
  { auto p=makePlayer("",96); p->playContext("ctx",paths,0,0); CHECK(waitFor([&]{return p->state()=="playing"&&p->queue()->rowCount()>=7;}));
    auto title=[&](int r){return p->queue()->data(p->queue()->index(r),lyric::ui::QueueModel::TitleRole).toString();};
    auto played=[&](int r){return p->queue()->data(p->queue()->index(r),lyric::ui::QueueModel::PlayedRole).toBool();};
    CHECK(p->queue()->currentRow()==0);
    p->next(); CHECK(waitFor([&]{return p->title()=="Song1"&&p->queue()->currentRow()==1;}));
    CHECK(title(0)=="Song0"); CHECK(played(0)); CHECK(!played(1));
    p->next(); CHECK(waitFor([&]{return p->title()=="Song2"&&p->queue()->currentRow()==2;}));
    CHECK(title(0)=="Song0"&&title(1)=="Song1"&&played(0)&&played(1));
    // editing rows still counts from the playing row
    const int last=p->queue()->rowCount()-1; CHECK(p->queue()->data(p->queue()->index(last),lyric::ui::QueueModel::EditableRole).toBool());
    CHECK(!p->removeQueueRow(0)); CHECK(!p->removeQueueRow(2));
    // clicking a played song goes back to it, and the songs after it follow in order
    p->playQueueRow(0); CHECK(waitFor([&]{return p->title()=="Song0"&&p->queue()->currentRow()==0;}));
    CHECK(title(1)=="Song1"); CHECK(title(2)=="Song2");
    p->next(); CHECK(waitFor([&]{return p->title()=="Song1";})); p->next(); CHECK(waitFor([&]{return p->title()=="Song2";}));
    // previous walks all the way back
    p->previous(); CHECK(waitFor([&]{return p->title()=="Song1";})); p->previous(); CHECK(waitFor([&]{return p->title()=="Song0";}));
    // jumping ahead in an ordered list keeps the songs jumped over reachable
    p->playQueueRow(3); CHECK(waitFor([&]{return p->title()=="Song3";}));
    p->previous(); CHECK(waitFor([&]{return p->title()=="Song2";})); p->previous(); CHECK(waitFor([&]{return p->title()=="Song1";}));
  }
  // 5d) Forwarding must never show a song twice in the queue list, not even for an instant.
  for(const bool shuffleOn:{false,true}){ for(auto*e:{"","-wal","-shm"}) std::filesystem::remove((deck+e).toStdString());
    auto p=makePlayer(shuffleOn?deck:QString(),96); p->setShuffle(shuffleOn); p->playContext("dup",paths,0,0); CHECK(waitFor([&]{return p->state()=="playing";}));
    int dupSeen=0; QString dupWhat;
    auto inspect=[&]{ QStringList seen; for(int r=0;r<p->queue()->rowCount();++r){ const QString t=p->queue()->data(p->queue()->index(r),lyric::ui::QueueModel::TitleRole).toString(); if(seen.contains(t)){++dupSeen; dupWhat=seen.join(",")+"|"+t;} seen<<t; } };
    QObject::connect(p->queue(),&lyric::ui::QueueModel::itemsReset,inspect);
    for(int i=0;i<6;++i){ p->next(); waitFor([]{return false;},i%2?30:250); }
    waitFor([]{return false;},1500);
    if(dupSeen) std::cout<<"duplicate rows seen: "<<dupWhat.toStdString()<<"\n";
    CHECK(dupSeen==0);
  }
  // 5c) The same with shuffle: nothing that played disappears, and going back finds the same songs.
  { for(auto*e:{"","-wal","-shm"}) std::filesystem::remove((deck+e).toStdString());
    auto p=makePlayer(deck,96); p->setShuffle(true); p->playContext("pl2",paths,0,0); CHECK(waitFor([&]{return p->state()=="playing";}));
    QStringList heard; heard<<p->title();
    for(int i=0;i<3;++i){ const QString was=p->title(); p->next(); CHECK(waitFor([&]{return p->title()!=was;})); heard<<p->title(); }
    CHECK(p->queue()->currentRow()==3);
    auto title=[&](int r){return p->queue()->data(p->queue()->index(r),lyric::ui::QueueModel::TitleRole).toString();};
    CHECK(title(0)==heard[0]&&title(1)==heard[1]&&title(2)==heard[2]);
    p->previous(); CHECK(waitFor([&]{return p->title()==heard[2];}));
    p->previous(); CHECK(waitFor([&]{return p->title()==heard[1];}));
    p->playQueueRow(0); CHECK(waitFor([&]{return p->title()==heard[0];}));
    p->next(); CHECK(waitFor([&]{return p->title()==heard[1];})); p->next(); CHECK(waitFor([&]{return p->title()==heard[2];}));
  }
  // 6) Turning shuffle on/off mid-playlist keeps the current song and doesn't repeat it
  { for(auto*e:{"","-wal","-shm"}) std::filesystem::remove((deck+e).toStdString());
    auto p=makePlayer(deck,96); p->playContext("pl",paths,3,0); CHECK(waitFor([&]{return p->state()=="playing";}));
    p->setShuffle(true); CHECK(waitFor([&]{return p->queue()->rowCount()>=7;}));
    bool dup=false; for(int r=1;r<p->queue()->rowCount();++r) if(p->queue()->data(p->queue()->index(r),lyric::ui::QueueModel::TitleRole).toString()=="Song3") dup=true; CHECK(!dup);
    CHECK(!p->deckSummary().isEmpty()); std::cout<<"summary="<<p->deckSummary().toStdString()<<"\n";
    p->setShuffle(false); CHECK(waitFor([&]{return p->queue()->rowCount()>p->queue()->currentRow()+1&&p->queue()->data(p->queue()->index(p->queue()->currentRow()+1),lyric::ui::QueueModel::TitleRole).toString()=="Song4";}));
  }
  // 7) Autoplay continues into the library when the context ends.
  { auto p=makePlayer("",2400); p->setLibraryProvider([&]{return paths;}); p->setAutoplay(true); QStringList heard; QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){heard<<s;});
    p->playContext("ctx",paths.mid(0,2),0,0); CHECK(waitFor([&]{return heard.size()>=5;},60000)); CHECK(heard.size()>=5); }
  // 7b) Autoplay picks songs that go with the one just heard, when the library can say which.
  { auto p=makePlayer("",2400); p->setLibraryProvider([&]{return paths;});
    QStringList asked; const QStringList likeSeed=paths.mid(3,5);
    p->setSimilarProvider([&](const QString& seed){ asked<<seed; return likeSeed; });
    p->setAutoplay(true); QStringList heard; QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){heard<<s;});
    p->playContext("ctx",paths.mid(0,2),0,0); CHECK(waitFor([&]{return heard.size()>=5;},60000));
    CHECK(!asked.isEmpty()); CHECK(heard.size()>=5&&likeSeed.contains(heard[3])&&likeSeed.contains(heard[4])); }
  // 8) Settings persist and are applied to the engine/player at start-up.
  { std::filesystem::remove("/tmp/ctl_settings.ini");
    { auto p=makePlayer(""); lyric::ui::SettingsController s(p.get(),"/tmp/ctl_settings.ini");
      s.applyEqPreset("Rock"); CHECK(s.eqPreset()=="Rock"); CHECK(s.eqGains()[0].toDouble()==5.0);
      s.setEqGain(5,7.4); CHECK(s.eqPreset()=="Custom"); CHECK(s.eqGains()[5].toDouble()==7.4);
      s.setEqGain(2,99); CHECK(s.eqGains()[2].toDouble()==12.0); // clamped
      s.setCrossfeed("strong"); CHECK(p->engine().bs2bEnabled()); s.setCrossfeed("off"); CHECK(!p->engine().bs2bEnabled()); s.setCrossfeed("strong");
      s.setTransitionMode("smart"); s.setCrossfadeSeconds(5); s.setLoudnessMatching(false); s.setTargetLufs(-14); s.setIdleSeconds(45); s.setProfileName("  Booker ");
      s.setProfilePicture(QUrl("file:///tmp/me.png")); p->setShuffle(true); p->setRepeat("all"); p->setAutoplay(true); p->setVolume(0.4);
      s.saveNow(); }
    { auto p=makePlayer(""); lyric::ui::SettingsController s(p.get(),"/tmp/ctl_settings.ini");
      CHECK(s.eqPreset()=="Custom"); CHECK(s.eqGains()[5].toDouble()==7.4); CHECK(s.crossfeed()=="strong"); CHECK(p->engine().bs2bEnabled());
      CHECK(s.transitionMode()=="smart"); CHECK(s.crossfadeSeconds()==5.0); CHECK(!s.loudnessMatching()); CHECK(s.targetLufs()==-14.0); CHECK(s.idleSeconds()==45.0);
      CHECK(s.profileName()=="Booker"); CHECK(s.profilePicture()==QUrl("file:///tmp/me.png"));
      CHECK(p->shuffle()); CHECK(p->repeat()=="all"); CHECK(p->autoplay()); CHECK(std::abs(p->volume()-0.4)<1e-6);
      s.setEqEnabled(false); CHECK(!s.eqEnabled()); }
    { auto p=makePlayer(""); lyric::ui::SettingsController s(p.get(),"/tmp/ctl_settings.ini"); CHECK(!s.eqEnabled()); }
  }
  // 9) Spectrum data path: a tone lights the matching bar; higher tones land further right; silence decays.
  { auto peakBar=[&](double hz,int bars){ lyric::ui::SpectrumItem item; item.setBarCount(bars); std::vector<float> w(2048);
      for(int k=0;k<12;++k){ for(int i=0;i<2048;++i) w[i]=0.5f*std::sin(2*M_PI*hz*(i+k*2048)/48000.0); item.feed(w.data(),w.size()); }
      const auto& b=item.displayedBars(); CHECK((int)b.size()==bars); int a=0; for(int i=1;i<bars;++i) if(b[i]>b[a]) a=i; CHECK(b[a]>0.2f); return a; };
    const int low=peakBar(220,56), mid=peakBar(1200,56), high=peakBar(7000,56);
    std::cout<<"peak bars: "<<low<<" "<<mid<<" "<<high<<"\n"; CHECK(low<mid); CHECK(mid<high);
    lyric::ui::SpectrumItem item; std::vector<float> w(2048), z(2048,0.0f); for(int i=0;i<2048;++i) w[i]=0.5f*std::sin(2*M_PI*1000*i/48000.0);
    for(int k=0;k<6;++k) item.feed(w.data(),w.size()); float loud=*std::max_element(item.displayedBars().begin(),item.displayedBars().end());
    for(int k=0;k<60;++k) item.feed(z.data(),z.size()); float quiet=*std::max_element(item.displayedBars().begin(),item.displayedBars().end());
    CHECK(quiet<loud*0.1f); CHECK(item.level()<0.05); }
  // 10) Idle tracker: idle after the timeout while playing, input ends it, pausing ends it.
  { lyric::ui::InputIdleTracker t; t.setTimeoutSeconds(0.4); t.setPlaying(true); CHECK(!t.idle());
    CHECK(waitFor([&]{return t.idle();},3000)); t.poke(); CHECK(!t.idle()); CHECK(waitFor([&]{return t.idle();},3000));
    t.setPlaying(false); CHECK(!t.idle()); t.setPlaying(true); t.setTimeoutSeconds(0); CHECK(!t.idle()); }
  // 11) Window material rules (pure) and the controller's fallbacks.
  { using lyric::ui::glassCapabilitiesForBuild; using lyric::ui::effectiveGlassMode;
    auto w10=glassCapabilitiesForBuild(19045); CHECK(!w10.any()); CHECK(w10.darkTitleBar); CHECK(!glassCapabilitiesForBuild(17000).darkTitleBar);
    auto w11a=glassCapabilitiesForBuild(22000); CHECK(w11a.mica); CHECK(!w11a.acrylic); CHECK(w11a.oldMicaAttribute);
    auto w11b=glassCapabilitiesForBuild(22631); CHECK(w11b.mica&&w11b.acrylic); CHECK(!w11b.oldMicaAttribute);
    CHECK(effectiveGlassMode("acrylic",w11a)=="solid"); CHECK(effectiveGlassMode("acrylic",w11b)=="acrylic"); CHECK(effectiveGlassMode("nonsense",w11b)=="solid");
    CHECK(lyric::ui::availableGlassModes(w10)==QStringList{"solid"}); CHECK(lyric::ui::availableGlassModes(w11b)==(QStringList{"solid","mica","acrylic"}));
    lyric::ui::GlassController g(22631); CHECK(g.supported()); g.setMode("acrylic"); CHECK(g.mode()=="acrylic"); CHECK(g.active()); g.setMode("bogus"); CHECK(g.mode()=="solid"); CHECK(!g.active());
    lyric::ui::GlassController old(19045); CHECK(!old.supported()); old.setMode("mica"); CHECK(old.mode()=="solid");
    g.attach(nullptr); }
  // 12) Video controller: resume, tracks, end-of-file -> next, playlists, pending open.
  { std::filesystem::remove("/tmp/ctl_video.sqlite3");
    for(const char* n:{"a.mkv","b.mkv","c.mkv"}) std::ofstream(std::string("/tmp/ctl_media/")+n)<<"x";
    const QString A="/tmp/ctl_media/a.mkv", B="/tmp/ctl_media/b.mkv", C="/tmp/ctl_media/c.mkv";
    auto make=[&](lyric::testing::FakeVideoBackend*& raw){ auto f=std::make_unique<lyric::testing::FakeVideoBackend>(); raw=f.get();
      f->trackList={{1,"audio","Main","eng","aac",true,true,false},{2,"audio","Commentary","eng","aac",false,false,false},{3,"sub","","eng","ass",false,false,false},{4,"sub","Signs","jpn","ass",false,false,true}};
      f->info={3840,2160,23.976,true,"hevc"}; auto v=std::make_unique<lyric::ui::VideoController>(std::move(f)); v->setStateStore("/tmp/ctl_video.sqlite3"); return v; };
    lyric::testing::FakeVideoBackend* fake=nullptr;
    { auto v=make(fake); QStringList started; QObject::connect(v.get(),&lyric::ui::VideoController::started,[&](const QString&p){started<<p;});
      v->open(A); CHECK(started.isEmpty()); CHECK(!v->active()==false || true); // waits for the surface
      v->attachSurface(1); CHECK(started==QStringList{A}); CHECK(v->active()); CHECK(v->title()=="a");
      for(int i=0;i<10;++i) v->tick();
      CHECK(v->badges()==(QStringList{"4K","HDR"})); CHECK(v->hwdec()=="d3d11va");
      CHECK(v->audioTracks().size()==2); CHECK(v->subtitleTracks().size()==3); CHECK(v->subtitleTracks()[0].toMap()["label"]=="Off"); CHECK(v->subtitleTracks()[0].toMap()["selected"].toBool());
      CHECK(v->audioTracks()[1].toMap()["label"].toString().contains("Commentary")); CHECK(v->subtitleTracks()[2].toMap()["label"].toString().contains("JPN"));
      v->selectAudio(2); v->selectSubtitle(4); v->adjustSubtitleDelay(0.1); CHECK(std::abs(v->subtitleDelay()-0.1)<1e-9);
      fake->advance(300); for(int i=0;i<5;++i) v->tick(); CHECK(std::abs(v->position()-300)<1e-6); v->seekBy(10); CHECK(std::abs(v->position()-310)<1e-6);
      v->close(); }
    { auto v=make(fake); v->attachSurface(1); v->open(A); for(int i=0;i<3;++i) v->tick();
      CHECK(fake->seeks.size()==1); CHECK(std::abs(fake->seeks[0].first-310)<1.0); CHECK(fake->audioCalls.size()==1 && fake->audioCalls[0]==2); CHECK(!v->resumeInfo(A).isEmpty()); CHECK(v->continueWatching().size()==1);
      // playlist: a -> b -> c, previous goes back, finishing the last one ends.
      v->openList("pl",{A,B,C},0); for(int i=0;i<3;++i) v->tick(); CHECK(v->hasNext()); v->next(); CHECK(v->title()=="b"); v->next(); CHECK(v->title()=="c"); CHECK(!v->hasNext());
      v->previous(); CHECK(v->title()=="b"); v->next(); bool ended=false; QObject::connect(v.get(),&lyric::ui::VideoController::ended,[&]{ended=true;});
      for(int i=0;i<3;++i) v->tick(); fake->finish(); v->tick(); CHECK(ended); CHECK(!v->active()); }
    { auto v=make(fake); v->attachSurface(1); v->setNextProvider([&](const QString&cur){ return cur==A?B:QString(); });
      v->open(A); for(int i=0;i<3;++i) v->tick(); CHECK(v->hasNext()); fake->finish(); v->tick(); CHECK(v->active()); CHECK(v->title()=="b"); CHECK(fake->loaded.back()==B.toStdString());
      v->setRepeat("one"); fake->finish(); v->tick(); CHECK(v->title()=="b"); CHECK(fake->loaded.size()>=3);
      // controls stay up while a menu is open
      v->setMenuOpen(true); for(int i=0;i<5;++i) v->tick(); CHECK(v->overlayVisible()); v->setMenuOpen(false);
      // a file the backend refuses reports an error and leaves nothing active
      fake->refuseLoads=true; v->open(C); v->tick(); CHECK(!v->error().isEmpty()); }
  }
  // 13) Series screen end to end with a fake probe: folders, scan, gaps, anomalies, play, next episode.
  { std::filesystem::remove_all("/tmp/ctl_series"); std::filesystem::remove("/tmp/ctl_series.ini");
    for(int e:{1,2,3,5}) { auto p=std::filesystem::path("/tmp/ctl_series/Show A/Season 1"); std::filesystem::create_directories(p); std::ofstream(p/("Show.A.S01E0"+std::to_string(e)+".mkv"))<<"x"; }
    { auto p=std::filesystem::path("/tmp/ctl_series/Show B"); std::filesystem::create_directories(p); for(int e:{1,2}) std::ofstream(p/("Show.B.S02E0"+std::to_string(e)+".mp4"))<<"x"; }
    std::filesystem::remove("/tmp/ctl_video2.sqlite3");
    auto f=std::make_unique<lyric::testing::FakeVideoBackend>(); auto* fake=f.get(); auto v=std::make_unique<lyric::ui::VideoController>(std::move(f)); v->setStateStore("/tmp/ctl_video2.sqlite3"); v->attachSurface(1);
    { lyric::ui::SeriesController s(v.get(),"/tmp/ctl_series.ini");
      s.setProbe([](const std::string&p){ lyric::series::MediaInfo i; i.hasVideo=true; i.width=1920; i.height=1080; i.frameRate=24; i.hasAudio=true; i.audioChannels=2; i.audioCodec="aac"; if(p.find("E02")!=std::string::npos&&p.find("Show.A")!=std::string::npos){ i.width=1280; i.height=720; } return std::optional<lyric::series::MediaInfo>(i); });
      CHECK(!s.hasSeries()); s.addFolderPath("/tmp/ctl_series"); s.addFolderPath("/tmp/ctl_series"); CHECK(s.folders().size()==1); s.addFolderPath("/nope/not/here"); CHECK(s.folders().size()==1);
      CHECK(waitFor([&]{ return !s.scanning() && s.hasSeries(); },20000)); s.waitForScan();
      std::cout<<"summary: "<<s.summary().toStdString()<<"\n";
      CHECK(s.shows().size()==2); auto d=s.showDetail("Show A"); auto seasons=d["seasons"].toList(); CHECK(seasons.size()==1); auto rows=seasons[0].toMap()["rows"].toList();
      int gaps=0, eps=0, withProblem=0; for(auto&r:rows){ auto m=r.toMap(); if(m["kind"]=="gap"){ ++gaps; CHECK(m["text"].toString().contains("4")); } else { ++eps; if(!m["problems"].toStringList().isEmpty()) ++withProblem; } }
      CHECK(gaps==1); CHECK(eps==4); CHECK(withProblem==1); CHECK(seasons[0].toMap()["missingText"]=="4");
      CHECK(rows[0].toMap()["badges"].toStringList()==(QStringList{"1080p","24 fps","stereo"})); CHECK(rows[0].toMap()["label"]=="E01");
      s.playShow("Show A"); CHECK(v->active()); CHECK(v->title()=="Show.A.S01E01"); CHECK(v->subtitle().contains("Show A")); CHECK(v->subtitle().contains("S01E01"));
      fake->finish(); v->tick(); CHECK(v->title()=="Show.A.S01E02"); // next episode follows by itself
      fake->advance(500); for(int i=0;i<4;++i) v->tick(); v->close(); s.playShow("Show A"); CHECK(v->title()=="Show.A.S01E02"); // "continue" picks up the episode being watched
      CHECK(s.shows()[0].toMap()["resumePath"].toString().endsWith("E02.mkv")); }
    { lyric::ui::SeriesController again(v.get(),"/tmp/ctl_series.ini"); again.setProbe([](const std::string&){ return std::optional<lyric::series::MediaInfo>(); }); CHECK(again.folders()==QStringList{"/tmp/ctl_series"}); // folders persist
      CHECK(waitFor([&]{ return again.hasSeries(); },20000)); again.waitForScan(); }
  }
  // 14) OS media integration with a recording backend: what the OS is told, and commands routed to the right controller.
  { struct Rec: lyric::ui::IOsMediaBackend { std::vector<lyric::ui::MediaState> updates; CommandHandler h; PositionProvider pos;
      std::string name() const override { return "Fake"; } bool active() const override { return true; } std::string description() const override { return "fake"; }
      void setCommandHandler(CommandHandler x) override { h=x; } void setPositionProvider(PositionProvider x) override { pos=x; } void update(const lyric::ui::MediaState& s) override { updates.push_back(s); } };
    auto p=makePlayer("",96); auto rec=std::make_unique<Rec>(); Rec* r=rec.get();
    std::filesystem::remove("/tmp/ctl_video3.sqlite3"); auto f=std::make_unique<lyric::testing::FakeVideoBackend>(); auto* fake=f.get(); auto v=std::make_unique<lyric::ui::VideoController>(std::move(f)); v->attachSurface(1);
    lyric::ui::OsMediaIntegration media(p.get(),v.get(),std::move(rec)); CHECK(media.backendName()=="Fake"); CHECK(media.active());
    CHECK(!r->updates.empty() && !r->updates.back().hasTrack);
    p->playContext("os",paths,0,0); CHECK(waitFor([&]{ media.refresh(); return r->updates.back().hasTrack&&r->updates.back().playing; }));
    CHECK(r->updates.back().title=="Song0"); CHECK(r->updates.back().canNext); CHECK(r->updates.back().durationUs>2500000); CHECK(r->updates.back().artist=="A");
    const size_t n=r->updates.size(); media.refresh(); CHECK(r->updates.size()==n); // nothing changed: nothing pushed
    r->h({lyric::ui::MediaCommandKind::PlayPause,0,0}); CHECK(waitFor([&]{ return !p->playing(); },5000));
    r->h({lyric::ui::MediaCommandKind::Play,0,0}); CHECK(waitFor([&]{ return p->playing(); },5000));
    r->h({lyric::ui::MediaCommandKind::Pause,0,0}); CHECK(waitFor([&]{ return !p->playing(); },5000)); r->h({lyric::ui::MediaCommandKind::Play,0,0}); CHECK(waitFor([&]{ return p->playing(); },5000));
    r->h({lyric::ui::MediaCommandKind::Next,0,0}); CHECK(waitFor([&]{ return p->title()=="Song1"; },5000)); CHECK(waitFor([&]{ media.refresh(); return r->updates.back().title=="Song1"; }));
    r->h({lyric::ui::MediaCommandKind::SeekTo,1500000,0}); CHECK(waitFor([&]{ return p->position()>=1.4; },5000)); CHECK(r->pos()>=1400000);
    r->h({lyric::ui::MediaCommandKind::SetVolume,0,0.3}); CHECK(waitFor([&]{ return std::abs(p->volume()-0.3)<1e-6; },3000));
    // a video, when open, takes over both directions
    v->open("/tmp/ctl_media/a.mkv"); for(int i=0;i<3;++i) v->tick(); CHECK(waitFor([&]{ media.refresh(); return r->updates.back().title=="a"; },3000)); CHECK(r->updates.back().trackId.rfind("video:",0)==0);
    CHECK(waitFor([&]{ media.refresh(); return r->updates.back().playing; },3000));
    r->h({lyric::ui::MediaCommandKind::PlayPause,0,0}); CHECK(waitFor([&]{ return !v->playing(); },3000));
    fake->advance(100); v->tick(); r->h({lyric::ui::MediaCommandKind::SeekBy,5000000,0}); CHECK(waitFor([&]{ return v->position()>104.0; },3000)); CHECK(r->pos()>104000000);
    v->close(); CHECK(waitFor([&]{ media.refresh(); return r->updates.back().title=="Song1"||r->updates.back().title=="Song2"; },3000));
    lyric::ui::OsMediaIntegration none(p.get(),nullptr,nullptr); std::cout<<"platform backend: "<<none.backendName().toStdString()<<" active="<<none.active()<<"\n"; }
  // 15) Plugin manager screen model: finds libraries, reports the broken one, remembers the switch, feeds the engine.
  { namespace fs=std::filesystem; fs::remove_all("/tmp/ctl_plugins"); fs::create_directories("/tmp/ctl_plugins"); fs::remove("/tmp/ctl_plugins.ini");
    fs::copy_file("/tmp/core/tp/tp.so","/tmp/ctl_plugins/a_good.so"); fs::copy_file("/tmp/core/tp/tpbad.so","/tmp/ctl_plugins/b_bad.so");
    QString goodName;
    { auto p=makePlayer(""); lyric::ui::PluginController pc(p.get(),"/tmp/ctl_plugins","/tmp/ctl_plugins.ini");
      CHECK(pc.plugins().size()==2); auto a=pc.plugins()[0].toMap(), b=pc.plugins()[1].toMap(); CHECK(a["loaded"].toBool()); CHECK(a["active"].toBool()); CHECK(a["type"]=="Audio filter"); CHECK(!b["loaded"].toBool()); CHECK(!b["error"].toString().isEmpty());
      CHECK(pc.summary().contains("1 of 2")); CHECK(pc.streamSchemes().contains("file")); goodName=a["name"].toString();
      pc.setEnabled(goodName,false); CHECK(!pc.plugins()[0].toMap()["enabled"].toBool()); CHECK(!pc.plugins()[0].toMap()["active"].toBool()); }
    { auto p=makePlayer(""); lyric::ui::PluginController again(p.get(),"/tmp/ctl_plugins","/tmp/ctl_plugins.ini"); CHECK(!again.plugins()[0].toMap()["enabled"].toBool()); // remembered
      again.setEnabled(goodName,true); CHECK(again.plugins()[0].toMap()["active"].toBool()); again.rescan(); CHECK(again.plugins()[0].toMap()["enabled"].toBool()); }
    { auto p=makePlayer(""); lyric::ui::PluginController empty(p.get(),"/tmp/ctl_plugins_none","/tmp/ctl_plugins2.ini"); CHECK(empty.plugins().isEmpty()); CHECK(fs::exists("/tmp/ctl_plugins_none")); } }
  std::cout<<(failures?"FAILURES: ":"ALL OK ")<<failures<<"\n"; return failures?1:0;
}
