// Lyric application entry point.
//
// Starts Qt Quick and loads the "Lyric.UI" QML module (src/ui). The engine
// libraries (lyric_core, lyric_video, ...) contain no Qt code; screens reach
// them through small QObject adapters registered here as they are added.

#include <QByteArray>
#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QUrl>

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

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [](const QUrl&) { QCoreApplication::exit(-1); }, Qt::QueuedConnection);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Lyric/UI/Main.qml")));

    return app.exec();
}
