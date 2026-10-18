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
    for(int c=0;c<2;++c) CHECK(QSet<QString>(heard.begin()+c*8,heard.begin()+c*8+8).size()==8);
    CHECK(p->state()!="finished");
  }
  // 4) Repeat one repeats the same song.
  { auto p=makePlayer(""); QStringList heard; QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){heard<<s;});
    p->playContext("ctx",paths,2,0); p->setRepeat("one"); CHECK(waitFor([&]{return heard.size()>=3;},60000));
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
    p->playQueueRow(3); CHECK(waitFor([&]{return p->title()==title(0)&&p->title()!="Song0";}));
  }
  // 6) Turning shuffle on/off mid-playlist keeps the current song and doesn't repeat it
  { for(auto*e:{"","-wal","-shm"}) std::filesystem::remove((deck+e).toStdString());
    auto p=makePlayer(deck,96); p->playContext("pl",paths,3,0); CHECK(waitFor([&]{return p->state()=="playing";}));
    p->setShuffle(true); CHECK(waitFor([&]{return p->queue()->rowCount()>=7;}));
    bool dup=false; for(int r=1;r<p->queue()->rowCount();++r) if(p->queue()->data(p->queue()->index(r),lyric::ui::QueueModel::TitleRole).toString()=="Song3") dup=true; CHECK(!dup);
    CHECK(!p->deckSummary().isEmpty()); std::cout<<"summary="<<p->deckSummary().toStdString()<<"\n";
    p->setShuffle(false); CHECK(waitFor([&]{return p->queue()->rowCount()>=2&&p->queue()->data(p->queue()->index(1),lyric::ui::QueueModel::TitleRole).toString()=="Song4";}));
  }
  // 7) Autoplay continues into the library when the context ends.
  { auto p=makePlayer("",2400); p->setLibraryProvider([&]{return paths;}); p->setAutoplay(true); QStringList heard; QObject::connect(p.get(),&PlayerController::trackStarted,[&](const QString&s){heard<<s;});
    p->playContext("ctx",paths.mid(0,2),0,0); CHECK(waitFor([&]{return heard.size()>=5;},60000)); CHECK(heard.size()>=5); }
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
  std::cout<<(failures?"FAILURES: ":"ALL OK ")<<failures<<"\n"; return failures?1:0;
}
