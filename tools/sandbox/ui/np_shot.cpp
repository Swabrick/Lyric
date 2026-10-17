#include "media.hpp"
#include "PlayerController.hpp"
#include "CoverImageProvider.hpp"
#include "support/RecordingSink.hpp"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <iostream>
int main(int argc,char**argv){
  qputenv("QT_QPA_PLATFORM","offscreen"); qputenv("QT_QUICK_BACKEND","software");
  QGuiApplication app(argc,argv);
  const QString out=argc>1?argv[1]:"/tmp/np.png"; const int w=argc>2?atoi(argv[2]):1217,h=argc>3?atoi(argv[3]):694; const int waitMs=argc>4?atoi(argv[4]):4500;
  auto files=makeAlbum("/tmp/np_media");
  auto sink=std::make_unique<lyric::testing::RecordingSink>(96);  // 48 kHz stereo, real time
  auto engine=std::make_unique<lyric::core::AudioEngine>(std::move(sink));
  lyric::ui::PlayerController player(std::move(engine));
  QQmlApplicationEngine qml;
  qml.addImageProvider("cover",new lyric::ui::CoverImageProvider);
  qml.setInitialProperties({{"player",QVariant::fromValue(&player)}});
  qml.load(QUrl("qrc:/qt/qml/Lyric/UI/Main.qml"));
  if(qml.rootObjects().isEmpty()){std::cerr<<"LOAD FAILED\n";return 2;}
  auto* win=qobject_cast<QQuickWindow*>(qml.rootObjects().first()); win->setMinimumSize(QSize(100,100)); win->resize(w,h);
  QList<QUrl> urls; for(auto&f:files) urls<<QUrl::fromLocalFile(QString::fromStdString(f));
  player.playFiles(urls);
  QTimer::singleShot(waitMs,[&]{ QImage img=win->grabWindow(); img.save(out);
    std::cout<<"saved "<<out.toStdString()<<" title='"<<player.title().toStdString()<<"' pos="<<player.position()<<" lyricIndex="<<player.lyricIndex()<<" queue="<<player.queue()->rowCount()<<" bpm="<<player.bpm()<<" key='"<<player.keyName().toStdString()<<"' energy="<<player.energy()<<" analysis="<<player.analysisState().toStdString()<<" palette="<<player.palette().size()<<"\n";
    app.quit();});
  return app.exec();
}
