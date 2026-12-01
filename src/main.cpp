#include "tabbed_reader_window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Nightreader");
    QApplication::setApplicationVersion(QStringLiteral(NIGHTREADER_VERSION));
    QApplication::setOrganizationName("Nightreader");
    QApplication::setDesktopFileName("nightreader");
    QApplication::setWindowIcon(QIcon::fromTheme("nightreader", QIcon(":/icons/nightreader.png")));
    QCommandLineParser parser;
    parser.setApplicationDescription("A PDF reader with vi navigation and separate annotations.");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("pdf", "PDF documents to open.", "[pdf...]");
    parser.process(app);
    TabbedReaderWindow window;
    window.show();
    for (const auto &path : parser.positionalArguments()) window.openDocument(path);
    return app.exec();
}
