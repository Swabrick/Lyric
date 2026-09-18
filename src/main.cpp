// This is a temporary smoke-test entry point. Its only job is to prove the
// full toolchain works end to end: CMake finds Qt6, clang++ compiles it,
// Ninja links it, and the resulting .exe actually opens a window.
//
// This will be replaced with the real application bootstrap once we start
// building out src/core, src/video, src/catalog, src/ui and src/platform.

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <iostream>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    QQmlApplicationEngine engine;
    engine.loadData(R"(
        import QtQuick
        import QtQuick.Window

        Window {
            visible: true
            width: 480
            height: 270
            title: "Lyric - Environment Check"

            Rectangle {
                anchors.fill: parent
                color: "#1a1a2e"

                Text {
                    anchors.centerIn: parent
                    text: "Lyric toolchain is working."
                    color: "white"
                    font.pixelSize: 20
                }
            }
        }
    )");

    if (engine.rootObjects().isEmpty()) {
        std::cerr << "Failed to load QML - check your Qt6 installation.\n";
        return -1;
    }

    return app.exec();
}
