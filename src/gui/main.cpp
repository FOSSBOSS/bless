// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QUrl>

int main(int argc, char **argv)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("bless-qt"));
    QCoreApplication::setApplicationVersion(QStringLiteral(BLESS_VERSION));
    QGuiApplication::setApplicationDisplayName(QString());
    QGuiApplication::setDesktopFileName(QStringLiteral("bless-qt"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/images/bless.png")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QCoreApplication::translate("main", "Bless hex editor"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("files"), QCoreApplication::translate("main", "Files to open."),
                                 QStringLiteral("[files...]"));
    parser.process(app);

    QStringList paths;
    const QStringList arguments = parser.positionalArguments();
    for (const QString &argument : arguments)
        paths.append(argument.startsWith(QLatin1String("file://")) ? QUrl(argument).toLocalFile() : argument);

    MainWindow window;
    window.show();
    window.start(paths);
    return QApplication::exec();
}
