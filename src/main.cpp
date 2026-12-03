#include "ui/appcontext.h"
#include "ui/mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QIcon>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    // These names decide where settings and presets are stored, so set them
    // before anything reads a setting.
    QCoreApplication::setOrganizationName(QStringLiteral("Recast"));
    QCoreApplication::setApplicationName(QStringLiteral("recast"));
    QCoreApplication::setApplicationVersion(QStringLiteral(RECAST_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("recast"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/recast.svg")));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QCoreApplication::translate("main", "A Qt front end for FFmpeg."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("files"),
                                 QCoreApplication::translate("main", "Media files to open."),
                                 QStringLiteral("[files...]"));
    parser.process(app);

    AppServices services;
    services.start();

    MainWindow window(services.context());
    window.show();

    QStringList files;
    for (const QString& argument : parser.positionalArguments())
        files << QFileInfo(argument).absoluteFilePath();
    window.addFiles(files);

    return app.exec();
}
