// Lyric application entry point.
//
// Starts Qt Quick and loads the "Lyric.UI" QML module (src/ui). The engine
// libraries (lyric_core, lyric_video, ...) contain no Qt code; screens reach
// them through the QObject adapters in src/ui (PlayerController and friends),
// which this file creates and hands to the QML.

#include "CoverImageProvider.hpp"
#include "LibraryController.hpp"
#include "PlayerController.hpp"
#include "SettingsController.hpp"
#include "SeriesController.hpp"
#include "VideoController.hpp"
#include "GlassController.hpp"
#include "OsMediaIntegration.hpp"
#include "PluginController.hpp"

#include <QByteArray>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QFileInfo>
#include <QList>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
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
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/qt/qml/Lyric/UI/lyric-icon.png")));
    QGuiApplication::setOrganizationName(QStringLiteral("Lyric"));

    // Declared before the QML engine so it outlives every QML object using it.
    lyric::ui::PlayerController player;

    // The library database lives in the user's app-data folder (created if needed).
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    // Shuffle decks live beside the library so "no repeats" survives restarts and crashes.
    player.setShuffleStore(QDir(dataDir).filePath(QStringLiteral("shuffle.sqlite3")));
    lyric::ui::LibraryController library(&player, QDir(dataDir).filePath(QStringLiteral("library.sqlite3")));

    // Created after the library: its constructor registers the library paths used by autoplay.
    lyric::ui::SettingsController settings(&player, QDir(dataDir).filePath(QStringLiteral("settings.ini")));

    // Video: the player, "continue watching" state, and the Series screen's data.
    lyric::ui::VideoController video;
    video.setStateStore(QDir(dataDir).filePath(QStringLiteral("video_state.sqlite3")));
    lyric::ui::SeriesController series(&video, QDir(dataDir).filePath(QStringLiteral("series.ini")));

    // Third-party plugins live in <app data>/plugins; the on/off choices are remembered by name.
    lyric::ui::PluginController plugins(&player, QDir(dataDir).filePath(QStringLiteral("plugins")), QDir(dataDir).filePath(QStringLiteral("plugins.ini")));

    // Module 6: media keys / MPRIS (reports which one is active in Settings).
    lyric::ui::OsMediaIntegration media(&player, &video, nullptr);

    // Window material (Mica / Acrylic where Windows 11 has them; solid otherwise).
    lyric::ui::GlassController glass;
    glass.setMode(settings.windowMaterial());
    QObject::connect(&settings, &lyric::ui::SettingsController::changed, &glass, [&] { glass.setMode(settings.windowMaterial()); });
    if (glass.supported()) {
        QQuickWindow::setDefaultAlphaBuffer(true);  // translucent pixels need an alpha channel
    }

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("cover"), new lyric::ui::CoverImageProvider);  // engine owns it
    engine.setInitialProperties({{QStringLiteral("player"), QVariant::fromValue(&player)},
                                 {QStringLiteral("library"), QVariant::fromValue(&library)},
                                 {QStringLiteral("settings"), QVariant::fromValue(&settings)},
                                 {QStringLiteral("video"), QVariant::fromValue(&video)},
                                 {QStringLiteral("series"), QVariant::fromValue(&series)},
                                 {QStringLiteral("glass"), QVariant::fromValue(&glass)},
                                 {QStringLiteral("media"), QVariant::fromValue(&media)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)}});

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [](const QUrl&) { QCoreApplication::exit(-1); }, Qt::QueuedConnection);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Lyric/UI/Main.qml")));
    if (!engine.rootObjects().isEmpty()) {
        if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
            glass.attach(window);  // dark title bar + backdrop, checked against the real Windows build
        }
    }

    // Command line:
    //   lyric.exe song.mp3 "D:\Music\Album"     plays what it is given
    //   lyric.exe --add "D:\Music"               adds a folder to the library
    QList<QUrl> files;
    QUrl videoFile;
    static const QStringList kVideoSuffixes{"mkv", "mp4", "m4v", "avi", "mov", "webm", "wmv", "flv", "ts", "mpg", "mpeg"};
    const QStringList args = QGuiApplication::arguments();
    for (qsizetype i = 1; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--add") && i + 1 < args.size()) {
            library.addFolder(QUrl::fromLocalFile(args[++i]));
        } else if (kVideoSuffixes.contains(QFileInfo(args[i]).suffix(), Qt::CaseInsensitive)) {
            videoFile = QUrl::fromLocalFile(args[i]);
        } else {
            files << QUrl::fromLocalFile(args[i]);
        }
    }
    if (videoFile.isValid()) {
        video.open(videoFile.toLocalFile());
    } else if (!files.isEmpty()) {
        player.playFiles(files);
    }

    return app.exec();
}
