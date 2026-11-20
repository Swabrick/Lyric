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
#include "SoundController.hpp"
#include "SeriesController.hpp"
#include "VideoController.hpp"
#include "GlassController.hpp"
#include "OsMediaIntegration.hpp"
#include "PluginController.hpp"
#include "YouTubeController.hpp"
#include "PulseController.hpp"
#include "Lyric/core/AudioDecoder.hpp"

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
#include <QNetworkInformation>
#include <QSurfaceFormat>
#include <QVariant>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#endif

namespace {

#ifdef _WIN32
// lyric.exe is a GUI program (no console window of its own). Started from a terminal,
// connect its output to that terminal so qDebug()/std::cerr stay visible there. When
// output is already redirected (to a file or a pipe) it is left alone.
void attachToParentConsole() {
    const auto missing = [](DWORD which) {
        const HANDLE h = GetStdHandle(which);
        return h == nullptr || h == INVALID_HANDLE_VALUE;
    };
    const bool needOut = missing(STD_OUTPUT_HANDLE);
    const bool needErr = missing(STD_ERROR_HANDLE);
    if (!needOut && !needErr) {
        return;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        return;  // started by double-click / Explorer: no terminal to print to
    }
    if (needOut) {
        std::freopen("CONOUT$", "w", stdout);
    }
    if (needErr) {
        std::freopen("CONOUT$", "w", stderr);
    }
}
#endif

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
#ifdef _WIN32
    attachToParentConsole();
#endif
    pointQtAtItsInstallTree();
    // 4x multisampling for the whole window: it is what smooths the edges of the vector icons
    // (they are drawn straight to the window, so they stay sharp on scaled displays).
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);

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
    player.setHistoryFile(QDir(dataDir).filePath(QStringLiteral("listening.log")));
    lyric::ui::LibraryController library(&player, QDir(dataDir).filePath(QStringLiteral("library.sqlite3")));

    // Created after the library: its constructor registers the library paths used by autoplay.
    lyric::ui::SettingsController settings(&player, QDir(dataDir).filePath(QStringLiteral("settings.ini")));

    // Sound: output device, listening level (loudness balance), bass studio, diagnostics. Its measured loudness
    // values are remembered across runs in loudness_cache.txt.
    player.setAnalysisStoreFile(QDir(dataDir).filePath(QStringLiteral("analysis_cache.txt")));
    lyric::ui::SoundController sound(&player, QDir(dataDir).filePath(QStringLiteral("sound.ini")),
                                     QDir(dataDir).filePath(QStringLiteral("loudness_cache.txt")));

    // Video: the player, "continue watching" state, and the Series screen's data.
    lyric::ui::VideoController video;
    video.setStateStore(QDir(dataDir).filePath(QStringLiteral("video_state.sqlite3")));
    lyric::ui::SeriesController series(&video, QDir(dataDir).filePath(QStringLiteral("series.ini")));

    // Third-party plugins live in <app data>/plugins; the on/off choices are remembered by name.
    lyric::ui::PluginController plugins(&player, QDir(dataDir).filePath(QStringLiteral("plugins")), QDir(dataDir).filePath(QStringLiteral("plugins.ini")));

    // Discover: the YouTube-style feed, streaming and downloads. Streamed songs are opened through the
    // stream registry as "yt://<video id>"; the decoder looks addresses up there.
    lyric::ui::YouTubeController youtube(&player, &library, &series, QDir(dataDir).filePath(QStringLiteral("youtube.ini")),
                                         QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    // Lyric Pulse: learns from what is played (kept on this computer), de-duplicates recordings and chooses what the
    // online radio plays next.
    lyric::ui::PulseController pulse;
    pulse.open(QDir(dataDir).filePath(QStringLiteral("pulse")));
    pulse.attach(&player);
    youtube.setPulse(&pulse);
    // A video chosen from Discover starts from its streams as found by the yt-dlp helper (about a second, or already
    // done while the pointer rested on the card), not from the video player's own slow look-up of the address.
    video.setStreamResolver([&youtube](const QString& url, lyric::ui::VideoController::StreamsDone done) {
        youtube.resolveVideoStreams(url, std::move(done));
    });
    // What the video player suggests to watch next (and plays when autoplay is on): the feed's videos.
    video.setSuggestionsProvider([&youtube]() { return youtube.videoCandidates(); });
    plugins.streams().registerScheme("yt", [resolver = youtube.sharedResolver()](const std::string& uri) { return resolver->open(uri); });
    lyric::core::AudioDecoder::setStreamRegistry(&plugins.streams());

    // Module 6: media keys / MPRIS (reports which one is active in Settings).
    lyric::ui::OsMediaIntegration media(&player, &video, nullptr);
    media.setBroadcast(settings.broadcastStatus());
    library.setShowUnplayable(settings.showUnplayable());
    QObject::connect(&settings, &lyric::ui::SettingsController::changed, &library, [&] { library.setShowUnplayable(settings.showUnplayable()); });
    QObject::connect(&settings, &lyric::ui::SettingsController::changed, &media, [&] { media.setBroadcast(settings.broadcastStatus()); });

    // Window material (Mica / Acrylic where Windows 11 has them; solid otherwise).
    lyric::ui::GlassController glass;
    glass.setMode(settings.windowMaterial());
    QObject::connect(&settings, &lyric::ui::SettingsController::changed, &glass, [&] { glass.setMode(settings.windowMaterial()); });
    if (glass.supported()) {
        QQuickWindow::setDefaultAlphaBuffer(true);  // translucent pixels need an alpha channel
    }

    // Open on Home when offline, and where the last session ended when online.
    bool startOnline = true;
    if (QNetworkInformation::loadDefaultBackend()) {
        startOnline = QNetworkInformation::instance()->reachability() == QNetworkInformation::Reachability::Online;
    }

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("cover"), new lyric::ui::CoverImageProvider);  // engine owns it
    engine.setInitialProperties({{QStringLiteral("player"), QVariant::fromValue(&player)},
                                 {QStringLiteral("library"), QVariant::fromValue(&library)},
                                 {QStringLiteral("settings"), QVariant::fromValue(&settings)},
                                 {QStringLiteral("sound"), QVariant::fromValue(&sound)},
                                 {QStringLiteral("video"), QVariant::fromValue(&video)},
                                 {QStringLiteral("series"), QVariant::fromValue(&series)},
                                 {QStringLiteral("glass"), QVariant::fromValue(&glass)},
                                 {QStringLiteral("media"), QVariant::fromValue(&media)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("youtube"), QVariant::fromValue(&youtube)},
                                 {QStringLiteral("pulse"), QVariant::fromValue(&pulse)},
                                 {QStringLiteral("startOnline"), startOnline}});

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
