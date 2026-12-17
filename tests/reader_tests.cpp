#include "annotations.h"
#include "epub_fixture.h"
#include "keymap.h"
#include "document.h"
#include "page_canvas.h"
#include "reader_window.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QAbstractButton>
#include <QComboBox>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDockWidget>
#include <QFile>
#include <QInputDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QContextMenuEvent>
#include <QMessageBox>
#include <QMenu>
#include <QToolBar>
#include <QToolButton>
#include <QWheelEvent>
#include <QDir>
#include <QListWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopeGuard>
#include <QStatusBar>
#include <QStackedWidget>
#include <QTabBar>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>
#include <QTextBrowser>
#include <functional>

// The application window as users see it. -> and * reach the current tab, which
// changes when a document opens in a new tab.
class AppWindow {
public:
    ReaderWindow &operator*() const {
        return *qobject_cast<ReaderWindow *>(tabs.findChild<QStackedWidget *>("documentReaders")->currentWidget());
    }
    ReaderWindow *operator->() const { return &**this; }
    TabbedReaderWindow tabs;
};

class ReaderTests : public QObject {
    Q_OBJECT
private:
    QTemporaryDir directory_;
    QString pdf_;
    static QByteArray contents(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        return file.readAll();
    }
    static bool writePdf(const QString &path, const QList<QByteArray> &objects) {
        QByteArray pdf = "%PDF-1.4\n";
        QList<int> offsets;
        for (int i = 0; i < objects.size(); ++i) {
            offsets.append(pdf.size());
            pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }
        const int xref = pdf.size();
        pdf += "xref\n0 " + QByteArray::number(objects.size() + 1) + "\n0000000000 65535 f \n";
        for (int offset : offsets) pdf += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
        pdf += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) +
            " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(pdf) == pdf.size();
    }
    static void waitForRendering(DocumentView *view) {
        if (!view->isRendering()) return;
        QTRY_VERIFY_WITH_TIMEOUT(!view->isRendering(), 10000);
    }
    static void perform(ReaderWindow &window, const QString &keys, std::function<void()> dialogAction = {}) {
        auto *view = window.findChild<DocumentView *>();
        window.activateWindow();
        QApplication::processEvents();
        if (auto *input = window.findChild<QLineEdit *>("actionInput"); input->isVisible())
            QTest::keyClick(input, Qt::Key_Escape);
        view->setFocus();
        const auto separator = keys.indexOf(' ');
        const auto sequence = separator < 0 ? keys : keys.left(separator);
        const auto value = separator < 0 ? QString{} : keys.mid(separator + 1);
        if (dialogAction) QTimer::singleShot(0, std::move(dialogAction));
        if (sequence == "save") QTest::keyClick(view, Qt::Key_S, Qt::ControlModifier);
        else if (sequence == "outline") QTest::keyClick(view, Qt::Key_Tab);
        else if (sequence == "bookmarks") QTest::keyClick(view, Qt::Key_B, Qt::ShiftModifier);
        else if (sequence == "bookmark") QTest::keyClick(view, Qt::Key(Qt::Key_0 + value.toInt() % 10), Qt::ControlModifier);
        else if (sequence == "tabs") QTest::keyClick(view, Qt::Key_Tab, Qt::ShiftModifier);
        else QTest::keyClicks(view, sequence);
        auto *input = window.findChild<QLineEdit *>("actionInput");
        if (input->isVisible()) {
            input->setText(value);
            QTest::keyClick(input, Qt::Key_Return);
        }
        QApplication::processEvents();
        waitForRendering(view);
    }
    static void deleteBookmark(ReaderWindow &window, int id) {
        perform(window, "B");
        auto *list = window.findChild<QListWidget *>("bookmarksList");
        for (int i = 0; i < list->count(); ++i) {
            if (list->item(i)->data(Qt::UserRole).toInt() != id) continue;
            list->setCurrentRow(i);
            QTest::keyClicks(list, "d");
            break;
        }
        QTest::keyClick(list, Qt::Key_Escape);
    }
    static QAction *action(ReaderWindow &window, const QString &text) {
        waitForRendering(window.findChild<DocumentView *>());
        for (auto *candidate : window.findChildren<QAction *>())
            if (candidate->text() == text) return candidate;
        return nullptr;
    }
    // The reading position shown at the right of the status bar.
    static QString positionText(ReaderWindow &window) {
        for (auto *label : window.statusBar()->findChildren<QLabel *>())
            if (label->text().startsWith("Page")) return label->text();
        return {};
    }
    static void activate(AppWindow &window) {
        window.tabs.show();
        window.tabs.activateWindow();
        window.tabs.raise();
        QApplication::processEvents();
    }
    static void drag(PageCanvas &canvas, QPoint from, QPoint to) {
        for (auto *parent = canvas.parentWidget(); parent; parent = parent->parentWidget()) {
            if (auto *view = qobject_cast<DocumentView *>(parent)) {
                waitForRendering(view);
                break;
            }
        }
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(&canvas, to);
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, to);
    }
