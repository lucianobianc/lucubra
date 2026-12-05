#include "tabbed_reader_window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Lucubra");
    QApplication::setApplicationVersion(QStringLiteral(LUCUBRA_VERSION));
    QApplication::setOrganizationName("Lucubra");
    QApplication::setDesktopFileName("lucubra");
    QApplication::setWindowIcon(QIcon::fromTheme("lucubra", QIcon(":/icons/lucubra.png")));
    QCommandLineParser parser;
    parser.setApplicationDescription("A document reader with vi navigation and separate annotations.");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("document", "Documents to open.", "[document...]");
    parser.process(app);
    TabbedReaderWindow window;
    window.show();
    for (const auto &path : parser.positionalArguments()) window.openDocument(path);
    return app.exec();
}
