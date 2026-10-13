// Lyric application entry point.
//
// Starts Qt Quick and loads the "Lyric.UI" QML module (src/ui). The engine
// libraries (lyric_core, lyric_video, ...) contain no Qt code; screens reach
// them through the QObject adapters in src/ui (PlayerController and friends),
// which this file creates and hands to the QML.

#include "CoverImageProvider.hpp"
#include "PlayerController.hpp"

#include <QByteArray>
#include <QDir>
#include <QGuiApplication>
#include <QList>
#include <QQmlApplicationEngine>
#include <QUrl>
#include <QVariant>

namespace {

// The runtime-DLL copy step puts Qt's DLLs next to lyric.exe, but Qt also
// needs its QML modules and platform plugin from its install tree. CMake
// tells us where that is; point Qt at it unless the environment already does.
void pointQtAtItsInstallTree() {
#ifdef LYRIC_QT_QML_DIR
    if (qEnvironmentVariableIsEmpty("QML2_IMPORT_PATH") && QDir(QStringLiteral(LYRIC_QT_QML_DIR)).exists()) {
        qputenv("QML2_IMPORT_PATH", QByteArrayLiteral(LYRIC_QT_QML_DIR));
    }
#endif
#ifdef LYRIC_QT_PLUGIN_DIR
    if (qEnvironmentVariableIsEmpty("QT_PLUGIN_PATH") && QDir(QStringLiteral(LYRIC_QT_PLUGIN_DIR)).exists()) {
        qputenv("QT_PLUGIN_PATH", QByteArrayLiteral(LYRIC_QT_PLUGIN_DIR));
    }
#endif
}

} // namespace

int main(int argc, char* argv[]) {
    pointQtAtItsInstallTree();

    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("Lyric"));
    QGuiApplication::setOrganizationName(QStringLiteral("Lyric"));

    // Declared before the QML engine so it outlives every QML object using it.
    lyric::ui::PlayerController player;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("cover"), new lyric::ui::CoverImageProvider);  // engine owns it
    engine.setInitialProperties({{QStringLiteral("player"), QVariant::fromValue(&player)}});

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [](const QUrl&) { QCoreApplication::exit(-1); }, Qt::QueuedConnection);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Lyric/UI/Main.qml")));

    // `lyric.exe song.mp3 "D:\Music\Album"` plays what it is given.
    // (Temporary entry point until the library screen can add music.)
    QList<QUrl> files;
    const QStringList args = QGuiApplication::arguments();
    for (qsizetype i = 1; i < args.size(); ++i) {
        files << QUrl::fromLocalFile(args[i]);
    }
    if (!files.isEmpty()) {
        player.playFiles(files);
    }

    return app.exec();
}