private slots:
    void initTestCase() {
        QVERIFY(directory_.isValid());
        QCoreApplication::setOrganizationName("LucubraTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory_.filePath("settings"));
        pdf_ = directory_.filePath("sample.pdf");
        QPdfWriter writer(pdf_);
        writer.setResolution(96);
        QPainter painter(&writer);
        for (int i = 0; i < 3; ++i) {
            if (i) QVERIFY(writer.newPage());
            painter.drawText(50, 80, QString("Readable PDF page %1").arg(i + 1));
        }
        painter.end();
    }
    void renderAndPreserveOriginal() {
        const auto before = contents(pdf_);
        Document document;
        QString error;
        QVERIFY2(document.open(pdf_, error), qPrintable(error));
        QCOMPARE(document.pageCount(), 3);
        QVERIFY(!document.render(0, 1).isNull());
        QVERIFY(document.render(-1, 1).isNull());
        QVERIFY(document.render(3, 1).isNull());
        QCOMPARE(documentFingerprint(document.path()), QString::fromLatin1(QCryptographicHash::hash(before, QCryptographicHash::Sha256).toHex()));
        QVERIFY(!document.open(directory_.filePath("missing.pdf"), error));
        QCOMPARE(document.pageCount(), 3); // Failed opens preserve the current document.
        QCOMPARE(contents(pdf_), before);
    }
    void epubDocumentFeaturesAndBackendCapability() {
        const auto path = directory_.filePath("sample.EPUB");
        QVERIFY(writeEpubFixture(path));
        Document document;
        QString error;
        QVERIFY(document.open(pdf_, error));
        const auto fingerprint = documentFingerprint(document.path());
        QCOMPARE(Document::supportsFile(path), Document::supportsEpub());
        if (!Document::supportsEpub()) {
            QVERIFY(!document.open(path, error));
            QVERIFY(error.contains("MuPDF"));
            QCOMPARE(documentFingerprint(document.path()), fingerprint);
            QCOMPARE(document.pageCount(), 3);
            return;
        }
        const auto original = contents(path);
        QVERIFY2(document.open(path, error), qPrintable(error));
        QVERIFY(document.pageCount() > 4);
        const auto chapters = document.chapters();
        QCOMPARE(chapters.size(), 2);
        QCOMPARE(chapters[0].title, QString("Chapter One"));
        QCOMPARE(chapters[0].page, 0);
        QVERIFY(chapters[1].page > 0);
        const auto outline = document.outline();
        QCOMPARE(outline[0].children.size(), 1);
        QCOMPARE(outline[0].children[0].title, QString("First Section"));
        QVERIFY(document.pageSize(0).width() > 0);
        const auto image = document.render(0, 1);
        QVERIFY(!image.isNull());
        bool hasRedImage = false;
        for (int y = 0; y < image.height() && !hasRedImage; y += 2)
            for (int x = 0; x < image.width() && !hasRedImage; x += 2)
                hasRedImage = image.pixelColor(x, y) == QColor(Qt::red);
        QVERIFY(hasRedImage);
        const auto glyphs = document.textGlyphs(0);
        QVERIFY(!glyphs.isEmpty());
        int matches = 0;
        for (int page = 0; page < document.pageCount(); ++page)
            matches += document.findText(page, "QUARTZ").size();
        QCOMPARE(matches, 75);
        QVERIFY(!document.findText(0, QString::fromUtf8("café")).isEmpty());
        QCOMPARE(contents(path), original);
    }

    void epub3NavigationWithoutLegacyNcx() {
        if (!Document::supportsEpub()) QSKIP("EPUB is supported by the MuPDF build.");
        const auto path = directory_.filePath("nav-only.epub");
        QVERIFY(writeEpubFixture(path, false));
        Document document;
        QString error;
        QVERIFY2(document.open(path, error), qPrintable(error));
        const auto chapters = document.chapters();
        QCOMPARE(chapters.size(), 2);
        QCOMPARE(chapters[0].title, QString("Chapter One"));
        QCOMPARE(chapters[0].page, 0);
        QVERIFY(chapters[1].page > 0);
        QCOMPARE(document.outline()[0].children[0].title, QString("First Section"));
    }

    void epubOpeningBookmarksAndSession() {
        if (!Document::supportsEpub()) QSKIP("EPUB is supported by the MuPDF build.");
        const auto path = directory_.filePath("reading-sample.epub");
        QVERIFY(writeEpubFixture(path));
        Document document;
        QString error;
        QVERIFY(document.open(path, error));
        int scroll = 0;
        {
            TabbedReaderWindow window;
            window.show();
            window.activateWindow();
            QApplication::processEvents();
            QVERIFY(window.openDocument(pdf_));
            auto *stack = window.findChild<QStackedWidget *>("documentReaders");
            auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            auto *input = reader->findChild<QLineEdit *>("actionInput");
            auto *view = reader->findChild<DocumentView *>();
            QTest::keyClicks(view, "o");
            QTest::keyClicks(input, path.left(path.size() - 5));
            QTest::keyClick(input, Qt::Key_Tab);
            QCOMPARE(input->text(), "" + path);
            QTest::keyClick(input, Qt::Key_Return);
            reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            view = reader->findChild<DocumentView *>();
            waitForRendering(view);
            auto *bar = window.findChild<QTabBar *>("documentTabs");
            QCOMPARE(bar->count(), 2);
            QCOMPARE(bar->tabToolTip(1), QString("reading-sample.epub"));
            QVERIFY(QSettings().value("recentFiles").toStringList().contains(path));
            const auto glyphs = document.textGlyphs(0);
            auto *canvas = view->pageCanvas(0);
            const auto pixel = [canvas, &glyphs](int index) {
                const auto p = glyphs[index].bounds.center();
                return QPoint(qRound(p.x() * canvas->width()), qRound(p.y() * canvas->height()));
            };
            drag(*canvas, pixel(0), pixel(6));
            QCOMPARE(view->selectedText(), QString("Chapter"));
            QTest::keyClick(view, Qt::Key_C, Qt::ControlModifier);
            QCOMPARE(QApplication::clipboard()->text(), QString("Chapter"));
            action(*reader, "Highlight")->trigger();
            action(*reader, "Navigate [Esc]")->trigger();
            perform(*reader, "T burgundy");
            perform(*reader, "z 150");
            perform(*reader, "3G");
            view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() + 120);
            const auto pageSize = view->pageCanvas(2)->size();
            window.resize(1400, 950);
            QApplication::processEvents();
            QCOMPARE(view->pageCanvas(2)->size(), pageSize);
            perform(*reader, "b Reading");
            scroll = view->verticalScrollBar()->value();
            perform(*reader, "1G");
            perform(*reader, "bookmark 1");
            QCOMPARE(view->currentPage(), 2);
            QCOMPARE(view->verticalScrollBar()->value(), scroll);
            AnnotationStore marks;
            QVERIFY(marks.load(path, documentFingerprint(document.path()), document.pageCount(), error));
            QCOMPARE(marks.bookmarks.size(), 1);
            QCOMPARE(marks.items.size(), 1);
            QVERIFY(window.close());
        }
        {
            TabbedReaderWindow window;
            window.show();
            window.activateWindow();
            QApplication::processEvents();
            auto *welcome = window.findChild<QListWidget *>("welcomeRecentList");
            QTest::keyClicks(welcome, "0");
            auto *stack = window.findChild<QStackedWidget *>("documentReaders");
            auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            auto *view = reader->findChild<DocumentView *>();
            QCOMPARE(window.findChild<QTabBar *>("documentTabs")->currentIndex(), 1);
            QCOMPARE(reader->currentPage(), 2);
            QCOMPARE(view->verticalScrollBar()->value(), scroll);
            QCOMPARE(reader->readingTheme(), 3);
            perform(*reader, "1G");
            perform(*reader, "bookmark 1");
            QCOMPARE(reader->currentPage(), 2);
            perform(*reader, "1G");
            QTest::keyClicks(view, "/");
            auto *find = reader->findChild<QLineEdit *>("findInput");
            QTest::keyClicks(find, "quartz");
            QTest::keyClick(find, Qt::Key_Return);
            QTRY_VERIFY(reader->findChild<QLabel *>("findStatus")->text().contains("of 75"));
            QTest::keyClicks(view, "n");
            QTest::keyClick(view, Qt::Key_Escape);
            perform(*reader, "1G");
            perform(*reader, "L");
            QCOMPARE(reader->currentPage(), document.chapters()[1].page);
            QVERIFY(window.close());
        }
        QSettings().remove("lastSession");
    }
    void documentLinksPreserveSelectionRotationAndJumpOrigin() {
        const auto path = directory_.filePath("pdf-links.pdf");
        const QByteArray content = "BT /F1 18 Tf 50 700 Td (Reference text) Tj ET";
        QVERIFY(writePdf(path, {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 5 0 R >> >> /Contents 6 0 R /Annots [7 0 R 8 0 R 9 0 R] >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
            "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream",
            "<< /Type /Annot /Subtype /Link /Rect [48 690 150 720] /Border [0 0 0] /Dest [4 0 R /XYZ 100 600 null] >>",
            "<< /Type /Annot /Subtype /Link /Rect [200 690 300 720] /A << /S /URI /URI (https://example.org/reference) >> >>",
            "<< /Type /Annot /Subtype /Link /Rect [350 690 450 720] /A << /S /URI /URI (javascript:alert) >> >>"
        }));
        Document document;
        QString error;
        QVERIFY(document.open(path, error));
        const auto links = document.links(0);
        QCOMPARE(links.size(), 2);
        const auto internal = std::find_if(links.cbegin(), links.cend(), [](const auto &link) { return link.page == 1; });
        const auto external = std::find_if(links.cbegin(), links.cend(), [](const auto &link) { return !link.url.isEmpty(); });
        QVERIFY(internal != links.cend());
        QVERIFY(external != links.cend());
        DocumentView view;
        view.resize(1100, 800);
        view.show();
        view.activateWindow();
        view.setDocument(&document);
        waitForRendering(&view);
        auto *canvas = view.pageCanvas(0);
        QCOMPARE(canvas->links().size(), 2);
        const QPoint origin(view.horizontalScrollBar()->value(), view.verticalScrollBar()->value());
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->mapPageRect(internal->bounds).center().toPoint());
        QCOMPARE(view.currentPage(), 1);
        view.toggleJumpPosition();
        QCOMPARE(view.currentPage(), 0);
        QCOMPARE(view.verticalScrollBar()->value(), origin.y());
        QCOMPARE(view.horizontalScrollBar()->value(), origin.x());
        waitForRendering(&view);
        const auto glyphs = document.textGlyphs(0);
        const auto pixel = [canvas, &glyphs](int index) { return canvas->mapPageRect(glyphs[index].bounds).center().toPoint(); };
        drag(*canvas, pixel(0), pixel(8));
        QCOMPARE(view.selectedText(), QString("Reference"));
        QCOMPARE(view.currentPage(), 0);
        QSignalSpy urls(&view, &DocumentView::externalLinkRequested);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->mapPageRect(external->bounds).center().toPoint());
        QCOMPARE(urls.count(), 1);
        QCOMPARE(urls.first().at(0).toUrl(), QUrl("https://example.org/reference"));
        QCOMPARE(view.currentPage(), 0);
        view.setTool(PageCanvas::Tool::Highlight);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->mapPageRect(internal->bounds).center().toPoint());
        QCOMPARE(view.currentPage(), 0);
        view.setTool(PageCanvas::Tool::Navigate);
        view.rotatePages(1);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->mapPageRect(internal->bounds).center().toPoint());
        QCOMPARE(view.currentPage(), 1);

        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        // Link hints label the links in view; typing a label follows its link.
        auto *hints = window->findChild<QWidget *>("linkHints");
        perform(*window, "f");
        QVERIFY(hints->isVisible());
        QTest::keyClicks(window->findChild<DocumentView *>(), "x"); // Matches no label, so it is ignored.
        QVERIFY(hints->isVisible());
        QTest::keyClicks(window->findChild<DocumentView *>(), "s");
        QVERIFY(!hints->isVisible());
        QCOMPARE(window->currentPage(), 1);
        window->activateWindow();
        QApplication::processEvents();
        QTest::keyClicks(window->findChild<DocumentView *>(), "''");
        QCOMPARE(window->currentPage(), 0);
        perform(*window, "f");
        QVERIFY(hints->isVisible());
        QTest::keyClick(window->findChild<DocumentView *>(), Qt::Key_Escape);
        QVERIFY(!hints->isVisible());
        QCOMPARE(window->currentPage(), 0);
    }

    void epubFootnotesAndBacklinks() {
        if (!Document::supportsEpub()) QSKIP("EPUB is supported by the MuPDF build.");
        const auto path = directory_.filePath("footnotes.epub");
        QVERIFY(writeEpubFixture(path, false));
        Document document;
        QString error;
        QVERIFY(document.open(path, error));
        const auto links = document.links(0);
        const auto note = std::find_if(links.cbegin(), links.cend(), [](const auto &link) { return link.page > 0; });
        QVERIFY(note != links.cend());
        QVERIFY(note->position.y() > 0);
        DocumentView view;
        view.resize(700, 600);
        view.show();
        view.activateWindow();
        view.setDocument(&document);
        waitForRendering(&view);
        const int originalScroll = view.verticalScrollBar()->value();
        auto *page = view.pageCanvas(0);
        QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, page->mapPageRect(note->bounds).center().toPoint());
        QCOMPARE(view.currentPage(), note->page);
        waitForRendering(&view);
        const auto backlinks = document.links(note->page);
        const auto backlink = std::find_if(backlinks.cbegin(), backlinks.cend(), [](const auto &link) { return link.page == 0; });
        QVERIFY(backlink != backlinks.cend());
        auto *footnotePage = view.pageCanvas(note->page);
        QTest::mouseClick(footnotePage, Qt::LeftButton, Qt::NoModifier, footnotePage->mapPageRect(backlink->bounds).center().toPoint());
        QCOMPARE(view.currentPage(), 0);
        view.followLink(*note);
        view.toggleJumpPosition();
        QCOMPARE(view.currentPage(), 0);
        QVERIFY(view.verticalScrollBar()->value() >= originalScroll);
    }

    void annotationRoundTripAndValidation() {
        const QString path = directory_.filePath("marks.pdf");
        AnnotationStore original;
        original.items = {
            {0, Annotation::Kind::Highlight, QColor("yellow"), .004, {{.1, .1}, {.4, .2}}, {}},
            {1, Annotation::Kind::Ink, QColor("red"), .004, {{.1, .1}, {.2, .3}, {.4, .2}}, {}},
            {2, Annotation::Kind::Text, QColor("blue"), .022, {{.1, .1}, {.5, .4}}, "Text\nAção ✓"}
        };
        QString error;
        QVERIFY2(original.save(path, "fingerprint", error), qPrintable(error));
        const QByteArray before = contents(path + ".lucubra.json");
        AnnotationStore loaded;
        QVERIFY(loaded.load(path, "fingerprint", 3, error));
        QCOMPARE(loaded.items.size(), 3);
        QCOMPARE(loaded.items[2].text, original.items[2].text);
        QCOMPARE(loaded.items[1].points, original.items[1].points);
        QCOMPARE(loaded.items[0].color, original.items[0].color);
        QVERIFY(!loaded.load(path, "different-document", 3, error));
        QVERIFY(loaded.items.isEmpty());
        QCOMPARE(contents(path + ".lucubra.json"), before);
        QVERIFY(!loaded.load(path, "fingerprint", 1, error));
        QVERIFY(!original.save(directory_.filePath("missing/marks.pdf"), "fingerprint", error));
    }
    void legacyAnnotationFiles() {
        const QString path = directory_.filePath("legacy.pdf");
        AnnotationStore original;
        original.items = {{0, Annotation::Kind::Text, QColor("blue"), .022,
            {{.1, .1}, {.5, .4}}, "Existing note"}};
        QString error;
        QVERIFY(original.save(path, "fingerprint", error));
        QVERIFY(QFile::rename(path + ".lucubra.json", path + ".vireo.json"));
        const auto legacyContents = contents(path + ".vireo.json");
        AnnotationStore loaded;
        QVERIFY(loaded.load(path, "fingerprint", 1, error));
        QCOMPARE(loaded.items.size(), 1);
        QCOMPARE(loaded.items[0].text, QString("Existing note"));
        original.items[0].text = "Later note";
        QVERIFY(original.save(path, "fingerprint", error));
        QVERIFY(QFile::rename(path + ".lucubra.json", path + ".nightreader.json"));
        const auto nightreaderContents = contents(path + ".nightreader.json");
        QVERIFY(loaded.load(path, "fingerprint", 1, error));
        QCOMPARE(loaded.items[0].text, QString("Later note"));
        loaded.items[0].text = "Updated note";
        QVERIFY(loaded.save(path, "fingerprint", error));
        QCOMPARE(contents(path + ".vireo.json"), legacyContents);
        QCOMPARE(contents(path + ".nightreader.json"), nightreaderContents);
        QVERIFY(loaded.load(path, "fingerprint", 1, error));
        QCOMPARE(loaded.items[0].text, QString("Updated note"));
        QFile corrupted(path + ".lucubra.json");
        QVERIFY(corrupted.open(QIODevice::WriteOnly | QIODevice::Truncate));
        corrupted.write("invalid json");
        corrupted.close();
        QVERIFY(!loaded.load(path, "fingerprint", 1, error));
        QVERIFY(loaded.items.isEmpty()); // Never silently fall back to stale notes.
    }
    void readingThemes() {
        QImage source(2, 1, QImage::Format_RGB32);
        source.setPixelColor(0, 0, Qt::white);
        source.setPixelColor(1, 0, Qt::black);
        QCOMPARE(PageCanvas::applyTheme(source, PageCanvas::Theme::Light), source);
        const auto dark = PageCanvas::applyTheme(source, PageCanvas::Theme::Dark);
        QCOMPARE(dark.pixelColor(0, 0), QColor("#202329"));
        QCOMPARE(dark.pixelColor(1, 0), QColor("#dadde3"));
        QCOMPARE(PageCanvas::applyTheme(source, PageCanvas::Theme::Sepia).pixelColor(0, 0), QColor("#ead9b5"));
        QCOMPARE(PageCanvas::applyTheme(source, PageCanvas::Theme::Burgundy).pixelColor(0, 0), QColor("#301b29"));
        QCOMPARE(source.pixelColor(0, 0), QColor(Qt::white));
    }
    void themeChangesReuseRasters() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        waitForRendering(view);
        const auto originalKey = view->pageCanvas(0)->originalImage().cacheKey();
        QSignalSpy rendered(view->findChild<PageRenderer *>(), &PageRenderer::finished);
        perform(*window, "T dark");
        waitForRendering(view);
        // The page is not rendered again; only its colors change.
        QCOMPARE(view->pageCanvas(0)->originalImage().cacheKey(), originalKey);
        QVERIFY(!rendered.isEmpty());
        const auto result = rendered.last();
        QCOMPARE(qvariant_cast<QImage>(result[3]),
            PageCanvas::applyTheme(qvariant_cast<QImage>(result[2]), PageCanvas::Theme::Dark));
        // Brackets no longer adjust anything and are plain text in fields.
        QTest::keyClicks(view, "b");
        auto *title = window->findChild<QLineEdit *>("actionInput");
        QTest::keyClicks(title, "[]{}");
        QCOMPARE(title->text(), QString("[]{}"));
        QTest::keyClick(title, Qt::Key_Escape);
    }
    void largeDocumentsLoadAnnotationsInTheBackground() {
        const auto path = directory_.filePath("large.pdf");
        // An unused 9 MB stream makes the file large enough to be hashed in the background.
        const QByteArray padding(9 * 1024 * 1024, 'x');
        QVERIFY(writePdf(path, {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Length " + QByteArray::number(padding.size()) + " >>\nstream\n" + padding + "\nendstream",
        }));
        {
            AppWindow window;
            activate(window);
            QVERIFY(window->openDocument(path));
            QTRY_VERIFY(!positionText(*window).contains("loading"));
            perform(*window, "b Saved");
            QCOMPARE(window->findChild<QListWidget *>("bookmarksList")->count(), 1);
        }
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        auto *view = window->findChild<DocumentView *>();
        auto *list = window->findChild<QListWidget *>("bookmarksList");
        // The page is shown at once; the annotations follow when the file is hashed.
        QCOMPARE(window->currentPage(), 0);
        QVERIFY(positionText(*window).contains("loading annotations"));
        QCOMPARE(list->count(), 0);
        QTest::keyClicks(view, "b");
        QVERIFY(!window->findChild<QLineEdit *>("actionInput")->isVisible());
        QVERIFY(window->statusBar()->currentMessage().contains("still loading"));
        QTRY_COMPARE(list->count(), 1);
        QVERIFY(!positionText(*window).contains("loading"));
        QVERIFY(list->item(0)->text().contains("Saved"));
    }
    void drawTextAndEraseHitTesting() {
        PageCanvas canvas;
        QImage paper(500, 700, QImage::Format_RGB32);
        paper.fill(Qt::white);
        canvas.setPage(paper, 0);
        canvas.show();
        QSignalSpy marks(&canvas, &PageCanvas::annotationCreated);
        QSignalSpy text(&canvas, &PageCanvas::textBoxRequested);
        QSignalSpy erases(&canvas, &PageCanvas::annotationEraseRequested);
        canvas.setTool(PageCanvas::Tool::Highlight);
        drag(canvas, {50, 70}, {200, 140});
        QCOMPARE(marks.count(), 1);
        const auto highlight = qvariant_cast<Annotation>(marks.takeFirst()[0]);
        QCOMPARE(highlight.points.first(), QPointF(.1, .1));
        QCOMPARE(highlight.points.last(), QPointF(.4, .2));
        canvas.setTool(PageCanvas::Tool::Text);
        drag(canvas, {250, 350}, {450, 550});
        QCOMPARE(text.count(), 1);
        auto box = qvariant_cast<Annotation>(text.takeFirst()[0]);
        QCOMPARE(box.kind, Annotation::Kind::Text);
        box.text = "Note";
        canvas.setAnnotations({highlight, box,
            {0, Annotation::Kind::Ink, Qt::red, .004, {{.1,.8},{.4,.8}}, {}}});
        canvas.setTool(PageCanvas::Tool::Eraser);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {300, 400});
        QCOMPARE(erases.takeFirst()[0].toInt(), 1);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {100, 100});
        QCOMPARE(erases.takeFirst()[0].toInt(), 0);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {100, 560});
        QCOMPARE(erases.takeFirst()[0].toInt(), 2);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {480, 680});
        QCOMPARE(erases.count(), 0);
        canvas.setPage(paper.scaled(1000,1400), 0);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {600, 800});
        QCOMPARE(erases.takeFirst()[0].toInt(), 1); // Hit positions remain correct after zoom.
    }
    void viNavigationAndPanels() {
        AppWindow window;
        activate(window);
        auto *dock = window->findChild<QDockWidget *>("outlineDock");
        QVERIFY(!dock->isVisible());
        QVERIFY(!dock->toggleViewAction()->isEnabled());
        QTest::keyClick(&*window, Qt::Key_Tab);
        QVERIFY(!dock->isVisible());
        QVERIFY(window->openDocument(pdf_));
        QApplication::processEvents();
        auto *scroll = window->findChild<QScrollArea *>("pageScroll");
        QVERIFY(!dock->isVisible());
        QVERIFY(!dock->toggleViewAction()->isEnabled());
        QTest::keyClick(scroll, Qt::Key_G, Qt::ShiftModifier);
        QCOMPARE(window->currentPage(), 2);
        QTest::keyClicks(scroll, "gg");
        QCOMPARE(window->currentPage(), 0);
        // A count before G goes to that page; a count past the end goes to the last page.
        QTest::keyClicks(scroll, "2G");
        QCOMPARE(window->currentPage(), 1);
        QTest::keyClicks(scroll, "999G");
        QCOMPARE(window->currentPage(), 2);
        // Esc drops a count that was typed.
        QTest::keyClicks(scroll, "2");
        QTest::keyClick(scroll, Qt::Key_Escape);
        QTest::keyClicks(scroll, "gg");
        QCOMPARE(window->currentPage(), 0);
        QApplication::processEvents();
        scroll->verticalScrollBar()->setValue(0);
        QTest::keyClicks(scroll, "j");
        QVERIFY(scroll->verticalScrollBar()->value() > 0);
        QTest::keyClicks(scroll, "k");
        QCOMPARE(scroll->verticalScrollBar()->value(), 0);
        QTest::keyClicks(scroll, "d");
        QVERIFY(scroll->verticalScrollBar()->value() > 0);
        QTest::keyClicks(scroll, "u");
        QCOMPARE(scroll->verticalScrollBar()->value(), 0);
        QVERIFY(!dock->isVisible());
        QVERIFY(!dock->toggleViewAction()->isEnabled());
        QTest::keyClick(scroll, Qt::Key_Tab);
        QVERIFY(!dock->isVisible());
        QTest::keyClick(scroll, Qt::Key_Tab);
        QVERIFY(!dock->isVisible());
    }
    void addTextEraseUndoAndPreservePdf() {
        const QString path = directory_.filePath("interactive.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        const auto before = contents(path);
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        QApplication::processEvents();
        auto *canvas = window->findChild<PageCanvas *>("pageCanvas");
        auto *textAction = action(*window, "Text");
        QVERIFY(textAction);
        textAction->trigger();
        QTimer::singleShot(0, [] {
            auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            if (dialog) { dialog->setTextValue("A note\nSecond line"); dialog->accept(); }
        });
        drag(*canvas, {50, 70}, {350, 240});
        QString error;
        Document document;
        QVERIFY(document.open(path, error));
        AnnotationStore saved;
        QVERIFY(saved.load(path, documentFingerprint(document.path()), 3, error));
        QCOMPARE(saved.items.size(), 1);
        QCOMPARE(saved.items[0].text, QString("A note\nSecond line"));
        action(*window, "Eraser")->trigger();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, {100, 100});
        QVERIFY(saved.load(path, documentFingerprint(document.path()), 3, error));
        QCOMPARE(saved.items.size(), 0);
        action(*window, "Undo")->trigger();
        QVERIFY(saved.load(path, documentFingerprint(document.path()), 3, error));
        QCOMPARE(saved.items.size(), 1);
        QCOMPARE(contents(path), before);
        window->close();
        AppWindow reopened;
        activate(reopened);
        QVERIFY(reopened->openDocument(path));
        QVERIFY(saved.load(path, documentFingerprint(document.path()), 3, error));
        QCOMPARE(saved.items.size(), 1);
    }
    void nestedDocumentOutline() {
        const QString path = directory_.filePath("outline.pdf");
        const QList<QByteArray> objects = {
            "<< /Type /Catalog /Pages 2 0 R /Outlines 5 0 R >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R 8 0 R 9 0 R] /Count 4 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Outlines /First 6 0 R /Last 10 0 R /Count 3 >>",
            "<< /Title (Chapter) /Parent 5 0 R /Dest [3 0 R /Fit] /First 7 0 R /Last 7 0 R /Count 1 /Next 10 0 R >>",
            "<< /Title (Section) /Parent 6 0 R /Dest [4 0 R /Fit] >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Title (Next chapter) /Parent 5 0 R /Dest [9 0 R /Fit] /Prev 6 0 R >>"
        };
        QVERIFY(writePdf(path, objects));
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        QApplication::processEvents();
        auto *dock = window->findChild<QDockWidget *>("outlineDock");
        QVERIFY(dock->isVisible());
        auto *view = window->findChild<DocumentView *>();
        QTest::keyClick(view, Qt::Key_Tab); // Focuses the visible outline.
        QTest::keyClick(window->findChild<QTreeWidget *>("documentOutline"), Qt::Key_Tab);
        QVERIFY(dock->isHidden());
        QTest::keyClick(view, Qt::Key_Tab);
        QVERIFY(dock->isVisible());
        QVERIFY(dock->toggleViewAction()->isEnabled());
        auto *scroll = window->findChild<DocumentView *>();
        auto *tree = window->findChild<QTreeWidget *>("documentOutline");
        QVERIFY(tree->hasFocus());
        QTest::keyClick(tree, Qt::Key_Escape); // Back to the page; the outline stays open.
        QVERIFY(scroll->hasFocus());
        QVERIFY(dock->isVisible());
        QCOMPARE(tree->topLevelItemCount(), 2);
        auto *chapter = tree->topLevelItem(0);
        QCOMPARE(chapter->text(0), QString("Chapter"));
        QCOMPARE(chapter->childCount(), 1);
        auto *section = chapter->child(0);
        QCOMPARE(tree->currentItem(), chapter);
        chapter->setExpanded(false);
        QTest::keyClick(scroll, Qt::Key_J, Qt::ShiftModifier);
        QCOMPARE(tree->currentItem(), section);
        QTest::keyClick(scroll, Qt::Key_K, Qt::ShiftModifier);
        QCOMPARE(window->currentPage(), 0);
        QTest::keyClick(scroll, Qt::Key_L, Qt::ShiftModifier);
        QCOMPARE(window->currentPage(), 3);
        QTest::keyClick(scroll, Qt::Key_H, Qt::ShiftModifier);
        QCOMPARE(window->currentPage(), 0);
        QTest::keyClick(scroll, Qt::Key_J, Qt::ShiftModifier);
        QCOMPARE(tree->currentItem(), section);
        QVERIFY(chapter->isExpanded());
        QVERIFY(scroll->hasFocus());
        QVERIFY(section->font(0).bold());
        QCOMPARE(section->background(0), tree->palette().brush(QPalette::Active, QPalette::Highlight));
        QVERIFY(!chapter->data(0, Qt::BackgroundRole).isValid());
        scroll->verticalScrollBar()->setValue(scroll->pageCanvas(2)->y());
        QCOMPARE(window->currentPage(), 2);
        QCOMPARE(tree->currentItem(), section);
        perform(*window, "4G");
        QCOMPARE(tree->currentItem(), tree->topLevelItem(1));
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
            tree->visualItemRect(section).center());
        QCOMPARE(window->currentPage(), 1);
        QVERIFY(window->openDocument(pdf_)); // Opens in a second tab.
        auto *plainDock = window->findChild<QDockWidget *>("outlineDock");
        QVERIFY(!plainDock->isVisible());
        QVERIFY(!plainDock->toggleViewAction()->isEnabled());
        QTest::keyClick(window->findChild<DocumentView *>(), Qt::Key_Tab);
        QVERIFY(!plainDock->isVisible());
        QVERIFY(window->openDocument(path));
        QVERIFY(dock->isVisible());
    }
    void outlineTracksPositionsWithinPage() {
        const auto path = directory_.filePath("sections.pdf");
        QVERIFY(writePdf(path, {
            "<< /Type /Catalog /Pages 2 0 R /Outlines 4 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 2400] /Resources << >> >>",
            "<< /Type /Outlines /First 5 0 R /Last 6 0 R /Count 2 >>",
            "<< /Title (First) /Parent 4 0 R /Dest [3 0 R /XYZ 0 2400 null] /Next 6 0 R >>",
            "<< /Title (Second) /Parent 4 0 R /Dest [3 0 R /XYZ 0 1200 null] /Prev 5 0 R >>"
        }));
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        auto *view = window->findChild<DocumentView *>();
        auto *tree = window->findChild<QTreeWidget *>();
        QCOMPARE(tree->currentItem(), tree->topLevelItem(0));
        view->verticalScrollBar()->setValue(view->pageCanvas(0)->y() + view->pageCanvas(0)->height() / 2 + 5);
        QCOMPARE(tree->currentItem(), tree->topLevelItem(1));
        view->verticalScrollBar()->setValue(0);
        QCOMPARE(tree->currentItem(), tree->topLevelItem(0));
        QTest::keyClick(view, Qt::Key_J, Qt::ShiftModifier);
        QCOMPARE(tree->currentItem(), tree->topLevelItem(1));
        const int sectionTop = view->verticalScrollBar()->value();
        QVERIFY(sectionTop > 0);
        QTest::keyClicks(view, "''");
        QCOMPARE(view->verticalScrollBar()->value(), 0);
        QTest::keyClicks(view, "''");
        QCOMPARE(view->verticalScrollBar()->value(), sectionTop);
        QTest::keyClick(view, Qt::Key_J, Qt::ShiftModifier);
        QCOMPARE(view->verticalScrollBar()->value(), sectionTop);
        QTest::keyClick(view, Qt::Key_K, Qt::ShiftModifier);
        QCOMPARE(tree->currentItem(), tree->topLevelItem(0));
        const int firstTop = view->verticalScrollBar()->value();
        QTest::keyClick(view, Qt::Key_K, Qt::ShiftModifier);
        QCOMPARE(view->verticalScrollBar()->value(), firstTop);
    }
    void fullPageKeysAndPageInput() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        QApplication::processEvents();
        auto *scroll = window->findChild<QScrollArea *>("pageScroll");
        for (int expected : {1, 2, 2}) {
            QTest::keyClick(scroll, Qt::Key_Space);
            QApplication::processEvents();
            QCOMPARE(window->currentPage(), expected);
            auto *view = qobject_cast<DocumentView *>(scroll);
            QCOMPARE(view->pageCanvas(expected)->mapTo(scroll->viewport(), QPoint{}).y(), 0);
        }
        for (int expected : {1, 0, 0}) {
            QTest::keyClick(scroll, Qt::Key_Space, Qt::ShiftModifier);
            QApplication::processEvents();
            QCOMPARE(window->currentPage(), expected);
            auto *view = qobject_cast<DocumentView *>(scroll);
            QCOMPARE(view->pageCanvas(expected)->mapTo(scroll->viewport(), QPoint{}).y(), 0);
        }
        QTest::keyClick(scroll, Qt::Key_J, Qt::ShiftModifier);
        QCOMPARE(window->currentPage(), 0);
        QTest::keyClick(scroll, Qt::Key_K, Qt::ShiftModifier);
        QCOMPARE(window->currentPage(), 0);
        // Space is plain text in fields.
        QTest::keyClicks(scroll, "z");
        auto *editing = window->findChild<QLineEdit *>("actionInput");
        QTest::keyClick(editing, Qt::Key_Space);
        QCOMPARE(editing->text(), QString(" "));
        QTest::keyClick(editing, Qt::Key_Escape);
        // A count moves several pages.
        perform(*window, "1G");
        QTest::keyClicks(scroll, "2");
        QTest::keyClick(scroll, Qt::Key_Space);
        QCOMPARE(window->currentPage(), 2);
        QTest::keyClicks(scroll, "2");
        QTest::keyClick(scroll, Qt::Key_Space, Qt::ShiftModifier);
        QCOMPARE(window->currentPage(), 0);
    }
    void spaceMovesByPairsInTwoPageView() {
        const auto path = directory_.filePath("five-pages.pdf");
        {
            QPdfWriter writer(path);
            QPainter painter(&writer);
            for (int i = 0; i < 5; ++i) {
                if (i) QVERIFY(writer.newPage());
                painter.drawText(50, 80, QString("Page %1").arg(i + 1));
            }
        }
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        auto *view = window->findChild<DocumentView *>();
        perform(*window, "s");
        // Rows are the cover alone, then pages 2–3 and 4–5.
        const auto press = [view](Qt::KeyboardModifiers modifiers) {
            const int before = view->verticalScrollBar()->value();
            QTest::keyClick(view, Qt::Key_Space, modifiers);
            return view->verticalScrollBar()->value() - before;
        };
        QVERIFY(press(Qt::NoModifier) > 0);
        QCOMPARE(window->currentPage(), 1);
        QVERIFY(press(Qt::NoModifier) > 0);
        QCOMPARE(window->currentPage(), 3);
        QCOMPARE(press(Qt::NoModifier), 0);
        QCOMPARE(window->currentPage(), 3);
        QVERIFY(press(Qt::ShiftModifier) < 0);
        QCOMPARE(window->currentPage(), 1);
        QVERIFY(press(Qt::ShiftModifier) < 0);
        QCOMPARE(window->currentPage(), 0);
        perform(*window, "s");
        QTest::keyClick(view, Qt::Key_Space);
        QCOMPARE(window->currentPage(), 1);
        QTest::keyClick(view, Qt::Key_Space);
        QCOMPARE(window->currentPage(), 2);
    }
    void scrollStepsFollowZoomAndCounts() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        auto *bar = view->verticalScrollBar();
        perform(*window, "z 200");
        bar->setValue(0);
        // A step covers the same part of the page at every zoom.
        QTest::keyClicks(view, "j");
        QCOMPARE(bar->value(), 96);
        QTest::keyClicks(view, "k");
        QCOMPARE(bar->value(), 0);
        QTest::keyClicks(view, "3j");
        QCOMPARE(bar->value(), 3 * 96);
        // Holding a key scrolls with the keyboard's auto-repeat.
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_J, Qt::NoModifier, "j", true);
        QApplication::sendEvent(view, &repeat);
        QCOMPARE(bar->value(), 4 * 96);
    }
    void homeEndAndCenteringKeys() {
        const auto path = directory_.filePath("home-end.pdf");
        {
            QPdfWriter writer(path);
            QPainter painter(&writer);
            for (int i = 0; i < 5; ++i) {
                if (i) QVERIFY(writer.newPage());
                painter.drawText(50, 80, QString("Page %1").arg(i + 1));
            }
        }
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        auto *view = window->findChild<DocumentView *>();
        QTest::keyClick(view, Qt::Key_End);
        QCOMPARE(window->currentPage(), 4);
        QTest::keyClick(view, Qt::Key_Home);
        QCOMPARE(window->currentPage(), 0);
        QTest::keyClicks(view, "3");
        QTest::keyClick(view, Qt::Key_Home); // With a count, like 3gg.
        QCOMPARE(window->currentPage(), 2);
        // 0 centers the page after scrolling sideways at a high zoom.
        perform(*window, "z 300");
        auto *bar = view->horizontalScrollBar();
        QVERIFY(bar->maximum() > 0);
        bar->setValue(0);
        QTest::keyClicks(view, "0");
        const auto *page = view->pageCanvas(window->currentPage());
        const int pageCenter = page->mapTo(view->viewport(), QPoint{}).x() + page->width() / 2;
        QVERIFY(std::abs(pageCenter - view->viewport()->width() / 2) <= 1);
        // A 0 after a digit is still part of a count.
        perform(*window, "1G");
        QTest::keyClicks(view, "10");
        QTest::keyClick(view, Qt::Key_End);
        QCOMPARE(window->currentPage(), 4); // Past the end, so the last page.
        // In a focused panel, Home and End move within the list.
        perform(*window, "b First");
        perform(*window, "2G");
        perform(*window, "b Second");
        perform(*window, "B");
        auto *list = window->findChild<QListWidget *>("bookmarksList");
        QVERIFY(list->hasFocus());
        QTest::keyClick(list, Qt::Key_End);
        QCOMPARE(list->currentRow(), 1);
        QTest::keyClick(list, Qt::Key_Home);
        QCOMPARE(list->currentRow(), 0);
        QCOMPARE(window->currentPage(), 1);
    }
    void keymapResolvesSequencesAndContexts() {
        QStringList ran;
        Keymap keys;
        keys.add("j", "Scroll down", [&] { ran.append("j"); });
        keys.add("gg", "First page", [&] { ran.append("gg"); }).withHint("first page");
        keys.add("gp", "Enter a page", [&] { ran.append("gp"); });
        keys.add("<Space>", "Next page", [&] { ran.append("space"); }).requireDocument();
        keys.add("<C-Tab>", "Bookmarks", [&] { ran.append("bookmarks"); }).allowWhileEditing();
        keys.add("o", "Open", [&] { ran.append("o"); }).noRepeat();
        const auto press = [&](const QString &key, bool hasDocument, bool editing, bool autoRepeat) {
            const auto result = keys.press(key, {hasDocument, editing, autoRepeat});
            if (result.action) result.action();
            return result.result;
        };
        QCOMPARE(press("j", true, false, false), Keymap::Result::Handled);
        QCOMPARE(press("g", true, false, false), Keymap::Result::Pending);
        QCOMPARE(keys.pendingHint(), QString("g: g first page · p Enter a page · Esc cancel"));
        // A held key neither completes nor drops the pending sequence.
        QCOMPARE(press("g", true, false, true), Keymap::Result::Handled);
        QVERIFY(keys.isPending());
        QCOMPARE(press("g", true, false, false), Keymap::Result::Handled);
        QCOMPARE(press("g", true, false, false), Keymap::Result::Pending);
        QCOMPARE(press("q", true, false, false), Keymap::Result::Invalid);
        QVERIFY(!keys.isPending());
        QCOMPARE(press("<Space>", false, false, false), Keymap::Result::Unbound);
        QCOMPARE(press("<Space>", true, false, false), Keymap::Result::Handled);
        QCOMPARE(press("j", true, true, false), Keymap::Result::Unbound);
        QCOMPARE(press("<C-Tab>", true, true, false), Keymap::Result::Handled);
        QCOMPARE(press("o", true, false, true), Keymap::Result::Handled);
        QCOMPARE(press("x", true, false, false), Keymap::Result::Unbound);
        QCOMPARE(ran, QStringList({"j", "gg", "space", "bookmarks"}));
    }
    void keymapCountsAndGroupedHints() {
        int received = -1;
        Keymap keys;
        keys.addCounted("j", "Scroll down", [&](int count) { received = count; });
        for (QChar letter : {QChar('a'), QChar('b'), QChar('c')})
            keys.add(QStringLiteral("m") + letter, "Mark", [] {}).withHint("mark this position");
        const auto press = [&](const QString &key) {
            const auto result = keys.press(key, {true, false, false});
            if (result.action) result.action();
            return result.result;
        };
        QCOMPARE(press("1"), Keymap::Result::Pending);
        QCOMPARE(press("2"), Keymap::Result::Pending);
        QCOMPARE(keys.pendingKeys(), QString("12"));
        QVERIFY(keys.pendingHint().startsWith("12: count"));
        QCOMPARE(press("j"), Keymap::Result::Handled);
        QCOMPARE(received, 12);
        QCOMPARE(press("j"), Keymap::Result::Handled);
        QCOMPARE(received, 0); // No count typed.
        QCOMPARE(press("0"), Keymap::Result::Unbound); // 0 only continues a count.
        QCOMPARE(press("m"), Keymap::Result::Pending);
        QCOMPARE(keys.pendingHint(), QString("m: a–c mark this position · Esc cancel"));
        keys.cancel();
        QCOMPARE(press("5"), Keymap::Result::Pending);
        QCOMPARE(press("y"), Keymap::Result::Invalid);
        QVERIFY(!keys.isPending());
    }
    void vimStyleTabsMarksAndQuit() {
        QStringList paths;
        for (const auto &name : {"vim-one.pdf", "vim-two.pdf", "vim-three.pdf"}) {
            paths.append(directory_.filePath(name));
            QVERIFY(QFile::copy(pdf_, paths.last()));
        }
        AppWindow window;
        activate(window);
        for (const auto &path : paths) QVERIFY(window->openDocument(path));
        auto *bar = window.tabs.findChild<QTabBar *>("documentTabs");
        const auto keys = [&](const QString &text) {
            QTest::keyClicks(window->findChild<DocumentView *>(), text);
        };
        QCOMPARE(bar->currentIndex(), 2);
        keys("gt");
        QCOMPARE(bar->currentIndex(), 0); // Wraps around.
        keys("gT");
        QCOMPARE(bar->currentIndex(), 2);
        keys("2gt");
        QCOMPARE(bar->currentIndex(), 1);
        keys("9gt");
        QCOMPARE(bar->currentIndex(), 1);
        QVERIFY(window->statusBar()->currentMessage().contains("no tab 9"));
        // A mark returns to its exact position and lasts while the tab is reopened.
        keys("2G");
        auto *view = window->findChild<DocumentView *>();
        view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() + 40);
        const int marked = view->verticalScrollBar()->value();
        keys("ma");
        keys("gg");
        QCOMPARE(window->currentPage(), 0);
        keys("'a");
        QCOMPARE(window->currentPage(), 1);
        QCOMPARE(view->verticalScrollBar()->value(), marked);
        keys("'b");
        QVERIFY(window->statusBar()->currentMessage().contains("Mark b is not set"));
        keys("2x");
        QCOMPARE(bar->count(), 2);
        QTest::keyClick(window->findChild<DocumentView *>(), Qt::Key_X, Qt::ShiftModifier);
        QCOMPARE(bar->tabToolTip(bar->currentIndex()), QString("vim-two.pdf"));
        keys("gg'a");
        QCOMPARE(window->currentPage(), 1);
        // Search: N goes back like p.
        QTest::keyClicks(window->findChild<DocumentView *>(), "/");
        auto *find = window->findChild<QLineEdit *>("findInput");
        QTest::keyClicks(find, "Readable");
        QTest::keyClick(find, Qt::Key_Return);
        auto *status = window->findChild<QLabel *>("findStatus");
        QTRY_VERIFY(status->text().startsWith("Match 2 of 3"));
        QTest::keyClick(window->findChild<DocumentView *>(), Qt::Key_N, Qt::ShiftModifier);
        QVERIFY(status->text().startsWith("Match 1 of 3"));
        QTest::keyClick(window->findChild<DocumentView *>(), Qt::Key_Escape);
        // q alone does not quit; qq does.
        keys("q");
        QVERIFY(window.tabs.isVisible());
        QVERIFY(window->statusBar()->currentMessage().contains("q quit"));
        keys("q");
        QVERIFY(!window.tabs.isVisible());
    }
    void keyNamesFollowBindingSpelling() {
        const auto name = [](int key, Qt::KeyboardModifiers modifiers, const QString &text = {}) {
            return keyName(QKeyEvent(QEvent::KeyPress, key, modifiers, text));
        };
        QCOMPARE(name(Qt::Key_J, Qt::NoModifier, "j"), QString("j"));
        QCOMPARE(name(Qt::Key_G, Qt::ShiftModifier, "g"), QString("G"));
        QCOMPARE(name(Qt::Key_Apostrophe, Qt::NoModifier, "'"), QString("'"));
        QCOMPARE(name(Qt::Key_Space, Qt::ShiftModifier, " "), QString("<S-Space>"));
        QCOMPARE(name(Qt::Key_Backtab, Qt::ShiftModifier), QString("<S-Tab>"));
        QCOMPARE(name(Qt::Key_Tab, Qt::ControlModifier), QString("<C-Tab>"));
        QCOMPARE(name(Qt::Key_1, Qt::AltModifier, "1"), QString("<A-1>"));
        QCOMPARE(name(Qt::Key_0, Qt::ControlModifier | Qt::KeypadModifier), QString("<C-0>"));
        QCOMPARE(name(Qt::Key_BracketLeft, Qt::ControlModifier, "\x1b"), QString("<C-[>"));
        QCOMPARE(name(Qt::Key_BraceRight, Qt::ShiftModifier, "}"), QString("}"));
        QCOMPARE(name(Qt::Key_Shift, Qt::ShiftModifier), QString());
        QCOMPARE(name(Qt::Key_C, Qt::ControlModifier), QString("<C-c>"));
        QCOMPARE(name(Qt::Key_Home, Qt::NoModifier), QString("<Home>"));
        QCOMPARE(keyLabel("<End>"), QString("End"));
        QCOMPARE(keyLabel("<C-Tab>"), QString("Ctrl+Tab"));
        QCOMPARE(keyLabel("<S-Space>"), QString("Shift+Space"));
        QCOMPARE(keyLabel("gg"), QString("gg"));
    }
    void inlineValidationAndPrefixContexts() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        auto *input = window->findChild<QLineEdit *>("actionInput");
        QTest::keyClicks(view, ":");
        QVERIFY(!input->isVisible());
        QTest::keyClicks(view, "g");
        QVERIFY(window->statusBar()->currentMessage().contains("g first page"));
        // Ctrl+[ cancels like Esc.
        QTest::keyClick(view, Qt::Key_BracketLeft, Qt::ControlModifier);
        QVERIFY(window->statusBar()->currentMessage().isEmpty());
        QTest::keyClicks(view, "z");
        QVERIFY(input->hasFocus());
        QTest::keyClicks(input, "invalid");
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(window->statusBar()->currentMessage().contains("zoom percentage"));
        QCOMPARE(input->selectedText(), QString("invalid"));
        QTest::keyClick(input, Qt::Key_Escape);
        QVERIFY(view->hasFocus());
        QTest::keyClicks(view, "gq");
        QVERIFY(window->isVisible());
        QVERIFY(window->statusBar()->currentMessage().contains("Unknown keys: gq"));
        QTest::keyClick(view, Qt::Key_Z, Qt::ShiftModifier);
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(window->statusBar()->currentMessage().isEmpty());
        // Ctrl+[ also closes a field.
        QTest::keyClicks(view, "z");
        QVERIFY(input->isVisible());
        QTest::keyClick(input, Qt::Key_BracketLeft, Qt::ControlModifier);
        QVERIFY(!input->isVisible());
        QVERIFY(view->hasFocus());
        perform(*window, "2G");
        QCOMPARE(window->currentPage(), 1);
        QTest::keyClicks(view, "o");
        QVERIFY(!QApplication::activeModalWidget());
        QTest::keyClicks(input, "xq:");
        QCOMPARE(input->text(), QString("xq:"));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(input->hasFocus());
        QVERIFY(window->statusBar()->currentMessage().contains("Could not open"));
        QCOMPARE(window->currentPage(), 1);
        QTest::keyClick(input, Qt::Key_Escape);
        QVERIFY(window->isVisible());
    }
    void chapterNavigationAndOutlineFocus() {
        const QString path = directory_.filePath("chapters.pdf");
        const QList<QByteArray> objects = {
            "<< /Type /Catalog /Pages 2 0 R /Outlines 8 0 R >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R 6 0 R 7 0 R] /Count 5 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << >> >>",
            "<< /Type /Outlines /First 9 0 R /Last 16 0 R /Count 8 >>",
            "<< /Title (Opening) /Parent 8 0 R /Next 11 0 R /Dest [3 0 R /Fit] /First 10 0 R /Last 10 0 R /Count 1 >>",
            "<< /Title (Subsection) /Parent 9 0 R /Dest [4 0 R /Fit] >>",
            "<< /Title (Middle) /Parent 8 0 R /Prev 9 0 R /Next 13 0 R /First 12 0 R /Last 12 0 R /Count 1 >>",
            "<< /Title (Middle section) /Parent 11 0 R /Dest [5 0 R /Fit] >>",
            "<< /Title (Final) /Parent 8 0 R /Prev 11 0 R /Next 14 0 R /Dest [7 0 R /Fit] >>",
            "<< /Title (Duplicate) /Parent 8 0 R /Prev 13 0 R /Next 15 0 R /Dest [7 0 R /Fit] >>",
            "<< /Title (External) /Parent 8 0 R /Prev 14 0 R /Next 16 0 R /A << /S /GoToR /F (other.pdf) /D [0 /Fit] >> >>",
            "<< /Title (Broken) /Parent 8 0 R /Prev 15 0 R /Dest [99 0 R /Fit] >>"
        };
        QVERIFY(writePdf(path, objects));
        Document document;
        QString error;
        QVERIFY(document.open(path, error));
        const auto chapters = document.chapters();
        QCOMPARE(chapters.size(), 4); // Sections, external links and broken links are excluded.
        QCOMPARE(chapters[0].title, QString("Opening"));
        QCOMPARE(chapters[1].title, QString("Middle"));
        QCOMPARE(chapters[1].page, 2); // Group heading falls back to its first local section.
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        QApplication::processEvents();
        auto *scroll = window->findChild<QScrollArea *>("pageScroll");
        for (int expected : {2, 4, 4}) {
            QTest::keyClick(scroll, Qt::Key_L, Qt::ShiftModifier);
            QCOMPARE(window->currentPage(), expected);
        }
        for (int expected : {2, 0, 0}) {
            QTest::keyClick(scroll, Qt::Key_H, Qt::ShiftModifier);
            QCOMPARE(window->currentPage(), expected);
        }
        perform(*window, "4G");
        QTest::keyClick(scroll, Qt::Key_H, Qt::ShiftModifier);
        QCOMPARE(window->currentPage(), 2); // From inside a chapter, return to its start.
        perform(*window, "1G");
        perform(*window, "2L"); // A count moves several chapters.
        QCOMPARE(window->currentPage(), 4);
        perform(*window, "H");
        QCOMPARE(window->currentPage(), 2);
        // Tab shows the outline with focus, Esc returns to the page, and Tab on the
        // focused outline hides it.
        auto *dock = window->findChild<QDockWidget *>("outlineDock");
        auto *outline = window->findChild<QTreeWidget *>("documentOutline");
        dock->hide();
        QTest::keyClick(scroll, Qt::Key_Tab);
        QVERIFY(dock->isVisible());
        QVERIFY(outline->hasFocus());
        QTest::keyClick(outline, Qt::Key_Escape);
        QVERIFY(scroll->hasFocus());
        QVERIFY(dock->isVisible());
        QTest::keyClick(scroll, Qt::Key_Tab);
        QVERIFY(outline->hasFocus());
        QTest::keyClick(outline, Qt::Key_Tab);
        QVERIFY(dock->isHidden());
        QVERIFY(scroll->hasFocus());
        QVERIFY(window->openDocument(pdf_)); // Opens in a second tab.
        QTest::keyClick(window->findChild<DocumentView *>(), Qt::Key_Tab);
        QVERIFY(window->statusBar()->currentMessage().contains("no outline"));
    }
    void zoomInputSetsExactPercentage() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        const int width = view->pageCanvas(0)->width();
        perform(*window, "z 175%");
        QVERIFY(std::abs(view->pageCanvas(0)->width() - width * 1.75) <= 2);
        perform(*window, "z %125");
        QVERIFY(std::abs(view->pageCanvas(0)->width() - width * 1.25) <= 2);
        const int unchanged = view->pageCanvas(0)->width();
        perform(*window, "z 601");
        QCOMPARE(view->pageCanvas(0)->width(), unchanged);
        QVERIFY(window->findChild<QLineEdit *>("actionInput")->isVisible());
    }
    void controlWheelZoomsPastThreeHundredPercent() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        auto *page = view->pageCanvas(0);
        const int originalHeight = page->height();
        auto wheel = [page](int delta, Qt::KeyboardModifiers modifiers) {
            const QPoint position(50, 50);
            QWheelEvent event(position, page->mapToGlobal(position), {}, QPoint(0, delta),
                Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
            QApplication::sendEvent(page, &event);
        };
        wheel(8 * 120, Qt::ControlModifier);
        const int heightAtThreeHundred = page->height();
        QVERIFY(heightAtThreeHundred > originalHeight);
        wheel(120, Qt::ControlModifier);
        QVERIFY(page->height() > heightAtThreeHundred);
        wheel(-120, Qt::ControlModifier);
        QCOMPARE(page->height(), heightAtThreeHundred);
        wheel(-120, Qt::NoModifier);
        QCOMPARE(page->height(), heightAtThreeHundred);
        wheel(20 * 120, Qt::ControlModifier);
        QVERIFY(std::abs(page->height() - 6 * originalHeight) <= 3);
    }
    void continuousPagesAndAnnotations() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        QApplication::processEvents();
        auto *first = view->pageCanvas(0);
        auto *second = view->pageCanvas(1);
        const int boundary = first->y() + first->height();
        view->verticalScrollBar()->setValue(boundary - view->viewport()->height() / 2);
        QApplication::processEvents();
        const QRect viewport = view->viewport()->rect();
        QVERIFY(viewport.intersects(QRect(first->mapTo(view->viewport(), QPoint{}), first->size())));
        QVERIFY(viewport.intersects(QRect(second->mapTo(view->viewport(), QPoint{}), second->size())));
        QTRY_VERIFY(first->hasImage());
        QTRY_VERIFY(second->hasImage());
        const int oldScroll = view->verticalScrollBar()->value();
        QTest::keyClicks(view, "j");
        QCOMPARE(view->verticalScrollBar()->value(), oldScroll + 48);
        QTest::keyClicks(view, "k");
        QCOMPARE(view->verticalScrollBar()->value(), oldScroll);
        const QPoint center = view->viewport()->rect().center();
        QWheelEvent wheel(center, view->viewport()->mapToGlobal(center), {}, QPoint(0, -120),
            Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(view->viewport(), &wheel);
        QVERIFY(view->verticalScrollBar()->value() > oldScroll);
        view->verticalScrollBar()->setValue(second->y());
        QApplication::processEvents();
        QCOMPARE(window->currentPage(), 1);
        QSignalSpy annotations(view, &DocumentView::annotationCreated);
        action(*window, "Highlight")->trigger();
        drag(*second, {50, 70}, {200, 140});
        QCOMPARE(annotations.count(), 1);
        const auto mark = qvariant_cast<Annotation>(annotations.takeFirst()[0]);
        QCOMPARE(mark.page, 1);
        QCOMPARE(mark.points.first(), QPointF(50.0 / second->width(), 70.0 / second->height()));
        action(*window, "Navigate [Esc]")->trigger();
        view->verticalScrollBar()->setValue(second->y() + 100);
        const double offset = double(view->verticalScrollBar()->value() - second->y()) / second->height();
        QTest::keyClicks(view, "+");
        QApplication::processEvents();
        QCOMPARE(window->currentPage(), 1);
        const double resizedOffset = double(view->verticalScrollBar()->value() - second->y()) / second->height();
        QVERIFY(std::abs(offset - resizedOffset) < .003);
        // The annotation remains attached to page 2 after zoom, theme and scrolling.
        perform(*window, "T dark");
        QSignalSpy erased(view, &DocumentView::annotationEraseRequested);
        action(*window, "Eraser")->trigger();
        QTest::mouseClick(second, Qt::LeftButton, Qt::NoModifier,
            {qRound(.12 * second->width()), qRound(.08 * second->height())});
        QCOMPARE(erased.count(), 1);
        action(*window, "Undo")->trigger();
        const auto screenshots = qEnvironmentVariable("LUCUBRA_TEST_SCREENSHOT_DIR");
        if (!screenshots.isEmpty()) {
            view->verticalScrollBar()->setValue(first->y() + first->height() - view->viewport()->height() / 2);
            QApplication::processEvents();
            QVERIFY(window->grab().save(screenshots + "/continuous.png"));
        }
    }
    void nearbyPagesOnlyAndMixedSizes() {
        const QString path = directory_.filePath("long.pdf");
        {
            QPdfWriter writer(path);
            writer.setResolution(96);
            QPainter painter(&writer);
            for (int i = 0; i < 12; ++i) {
                if (i) QVERIFY(writer.newPage());
                painter.drawText(50, 80, QString("Page %1").arg(i + 1));
            }
        }
        Document document;
        QString error;
        QVERIFY(document.open(path, error));
        DocumentView view;
        view.resize(700, 600);
        view.show();
        view.setDocument(&document);
        QApplication::processEvents();
        QTRY_VERIFY(view.pageCanvas(0)->hasImage());
        QVERIFY(!view.pageCanvas(10)->hasImage());
        view.goToPage(10);
        QApplication::processEvents();
        QCOMPARE(view.currentPage(), 10);
        QTRY_VERIFY(view.pageCanvas(10)->hasImage());
        QVERIFY(!view.pageCanvas(0)->hasImage());
        int loaded = 0;
        for (auto *canvas : view.findChildren<PageCanvas *>()) if (canvas->hasImage()) ++loaded;
        QVERIFY(loaded <= 4);
        view.setZoom(.5);
        view.goToPage(11, true);
        QCOMPARE(view.verticalScrollBar()->value(), view.verticalScrollBar()->maximum());
        QCOMPARE(view.currentPage(), 11);
        const QString mixedPath = directory_.filePath("mixed.pdf");
        QVERIFY(writePdf(mixedPath, {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 500] /Resources << >> >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 250] /Resources << >> >>"
        }));
        QVERIFY(document.open(mixedPath, error));
        view.setDocument(&document);
        QCOMPARE(view.findChildren<PageCanvas *>().size(), 2);
        QVERIFY(view.pageCanvas(0)->height() > view.pageCanvas(1)->height());
        QVERIFY(view.pageCanvas(0)->width() < view.pageCanvas(1)->width());
        QCOMPARE(view.pageCanvas(0)->geometry().center().x(), view.pageCanvas(1)->geometry().center().x());
        view.resize(1000, 900);
        QApplication::processEvents();
        QTRY_VERIFY(view.pageCanvas(0)->hasImage());
        QTRY_VERIFY(view.pageCanvas(1)->hasImage());
    }
    void renderingReusesRastersAndRejectsObsoleteResults() {
        Document document;
        QString error;
        QVERIFY(document.open(pdf_, error));
        DocumentView view;
        view.resize(700, 600);
        view.show();
        view.setZoom(3);
        view.setDocument(&document);
        QVERIFY(view.isRendering());
        waitForRendering(&view);
        auto *page = view.pageCanvas(0);
        const auto originalKey = page->originalImage().cacheKey();
        QSignalSpy finished(view.findChild<PageRenderer *>(), &PageRenderer::finished);
        view.setTwoPageView(true);
        view.rotatePages(1);
        view.setTwoPageView(false);
        waitForRendering(&view);
        QCOMPARE(page->originalImage().cacheKey(), originalKey);
        QCOMPARE(finished.count(), 0);

        // Filtering uses the existing raster and returns to the original colors exactly.
        view.setTheme(PageCanvas::Theme::Dark);
        QVERIFY(view.isRendering());
        QCOMPARE(finished.count(), 0);
        waitForRendering(&view);
        QCOMPARE(page->originalImage().cacheKey(), originalKey);
        view.setTheme(PageCanvas::Theme::Light);
        waitForRendering(&view);
        QCOMPARE(page->originalImage().cacheKey(), originalKey);

        // Replace the document while a high-resolution job and a theme change are pending.
        view.setZoom(6);
        view.setTheme(PageCanvas::Theme::Burgundy);
        const auto replacement = directory_.filePath("replacement-render.pdf");
        QVERIFY(writePdf(replacement, {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 150] /Resources << >> >>"
        }));
        QVERIFY(document.open(replacement, error));
        view.setDocument(&document);
        view.setZoom(1);
        view.setTheme(PageCanvas::Theme::Light);
        waitForRendering(&view);
        QCOMPARE(view.findChildren<PageCanvas *>().size(), 1);
        QCOMPARE(view.pageCanvas(0)->originalImage(), document.render(0, 1));
        QCOMPARE(view.currentPage(), 0);

        // Destroying a view cancels its worker before its resources are released.
        auto *closing = new DocumentView;
        closing->setDocument(&document);
        closing->setZoom(6);
        closing->setTheme(PageCanvas::Theme::Dark);
        delete closing;
    }
    void floatingIconToolsAndThemes() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        QApplication::processEvents();
        QVERIFY(window->findChildren<QToolBar *>().isEmpty());
        auto *view = window->findChild<DocumentView *>();
        auto *canvas = view->pageCanvas(0);
        auto *menu = window->findChild<QMenu *>("annotationMenu");
        QVERIFY(menu);
        QVERIFY(!menu->isVisible());
        const QPoint at(100, 100);
        QContextMenuEvent context(QContextMenuEvent::Mouse, at, canvas->mapToGlobal(at));
        QApplication::sendEvent(canvas, &context);
        QApplication::processEvents();
        QVERIFY(menu->isVisible());
        const QStringList expectedTools{"Navigate [Esc]", "Highlight", "Draw", "Text", "Eraser", "Color…", "Undo", "Save"};
        QStringList toolNames;
        for (auto *button : menu->findChildren<QToolButton *>()) toolNames.append(button->defaultAction()->text());
        QCOMPARE(toolNames, expectedTools);
        QToolButton *highlight = nullptr;
        for (auto *button : menu->findChildren<QToolButton *>()) {
            QVERIFY(!button->icon().isNull());
            QCOMPARE(button->toolButtonStyle(), Qt::ToolButtonIconOnly);
            QVERIFY(!button->accessibleName().isEmpty());
            QVERIFY(!button->toolTip().isEmpty());
            if (button->defaultAction()->text() == "Highlight") highlight = button;
        }
        QVERIFY(highlight);
        const auto screenshots = qEnvironmentVariable("LUCUBRA_TEST_SCREENSHOT_DIR");
        if (!screenshots.isEmpty()) QVERIFY(menu->grab().save(screenshots + "/tools.png"));
        QTest::mouseClick(highlight, Qt::LeftButton);
        QVERIFY(!menu->isVisible());
        QVERIFY(action(*window, "Highlight")->isChecked());
        QSignalSpy marks(view, &DocumentView::annotationCreated);
        drag(*canvas, {50, 70}, {200, 140});
        QCOMPARE(marks.count(), 1);
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(action(*window, "Navigate [Esc]")->isChecked());
        QVERIFY(!window->findChild<QComboBox *>("readingTheme"));
        const auto windowPalette = window->palette();
        const auto menuPalette = menu->palette();
        const auto viewportPalette = view->viewport()->palette();
        for (int expected : {1, 2, 3, 0}) {
            QTest::keyClicks(view, "t");
            QCOMPARE(window->readingTheme(), expected);
        }
        QCOMPARE(window->palette(), windowPalette);
        QCOMPARE(menu->palette(), menuPalette);
        QCOMPARE(view->viewport()->palette(), viewportPalette);
        perform(*window, "T burgundy");
        QCOMPARE(window->readingTheme(), 3);
        perform(*window, "T dark");
        QCOMPARE(window->readingTheme(), 1);
        perform(*window, "t");
        QCOMPARE(window->readingTheme(), 2);
        perform(*window, "T unknown");
        QCOMPARE(window->readingTheme(), 2);
        auto *input = window->findChild<QLineEdit *>("actionInput");
        QVERIFY(input->isVisible());
        QTest::keyClick(input, Qt::Key_Escape);
        QTest::keyClicks(view, "a");
        QVERIFY(menu->isVisible());
        QTest::keyClicks(menu, "l");
        QCOMPARE(QApplication::focusWidget(), highlight);
        QTest::keyClick(menu, Qt::Key_Return);
        QVERIFY(action(*window, "Highlight")->isChecked());
        QTest::keyClicks(view, "a");
        QVERIFY(menu->isVisible());
        QTest::keyClicks(menu, "x");
        QVERIFY(!menu->isVisible());
        QVERIFY(action(*window, "Highlight")->isChecked());
    }
    void tabBarTracksReadingThemeAndRestoresSystemColors() {
        const auto originalPalette = QApplication::palette();
        const auto restore = qScopeGuard([&] { QApplication::setPalette(originalPalette); });
        auto systemPalette = originalPalette;
        const QColor systemBackground("#30343b");
        const QColor systemButton("#3a3e45");
        systemPalette.setColor(QPalette::Window, systemBackground);
        systemPalette.setColor(QPalette::Button, systemButton);
        systemPalette.setColor(QPalette::WindowText, Qt::white);
        QApplication::setPalette(systemPalette);

        const auto second = directory_.filePath("themed-tab.pdf");
        QVERIFY(QFile::copy(pdf_, second));
        TabbedReaderWindow window;
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        auto *bar = window.findChild<QTabBar *>("documentTabs");
        auto *stack = window.findChild<QStackedWidget *>("documentReaders");
        const auto active = [stack] { return qobject_cast<ReaderWindow *>(stack->currentWidget()); };
        QCOMPARE(window.palette().color(QPalette::Window), systemBackground);
        QVERIFY(window.openDocument(pdf_));
        auto *first = active();
        perform(*first, "T dark");
        QCOMPARE(window.palette().color(QPalette::Window), QColor("#17191e"));
        QVERIFY(window.openDocument(second));
        auto *other = active();
        QVERIFY(bar->isVisible());
        QCOMPARE(bar->palette().color(QPalette::Button), systemButton);
        perform(*other, "T burgundy");
        QCOMPARE(bar->palette().color(QPalette::Button), QColor("#21141d"));
        perform(*other, "1gt");
        QCOMPARE(bar->palette().color(QPalette::Button), QColor("#17191e"));
        perform(*first, "T light");
        QCOMPARE(window.palette().color(QPalette::Window), systemBackground);
        QCOMPARE(bar->palette().color(QPalette::Button), systemButton);
        perform(*first, "2gt");
        QCOMPARE(bar->palette().color(QPalette::Button), QColor("#21141d"));
        perform(*other, "1x");
        perform(*other, "x");
        QCOMPARE(window.palette().color(QPalette::Window), systemBackground);
    }
    void bookmarkTitleInputAndCancellation() {
        const auto path = directory_.filePath("toolbox-bookmarks.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        auto *view = window->findChild<DocumentView *>();
        auto *list = window->findChild<QListWidget *>("bookmarksList");
        perform(*window, "2G");
        QTest::keyClicks(view, "b");
        auto *title = window->findChild<QLineEdit *>("actionInput");
        QVERIFY(title->isVisible());
        QVERIFY(title->hasFocus());
        QVERIFY(!QApplication::activeModalWidget());
        QTest::keyClicks(title, "Review");
        QTest::keyClick(title, Qt::Key_Return);
        QVERIFY(!title->isVisible());
        QVERIFY(view->hasFocus());
        QCOMPARE(list->count(), 1);
        QCOMPARE(list->item(0)->text(), QString("1: Review (Page 2)"));
        auto *find = window->findChild<QLineEdit *>("findInput");
        QTest::keyClicks(view, "b");
        QVERIFY(title->hasFocus());
        QTest::keyClicks(title, "texto x");
        QTest::keyClick(title, Qt::Key_Return);
        QCOMPARE(list->count(), 2);
        QCOMPARE(list->item(1)->text(), QString("2: texto x (Page 2)"));
        QTest::keyClicks(view, "b");
        QTest::keyClicks(title, "Discard");
        QTest::keyClick(title, Qt::Key_Escape);
        QVERIFY(!title->isVisible());
        QVERIFY(view->hasFocus());
        QCOMPARE(list->count(), 2);
        QTest::keyClicks(view, "b");
        QVERIFY(title->text().isEmpty());
        QTest::keyClick(title, Qt::Key_Return);
        QCOMPARE(list->count(), 3);
        QCOMPARE(list->item(2)->text(), QString("3: Page 2"));
        // Cancelling a bookmark title preserves the active search.
        QTest::keyClicks(view, "/");
        QTest::keyClicks(find, "Readable");
        QTest::keyClick(find, Qt::Key_Return);
        QTRY_VERIFY(window->findChild<QLabel *>("findStatus")->text().startsWith("Match"));
        QTest::keyClicks(view, "b");
        QTest::keyClick(title, Qt::Key_Escape);
        QVERIFY(window->findChild<QLabel *>("findStatus")->isVisible());
        QTest::keyClick(view, Qt::Key_Escape);
    }
    void bookmarksKeepTheirNumbersAndPositions() {
        const auto path = directory_.filePath("bookmarks.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        int scroll = 0;
        {
            AppWindow window;
            activate(window);
            QVERIFY(window->openDocument(path));
            auto *view = window->findChild<DocumentView *>();
            perform(*window, "2G");
            view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() + 33);
            scroll = view->verticalScrollBar()->value();
            perform(*window, "b reler este trecho");
            perform(*window, "b");
            auto *dock = window->findChild<QDockWidget *>("bookmarksDock");
            QVERIFY(!dock->isVisible());
            auto *list = dock->findChild<QListWidget *>();
            // B shows the bookmarks with focus and hides them when they have focus.
            QTest::keyClick(view, Qt::Key_B, Qt::ShiftModifier);
            QVERIFY(dock->isVisible());
            QVERIFY(list->hasFocus());
            QTest::keyClick(list, Qt::Key_B, Qt::ShiftModifier);
            QVERIFY(dock->isHidden());
            QVERIFY(view->hasFocus());
            QTest::keyClick(view, Qt::Key_B, Qt::ShiftModifier);
            QVERIFY(dock->isVisible());
            QCOMPARE(window->dockWidgetArea(dock), Qt::RightDockWidgetArea);
            QCOMPARE(list->count(), 2);
            QCOMPARE(list->item(1)->text(), QString("2: Page 2"));
            perform(*window, "B");
            list->setCurrentRow(1);
            QTest::keyClicks(list, "r");
            auto *title = window->findChild<QLineEdit *>("actionInput");
            QVERIFY(title->hasFocus());
            title->setText("Important");
            QTest::keyClick(title, Qt::Key_Return);
            QTest::keyClicks(list, "r");
            title->setText("Discarded rename");
            QTest::keyClick(title, Qt::Key_Escape);
            QVERIFY(list->hasFocus());
            QVERIFY(list->currentItem()->text().contains("Important"));
            QTest::keyClicks(list, "g");
            QTest::keyClick(list, Qt::Key_Escape);
            QVERIFY(list->hasFocus());
            QTest::keyClick(list, Qt::Key_Escape);
            QVERIFY(view->hasFocus());
            QTest::keyClicks(view, "B");
            QVERIFY(list->hasFocus());
            list->setCurrentRow(0);
            QTest::keyClicks(list, "d");
            QCOMPARE(list->count(), 1);
            QCOMPARE(list->item(0)->text(), QString("2: Important (Page 2)"));
        }
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        perform(*window, "bookmark 2");
        QCOMPARE(window->currentPage(), 1);
        QCOMPARE(window->findChild<DocumentView *>()->verticalScrollBar()->value(), scroll);
        perform(*window, "1G");
        QTest::keyClick(window->findChild<DocumentView *>(), Qt::Key_2, Qt::ControlModifier);
        QCOMPARE(window->currentPage(), 1);
        deleteBookmark(*window, 2);
        perform(*window, "b");
        perform(*window, "B");
        auto *list = window->findChild<QListWidget *>("bookmarksList");
        QVERIFY(list->isVisible());
        QCOMPARE(list->count(), 1);
        QCOMPARE(list->item(0)->text(), QString("3: Page 2"));
        QVERIFY(list->hasFocus());
        QTest::keyClick(list, Qt::Key_B, Qt::ShiftModifier);
        QVERIFY(!list->isVisible());
        perform(*window, "bookmarks");
        QVERIFY(list->isVisible());
    }
    void restoreLastSessionWithViewSettings() {
        const auto cleanup = qScopeGuard([] {
            QSettings().remove("filterIntensity");
            QSettings().remove("filterContrast");
            QSettings().remove("filterSaturation");
        });
        QSettings().remove("lastSession");
        const auto second = directory_.filePath("session-second.pdf");
        QVERIFY(QFile::copy(pdf_, second));
        QSize savedPageSize;
        int savedScroll = 0;
        {
            TabbedReaderWindow window;
            window.show();
            window.activateWindow();
            QApplication::processEvents();
            QVERIFY(window.openDocument(pdf_));
            QVERIFY(window.openDocument(second));
            auto *stack = window.findChild<QStackedWidget *>("documentReaders");
            auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            perform(*reader, "T burgundy");
            perform(*reader, "s");
            perform(*reader, "r");
            perform(*reader, "2G");
            auto *view = reader->findChild<DocumentView *>();
            QTest::keyClicks(view, "+");
            view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() + 30);
            savedScroll = view->verticalScrollBar()->value();
            savedPageSize = view->pageCanvas(1)->size();
            QVERIFY(window.close());
        }
        TabbedReaderWindow window;
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        auto *welcome = window.findChild<QListWidget *>("welcomeRecentList");
        QVERIFY(welcome && welcome->isVisible());
        QCOMPARE(welcome->item(0)->text(), QString("0: Restore last session"));
        QVERIFY(welcome->item(1)->text().startsWith("1: "));
        QTest::keyClicks(welcome, "0");
        auto *bar = window.findChild<QTabBar *>("documentTabs");
        auto *stack = window.findChild<QStackedWidget *>("documentReaders");
        QCOMPARE(bar->count(), 2);
        QCOMPARE(bar->currentIndex(), 1);
        auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        QCOMPARE(reader->currentPage(), 1);
        auto *view = reader->findChild<DocumentView *>();
        QCOMPARE(view->rotation(), 1);
        QVERIFY(action(*reader, "Two-page view")->isChecked());
        QCOMPARE(reader->readingTheme(), 3);
        QVERIFY(view->pageCanvas(1)->width() > view->pageCanvas(1)->height());
        QCOMPARE(view->pageCanvas(1)->size(), savedPageSize);
        QCOMPARE(view->verticalScrollBar()->value(), savedScroll);
        perform(*reader, "3G");
        perform(*reader, "gs");
        QCOMPARE(bar->count(), 2);
        QCOMPARE(reader->currentPage(), 2);
        QSettings().remove("lastSession");
    }
    void restoreLoadsActiveTabBeforeRenderingAndPreservesPendingTabs() {
        const auto first = directory_.filePath("lazy-first.pdf");
        const auto second = directory_.filePath("lazy-second.pdf");
        QVERIFY(QFile::copy(pdf_, first));
        QVERIFY(QFile::copy(pdf_, second));
        const QVariantMap firstState{
            {"path", first}, {"page", 2}, {"scrollPosition", QPoint(40, 3600)},
            {"theme", 1}, {"zoom", 1.5}, {"rotation", 0}, {"twoPages", false},
            {"outlineVisible", false}, {"bookmarksVisible", true}
        };
        const QVariantMap secondState{
            {"path", second}, {"page", 1}, {"scrollPosition", QPoint(80, 1300)},
            {"theme", 3}, {"zoom", 1.5}, {"rotation", 1}, {"twoPages", true},
            {"outlineVisible", false}, {"bookmarksVisible", false}
        };
        QSettings().setValue("lastSession", QVariantMap{
            {"tabs", QVariantList{firstState, secondState}}, {"activeTab", 1}, {"tabBarEnabled", true}
        });
        {
            TabbedReaderWindow window;
            window.show();
            window.activateWindow();
            QApplication::processEvents();
            QTest::keyClicks(&window, "gs");
            auto *stack = window.findChild<QStackedWidget *>("documentReaders");
            auto *bar = window.findChild<QTabBar *>("documentTabs");
            QCOMPARE(bar->count(), 2);
            QCOMPARE(bar->currentIndex(), 1);
            QCOMPARE(bar->tabToolTip(0), QString("lazy-first.pdf"));
            auto *inactive = qobject_cast<ReaderWindow *>(stack->widget(1));
            auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            auto *view = reader->findChild<DocumentView *>();
            QVERIFY(!inactive->findChild<DocumentView *>()->pageCanvas(0));
            QVERIFY(!inactive->findChild<DocumentView *>()->isRendering());
            QCOMPARE(reader->currentPage(), 1);
            QCOMPARE(view->rotation(), 1);
            QCOMPARE(reader->readingTheme(), 3);
            QSignalSpy finished(view->findChild<PageRenderer *>(), &PageRenderer::finished);
            QVERIFY(view->isRendering());
            waitForRendering(view);
            QVERIFY(!finished.isEmpty());
            QCOMPARE(finished.first().at(0).toInt(), 1);
            QCOMPARE(qvariant_cast<PageCanvas::Theme>(finished.first().at(1)), PageCanvas::Theme::Burgundy);
            QVERIFY(!finished.first().at(4).toBool());
            // A session saved before visiting another tab retains its full saved state.
            QVERIFY(window.close());
            const auto saved = QSettings().value("lastSession").toMap().value("tabs").toList();
            QCOMPARE(saved.at(0).toMap(), firstState);
        }
        {
            TabbedReaderWindow window;
            window.show();
            window.activateWindow();
            QApplication::processEvents();
            QTest::keyClicks(&window, "gs");
            auto *stack = window.findChild<QStackedWidget *>("documentReaders");
            auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            QTest::keyClick(reader->findChild<DocumentView *>(), Qt::Key_1, Qt::AltModifier);
            reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            auto *view = reader->findChild<DocumentView *>();
            QCOMPARE(reader->currentPage(), 2);
            QCOMPARE(view->rotation(), 0);
            QCOMPARE(view->verticalScrollBar()->value(), 3600);
            QCOMPARE(view->horizontalScrollBar()->value(), 40);
            QCOMPARE(reader->readingTheme(), 1);
            QVERIFY(reader->findChild<QDockWidget *>("bookmarksDock")->isVisible());
            QSignalSpy finished(view->findChild<PageRenderer *>(), &PageRenderer::finished);
            waitForRendering(view);
            QVERIFY(!finished.isEmpty());
            QCOMPARE(finished.first().at(0).toInt(), 2);
            QCOMPARE(qvariant_cast<PageCanvas::Theme>(finished.first().at(1)), PageCanvas::Theme::Dark);
            QVERIFY(window.close());
        }
        QSettings().remove("lastSession");
    }
    void restoreFallsBackWhenTheSavedActivePdfIsInvalid() {
        const auto broken = directory_.filePath("broken-session.pdf");
        QFile file(broken);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("invalid PDF") > 0);
        file.close();
        QSettings().setValue("lastSession", QVariantMap{
            {"tabs", QVariantList{
                QVariantMap{{"path", pdf_}, {"page", 1}, {"scrollPosition", QPoint(0, 1200)}},
                QVariantMap{{"path", broken}, {"page", 0}}
            }},
            {"activeTab", 1}
        });
        TabbedReaderWindow window;
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        QTest::keyClicks(&window, "gs");
        auto *bar = window.findChild<QTabBar *>("documentTabs");
        auto *stack = window.findChild<QStackedWidget *>("documentReaders");
        QCOMPARE(bar->count(), 1);
        auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        QCOMPARE(reader->currentPage(), 1);
        QVERIFY(reader->statusBar()->currentMessage().contains("Could not reopen"));
        waitForRendering(reader->findChild<DocumentView *>());
        QSettings().remove("lastSession");
    }
    void quotesToggleJumpPositionPerTab() {
        const auto path = directory_.filePath("jump-other.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        TabbedReaderWindow window;
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        QVERIFY(window.openDocument(pdf_));
        auto *stack = window.findChild<QStackedWidget *>("documentReaders");
        auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        auto *view = reader->findChild<DocumentView *>();
        const auto position = [](DocumentView *v) {
            return QPoint(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value());
        };
        const auto start = position(view);
        QTest::keyClicks(view, "''");
        QCOMPARE(position(view), start);
        perform(*reader, "z 200");
        view->horizontalScrollBar()->setValue(120);
        view->verticalScrollBar()->setValue(270);
        const auto origin = position(view);
        perform(*reader, "3G");
        QTest::keyClicks(view, "j");
        const auto destination = position(view);
        QTest::keyClicks(view, "''");
        QCOMPARE(position(view), origin);
        QTest::keyClicks(view, "''");
        QCOMPARE(position(view), destination);
        // Typing quotes into a path field must leave the PDF position alone.
        QTest::keyClicks(view, "o");
        auto *input = reader->findChild<QLineEdit *>("actionInput");
        QTest::keyClicks(input, "''");
        QCOMPARE(input->text(), QString("''"));
        QCOMPARE(position(view), destination);
        QTest::keyClick(input, Qt::Key_Escape);
        QTest::keyClicks(view, "''");
        QCOMPARE(position(view), origin);
        QVERIFY(window.openDocument(path));
        auto *other = qobject_cast<ReaderWindow *>(stack->currentWidget());
        auto *otherView = other->findChild<DocumentView *>();
        const auto otherStart = position(otherView);
        perform(*other, "2G");
        const auto otherEnd = position(otherView);
        QTest::keyClicks(otherView, "''");
        QCOMPARE(position(otherView), otherStart);
        QTest::keyClick(otherView, Qt::Key_1, Qt::AltModifier);
        QTest::keyClicks(view, "''");
        QCOMPARE(position(view), destination);
        QTest::keyClick(view, Qt::Key_2, Qt::AltModifier);
        QTest::keyClicks(otherView, "''");
        QCOMPARE(position(otherView), otherEnd);
        // Bookmarks on the same page still record the precise origin.
        perform(*other, "b Here");
        otherView->verticalScrollBar()->setValue(otherEnd.y() + 140);
        const auto withinPage = position(otherView);
        perform(*other, "bookmark 1");
        QTest::keyClicks(otherView, "''");
        QCOMPARE(position(otherView), withinPage);
        // A search result participates in the same toggle.
        QTest::keyClicks(otherView, "/");
        auto *find = other->findChild<QLineEdit *>("findInput");
        QTest::keyClicks(find, "Readable");
        QTest::keyClick(find, Qt::Key_Return);
        auto *status = other->findChild<QLabel *>("findStatus");
        QTRY_VERIFY(status->text().startsWith("Match"));
        QTest::keyClicks(otherView, "''");
        QCOMPARE(position(otherView), withinPage);
    }
    void reopenClosedTabsWithReadingState() {
        const auto first = directory_.filePath("reopen-first.pdf");
        const auto second = directory_.filePath("reopen-second.pdf");
        QVERIFY(QFile::copy(pdf_, first));
        QVERIFY(QFile::copy(pdf_, second));
        TabbedReaderWindow window;
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        QVERIFY(window.openDocument(first));
        auto *stack = window.findChild<QStackedWidget *>("documentReaders");
        auto *bar = window.findChild<QTabBar *>("documentTabs");
        auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        perform(*reader, "T burgundy");
        perform(*reader, "s");
        perform(*reader, "z 150");
        perform(*reader, "r");
        perform(*reader, "2G");
        auto *view = reader->findChild<DocumentView *>();
        const QPoint position(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value());
        QTest::keyClicks(view, "x");
        QCOMPARE(bar->count(), 0);
        QVERIFY(window.openDocument(second));
        reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        QTest::keyClicks(reader->findChild<DocumentView *>(), "x");
        QCOMPARE(bar->count(), 0);
        auto *welcome = qobject_cast<ReaderWindow *>(stack->currentWidget());
        QTest::keyClick(welcome->findChild<QListWidget *>("welcomeRecentList"), Qt::Key_X, Qt::ShiftModifier);
        QCOMPARE(bar->count(), 1);
        QCOMPARE(bar->tabToolTip(0), QString("reopen-second.pdf"));
        reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        QTest::keyClick(reader->findChild<DocumentView *>(), Qt::Key_X, Qt::ShiftModifier);
        QCOMPARE(bar->count(), 2);
        QCOMPARE(bar->tabToolTip(1), QString("reopen-first.pdf"));
        reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        view = reader->findChild<DocumentView *>();
        QCOMPARE(reader->currentPage(), 1);
        QCOMPARE(view->rotation(), 1);
        QCOMPARE(reader->readingTheme(), 3);
        QVERIFY(action(*reader, "Two-page view")->isChecked());
        QCOMPARE(view->horizontalScrollBar()->value(), position.x());
        QCOMPARE(view->verticalScrollBar()->value(), position.y());
        QTest::keyClick(view, Qt::Key_X, Qt::ShiftModifier);
        QCOMPARE(bar->count(), 2);
        QTest::keyClicks(view, "o");
        auto *input = reader->findChild<QLineEdit *>("actionInput");
        QTest::keyClicks(input, "X");
        QVERIFY(input->text().endsWith("X"));
        QCOMPARE(bar->count(), 2);
    }
    void multiplePdfTabsKeepTheirState() {
        const auto second = directory_.filePath("The second PDF has a deliberately long title.pdf");
        const auto third = directory_.filePath("third-tab.pdf");
        QVERIFY(QFile::copy(pdf_, second));
        QVERIFY(QFile::copy(pdf_, third));
        TabbedReaderWindow window;
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        auto *bar = window.findChild<QTabBar *>("documentTabs");
        auto *stack = window.findChild<QStackedWidget *>("documentReaders");
        const auto active = [stack] { return qobject_cast<ReaderWindow *>(stack->currentWidget()); };
        QVERIFY(window.openDocument(pdf_));
        auto *first = active();
        QVERIFY(bar->isHidden());
        perform(*first, "2G");
        perform(*first, "T sepia");
        auto *firstView = first->findChild<DocumentView *>();
        QTest::keyClicks(firstView, "+r");
        const QSize rotatedSize = firstView->pageCanvas(1)->size();
        const auto firstPalette = first->palette();

        perform(*first, QStringLiteral("o \"%1\"").arg(second));
        auto *secondReader = active();
        QVERIFY(secondReader != first);
        QCOMPARE(bar->count(), 2);
        QVERIFY(bar->isVisible());
        QCOMPARE(bar->tabToolTip(1), QFileInfo(second).fileName());
        QCOMPARE(bar->tabText(1).size(), 28);
        QVERIFY(bar->tabText(1).startsWith("2: "));
        QVERIFY(window.openDocument(third));
        QCOMPARE(bar->currentIndex(), 2);

        auto *thirdView = active()->findChild<DocumentView *>();
        QTest::keyClick(thirdView, Qt::Key_Tab, Qt::ShiftModifier);
        QVERIFY(bar->isHidden());
        QTest::keyClick(thirdView, Qt::Key_1, Qt::AltModifier);
        QCOMPARE(active(), first);
        QCOMPARE(first->currentPage(), 1);
        QCOMPARE(firstView->pageCanvas(1)->size(), rotatedSize);
        QCOMPARE(first->palette(), firstPalette);
        QVERIFY(bar->isHidden());
        QTest::keyClick(firstView, Qt::Key_Tab, Qt::ShiftModifier);
        QVERIFY(bar->isVisible());
        perform(*first, "tabs");
        QVERIFY(bar->isHidden());
        perform(*first, "tabs");
        QVERIFY(bar->isVisible());

        QVERIFY(window.openDocument(second));
        QCOMPARE(bar->count(), 3);
        QCOMPARE(active(), secondReader);
        perform(*secondReader, "1gt");
        QCOMPARE(active(), first);
        perform(*first, "2x");
        QCOMPARE(bar->count(), 2);
        QCOMPARE(active(), first);
        QCOMPARE(bar->tabText(1), QString("2: third-tab.pdf"));
        QTest::keyClicks(firstView, "x");
        QCOMPARE(bar->count(), 1);
        QCOMPARE(bar->tabToolTip(0), QFileInfo(third).fileName());
        QVERIFY(bar->isHidden());
        perform(*active(), "x");
        QCOMPARE(bar->count(), 0);
        QVERIFY(active()->findChild<QListWidget *>("welcomeRecentList")->isVisible());
        perform(*active(), "qq");
        QVERIFY(!window.isVisible());
    }
    void tabShortcutsAndUnsavedAnnotations() {
        TabbedReaderWindow window;
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        auto *bar = window.findChild<QTabBar *>("documentTabs");
        auto *stack = window.findChild<QStackedWidget *>("documentReaders");
        QString firstPath;
        for (int i = 1; i <= 10; ++i) {
            const auto path = directory_.filePath(QStringLiteral("tab-%1.pdf").arg(i));
            QVERIFY(QFile::copy(pdf_, path));
            QVERIFY(window.openDocument(path));
            if (i == 1) firstPath = path;
        }
        QTest::keyClick(&window, Qt::Key_1, Qt::AltModifier);
        QCOMPARE(bar->currentIndex(), 0);
        auto *first = qobject_cast<ReaderWindow *>(stack->currentWidget());
        QVERIFY(QDir().mkdir(firstPath + ".lucubra.json"));
        action(*first, "Highlight")->trigger();
        drag(*first->findChild<DocumentView *>()->pageCanvas(0), {50, 70}, {150, 140});

        QTest::keyClick(&window, Qt::Key_0, Qt::AltModifier);
        QCOMPARE(bar->currentIndex(), 9);
        auto *button = bar->tabButton(9, QTabBar::RightSide);
        if (!button) button = bar->tabButton(9, QTabBar::LeftSide);
        QVERIFY(button);
        QTest::mouseClick(button, Qt::LeftButton);
        QCOMPARE(bar->count(), 9);
        QCOMPARE(bar->currentIndex(), 8);

        bool warned = false;
        QTimer::singleShot(0, [&] {
            auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!prompt) return;
            warned = prompt->text().contains("tab-1.pdf");
            prompt->button(QMessageBox::Cancel)->click();
        });
        QVERIFY(!window.close());
        QVERIFY(warned);
        QCOMPARE(bar->count(), 9);
        QCOMPARE(stack->currentWidget(), first);

        window.activateWindow();
        QApplication::processEvents();
        QTimer::singleShot(0, [] {
            if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                prompt->button(QMessageBox::Discard)->click();
        });
        QTest::keyClicks(first->findChild<DocumentView *>(), "x");
        QCOMPARE(bar->count(), 8);
        QCOMPARE(bar->tabToolTip(0), QString("tab-2.pdf"));
    }
    void sharedAnnotationFile() {
        const auto path = directory_.filePath("shared.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        AppWindow first, second;
        activate(first);
        QVERIFY(first->openDocument(path));
        activate(second);
        QVERIFY(second->openDocument(path));
        perform(*first, "b First");
        auto *list = second->findChild<QListWidget *>("bookmarksList");
        QTRY_COMPARE(list->count(), 1);
        perform(*second, "b Second");
        auto *other = first->findChild<QListWidget *>("bookmarksList");
        QTRY_COMPARE(other->count(), 2);
        deleteBookmark(*first, 1);
        QTRY_COMPARE(list->count(), 1);
        QVERIFY(list->item(0)->text().contains("Second"));

        // Commit an external change before the event loop delivers its notification.
        Document doc;
        QString error;
        QVERIFY(doc.open(path, error));
        AnnotationStore external;
        QVERIFY(external.load(path, documentFingerprint(doc.path()), 3, error));
        external.bookmarks.append({external.nextBookmarkId++, 0, {}, "External"});
        QVERIFY(external.save(path, documentFingerprint(doc.path()), error));
        QTest::keyClicks(first->findChild<DocumentView *>(), "b");
        auto *input = first->findChild<QLineEdit *>("actionInput");
        input->setText("Local");
        QVERIFY(QMetaObject::invokeMethod(input, "returnPressed", Qt::DirectConnection));
        QTRY_COMPARE(list->count(), 3);
        QVERIFY(list->item(1)->text().contains("External"));
        QVERIFY(list->item(2)->text().contains("Local"));
    }
    void findModeSearchesAndWrapsThroughPdf() {
        const auto other = directory_.filePath("find-other-tab.pdf");
        QVERIFY(QFile::copy(pdf_, other));
        TabbedReaderWindow window;
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        QVERIFY(window.openDocument(pdf_));
        auto *stack = window.findChild<QStackedWidget *>("documentReaders");
        auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        auto *view = reader->findChild<DocumentView *>();
        auto *input = reader->findChild<QLineEdit *>("findInput");
        auto *status = reader->findChild<QLabel *>("findStatus");
        perform(*reader, "2G");
        const auto before = view->pageCanvas(1)->grab().toImage();
        QTest::keyClicks(view, "/");
        QVERIFY(input->hasFocus());
        QTest::keyClicks(input, "pAgE");
        QCOMPARE(input->text(), QString("pAgE"));
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_VERIFY(status->text().startsWith("Match 2 of 3"));
        QCOMPARE(reader->currentPage(), 1);
        QVERIFY(view->pageCanvas(1)->grab().toImage() != before);
        QTest::keyClicks(view, "o");
        QTest::keyClick(reader->findChild<QLineEdit *>("actionInput"), Qt::Key_Escape);
        QVERIFY(status->isVisible());
        QTest::keyClicks(view, "nn");
        QCOMPARE(reader->currentPage(), 0);
        QTest::keyClicks(view, "p");
        QCOMPARE(reader->currentPage(), 2);

        QVERIFY(window.openDocument(other));
        auto *otherReader = qobject_cast<ReaderWindow *>(stack->currentWidget());
        auto *otherView = otherReader->findChild<DocumentView *>();
        QTest::keyClicks(otherView, "np");
        QCOMPARE(otherReader->currentPage(), 0);
        QTest::keyClick(otherView, Qt::Key_1, Qt::AltModifier);
        QCOMPARE(stack->currentWidget(), reader);
        QVERIFY(status->isVisible());
        QTest::keyClicks(view, "p");
        QCOMPARE(reader->currentPage(), 1);
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(!status->isVisible());
        QCOMPARE(view->pageCanvas(1)->grab().toImage(), before);
        QTest::keyClicks(view, "n");
        QCOMPARE(reader->currentPage(), 1);

        QTest::keyClicks(view, "/");
        QTest::keyClicks(input, "nonexistent");
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_VERIFY(status->text().startsWith("No matches"));
        QCOMPARE(reader->currentPage(), 1);
    }
    void selectAndCopyPdfText() {
        Document document;
        QString error;
        QVERIFY(document.open(pdf_, error));
        const auto glyphs = document.textGlyphs(0);
        QVERIFY(glyphs.size() >= 11);
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        auto *page = view->pageCanvas(0);
        const QSize size = page->size();
        const auto pixel = [&glyphs, size](int index, bool rotated) {
            const auto point = glyphs[index].bounds.center();
            return rotated ? QPoint(qRound((1 - point.y()) * size.height()), qRound(point.x() * size.width())) :
                QPoint(qRound(point.x() * size.width()), qRound(point.y() * size.height()));
        };
        drag(*page, pixel(0, false), pixel(10, false));
        QCOMPARE(view->selectedText(), QString("Readable PDF"));
        QTest::keyClick(view, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), QString("Readable PDF"));

        QTest::keyClicks(view, "r");
        drag(*page, pixel(10, true), pixel(8, true));
        QCOMPARE(view->selectedText(), QString("PDF"));
        QTest::keyClick(view, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), QString("PDF"));
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(view->selectedText().isEmpty());
    }
    void highlightAppliesToSelectedText() {
        const auto path = directory_.filePath("text-highlight.pdf");
        {
            QPdfWriter writer(path);
            writer.setResolution(96);
            QPainter painter(&writer);
            painter.drawText(80, 100, "First line");
            painter.drawText(80, 180, "Second line");
        }
        Document document;
        QString error;
        QVERIFY(document.open(path, error));
        const auto glyphs = document.textGlyphs(0);
        QVERIFY(glyphs.size() > 2);
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        auto *view = window->findChild<DocumentView *>();
        auto *page = view->pageCanvas(0);
        const auto pixel = [page](QPointF position) {
            return QPoint(qRound(position.x() * page->width()), qRound(position.y() * page->height()));
        };
        const auto start = glyphs.first().bounds.center();
        const auto end = glyphs.last().bounds.center();
        drag(*page, pixel(start), pixel(end));
        QCOMPARE(view->selectedText(), QString("First line\nSecond line"));
        auto *menu = window->findChild<QMenu *>("annotationMenu");
        QTest::keyClicks(view, "a");
        QVERIFY(menu->isVisible());
        QToolButton *highlight = nullptr;
        for (auto *button : menu->findChildren<QToolButton *>()) {
            if (button->defaultAction() == action(*window, "Highlight")) highlight = button;
        }
        QVERIFY(highlight);
        QTest::mouseClick(highlight, Qt::LeftButton);
        QVERIFY(view->selectedText().isEmpty());
        AnnotationStore store;
        QVERIFY2(store.load(path, documentFingerprint(document.path()), 1, error), qPrintable(error));
        QCOMPARE(store.items.size(), 1);
        QCOMPARE(store.items.first().kind, Annotation::Kind::TextHighlight);
        QCOMPARE(store.items.first().points.size(), glyphs.size() * 2);
        action(*window, "Eraser")->trigger();
        QSignalSpy erased(view, &DocumentView::annotationEraseRequested);
        QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, pixel((start + end) / 2));
        QCOMPARE(erased.count(), 0);
        QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, pixel(end));
        QCOMPARE(erased.count(), 1);
        action(*window, "Undo")->trigger();
        QVERIFY(store.load(path, documentFingerprint(document.path()), 1, error));
        QCOMPARE(store.items.size(), 1);
    }
    void tabCompletesOpenPaths() {
        QVERIFY(QDir(directory_.path()).mkdir("a folder"));
        const auto folder = directory_.filePath("a folder");
        const auto first = QDir(folder).filePath("report one.pdf");
        const auto second = QDir(folder).filePath("report two.PDF");
        QVERIFY(QFile::copy(pdf_, first));
        QVERIFY(QFile::copy(pdf_, second));
        QVERIFY(QFile::copy(pdf_, QDir(folder).filePath("report.txt")));
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        auto *input = window->findChild<QLineEdit *>("actionInput");
        QTest::keyClicks(view, "o");
        input->setText(QStringLiteral("\"%1/a fo").arg(directory_.path()));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral("\"%1/").arg(folder));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral("\"%1\"").arg(first));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral("\"%1\"").arg(second));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral("\"%1\"").arg(first));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(window->windowTitle().startsWith("report one.pdf"));
        view = window->findChild<DocumentView *>();
        input = window->findChild<QLineEdit *>("actionInput");

        QTest::keyClicks(view, "o");
        const auto relative = QDir::current().relativeFilePath(folder);
        input->setText(QStringLiteral("%1").arg(relative));
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(input->text(), QStringLiteral("%1/").arg(relative));
        QTest::keyClicks(input, "report t");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral("%1/report two.PDF").arg(relative));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(window->windowTitle().startsWith("report two.PDF"));
        view = window->findChild<DocumentView *>();
        input = window->findChild<QLineEdit *>("actionInput");

        QTest::keyClicks(view, "o");
        input->setText("~");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString("~/"));
        QTest::keyClick(input, Qt::Key_Escape);
    }
    void directThemeSelectionCompletesAndRestoresFocus() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        auto *input = window->findChild<QLineEdit *>("actionInput");
        QTest::keyClicks(view, "T");
        QVERIFY(input->hasFocus());
        input->clear();
        for (const auto &name : {"light", "dark", "sepia", "burgundy", "light"}) {
            QTest::keyClick(input, Qt::Key_Tab);
            QCOMPARE(input->text(), QString(name));
        }
        input->setText("bur");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString("burgundy"));
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(window->readingTheme(), 3);
        QVERIFY(view->hasFocus());
        QTest::keyClicks(view, "t");
        QCOMPARE(window->readingTheme(), 0);
    }
    void rotateDocumentViewAndAnnotations() {
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(pdf_));
        auto *view = window->findChild<DocumentView *>();
        perform(*window, "2G");
        auto *page = view->pageCanvas(1);
        const QSize original = page->size();
        QTest::keyClicks(view, "r");
        QCOMPARE(page->size(), original.transposed());
        QCOMPARE(window->currentPage(), 1);
        QTest::keyClick(view, Qt::Key_R, Qt::ShiftModifier);
        QCOMPARE(page->size(), original);
        perform(*window, "r");
        QCOMPARE(page->size(), original.transposed());
        perform(*window, "R");
        QCOMPARE(page->size(), original);
        perform(*window, "r");
        QCOMPARE(page->size(), original.transposed());
        const auto other = directory_.filePath("unrotated.pdf");
        QVERIFY(QFile::copy(pdf_, other));
        QVERIFY(window->openDocument(other));
        QCOMPARE(window->findChild<DocumentView *>()->pageCanvas(1)->size(), original);

        PageCanvas canvas;
        QImage image(100, 160, QImage::Format_RGB32);
        image.fill(Qt::white);
        {
            QPainter painter(&image);
            painter.fillRect(QRect(0, 0, 20, 25), Qt::red);
        }
        canvas.preparePage(0, image.size(), 1);
        canvas.setImage(image);
        QCOMPARE(canvas.grab().toImage().pixelColor(148, 10), QColor(Qt::red));
        canvas.setTool(PageCanvas::Tool::Highlight);
        QSignalSpy created(&canvas, &PageCanvas::annotationCreated);
        drag(canvas, {120, 20}, {80, 40});
        QCOMPARE(created.count(), 1);
        const auto mark = qvariant_cast<Annotation>(created.takeFirst().first());
        QCOMPARE(mark.points.first(), QPointF(0.2, 0.25));
        QCOMPARE(mark.points.last(), QPointF(0.4, 0.5));
        canvas.setAnnotations({mark});
        canvas.setTool(PageCanvas::Tool::Eraser);
        QSignalSpy erased(&canvas, &PageCanvas::annotationEraseRequested);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {100, 30});
        QCOMPARE(erased.count(), 1);
        canvas.preparePage(0, image.size(), 3);
        canvas.setImage(image);
        QCOMPARE(canvas.grab().toImage().pixelColor(10, 90), QColor(Qt::red));
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {60, 70});
        QCOMPARE(erased.count(), 2);
    }
    void twoPageViewWithCover() {
        const auto path = directory_.filePath("spreads.pdf");
        QList<QByteArray> objects = {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R 6 0 R 7 0 R 8 0 R] /Count 6 >>"
        };
        for (int height : {720, 850, 600, 700, 800, 650})
            objects.append("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 " +
                QByteArray::number(height) + "] /Resources << >> >>");
        QVERIFY(writePdf(path, objects));
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        auto *view = window->findChild<DocumentView *>();
        auto *toggle = action(*window, "Two-page view");
        QVERIFY(toggle);
        QVERIFY(!toggle->isChecked());
        perform(*window, "3G");
        QCOMPARE(window->currentPage(), 2);
        QTest::keyClicks(view, "s");
        QVERIFY(toggle->isChecked());
        QCOMPARE(window->currentPage(), 2);
        auto *cover = view->pageCanvas(0);
        auto *left = view->pageCanvas(1);
        auto *right = view->pageCanvas(2);
        auto *last = view->pageCanvas(5);
        QVERIFY(cover->y() + cover->height() < left->y());
        QCOMPARE(left->y(), right->y());
        QVERIFY(left->x() + left->width() < right->x());
        QCOMPARE(cover->x(), last->x());
        QVERIFY(view->pageCanvas(3)->y() > left->y() + left->height());
        QCOMPARE(view->pageCanvas(3)->y(), view->pageCanvas(4)->y());
        QVERIFY(last->y() > view->pageCanvas(4)->y() + view->pageCanvas(4)->height());
        QVERIFY(view->viewport()->rect().intersects(QRect(right->mapTo(view->viewport(), QPoint{}), right->size())));
        perform(*window, "2G");
        QCOMPARE(window->currentPage(), 1);
        perform(*window, "s");
        QVERIFY(!toggle->isChecked());
        QVERIFY(left->y() < right->y());
        perform(*window, "s");
        QVERIFY(toggle->isChecked());
        QTest::keyClicks(view, "s");
        QVERIFY(!toggle->isChecked());
        toggle->trigger();
        QVERIFY(toggle->isChecked());
        QCOMPARE(left->y(), right->y());
        QCOMPARE(window->currentPage(), 1);
    }
    void legacyRecentFilesAreImported() {
        QSettings settings;
        settings.remove("recentFiles");
        QSettings legacy(QSettings::defaultFormat(), QSettings::UserScope, "Nightreader", "Nightreader");
        legacy.setValue("recentFiles", QStringList{pdf_});
        AppWindow window;
        auto *list = window->findChild<QListWidget *>("welcomeRecentList");
        QVERIFY(list);
        QCOMPARE(list->item(0)->data(Qt::UserRole).toString(), pdf_);
        QCOMPARE(settings.value("recentFiles").toStringList(), QStringList{pdf_});
        legacy.remove("recentFiles");
        settings.remove("recentFiles");
    }
    void recentFilesKeyboardNavigation() {
        QStringList paths;
        for (int i = 1; i <= 15; ++i) {
            const auto path = directory_.filePath(QStringLiteral("recent-%1.pdf").arg(i));
            QVERIFY(QFile::copy(pdf_, path));
            paths.append(path);
        }
        QSettings().setValue("recentFiles", paths);
        AppWindow window;
        activate(window);
        auto *welcome = window->findChild<QListWidget *>("welcomeRecentList");
        QVERIFY(welcome->hasFocus());
        QVERIFY(welcome->item(14)->text().startsWith("15: recent-15.pdf"));
        welcome->clearFocus();
        QTest::keyClicks(&*window, "jjk");
        QCOMPARE(welcome->currentRow(), 1);
        QTest::keyClicks(&*window, "1");
        QVERIFY(window->windowTitle().startsWith("recent-1.pdf"));

        QSettings().setValue("recentFiles", paths);
        bool enteredIndex = false;
        perform(*window, "gr", [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *list = dialog->findChild<QListWidget *>("recentFilesList");
            auto *index = dialog->findChild<QLineEdit *>("recentFileIndex");
            if (list && index) {
                QTest::keyClicks(dialog, "jjkg");
                QApplication::processEvents();
                enteredIndex = list->currentRow() == 1 && index->isVisible() && index->hasFocus();
                if (enteredIndex) {
                    QTest::keyClicks(index, "15");
                    QTest::keyClick(index, Qt::Key_Return);
                }
            }
            if (dialog->isVisible()) dialog->reject();
        });
        QVERIFY(enteredIndex);
        QVERIFY(window->windowTitle().startsWith("recent-15.pdf"));
        perform(*window, "2G");
        QCOMPARE(window->currentPage(), 1);

        QSettings().setValue("recentFiles", paths);
        AppWindow second;
        activate(second);
        QTest::keyClicks(&*second, "2");
        QVERIFY(second->windowTitle().startsWith("recent-2.pdf"));

        QSettings().setValue("recentFiles", paths);
        AppWindow startup;
        activate(startup);
        perform(*startup, "gr", [&] {
            auto *dialog = QApplication::activeModalWidget();
            if (!dialog) return;
            QTest::keyClicks(dialog->findChild<QListWidget *>(), "g");
            auto *input = dialog->findChild<QLineEdit *>();
            QTest::keyClicks(input, "12");
            QTest::keyClick(input, Qt::Key_Return);
        });
        QVERIFY(startup->windowTitle().startsWith("recent-12.pdf"));
    }
    void recentFilesFromWelcomeAndKeyboard() {
        QSettings().clear();
        const auto other = directory_.filePath("another.pdf");
        const auto missing = directory_.filePath("moved.pdf");
        QVERIFY(QFile::copy(pdf_, other));
        QVERIFY(QFile::copy(pdf_, missing));
        {
            AppWindow prior;
            QVERIFY(prior->openDocument(pdf_));
            QVERIFY(prior->openDocument(other));
            QVERIFY(prior->openDocument(pdf_));
            QVERIFY(prior->openDocument(missing));
        }
        QVERIFY(QFile::remove(missing));
        AppWindow window;
        activate(window);
        auto *welcome = window->findChild<QListWidget *>("welcomeRecentList");
        QVERIFY(welcome && welcome->isVisible());
        window.tabs.resize(1600, 800);
        QApplication::processEvents();
        const int wideList = welcome->width();
        QVERIFY(wideList >= 640);
        QVERIFY(std::abs(welcome->mapTo(&window.tabs, welcome->rect().center()).x() - window.tabs.rect().center().x()) <= 1);
        window.tabs.resize(540, 600);
        QApplication::processEvents();
        QVERIFY(welcome->width() < wideList);
        QVERIFY(welcome->width() >= window.tabs.width() - 80);
        QCOMPARE(welcome->count(), 3);
        QCOMPARE(welcome->item(1)->data(Qt::UserRole).toString(), pdf_);
        QVERIFY(welcome->item(1)->text().contains(directory_.path()));
        QTest::mouseClick(welcome->viewport(), Qt::LeftButton, Qt::NoModifier,
            welcome->visualItemRect(welcome->item(1)).center());
        QVERIFY(!welcome->isVisible());
        QVERIFY(window->windowTitle().startsWith("sample.pdf"));

        bool sawUnavailable = false;
        perform(*window, "gr", [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *list = dialog->findChild<QListWidget *>("recentFilesList");
            if (!list || list->count() != 3) { dialog->reject(); return; }
            list->setCurrentRow(1);
            QTest::keyClick(list, Qt::Key_Return);
            for (auto *label : dialog->findChildren<QLabel *>())
                sawUnavailable |= label->isVisible() && label->text().contains(missing);
            if (!dialog->isVisible()) return;
            list->setCurrentRow(2);
            QTest::keyClick(list, Qt::Key_Return);
            if (dialog->isVisible()) dialog->reject();
        });
        QVERIFY(sawUnavailable);
        QVERIFY(window->windowTitle().startsWith("another.pdf"));

    }
    void inlineOpenHelpAndQuit() {
        const auto path = directory_.filePath("with  spaces.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        AppWindow window;
        activate(window);
        perform(*window, "o " + path);
        QVERIFY(window->windowTitle().startsWith("with  spaces.pdf"));
        QVERIFY(!QApplication::activeModalWidget());
        perform(*window, "?", [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto *guide = dialog->findChild<QTextBrowser *>();
            const auto text = guide->toPlainText();
            dialog->accept();
            QVERIFY(text.contains("gg"));
            QVERIFY(text.contains("Highlight"));
            // The key reference is generated from the keymap.
            QVERIFY(text.contains("Shift+Tab"));
            QVERIFY(text.contains("Ctrl+1–9, Ctrl+0"));
            QVERIFY(text.contains("Return to the position before the last jump"));
        });
        perform(*window, "qq");
        QVERIFY(!window->isVisible());
    }
    void quitRespectsUnsavedAnnotations() {
        const QString path = directory_.filePath("unsaved.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        const auto original = contents(path);
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        // Block sidecar creation without relying on platform-specific permissions.
        QVERIFY(QDir().mkdir(path + ".lucubra.json"));
        action(*window, "Highlight")->trigger();
        drag(*window->findChild<DocumentView *>()->pageCanvas(0), {50, 70}, {200, 140});
        bool askedToDiscard = false;
        perform(*window, "qq", [&] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            askedToDiscard = dialog && dialog->button(QMessageBox::Cancel);
            if (askedToDiscard) QTest::mouseClick(dialog->button(QMessageBox::Cancel), Qt::LeftButton);
            else if (dialog) dialog->reject();
        });
        QVERIFY(askedToDiscard);
        QVERIFY(window->isVisible());
        perform(*window, "qq", [&] {
            if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                QTest::mouseClick(dialog->button(QMessageBox::Discard), Qt::LeftButton);
        });
        QVERIFY(!window->isVisible());
        QCOMPARE(contents(path), original);
    }
    void explicitSaveAndSaveBeforeQuit() {
        const QString path = directory_.filePath("write-commands.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        const auto original = contents(path);
        AppWindow window;
        activate(window);
        QVERIFY(window->openDocument(path));
        QVERIFY(QDir().mkdir(path + ".lucubra.json"));
        action(*window, "Highlight")->trigger();
        drag(*window->findChild<DocumentView *>()->pageCanvas(0), {50, 70}, {200, 140});
        perform(*window, "ZZ");
        QVERIFY(window->isVisible());
        QVERIFY(window->statusBar()->currentMessage().contains("Could not save"));
        QVERIFY(QDir().rmdir(path + ".lucubra.json"));
        Document document;
        QString error;
        QVERIFY(document.open(path, error));
        AnnotationStore saved;
        for (const auto &alias : {"save"}) {
            perform(*window, alias);
            QVERIFY(saved.load(path, documentFingerprint(document.path()), 3, error));
            QCOMPARE(saved.items.size(), 1);
            QCOMPARE(saved.items[0].kind, Annotation::Kind::Highlight);
            QVERIFY(window->isVisible());
            QVERIFY(!window->findChild<QLineEdit *>("actionInput")->isVisible());
            QVERIFY(QFile::remove(path + ".lucubra.json"));
        }
        // Explicit save writes even when autosave has already cleared the dirty flag.
        perform(*window, "save");
        QVERIFY(QFile::exists(path + ".lucubra.json"));
        QCOMPARE(contents(path), original);
        perform(*window, "ZZ");
        QVERIFY(!window->isVisible());
        QVERIFY(saved.load(path, documentFingerprint(document.path()), 3, error));
        QCOMPARE(saved.items.size(), 1);
        QCOMPARE(contents(path), original);
        AppWindow empty;
        activate(empty);
        perform(*empty, "ZZ");
        QVERIFY(empty->isVisible());
        QVERIFY(empty->statusBar()->currentMessage().contains("Open a document"));
    }

};
QTEST_MAIN(ReaderTests)
#include "reader_tests.moc"
