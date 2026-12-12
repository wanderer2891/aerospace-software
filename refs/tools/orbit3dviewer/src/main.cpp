// main.cpp - orbit3dviewer: 3D Earth + CubeSat orbit viewer.
//
// Usage: orbit3dviewer [--port <udp port>] [--textures <dir>]
//   --port   UDP port to receive cse telemetry on (default 5005, 0 = off);
//            run the simulation with: build\cse --udp 127.0.0.1:5005
#include "earthview.hpp"
#include "udpreceiver.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QSurfaceFormat>

#ifndef ORBIT3D_TEXTURE_DIR
#define ORBIT3D_TEXTURE_DIR "textures"
#endif

namespace {

// --textures, else textures\ next to the exe, else the source folder.
QString findTextureDir(const QString& option)
{
    if (!option.isEmpty()) return option;
    const QString besideExe = QCoreApplication::applicationDirPath() + QStringLiteral("/textures");
    if (QFileInfo::exists(besideExe + QStringLiteral("/8k_earth_daymap.jpg"))) return besideExe;
    return QStringLiteral(ORBIT3D_TEXTURE_DIR);
}

}  // namespace

int main(int argc, char* argv[])
{
    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setSamples(4);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("orbit3dviewer"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("3D Earth and CubeSat orbit viewer"));
    parser.addHelpOption();
    QCommandLineOption texOpt(QStringLiteral("textures"),
                              QStringLiteral("Folder with the Earth and star textures."),
                              QStringLiteral("dir"));
    parser.addOption(texOpt);
    QCommandLineOption portOpt(QStringLiteral("port"),
                               QStringLiteral("UDP port for cse telemetry (default 5005, 0 = off)."),
                               QStringLiteral("port"), QStringLiteral("5005"));
    parser.addOption(portOpt);
    parser.process(app);

    bool portOk = false;
    const uint port = parser.value(portOpt).toUInt(&portOk);
    if (!portOk || port > 65535) parser.showHelp(1);

    // A bind failure is shown in the window (rx.error()), so the Earth still shows.
    UdpReceiver rx;
    if (port != 0) rx.start(static_cast<std::uint16_t>(port));

    EarthView view(QDir::cleanPath(findTextureDir(parser.value(texOpt))), port != 0 ? &rx : nullptr);
    view.setWindowTitle(QStringLiteral("orbit3dviewer"));
    view.resize(1280, 800);
    view.show();
    return app.exec();
}
