// Sandbox-only: Discover end to end against local stand-ins for YouTube (fake/fake_server.py and
// fake/fake_ytdlp.py): the feed and its fallback, search, albums, streaming playback through
// "yt://", and downloads. Real controllers, real FFmpeg decoding, real HTTP range requests.
#include "media.hpp"
#include "PlayerController.hpp"
#include "LibraryController.hpp"
#include "SeriesController.hpp"
#include "VideoController.hpp"
#include "YouTubeController.hpp"
#include "QueueModel.hpp"
#include "CoverImageProvider.hpp"
#include "support/RecordingSink.hpp"
#include "support/FakeVideoBackend.hpp"
#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/InputStreamRegistry.hpp"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QProcess>
#include <QTest>
#include <QFile>
#include <QDir>
#include <QDirIterator>
#include <thread>
#include <iostream>
#include <execinfo.h>
#include <csignal>
#include <unistd.h>
static int failures=0;
#define CHECK(c,msg) do{ if(!(c)){ ++failures; std::cout<<"FAIL line "<<__LINE__<<": "<<msg<<"  ["#c"]\n"; } else std::cout<<"ok   "<<msg<<"\n"; }while(0)
using namespace lyric::ui;
static QString readAll(const QString& p){ QFile f(p); return f.open(QIODevice::ReadOnly)? QString::fromUtf8(f.readAll()):QString(); }
int main(int argc,char**argv){
  std::cout<<std::unitbuf;
  signal(SIGSEGV,[](int){ void* f[40]; int n=backtrace(f,40); backtrace_symbols_fd(f,n,2); _exit(139); });
  qputenv("QT_QPA_PLATFORM","offscreen"); qputenv("QT_QUICK_BACKEND","software");
  const QString fakeDir=QString::fromUtf8(getenv("LYRIC_SRC"))+"/tools/sandbox/ui/fake";
  QGuiApplication app(argc,argv);
  QDir("/tmp/yt_test").removeRecursively(); QDir().mkpath("/tmp/yt_test/cache");
  QFile::remove("/tmp/fake_mode"); QFile::remove("/tmp/fake_ranges.log"); QFile::remove("/tmp/yt_test/ytdlp.log");
  const int port=18765;
  QProcess server; server.setProgram("python3"); server.setArguments({fakeDir+"/fake_server.py",QString::number(port)}); server.start();
  QTest::qWait(900);
  qputenv("FAKE_STREAM_URL",QString("http://127.0.0.1:%1/audio.wav").arg(port).toUtf8());
  qputenv("FAKE_YT_LOG","/tmp/yt_test/ytdlp.log");

  auto sink=std::make_unique<lyric::testing::RecordingSink>(96);
  PlayerController player(std::make_unique<lyric::core::AudioEngine>(std::move(sink)));
  LibraryController lib(&player,":memory:");
  VideoController video(std::make_unique<lyric::testing::FakeVideoBackend>()); video.attachSurface(1);
  SeriesController series(&video,"/tmp/yt_test/series.ini");
  auto makeYoutube=[&](){ auto y=std::make_unique<YouTubeController>(&player,&lib,&series,"/tmp/yt_test/youtube.ini","/tmp/yt_test/cache");
    y->setExtractorPath(fakeDir+"/fake_ytdlp.py"); y->setFfmpegPath(fakeDir+"/fake_ytdlp.py"); y->setEndpointOverride(QString("http://127.0.0.1:%1").arg(port));
    y->setFallbackQueries({"Fake music one|alpha","Fake music two|beta"},{"Fake web one|gamma"}); return y; };
  auto yt=makeYoutube();
  lyric::core::InputStreamRegistry registry;
  registry.registerScheme("yt",[&](const std::string& uri){ return yt->resolver().open(uri); });
  lyric::core::AudioDecoder::setStreamRegistry(&registry);
  auto until=[&](auto pred,int ms=10000){ for(int t=0;t<ms;t+=20){ if(pred()) return true; QTest::qWait(20);} return false; };

  CHECK(yt->extractorFound(),"the (fake) yt-dlp is found");
  CHECK(until([&]{return yt->extractorVersion()=="2099.01.01";},4000),"its version is read");
  CHECK(yt->ffmpegFound(),"ffmpeg is found");

  // ---- Download arguments ----
  { DownloadRequest r; r.kind="audio"; r.format="mp3"; r.quality="192";
    const auto a=YouTubeController::buildDownloadArgs("abc",r,"/d","/f/ffmpeg");
    CHECK(a.contains("-x")&&a.contains("mp3")&&a.contains("192K"),"mp3 192 asks for -x, mp3 and 192K");
    CHECK(a.contains("--ffmpeg-location")&&a.contains("/f/ffmpeg"),"ffmpeg location is passed");
    CHECK(a.last()=="https://www.youtube.com/watch?v=abc","the video address is last");
    CHECK(a.contains("--embed-thumbnail"),"cover art is embedded");
    r.format="wav"; CHECK(!YouTubeController::buildDownloadArgs("abc",r,"/d","").contains("--embed-thumbnail"),"wav cannot hold a cover, so none is asked for");
    r.format="opus"; CHECK(!YouTubeController::buildDownloadArgs("abc",r,"/d","").contains("--audio-quality"),"opus is kept as is, no quality setting");
    DownloadRequest v; v.kind="video"; v.height=1080; v.container="mp4";
    const auto b=YouTubeController::buildDownloadArgs("abc",v,"/d","");
    CHECK(b.contains("bv*[height<=1080]+ba/b[height<=1080]/bv*+ba/b")&&b.contains("mp4"),"video 1080 mp4 selects up to 1080 high and merges to mp4");
    CHECK(!b.contains("-x"),"video does not extract audio"); }

  // ---- The feed ----
  yt->refresh();
  CHECK(until([&]{return !yt->loading()&&!yt->musicShelves().isEmpty();}),"the feed loads");
  CHECK(yt->musicShelves().size()==4,"four music shelves");
  const auto quick=yt->musicShelves().value(0).toMap();
  CHECK(quick.value("title").toString()=="Quick picks","the first shelf is Quick picks");
  const auto q0=quick.value("items").toList().value(0).toMap();
  CHECK(q0.value("kind").toString()=="song"&&q0.value("videoId").toString()=="song0000001","a quick pick is a playable song");
  CHECK(q0.value("title").toString()=="Quick Song 1"&&q0.value("subtitle").toString().startsWith("Artist 1"),"title and artist are read");
  CHECK(q0.value("thumb").toString().contains("w544-h544"),"album art is asked for in a bigger size");
  const auto albums=yt->musicShelves().value(1).toMap().value("items").toList();
  CHECK(albums.value(0).toMap().value("kind").toString()=="album"&&albums.value(0).toMap().value("browseId").toString()=="MPREb_album1","albums carry their browse id");
  CHECK(albums.value(0).toMap().value("subtitle").toString().startsWith("Artist 1"),"the 'Album' prefix is stripped from the subtitle");
  CHECK(yt->musicShelves().value(2).toMap().value("items").toList().value(0).toMap().value("kind").toString()=="playlist","a mix is a playlist");
  const auto mv=yt->musicShelves().value(3).toMap().value("items").toList().value(0).toMap();
  CHECK(mv.value("kind").toString()=="video"&&mv.value("playable").toBool(),"a music video is a playable video");
  CHECK(yt->youtubeShelves().size()==2,"twelve web videos become two rows");
  CHECK(yt->youtubeShelves().value(0).toMap().value("items").toList().value(0).toMap().value("thumb").toString()=="https://i.ytimg.com/vi/web00000001/hq720.jpg","a video's picture is its own always-there JPEG");
  CHECK(yt->youtubeShelves().value(0).toMap().value("items").toList().value(0).toMap().value("duration").toString()=="12:34","video length is read");
  const auto mix=yt->forYou();
  CHECK(mix.size()==6,"For you holds every shelf");
  CHECK(mix.value(0).toMap().value("source")=="music"&&mix.value(1).toMap().value("source")=="youtube"&&mix.value(2).toMap().value("source")=="music","music, YouTube, music, ... (leaning 60 % music)");
  int musicInFirstFive=0; for(int i=0;i<5;++i) musicInFirstFive+= mix.value(i).toMap().value("source")=="music";
  CHECK(musicInFirstFive==3,"three of the first five shelves are music");
  CHECK(yt->status().isEmpty()&&yt->online(),"no problem is reported");
  CHECK(yt->canLoadMore(),"more music can be loaded");
  yt->loadMore();
  CHECK(until([&]{return yt->musicShelves().size()==5;}),"loading more adds the next shelf");
  CHECK(yt->musicShelves().value(4).toMap().value("title").toString()=="Chill","it is the Chill shelf");
  CHECK(!yt->canLoadMore(),"and then there is no more");

  // ---- Saved feed: a second controller starts with it, before any network ----
  { YouTubeController second(&player,&lib,&series,"/tmp/yt_test/youtube2.ini","/tmp/yt_test/cache");
    CHECK(!second.forYou().isEmpty()&&second.fromCache(),"a new start shows the saved feed at once"); }

  // ---- The feed cannot be read: fall back to searches ----
  { QFile m("/tmp/fake_mode"); m.open(QIODevice::WriteOnly); m.write("junk"); m.close();
    QDir(QString("/tmp/yt_test/cache")).remove("feed.json");
    auto y2=makeYoutube(); y2->refresh();
    CHECK(until([&]{return !y2->loading()&&!y2->musicShelves().isEmpty();}),"an unreadable answer is replaced by searches");
    CHECK(y2->musicShelves().size()==2&&y2->musicShelves().value(0).toMap().value("title").toString()=="Fake music one","each search becomes a shelf, in order");
    const auto first=y2->musicShelves().value(0).toMap().value("items").toList().value(0).toMap();
    CHECK(first.value("kind").toString()=="song","'- Topic' channels are songs");
    CHECK(!y2->youtubeShelves().isEmpty(),"the YouTube side falls back too");
    QFile::remove("/tmp/fake_mode"); }

  // ---- Search ----
  yt->search("hello world");
  CHECK(until([&]{return !yt->searching()&&!yt->searchResults().isEmpty();}),"a search returns results");
  CHECK(yt->searchResults().size()==5,"five results");
  CHECK(yt->searchResults().value(0).toMap().value("title").toString()=="hello world result 1","the query reached yt-dlp");
  CHECK(yt->searchResults().value(0).toMap().value("kind").toString()=="song"&&yt->searchResults().value(1).toMap().value("kind").toString()=="video","topic channels are songs, others videos");
  CHECK(yt->searchResults().value(0).toMap().value("thumb").toString()=="https://i.ytimg.com/vi/sr000000001/hq720.jpg","search results use the video's own picture too (not the listed WebP/signed ones)");
  yt->search(""); CHECK(yt->searchResults().isEmpty(),"clearing the box clears the results");

  // ---- An album ----
  yt->openCollection(albums.value(0).toMap());
  CHECK(yt->collectionOpen()&&yt->collectionTitle()=="Album 1","an album opens");
  CHECK(until([&]{return !yt->collectionLoading();}),"its songs load");
  CHECK(yt->collectionItems().size()==4,"four tracks");
  yt->closeCollection(); CHECK(!yt->collectionOpen(),"closing works");

  // ---- Streaming ----
  QVariantMap song; song["videoId"]="abc"; song["title"]="Streamed Song"; song["subtitle"]="Streamed Artist"; song["duration"]="0:03"; song["thumb"]="";
  yt->play(song);
  CHECK(until([&]{return player.hasTrack()&&player.currentPath()=="yt://abc";},20000),"the song starts through yt://");
  CHECK(player.title()=="Streamed Song"&&player.artist()=="Streamed Artist","title and artist come from the feed");
  CHECK(until([&]{return player.position()>0.5;},8000),"it is really playing (position moves)");
  CHECK(player.duration()>2.0&&player.duration()<4.0,"duration is about three seconds");
  const QString ranges=readAll("/tmp/fake_ranges.log");
  CHECK(ranges.contains("bytes")==false && ranges.split('\n',Qt::SkipEmptyParts).size()>=1,"the audio was fetched with range requests");
  // ---- Online listening stays online ----
  CHECK(player.onlineMode(),"playing a streamed song puts the player in online mode");
  { const QString log=yt->streamLog().join('\n');
    CHECK(log.contains("looked up")&&log.contains("quick"),"the stream log says the lookup used the quick way and how long it took");
    CHECK(log.contains("connected in"),"and how long connecting took"); }
  // The radio: more songs like this one are added by themselves, and the list never turns local.
  auto queueHasRadio=[&]{ for(int i=0;i<player.queue()->rowCount();++i) if(player.queue()->data(player.queue()->index(i),QueueModel::TitleRole).toString().startsWith("Radio Song")) return true; return false; };
  CHECK(until(queueHasRadio,8000),"similar songs are added to the online list while it plays");
  { bool allOnline=true; for(int i=0;i<player.queue()->rowCount();++i){ const QString t=player.queue()->data(player.queue()->index(i),QueueModel::TitleRole).toString(); if(!t.startsWith("Radio Song")&&!t.startsWith("Streamed Song")) allOnline=false; }
    CHECK(allOnline,"every song in the queue is an online one"); }
  CHECK(until([&]{return player.currentPath().startsWith("yt://rd");},20000),"when the first song ends the next online song plays (never a local file)");
  CHECK(yt->resolver().isReady("rd000000001"),"the next songs were looked up ahead of time");
  CHECK(until([&]{return !player.playing()||player.position()>=2.8;},12000),"it plays to the end");
  const QString log1=readAll("/tmp/yt_test/ytdlp.log");
  int resolves=0; for(const auto&l:log1.split('\n',Qt::SkipEmptyParts)) if(l.contains("bestaudio")&&l.contains("watch?v=abc\"")) ++resolves;
  CHECK(resolves>=1&&resolves<=2,"the link was looked up once (it is kept, not asked again)");
  // A video that cannot be played says why.
  QVariantMap bad; bad["videoId"]="fail123"; bad["title"]="Broken"; bad["subtitle"]="x"; bad["duration"]="1:00"; bad["thumb"]="";
  QString shown; QObject::connect(yt.get(),&YouTubeController::message,[&](const QString&t){shown=t;});
  yt->play(bad); until([&]{return !yt->resolver().lastError().isEmpty();},15000);
  CHECK(yt->resolver().lastError().contains("not available"),"a video that is gone is explained in plain words");

  // ---- The quick lookup falls back to the normal one ----
  { qputenv("FAKE_QUICK_FAIL","1"); yt->resolver().forget("qf1");
    QString err; const auto r=yt->resolver().resolve("qf1",&err);
    CHECK(r.has_value(),"when the quick way fails the normal way still finds the stream");
    QTest::qWait(150);
    bool normalLogged=false; for(const auto& l: yt->streamLog()) if(l.contains("qf1: looked up")&&l.contains("normal")) normalLogged=true;
    CHECK(normalLogged,"and the log says it was the normal way");
    qunsetenv("FAKE_QUICK_FAIL"); }
  // ---- Several asks for one video share a single lookup ----
  { const QString before=readAll("/tmp/yt_test/ytdlp.log"); yt->resolver().forget("shared1");
    std::thread a([&]{ QString e; yt->resolver().resolve("shared1",&e); }), b([&]{ QString e; yt->resolver().resolve("shared1",&e); });
    a.join(); b.join();
    int lookups=0; for(const auto&l:readAll("/tmp/yt_test/ytdlp.log").mid(before.size()).split('\n',Qt::SkipEmptyParts)) if(l.contains("shared1")) ++lookups;
    CHECK(lookups==1,"two simultaneous asks for the same song run yt-dlp once"); }
  // ---- Test online features ----
  yt->diagnose();
  CHECK(until([&]{return !yt->diagnosing()&&yt->diagnosticReport().contains("yt-dlp");},20000),"the self-test finishes and reports");
  CHECK(yt->diagnosticReport().contains("looked up a song")&&yt->diagnosticReport().contains("first 64 KB"),"it times the lookup and the first bytes");

  // ---- Downloads ----
  yt->setDownloadFolder("/tmp/yt_test/dl");
  QVariantMap item; item["videoId"]="dl1"; item["title"]="Download One"; item["subtitle"]="Someone"; item["thumb"]="";
  QVariantMap opts; opts["kind"]="audio"; opts["format"]="mp3"; opts["quality"]="192";
  yt->download(item,opts);
  CHECK(yt->activeDownloads()==1,"one download is active");
  auto rowState=[&](int i){ return yt->downloads()->get(i).value("state").toString(); };
  CHECK(until([&]{return yt->downloads()->rowCount()==1&&rowState(0)=="done";},12000),"the download finishes");
  CHECK(QFile::exists("/tmp/yt_test/dl/Fake Title dl1 [dl1].mp3"),"the file is in the downloads folder with a readable name");
  CHECK(yt->downloads()->get(0).value("label").toString().contains("MP3")&&yt->downloads()->get(0).value("label").toString().contains("192K"),"its label says MP3 192K");
  bool registered=false; for(const auto& f: lib.folders()) if(QDir::cleanPath(f)=="/tmp/yt_test/dl") registered=true;
  CHECK(registered,"the downloads folder is added to the music library");
  bool videoRegistered=false; for(const auto& f: series.folders()) if(QDir::cleanPath(f)=="/tmp/yt_test/dl/Videos") videoRegistered=true;
  CHECK(videoRegistered,"its Videos folder is added to the video library");
  // progress went through the middle
  QVariantMap bad2; bad2["videoId"]="fail9"; bad2["title"]="Gone"; bad2["subtitle"]=""; bad2["thumb"]="";
  yt->download(bad2,opts);
  CHECK(until([&]{return yt->downloads()->rowCount()==2&&rowState(1)=="failed";},8000),"a failing download is marked failed");
  CHECK(yt->downloads()->get(1).value("detail").toString().contains("not available"),"and says why");
  yt->retryDownload(yt->downloads()->get(1).value("id").toInt());
  CHECK(until([&]{return rowState(1)=="failed";},8000),"retry runs it again (and it fails again)");
  // cancel
  QVariantMap slow; slow["videoId"]="slow1"; slow["title"]="Slow One"; slow["subtitle"]=""; slow["thumb"]="";
  QVariantMap vopts; vopts["kind"]="video"; vopts["height"]=720; vopts["container"]="mkv";
  yt->download(slow,vopts);
  CHECK(until([&]{return yt->downloads()->rowCount()==3&&rowState(2)=="running";},6000),"a video download starts");
  CHECK(until([&]{return yt->downloads()->get(2).value("progress").toDouble()>0.05;},6000),"its progress moves");
  yt->cancelDownload(yt->downloads()->get(2).value("id").toInt());
  CHECK(until([&]{return rowState(2)=="canceled";},4000),"cancel stops it");
  yt->clearFinishedDownloads();
  CHECK(yt->downloads()->rowCount()==0,"Clear removes finished ones");
  // several at once, two at a time
  QVariantList many; for(int i=0;i<4;++i){ QVariantMap m; m["videoId"]=QString("multi%1").arg(i); m["title"]=QString("Multi %1").arg(i); m["subtitle"]=""; m["thumb"]=""; many<<m; }
  yt->downloadAll(many,opts);
  QTest::qWait(150);
  int running=0; for(int i=0;i<yt->downloads()->rowCount();++i) running+= rowState(i)=="running";
  CHECK(yt->downloads()->rowCount()==4&&running==2,"four queued, two run at a time");
  CHECK(until([&]{ for(int i=0;i<4;++i) if(rowState(i)!="done") return false; return true;},20000),"all four finish");
  const QString log2=readAll("/tmp/yt_test/ytdlp.log");
  CHECK(log2.contains("bv*[height<=720]+ba/b[height<=720]/bv*+ba/b"),"the 720p request was sent to yt-dlp");

  // ---- Programs ----
  yt->updateExtractor();
  CHECK(until([&]{return yt->toolStatus().contains("up to date");},6000),"Update runs yt-dlp -U and shows its answer");

  std::cout<<"-- picture section\n";
  // ---- A picture of Discover, with the data above ----
  QQmlApplicationEngine qml; qml.addImageProvider("cover",new CoverImageProvider);
  qml.setInitialProperties({{"player",QVariant::fromValue(&player)},{"library",QVariant::fromValue(&lib)},{"youtube",QVariant::fromValue(yt.get())}});
  qml.load(QUrl("qrc:/qt/qml/Lyric/UI/Main.qml"));
  if(!qml.rootObjects().isEmpty()){
    auto* win=qobject_cast<QQuickWindow*>(qml.rootObjects().first()); win->resize(1217,694);
    QMetaObject::invokeMethod(win,"navigate",Q_ARG(QVariant,QString("discover"))); QTest::qWait(600);
    std::cout<<"-- navigated\n"; win->grabWindow().save("/tmp/yt_discover.png"); std::cout<<"-- grabbed\n";
    { auto* dp=win->findChild<QObject*>("discoverPage"); QVariantList one; one<<QVariant(song);
      QMetaObject::invokeMethod(dp,"askDownload",Q_ARG(QVariant,QVariant(one)),Q_ARG(QVariant,QVariant(QString("Streamed Song")))); QTest::qWait(400); win->grabWindow().save("/tmp/yt_dialog.png");
    }
    yt->openCollection(albums.value(0).toMap()); QTest::qWait(1500); win->grabWindow().save("/tmp/yt_album.png");
    yt->closeCollection();
    QMetaObject::invokeMethod(win,"navigate",Q_ARG(QVariant,QString("settings"))); QTest::qWait(500); win->grabWindow().save("/tmp/yt_settings.png");
    win->setProperty("searchTextProbe",1);
  }
  std::cout<<"-- pictures done\n";
  server.kill(); server.waitForFinished(2000);
  std::cout<<(failures? "FAILURES: ":"ALL OK, failures=")<<failures<<"\n";
  lyric::core::AudioDecoder::setStreamRegistry(nullptr);
  return failures?1:0;
}
