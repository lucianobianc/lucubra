#include "annotations.h"
#include "epub_fixture.h"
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
#include <QFileDialog>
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
    static void command(ReaderWindow &window, const QString &text, std::function<void()> dialogAction = {}) {
        auto *scroll = window.findChild<QScrollArea *>("pageScroll");
        auto *input = window.findChild<QLineEdit *>("pageCommand");
        window.activateWindow();
        QApplication::processEvents();
        scroll->setFocus();
        QTest::keyClicks(scroll, ":");
        QTest::keyClicks(input, text);
        if (dialogAction) QTimer::singleShot(0, std::move(dialogAction));
        QTest::keyClick(input, Qt::Key_Return);
        QApplication::processEvents();
        waitForRendering(window.findChild<DocumentView *>());
    }
    static QAction *action(ReaderWindow &window, const QString &text) {
        waitForRendering(window.findChild<DocumentView *>());
        for (auto *candidate : window.findChildren<QAction *>())
            if (candidate->text() == text) return candidate;
        return nullptr;
    }
    static void activate(ReaderWindow &window) {
        window.show();
        window.activateWindow();
        window.raise();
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
        QCOMPARE(document.fingerprint(), QString::fromLatin1(QCryptographicHash::hash(before, QCryptographicHash::Sha256).toHex()));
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
        const auto fingerprint = document.fingerprint();
        QCOMPARE(Document::supportsFile(path), Document::supportsEpub());
        if (!Document::supportsEpub()) {
            QVERIFY(!document.open(path, error));
            QVERIFY(error.contains("MuPDF"));
            QCOMPARE(document.fingerprint(), fingerprint);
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
            auto *input = reader->findChild<QLineEdit *>("pageCommand");
            auto *view = reader->findChild<DocumentView *>();
            QTest::keyClicks(view, ":");
            QTest::keyClicks(input, "o " + path.left(path.size() - 5));
            QTest::keyClick(input, Qt::Key_Tab);
            QCOMPARE(input->text(), ":o " + path);
            QTest::keyClick(input, Qt::Key_Return);
            reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            view = reader->findChild<DocumentView *>();
            waitForRendering(view);
            auto *bar = window.findChild<QTabBar *>("documentTabs");
            QCOMPARE(bar->count(), 2);
            QCOMPARE(bar->tabToolTip(1), QString("reading-sample.epub"));
            QVERIFY(QSettings().value("recentFiles").toStringList().contains(path));
            bool pickerIncludesEpub = false;
            QTimer::singleShot(0, [&] {
                if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                    pickerIncludesEpub = dialog->nameFilters().join(" ").contains("*.epub");
                    dialog->reject();
                }
            });
            QTest::keyClicks(view, "o");
            QVERIFY(pickerIncludesEpub);
            window.activateWindow();
            QApplication::processEvents();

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
            command(*reader, "theme burgundy");
            command(*reader, "zoom 150");
            command(*reader, "page 3");
            view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() + 120);
            const auto pageSize = view->pageCanvas(2)->size();
            window.resize(1400, 950);
            QApplication::processEvents();
            QCOMPARE(view->pageCanvas(2)->size(), pageSize);
            command(*reader, "b Reading");
            scroll = view->verticalScrollBar()->value();
            command(*reader, "page 1");
            command(*reader, "gb 1");
            QCOMPARE(view->currentPage(), 2);
            QCOMPARE(view->verticalScrollBar()->value(), scroll);
            AnnotationStore marks;
            QVERIFY(marks.load(path, document.fingerprint(), document.pageCount(), error));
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
            QCOMPARE(reader->findChild<QComboBox *>("readingTheme")->currentIndex(), 3);
            command(*reader, "page 1");
            command(*reader, "gb 1");
            QCOMPARE(reader->currentPage(), 2);
            command(*reader, "page 1");
            QTest::keyClicks(view, "/");
            auto *find = reader->findChild<QLineEdit *>("findInput");
            QTest::keyClicks(find, "quartz");
            QTest::keyClick(find, Qt::Key_Return);
            QTRY_VERIFY(reader->findChild<QLabel *>("findStatus")->text().contains("of 75"));
            QTest::keyClicks(view, "n");
            QTest::keyClick(view, Qt::Key_Escape);
            command(*reader, "chapter 2");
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

        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        bool sawList = false;
        command(window, "links", [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *list = dialog->findChild<QListWidget *>("linksList");
            if (!list) { dialog->reject(); return; }
            sawList = list->count() == 2 && dialog->findChildren<QAbstractButton *>().isEmpty();
            QTest::keyClicks(list, "jk");
            QTest::keyClick(list, Qt::Key_Return);
        });
        QVERIFY(sawList);
        QCOMPARE(window.currentPage(), 1);
        window.activateWindow();
        QApplication::processEvents();
        QTest::keyClicks(window.findChild<DocumentView *>(), "''");
        QCOMPARE(window.currentPage(), 0);
        command(window, "links", [&] {
            if (auto *dialog = QApplication::activeModalWidget()) QTest::keyClick(dialog, Qt::Key_Escape);
        });
        QCOMPARE(window.currentPage(), 0);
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
        ReaderWindow window;
        activate(window);
        auto *dock = window.findChild<QDockWidget *>("outlineDock");
        QVERIFY(!dock->isVisible());
        QVERIFY(!dock->toggleViewAction()->isEnabled());
        QTest::keyClick(&window, Qt::Key_Tab);
        QVERIFY(!dock->isVisible());
        QVERIFY(window.openDocument(pdf_));
        QApplication::processEvents();
        auto *scroll = window.findChild<QScrollArea *>("pageScroll");
        QVERIFY(!dock->isVisible());
        QVERIFY(!dock->toggleViewAction()->isEnabled());
        QTest::keyClick(scroll, Qt::Key_G, Qt::ShiftModifier);
        QCOMPARE(window.currentPage(), 2);
        QTest::keyClicks(scroll, "gg");
        QCOMPARE(window.currentPage(), 0);
        QTest::keyClicks(scroll, ":");
        auto *command = window.findChild<QLineEdit *>("pageCommand");
        QVERIFY(command->isVisible());
        QTest::keyClicks(command, "#2");
        QTest::keyClick(command, Qt::Key_Return);
        QCOMPARE(window.currentPage(), 1);
        QTest::keyClicks(scroll, ":");
        QTest::keyClicks(command, "999");
        QTest::keyClick(command, Qt::Key_Return);
        QCOMPARE(window.currentPage(), 1);
        QVERIFY(command->isVisible());
        QTest::keyClick(command, Qt::Key_Escape);
        QVERIFY(!command->isVisible());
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        QApplication::processEvents();
        auto *canvas = window.findChild<PageCanvas *>("pageCanvas");
        auto *textAction = action(window, "Text");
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
        QVERIFY(saved.load(path, document.fingerprint(), 3, error));
        QCOMPARE(saved.items.size(), 1);
        QCOMPARE(saved.items[0].text, QString("A note\nSecond line"));
        action(window, "Eraser")->trigger();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, {100, 100});
        QVERIFY(saved.load(path, document.fingerprint(), 3, error));
        QCOMPARE(saved.items.size(), 0);
        action(window, "Undo")->trigger();
        QVERIFY(saved.load(path, document.fingerprint(), 3, error));
        QCOMPARE(saved.items.size(), 1);
        QCOMPARE(contents(path), before);
        window.close();
        ReaderWindow reopened;
        activate(reopened);
        QVERIFY(reopened.openDocument(path));
        QVERIFY(saved.load(path, document.fingerprint(), 3, error));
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        QApplication::processEvents();
        auto *dock = window.findChild<QDockWidget *>("outlineDock");
        QVERIFY(dock->isVisible());
        command(window, "outline");
        QVERIFY(dock->isHidden());
        command(window, "outline");
        QVERIFY(dock->isVisible());
        QVERIFY(dock->toggleViewAction()->isEnabled());
        auto *scroll = window.findChild<DocumentView *>();
        QVERIFY(scroll->hasFocus());
        QTest::keyClick(scroll, Qt::Key_Tab);
        QVERIFY(!dock->isVisible());
        QVERIFY(scroll->hasFocus());
        QTest::keyClick(scroll, Qt::Key_Tab);
        QVERIFY(dock->isVisible());
        QVERIFY(scroll->hasFocus());
        auto *tree = window.findChild<QTreeWidget *>();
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
        QCOMPARE(window.currentPage(), 0);
        QTest::keyClick(scroll, Qt::Key_L, Qt::ShiftModifier);
        QCOMPARE(window.currentPage(), 3);
        QTest::keyClick(scroll, Qt::Key_H, Qt::ShiftModifier);
        QCOMPARE(window.currentPage(), 0);
        QTest::keyClick(scroll, Qt::Key_J, Qt::ShiftModifier);
        QCOMPARE(tree->currentItem(), section);
        QVERIFY(chapter->isExpanded());
        QVERIFY(scroll->hasFocus());
        QVERIFY(section->font(0).bold());
        QCOMPARE(section->background(0), tree->palette().brush(QPalette::Active, QPalette::Highlight));
        QVERIFY(!chapter->data(0, Qt::BackgroundRole).isValid());
        scroll->verticalScrollBar()->setValue(scroll->pageCanvas(2)->y());
        QCOMPARE(window.currentPage(), 2);
        QCOMPARE(tree->currentItem(), section);
        command(window, "4");
        QCOMPARE(tree->currentItem(), tree->topLevelItem(1));
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
            tree->visualItemRect(section).center());
        QCOMPARE(window.currentPage(), 1);
        QVERIFY(window.openDocument(pdf_));
        QVERIFY(!dock->isVisible());
        QVERIFY(!dock->toggleViewAction()->isEnabled());
        QTest::keyClick(scroll, Qt::Key_Tab);
        QVERIFY(!dock->isVisible());
        QVERIFY(window.openDocument(path));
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        auto *view = window.findChild<DocumentView *>();
        auto *tree = window.findChild<QTreeWidget *>();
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
    void fullPageKeysAndPageAliases() {
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        QApplication::processEvents();
        auto *scroll = window.findChild<QScrollArea *>("pageScroll");
        for (int expected : {1, 2, 2}) {
            QTest::keyClick(scroll, Qt::Key_Space);
            QApplication::processEvents();
            QCOMPARE(window.currentPage(), expected);
            auto *view = qobject_cast<DocumentView *>(scroll);
            QCOMPARE(view->pageCanvas(expected)->mapTo(scroll->viewport(), QPoint{}).y(), 0);
        }
        for (int expected : {1, 0, 0}) {
            QTest::keyClick(scroll, Qt::Key_Space, Qt::ShiftModifier);
            QApplication::processEvents();
            QCOMPARE(window.currentPage(), expected);
            auto *view = qobject_cast<DocumentView *>(scroll);
            QCOMPARE(view->pageCanvas(expected)->mapTo(scroll->viewport(), QPoint{}).y(), 0);
        }
        QTest::keyClick(scroll, Qt::Key_J, Qt::ShiftModifier);
        QCOMPARE(window.currentPage(), 0);
        QTest::keyClick(scroll, Qt::Key_K, Qt::ShiftModifier);
        QCOMPARE(window.currentPage(), 0);
        QTest::keyClicks(scroll, ":");
        auto *editing = window.findChild<QLineEdit *>("pageCommand");
        QTest::keyClick(editing, Qt::Key_Space);
        QCOMPARE(editing->text(), QString(": "));
        QTest::keyClick(editing, Qt::Key_Escape);
        for (const auto &alias : {"p 2", "page 2", "p #2", "page #2", "#2", "2"}) {
            command(window, "1");
            command(window, alias);
            QCOMPARE(window.currentPage(), 1);
        }
        command(window, "page 999");
        QCOMPARE(window.currentPage(), 1);
        auto *input = window.findChild<QLineEdit *>("pageCommand");
        QVERIFY(input->isVisible());
        QTest::keyClick(input, Qt::Key_Escape);
        command(window, "p");
        QVERIFY(input->isVisible());
        QCOMPARE(window.currentPage(), 1);
    }
    void commandErrorsDistinguishUnknownCommandsAndPageNumbers() {
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        const auto errorShown = [&window](const QString &text) {
            for (auto *label : window.findChildren<QLabel *>())
                if (label->text().startsWith(text)) return true;
            return false;
        };
        command(window, "zoon 150");
        QVERIFY(errorShown("Unknown command 'zoon'"));
        auto *input = window.findChild<QLineEdit *>("pageCommand");
        QVERIFY(input->hasFocus());
        QCOMPARE(input->selectedText(), QString(":zoon 150"));
        for (const auto &invalid : {"999", "9999999999999999999999999999", "#abc", "page abc", "p"}) {
            command(window, invalid);
            QVERIFY(errorShown("Invalid page."));
            QVERIFY(input->isVisible());
            QCOMPARE(window.currentPage(), 0);
        }
        command(window, "");
        QVERIFY(errorShown("Enter a command or page number."));
        command(window, "2");
        QCOMPARE(window.currentPage(), 1);
        QVERIFY(!input->isVisible());
        ReaderWindow empty;
        activate(empty);
        command(empty, "zoon 150");
        bool unknown = false;
        for (auto *label : empty.findChildren<QLabel *>())
            if (label->text().startsWith("Unknown command 'zoon'")) unknown = true;
        QVERIFY(unknown);
        command(empty, "page 2");
        bool needsPdf = false;
        for (auto *label : empty.findChildren<QLabel *>())
            if (label->text() == "Open a document first.") needsPdf = true;
        QVERIFY(needsPdf);
    }
    void chapterNavigationAndCommands() {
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        QApplication::processEvents();
        auto *scroll = window.findChild<QScrollArea *>("pageScroll");
        for (int expected : {2, 4, 4}) {
            QTest::keyClick(scroll, Qt::Key_L, Qt::ShiftModifier);
            QCOMPARE(window.currentPage(), expected);
        }
        for (int expected : {2, 0, 0}) {
            QTest::keyClick(scroll, Qt::Key_H, Qt::ShiftModifier);
            QCOMPARE(window.currentPage(), expected);
        }
        command(window, "page 4");
        QTest::keyClick(scroll, Qt::Key_H, Qt::ShiftModifier);
        QCOMPARE(window.currentPage(), 2); // From inside a chapter, return to its start.
        command(window, "c 3");
        QCOMPARE(window.currentPage(), 4);
        command(window, "chapter 2");
        QCOMPARE(window.currentPage(), 2);
        command(window, "c next");
        QCOMPARE(window.currentPage(), 4);
        command(window, "chapter prev");
        QCOMPARE(window.currentPage(), 2);
        command(window, "c 0");
        QCOMPARE(window.currentPage(), 2);
        auto *input = window.findChild<QLineEdit *>("pageCommand");
        QVERIFY(input->isVisible());
        QTest::keyClick(input, Qt::Key_Escape);
        for (const auto &alias : {"c", "chapter"}) {
            QCOMPARE(window.currentPage(), 2);
            bool sawDialog = false;
            int rowCount = -1;
            int selectedRow = -1;
            bool entered = false;
            bool buttonless = false;
            command(window, alias, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto *list = dialog->findChild<QListWidget *>("chapterList");
                if (!list) { dialog->reject(); return; }
                sawDialog = true;
                buttonless = dialog->findChildren<QAbstractButton *>().isEmpty();
                rowCount = list->count();
                selectedRow = list->currentRow();
                QTest::keyClicks(list, "jk");
                if (list->currentRow() != 1) { dialog->reject(); return; }
                QTest::keyClicks(list, "k");
                if (list->currentRow() != 0) { dialog->reject(); return; }
                QTest::keyClick(list, Qt::Key_Return);
                entered = !dialog->isVisible();
                if (!entered) dialog->reject();
            });
            QVERIFY(sawDialog);
            QVERIFY(buttonless);
            QCOMPARE(rowCount, 4);
            QCOMPARE(selectedRow, 1);
            QVERIFY(entered);
            QCOMPARE(window.currentPage(), 0);
            command(window, "c 2");
        }
        command(window, "c", [] {
            if (auto *dialog = QApplication::activeModalWidget()) {
                QTest::keyClick(dialog, Qt::Key_J, Qt::ShiftModifier);
                QTest::keyClick(dialog, Qt::Key_Escape);
            }
        });
        QCOMPARE(window.currentPage(), 2); // Cancelling the list does not navigate.
        command(window, "chapter", [] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *list = dialog->findChild<QListWidget *>("chapterList");
            auto *index = dialog->findChild<QLineEdit *>("chapterIndex");
            if (list && index) {
                QTest::keyClicks(list, ":");
                if (index->isVisible()) {
                    QTest::keyClick(index, Qt::Key_Escape);
                    QTest::keyClicks(list, "1");
                }
            }
            if (dialog->isVisible()) dialog->reject();
        });
        QCOMPARE(window.currentPage(), 0);
        bool closedWithX = false;
        command(window, "chapter", [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *list = dialog->findChild<QListWidget *>("chapterList");
            if (list) QTest::keyClicks(list, "jx");
            closedWithX = !dialog->isVisible();
            if (dialog->isVisible()) dialog->reject();
        });
        QVERIFY(closedWithX);
        QCOMPARE(window.currentPage(), 0);
        QVERIFY(window.openDocument(pdf_)); // A different PDF must not reuse the old chapters.
        QTest::keyClick(scroll, Qt::Key_L, Qt::ShiftModifier);
        QCOMPARE(window.currentPage(), 0);
        command(window, "c");
        QVERIFY(input->isVisible());
        QCOMPARE(window.currentPage(), 0);
        QTest::keyClick(input, Qt::Key_Escape);
        command(window, "chapter 1");
        QVERIFY(input->isVisible());
        QCOMPARE(window.currentPage(), 0);
    }
    void zoomCommandSetsExactPercentage() {
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        auto *view = window.findChild<DocumentView *>();
        const int width = view->pageCanvas(0)->width();
        command(window, "zoom 175%");
        QVERIFY(std::abs(view->pageCanvas(0)->width() - width * 1.75) <= 2);
        command(window, "z %125");
        QVERIFY(std::abs(view->pageCanvas(0)->width() - width * 1.25) <= 2);
        const int unchanged = view->pageCanvas(0)->width();
        command(window, "z 601");
        QCOMPARE(view->pageCanvas(0)->width(), unchanged);
        QVERIFY(window.findChild<QLineEdit *>("pageCommand")->isVisible());
    }
    void controlWheelZoomsPastThreeHundredPercent() {
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        auto *view = window.findChild<DocumentView *>();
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        auto *view = window.findChild<DocumentView *>();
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
        QCOMPARE(window.currentPage(), 1);
        QSignalSpy annotations(view, &DocumentView::annotationCreated);
        action(window, "Highlight")->trigger();
        drag(*second, {50, 70}, {200, 140});
        QCOMPARE(annotations.count(), 1);
        const auto mark = qvariant_cast<Annotation>(annotations.takeFirst()[0]);
        QCOMPARE(mark.page, 1);
        QCOMPARE(mark.points.first(), QPointF(50.0 / second->width(), 70.0 / second->height()));
        action(window, "Navigate [Esc]")->trigger();
        view->verticalScrollBar()->setValue(second->y() + 100);
        const double offset = double(view->verticalScrollBar()->value() - second->y()) / second->height();
        QTest::keyClicks(view, "+");
        QApplication::processEvents();
        QCOMPARE(window.currentPage(), 1);
        const double resizedOffset = double(view->verticalScrollBar()->value() - second->y()) / second->height();
        QVERIFY(std::abs(offset - resizedOffset) < .003);
        // The annotation remains attached to page 2 after zoom, theme and scrolling.
        command(window, "theme dark");
        QSignalSpy erased(view, &DocumentView::annotationEraseRequested);
        action(window, "Eraser")->trigger();
        QTest::mouseClick(second, Qt::LeftButton, Qt::NoModifier,
            {qRound(.12 * second->width()), qRound(.08 * second->height())});
        QCOMPARE(erased.count(), 1);
        action(window, "Undo")->trigger();
        const auto screenshots = qEnvironmentVariable("LUCUBRA_TEST_SCREENSHOT_DIR");
        if (!screenshots.isEmpty()) {
            view->verticalScrollBar()->setValue(first->y() + first->height() - view->viewport()->height() / 2);
            QApplication::processEvents();
            QVERIFY(window.grab().save(screenshots + "/continuous.png"));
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        QApplication::processEvents();
        QVERIFY(window.findChildren<QToolBar *>().isEmpty());
        auto *view = window.findChild<DocumentView *>();
        auto *canvas = view->pageCanvas(0);
        auto *menu = window.findChild<QMenu *>("annotationMenu");
        QVERIFY(menu);
        QVERIFY(!menu->isVisible());
        const QPoint at(100, 100);
        QContextMenuEvent context(QContextMenuEvent::Mouse, at, canvas->mapToGlobal(at));
        QApplication::sendEvent(canvas, &context);
        QApplication::processEvents();
        QVERIFY(menu->isVisible());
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
        QVERIFY(action(window, "Highlight")->isChecked());
        QSignalSpy marks(view, &DocumentView::annotationCreated);
        drag(*canvas, {50, 70}, {200, 140});
        QCOMPARE(marks.count(), 1);
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(action(window, "Navigate [Esc]")->isChecked());
        auto *themes = window.findChild<QComboBox *>("readingTheme");
        const auto windowPalette = window.palette();
        const auto menuPalette = menu->palette();
        const auto viewportPalette = view->viewport()->palette();
        for (int expected : {1, 2, 3, 0}) {
            QTest::keyClicks(view, "t");
            QCOMPARE(themes->currentIndex(), expected);
        }
        QCOMPARE(window.palette(), windowPalette);
        QCOMPARE(menu->palette(), menuPalette);
        QCOMPARE(view->viewport()->palette(), viewportPalette);
        command(window, "t burgundy");
        QCOMPARE(themes->currentIndex(), 3);
        command(window, "theme dark");
        QCOMPARE(themes->currentIndex(), 1);
        command(window, "t");
        QCOMPARE(themes->currentIndex(), 2);
        command(window, "theme unknown");
        QCOMPARE(themes->currentIndex(), 2);
        auto *input = window.findChild<QLineEdit *>("pageCommand");
        QVERIFY(input->isVisible());
        QTest::keyClick(input, Qt::Key_Escape);
        QTest::keyClicks(view, "a");
        QVERIFY(menu->isVisible());
        QTest::keyClicks(menu, "jl");
        QCOMPARE(QApplication::focusWidget(), highlight);
        QTest::keyClick(menu, Qt::Key_Return);
        QVERIFY(action(window, "Highlight")->isChecked());
        QTest::keyClicks(view, "a");
        QVERIFY(menu->isVisible());
        QTest::keyClicks(menu, "x");
        QVERIFY(!menu->isVisible());
        QVERIFY(action(window, "Highlight")->isChecked());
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
        command(*first, "theme dark");
        QCOMPARE(window.palette().color(QPalette::Window), QColor("#17191e"));
        QVERIFY(window.openDocument(second));
        auto *other = active();
        QVERIFY(bar->isVisible());
        QCOMPARE(bar->palette().color(QPalette::Button), systemButton);
        command(*other, "theme burgundy");
        QCOMPARE(bar->palette().color(QPalette::Button), QColor("#21141d"));
        command(*other, "tab 1");
        QCOMPARE(bar->palette().color(QPalette::Button), QColor("#17191e"));
        command(*first, "theme light");
        QCOMPARE(window.palette().color(QPalette::Window), systemBackground);
        QCOMPARE(bar->palette().color(QPalette::Button), systemButton);
        command(*first, "tab 2");
        QCOMPARE(bar->palette().color(QPalette::Button), QColor("#21141d"));
        command(*other, "tabclose 1");
        command(*other, "tabclose");
        QCOMPARE(window.palette().color(QPalette::Window), systemBackground);
    }
    void toolboxExposesBookmarkAndReadingActions() {
        const auto path = directory_.filePath("toolbox-bookmarks.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        auto *view = window.findChild<DocumentView *>();
        auto *menu = window.findChild<QMenu *>("annotationMenu");
        auto *list = window.findChild<QListWidget *>("bookmarksList");
        const auto click = [&window, view, menu](const QString &name, std::function<void()> dialogAction = {}) {
            window.activateWindow();
            QApplication::processEvents();
            QTest::keyClicks(view, "a");
            if (!menu->isVisible()) return false;
            for (auto *button : menu->findChildren<QToolButton *>()) {
                if (button->defaultAction()->text() != name) continue;
                if (dialogAction) QTimer::singleShot(0, std::move(dialogAction));
                QTest::mouseClick(button, Qt::LeftButton);
                window.activateWindow();
                QApplication::processEvents();
                return true;
            }
            return false;
        };
        command(window, "2");
        QVERIFY(click("Add bookmark…"));
        auto *title = window.findChild<QLineEdit *>("bookmarkTitle");
        QVERIFY(title->isVisible());
        QVERIFY(title->hasFocus());
        QVERIFY(!QApplication::activeModalWidget());
        QTest::keyClicks(title, "Review");
        QTest::keyClick(title, Qt::Key_Return);
        QVERIFY(!title->isVisible());
        QVERIFY(view->hasFocus());
        QCOMPARE(list->count(), 1);
        QCOMPARE(list->item(0)->text(), QString("1: Review (Page 2)"));
        QVERIFY(click("Bookmarks [Ctrl+Tab]"));
        QVERIFY(list->isVisible());
        QVERIFY(view->hasFocus());
        QVERIFY(click("Bookmarks [Ctrl+Tab]"));
        QVERIFY(!list->isVisible());
        QVERIFY(click("Find text… [/]"));
        auto *find = window.findChild<QLineEdit *>("findInput");
        QVERIFY(find->hasFocus());
        QTest::keyClick(find, Qt::Key_Escape);
        QVERIFY(click("Rotate clockwise [r]"));
        QCOMPARE(view->rotation(), 1);
        QVERIFY(click("Rotate counterclockwise [R]"));
        QCOMPARE(view->rotation(), 0);
        window.activateWindow();
        QApplication::processEvents();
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
        QTRY_VERIFY(window.findChild<QLabel *>("findStatus")->text().startsWith("Match"));
        QTest::keyClicks(view, "b");
        QTest::keyClick(title, Qt::Key_Escape);
        QVERIFY(window.findChild<QLabel *>("findStatus")->isVisible());
        QTest::keyClick(view, Qt::Key_Escape);
    }
    void bookmarksKeepTheirNumbersAndPositions() {
        const auto path = directory_.filePath("bookmarks.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        int scroll = 0;
        {
            ReaderWindow window;
            activate(window);
            QVERIFY(window.openDocument(path));
            auto *view = window.findChild<DocumentView *>();
            command(window, "2");
            view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() + 33);
            scroll = view->verticalScrollBar()->value();
            command(window, "bookmark reler este trecho");
            command(window, "b");
            auto *dock = window.findChild<QDockWidget *>("bookmarksDock");
            QVERIFY(!dock->isVisible());
            QTest::keyClick(view, Qt::Key_Tab, Qt::ControlModifier);
            QVERIFY(dock->isVisible());
            QVERIFY(view->hasFocus());
            QTest::keyClick(view, Qt::Key_Tab, Qt::ControlModifier);
            QVERIFY(dock->isHidden());
            QVERIFY(view->hasFocus());
            QTest::keyClick(view, Qt::Key_Tab, Qt::ControlModifier);
            QVERIFY(dock->isVisible());
            QCOMPARE(window.dockWidgetArea(dock), Qt::RightDockWidgetArea);
            auto *list = dock->findChild<QListWidget *>();
            QCOMPARE(list->count(), 2);
            QCOMPARE(list->item(1)->text(), QString("2: Page 2"));
            command(window, "rbookmark 2", [] {
                if (auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                    dialog->setTextValue("Important");
                    dialog->accept();
                }
            });
            command(window, "dbookmark 1");
            QCOMPARE(list->count(), 1);
            QCOMPARE(list->item(0)->text(), QString("2: Important (Page 2)"));
        }
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        command(window, "gbookmark 2");
        QCOMPARE(window.currentPage(), 1);
        QCOMPARE(window.findChild<DocumentView *>()->verticalScrollBar()->value(), scroll);
        command(window, "1");
        QTest::keyClick(window.findChild<DocumentView *>(), Qt::Key_2, Qt::ControlModifier);
        QCOMPARE(window.currentPage(), 1);
        command(window, "db 2");
        command(window, "b");
        command(window, "gb");
        auto *list = window.findChild<QListWidget *>("bookmarksList");
        QVERIFY(list->isVisible());
        QCOMPARE(list->count(), 1);
        QCOMPARE(list->item(0)->text(), QString("3: Page 2"));
        command(window, "bookmarks");
        QVERIFY(!list->isVisible());
        command(window, "bookmarks");
        QVERIFY(list->isVisible());
    }
    void restoreLastSessionWithViewSettings() {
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
            command(*reader, "theme burgundy");
            command(*reader, "double");
            command(*reader, "rotate");
            command(*reader, "2");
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
        QCOMPARE(reader->findChild<QComboBox *>("readingTheme")->currentIndex(), 3);
        QVERIFY(view->pageCanvas(1)->width() > view->pageCanvas(1)->height());
        QCOMPARE(view->pageCanvas(1)->size(), savedPageSize);
        QCOMPARE(view->verticalScrollBar()->value(), savedScroll);
        command(*reader, "3");
        command(*reader, "restore");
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
            auto *input = window.findChild<QLineEdit *>("pageCommand");
            input->setText(":restore");
            QVERIFY(QMetaObject::invokeMethod(input, "returnPressed", Qt::DirectConnection));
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
            QCOMPARE(reader->findChild<QComboBox *>("readingTheme")->currentIndex(), 3);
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
            auto *input = window.findChild<QLineEdit *>("pageCommand");
            input->setText(":restore");
            QVERIFY(QMetaObject::invokeMethod(input, "returnPressed", Qt::DirectConnection));
            auto *stack = window.findChild<QStackedWidget *>("documentReaders");
            auto *reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            QTest::keyClick(reader->findChild<DocumentView *>(), Qt::Key_1, Qt::AltModifier);
            reader = qobject_cast<ReaderWindow *>(stack->currentWidget());
            auto *view = reader->findChild<DocumentView *>();
            QCOMPARE(reader->currentPage(), 2);
            QCOMPARE(view->rotation(), 0);
            QCOMPARE(view->verticalScrollBar()->value(), 3600);
            QCOMPARE(view->horizontalScrollBar()->value(), 40);
            QCOMPARE(reader->findChild<QComboBox *>("readingTheme")->currentIndex(), 1);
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
        auto *input = window.findChild<QLineEdit *>("pageCommand");
        input->setText(":restore");
        QVERIFY(QMetaObject::invokeMethod(input, "returnPressed", Qt::DirectConnection));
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
        command(*reader, "zoom 200");
        view->horizontalScrollBar()->setValue(120);
        view->verticalScrollBar()->setValue(270);
        const auto origin = position(view);
        command(*reader, "3");
        QTest::keyClicks(view, "j");
        const auto destination = position(view);
        QTest::keyClicks(view, "''");
        QCOMPARE(position(view), origin);
        QTest::keyClicks(view, "''");
        QCOMPARE(position(view), destination);
        // Typing quotes into the command field must leave the PDF position alone.
        QTest::keyClicks(view, ":");
        auto *input = reader->findChild<QLineEdit *>("pageCommand");
        QTest::keyClicks(input, "''");
        QCOMPARE(input->text(), QString(":''"));
        QCOMPARE(position(view), destination);
        QTest::keyClick(input, Qt::Key_Escape);
        QTest::keyClicks(view, "''");
        QCOMPARE(position(view), origin);
        QVERIFY(window.openDocument(path));
        auto *other = qobject_cast<ReaderWindow *>(stack->currentWidget());
        auto *otherView = other->findChild<DocumentView *>();
        const auto otherStart = position(otherView);
        command(*other, "2");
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
        command(*other, "b Here");
        otherView->verticalScrollBar()->setValue(otherEnd.y() + 140);
        const auto withinPage = position(otherView);
        command(*other, "gb 1");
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
        command(*reader, "theme burgundy");
        command(*reader, "double");
        command(*reader, "zoom 150");
        command(*reader, "rotate");
        command(*reader, "2");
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
        QCOMPARE(reader->findChild<QComboBox *>("readingTheme")->currentIndex(), 3);
        QVERIFY(action(*reader, "Two-page view")->isChecked());
        QCOMPARE(view->horizontalScrollBar()->value(), position.x());
        QCOMPARE(view->verticalScrollBar()->value(), position.y());
        QTest::keyClick(view, Qt::Key_X, Qt::ShiftModifier);
        QCOMPARE(bar->count(), 2);
        QTest::keyClicks(view, ":");
        auto *input = reader->findChild<QLineEdit *>("pageCommand");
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
        command(*first, "2");
        command(*first, "theme sepia");
        auto *firstView = first->findChild<DocumentView *>();
        QTest::keyClicks(firstView, "+r");
        const QSize rotatedSize = firstView->pageCanvas(1)->size();
        const auto firstPalette = first->palette();

        command(*first, QStringLiteral("open \"%1\"").arg(second));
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
        command(*first, "tabs");
        QVERIFY(bar->isHidden());
        command(*first, "tabs");
        QVERIFY(bar->isVisible());

        QVERIFY(window.openDocument(second));
        QCOMPARE(bar->count(), 3);
        QCOMPARE(active(), secondReader);
        command(*secondReader, "tab 1");
        QCOMPARE(active(), first);
        command(*first, "tabclose 2");
        QCOMPARE(bar->count(), 2);
        QCOMPARE(active(), first);
        QCOMPARE(bar->tabText(1), QString("2: third-tab.pdf"));
        QTest::keyClicks(firstView, "x");
        QCOMPARE(bar->count(), 1);
        QCOMPARE(bar->tabToolTip(0), QFileInfo(third).fileName());
        QVERIFY(bar->isHidden());
        command(*active(), "tabclose");
        QCOMPARE(bar->count(), 0);
        QVERIFY(active()->findChild<QListWidget *>("welcomeRecentList")->isVisible());
        command(*active(), "q");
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
        ReaderWindow first, second;
        activate(first);
        QVERIFY(first.openDocument(path));
        activate(second);
        QVERIFY(second.openDocument(path));
        command(first, "b First");
        auto *list = second.findChild<QListWidget *>("bookmarksList");
        QTRY_COMPARE(list->count(), 1);
        command(second, "b Second");
        auto *other = first.findChild<QListWidget *>("bookmarksList");
        QTRY_COMPARE(other->count(), 2);
        command(first, "db 1");
        QTRY_COMPARE(list->count(), 1);
        QVERIFY(list->item(0)->text().contains("Second"));

        // Commit an external change before the event loop delivers its notification.
        Document doc;
        QString error;
        QVERIFY(doc.open(path, error));
        AnnotationStore external;
        QVERIFY(external.load(path, doc.fingerprint(), 3, error));
        external.bookmarks.append({external.nextBookmarkId++, 0, {}, "External"});
        QVERIFY(external.save(path, doc.fingerprint(), error));
        auto *input = first.findChild<QLineEdit *>("pageCommand");
        input->setText(":b Local");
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
        command(*reader, "2");
        const auto before = view->pageCanvas(1)->grab().toImage();
        QTest::keyClicks(view, "/");
        QVERIFY(input->hasFocus());
        QTest::keyClicks(input, "pAgE");
        QCOMPARE(input->text(), QString("pAgE"));
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_VERIFY(status->text().startsWith("Match 2 of 3"));
        QCOMPARE(reader->currentPage(), 1);
        QVERIFY(view->pageCanvas(1)->grab().toImage() != before);
        QTest::keyClicks(view, ":");
        QTest::keyClick(reader->findChild<QLineEdit *>("pageCommand"), Qt::Key_Escape);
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        auto *view = window.findChild<DocumentView *>();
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        auto *view = window.findChild<DocumentView *>();
        auto *page = view->pageCanvas(0);
        const auto pixel = [page](QPointF position) {
            return QPoint(qRound(position.x() * page->width()), qRound(position.y() * page->height()));
        };
        const auto start = glyphs.first().bounds.center();
        const auto end = glyphs.last().bounds.center();
        drag(*page, pixel(start), pixel(end));
        QCOMPARE(view->selectedText(), QString("First line\nSecond line"));
        auto *menu = window.findChild<QMenu *>("annotationMenu");
        QTest::keyClicks(view, "a");
        QVERIFY(menu->isVisible());
        QToolButton *highlight = nullptr;
        for (auto *button : menu->findChildren<QToolButton *>()) {
            if (button->defaultAction() == action(window, "Highlight")) highlight = button;
        }
        QVERIFY(highlight);
        QTest::mouseClick(highlight, Qt::LeftButton);
        QVERIFY(view->selectedText().isEmpty());
        AnnotationStore store;
        QVERIFY2(store.load(path, document.fingerprint(), 1, error), qPrintable(error));
        QCOMPARE(store.items.size(), 1);
        QCOMPARE(store.items.first().kind, Annotation::Kind::TextHighlight);
        QCOMPARE(store.items.first().points.size(), glyphs.size() * 2);
        action(window, "Eraser")->trigger();
        QSignalSpy erased(view, &DocumentView::annotationEraseRequested);
        QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, pixel((start + end) / 2));
        QCOMPARE(erased.count(), 0);
        QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, pixel(end));
        QCOMPARE(erased.count(), 1);
        action(window, "Undo")->trigger();
        QVERIFY(store.load(path, document.fingerprint(), 1, error));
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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        auto *view = window.findChild<DocumentView *>();
        auto *input = window.findChild<QLineEdit *>("pageCommand");
        QTest::keyClicks(view, ":");
        input->setText(QStringLiteral(":o \"%1/a fo").arg(directory_.path()));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral(":o \"%1/").arg(folder));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral(":o \"%1\"").arg(first));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral(":o \"%1\"").arg(second));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral(":o \"%1\"").arg(first));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(window.windowTitle().startsWith("report one.pdf"));

        QTest::keyClicks(view, ":");
        const auto relative = QDir::current().relativeFilePath(folder);
        input->setText(QStringLiteral(":open %1").arg(relative));
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(input->text(), QStringLiteral(":open %1/").arg(relative));
        QTest::keyClicks(input, "report t");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QStringLiteral(":open %1/report two.PDF").arg(relative));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(window.windowTitle().startsWith("report two.PDF"));

        QTest::keyClicks(view, ":");
        input->setText(":open ~");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString(":open ~/"));
        QTest::keyClick(input, Qt::Key_Escape);
    }
    void tabCompletesCommandsAndArguments() {
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        auto *view = window.findChild<DocumentView *>();
        auto *input = window.findChild<QLineEdit *>("pageCommand");
        QTest::keyClicks(view, ":");
        QTest::keyClicks(input, "g");
        for (const auto &expected : {QString(":gbookmark"), QString(":gb"), QString(":gbookmark")}) {
            QTest::keyClick(input, Qt::Key_Tab);
            QCOMPARE(input->text(), expected);
        }
        QTest::keyClick(input, Qt::Key_Escape);
        QTest::keyClicks(view, ":");
        QTest::keyClicks(input, "r");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString(":recents"));
        QVERIFY(input->hasFocus());
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString(":restore"));
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString(":rotate"));
        QTest::keyClicks(input, " l");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString(":rotate left"));
        QTest::keyClick(input, Qt::Key_Escape);
        QVERIFY(!input->isVisible());

        QTest::keyClicks(view, ":");
        QTest::keyClicks(input, "pag");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString(":page"));
        QTest::keyClicks(input, " 2");
        QTest::keyClick(input, Qt::Key_Tab);
        QCOMPARE(input->text(), QString(":page 2"));
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(window.currentPage(), 1);
    }
    void rotateDocumentViewAndAnnotations() {
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        auto *view = window.findChild<DocumentView *>();
        command(window, "2");
        auto *page = view->pageCanvas(1);
        const QSize original = page->size();
        QTest::keyClicks(view, "r");
        QCOMPARE(page->size(), original.transposed());
        QCOMPARE(window.currentPage(), 1);
        QTest::keyClick(view, Qt::Key_R, Qt::ShiftModifier);
        QCOMPARE(page->size(), original);
        command(window, "rotate right");
        QCOMPARE(page->size(), original.transposed());
        command(window, "rotate left");
        QCOMPARE(page->size(), original);
        command(window, "rotate");
        QCOMPARE(page->size(), original.transposed());
        QVERIFY(window.openDocument(pdf_));
        QCOMPARE(view->pageCanvas(1)->size(), original);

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
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        auto *view = window.findChild<DocumentView *>();
        auto *toggle = action(window, "Two-page view");
        QVERIFY(toggle);
        QVERIFY(!toggle->isChecked());
        command(window, "3");
        QCOMPARE(window.currentPage(), 2);
        QTest::keyClicks(view, "2");
        QVERIFY(toggle->isChecked());
        QCOMPARE(window.currentPage(), 2);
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
        command(window, "2");
        QCOMPARE(window.currentPage(), 1);
        command(window, "single");
        QVERIFY(!toggle->isChecked());
        QVERIFY(left->y() < right->y());
        command(window, "double");
        QVERIFY(toggle->isChecked());
        QTest::keyClicks(view, "1");
        QVERIFY(!toggle->isChecked());
        toggle->trigger();
        QVERIFY(toggle->isChecked());
        QCOMPARE(left->y(), right->y());
        QCOMPARE(window.currentPage(), 1);
    }
    void legacyRecentFilesAreImported() {
        QSettings settings;
        settings.remove("recentFiles");
        QSettings legacy(QSettings::defaultFormat(), QSettings::UserScope, "Nightreader", "Nightreader");
        legacy.setValue("recentFiles", QStringList{pdf_});
        ReaderWindow window;
        auto *list = window.findChild<QListWidget *>("welcomeRecentList");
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
        ReaderWindow window;
        activate(window);
        auto *welcome = window.findChild<QListWidget *>("welcomeRecentList");
        QVERIFY(welcome->hasFocus());
        QVERIFY(welcome->item(14)->text().startsWith("15: recent-15.pdf"));
        welcome->clearFocus();
        QTest::keyClicks(&window, "jjk");
        QCOMPARE(welcome->currentRow(), 1);
        QTest::keyClicks(&window, "1");
        QVERIFY(window.windowTitle().startsWith("recent-1.pdf"));

        QSettings().setValue("recentFiles", paths);
        bool enteredIndex = false;
        command(window, "recents", [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *list = dialog->findChild<QListWidget *>("recentFilesList");
            auto *index = dialog->findChild<QLineEdit *>("recentFileIndex");
            if (list && index) {
                QTest::keyClicks(dialog, "jjk:");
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
        QVERIFY(window.windowTitle().startsWith("recent-15.pdf"));
        command(window, "2");
        QCOMPARE(window.currentPage(), 1);

        QSettings().setValue("recentFiles", paths);
        ReaderWindow second;
        activate(second);
        QTest::keyClicks(&second, "2");
        QVERIFY(second.windowTitle().startsWith("recent-2.pdf"));

        QSettings().setValue("recentFiles", paths);
        ReaderWindow startup;
        activate(startup);
        QTest::keyClicks(startup.findChild<QListWidget *>("welcomeRecentList"), ":");
        auto *input = startup.findChild<QLineEdit *>("pageCommand");
        QVERIFY(input->hasFocus());
        QTest::keyClicks(input, "12");
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(startup.windowTitle().startsWith("recent-12.pdf"));
    }
    void recentFilesFromWelcomeCommandAndToolbox() {
        QSettings().clear();
        const auto other = directory_.filePath("another.pdf");
        const auto missing = directory_.filePath("moved.pdf");
        QVERIFY(QFile::copy(pdf_, other));
        QVERIFY(QFile::copy(pdf_, missing));
        {
            ReaderWindow prior;
            QVERIFY(prior.openDocument(pdf_));
            QVERIFY(prior.openDocument(other));
            QVERIFY(prior.openDocument(pdf_));
            QVERIFY(prior.openDocument(missing));
        }
        QVERIFY(QFile::remove(missing));
        ReaderWindow window;
        activate(window);
        auto *welcome = window.findChild<QListWidget *>("welcomeRecentList");
        QVERIFY(welcome && welcome->isVisible());
        window.resize(1600, 800);
        QApplication::processEvents();
        const int wideList = welcome->width();
        QVERIFY(wideList >= 640);
        QVERIFY(std::abs(welcome->mapTo(&window, welcome->rect().center()).x() - window.rect().center().x()) <= 1);
        window.resize(540, 600);
        QApplication::processEvents();
        QVERIFY(welcome->width() < wideList);
        QVERIFY(welcome->width() >= window.width() - 80);
        QCOMPARE(welcome->count(), 3);
        QCOMPARE(welcome->item(1)->data(Qt::UserRole).toString(), pdf_);
        QVERIFY(welcome->item(1)->text().contains(directory_.path()));
        QTest::mouseClick(welcome->viewport(), Qt::LeftButton, Qt::NoModifier,
            welcome->visualItemRect(welcome->item(1)).center());
        QVERIFY(!welcome->isVisible());
        QVERIFY(window.windowTitle().startsWith("sample.pdf"));

        bool sawUnavailable = false;
        command(window, "recents", [&] {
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
        QVERIFY(window.windowTitle().startsWith("another.pdf"));

        auto *view = window.findChild<DocumentView *>();
        auto *menu = window.findChild<QMenu *>("annotationMenu");
        {
            auto *canvas = view->pageCanvas(0);
            const QPoint point(100, 100);
            QContextMenuEvent context(QContextMenuEvent::Mouse, point, canvas->mapToGlobal(point));
            QApplication::sendEvent(canvas, &context);
            QApplication::processEvents();
            QVERIFY(menu->isVisible());
            QToolButton *target = nullptr;
            for (auto *button : menu->findChildren<QToolButton *>()) {
                QVERIFY(button->defaultAction()->text() != "Open document…");
                if (button->defaultAction()->text() == "Open recent…") target = button;
            }
            QVERIFY(target);
            bool sawDialog = false;
            QTimer::singleShot(0, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                sawDialog = dialog->objectName() == "recentFilesDialog";
                QTest::keyClick(dialog, Qt::Key_Escape);
                if (dialog->isVisible()) dialog->reject();
            });
            QTest::mouseClick(target, Qt::LeftButton);
            QVERIFY(sawDialog);
            QVERIFY(!menu->isVisible());
        }
    }
    void openPickerNavigatesWithVimKeys() {
        const auto root = directory_.filePath("picker-root");
        const auto folder = QDir(root).filePath("child");
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(QFile::copy(pdf_, QDir(folder).filePath("a.pdf")));
        QVERIFY(QFile::copy(pdf_, QDir(folder).filePath("b.pdf")));
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        auto *view = window.findChild<DocumentView *>();
        bool usedPicker = false;
        QTimer::singleShot(0, [&] {
            auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!picker) return;
            auto *list = picker->findChild<QAbstractItemView *>(
                picker->viewMode() == QFileDialog::List ? "listView" : "treeView");
            auto *buttons = picker->findChild<QDialogButtonBox *>();
            if (!list || !buttons || buttons->isVisible()) { picker->reject(); return; }
            const auto selectFirst = [list](int minimum) {
                for (int retry = 0; retry < 100; ++retry) {
                    const auto rootIndex = list->rootIndex();
                    if (list->model()->rowCount(rootIndex) >= minimum) {
                        list->setCurrentIndex(list->model()->index(0, 0, rootIndex));
                        list->setFocus();
                        return true;
                    }
                    QTest::qWait(10);
                }
                return false;
            };
            picker->setDirectory(root);
            if (!selectFirst(1)) { picker->reject(); return; }
            QTest::keyClicks(list, "l");
            if (picker->directory().absolutePath() != folder) { picker->reject(); return; }
            QTest::keyClicks(list, "h");
            if (picker->directory().absolutePath() != root || !selectFirst(1)) { picker->reject(); return; }
            QTest::keyClicks(list, "l");
            if (!selectFirst(2)) { picker->reject(); return; }
            QTest::keyClicks(list, "jkj");
            usedPicker = list->currentIndex().data().toString() == "b.pdf";
            QTest::keyClick(list, Qt::Key_Return);
            if (picker->isVisible()) picker->reject();
        });
        QTest::keyClicks(view, "o");
        QVERIFY(usedPicker);
        QVERIFY(window.windowTitle().startsWith("b.pdf"));
    }
    void openHelpAndQuitCommands() {
        const QString path = directory_.filePath("with  spaces.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(pdf_));
        for (const auto &alias : {"o", "open"}) {
            command(window, QString(alias) + " \"" + path + "\"");
            QVERIFY(window.windowTitle().startsWith("with  spaces.pdf"));
            command(window, "page 2");
            bool sawPicker = false;
            command(window, alias, [&] {
                auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                sawPicker = dialog != nullptr;
                if (auto *active = qobject_cast<QDialog *>(QApplication::activeModalWidget())) active->reject();
            });
            QVERIFY(sawPicker);
            QCOMPARE(window.currentPage(), 1);
        }
        for (const auto &alias : {"h", "help"}) {
            bool sawHelp = false;
            command(window, alias, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                auto *guide = dialog ? dialog->findChild<QTextBrowser *>() : nullptr;
                const auto text = guide ? guide->toPlainText() : QString{};
                sawHelp = text.contains(":open") && text.contains(":recents") &&
                    text.contains(":15") && text.contains("Tab") && text.contains(":rotate left") &&
                    text.contains(":rbookmark 3") && text.contains("Highlight to mark the selection");
                if (auto *active = qobject_cast<QDialog *>(QApplication::activeModalWidget())) active->accept();
            });
            QVERIFY(sawHelp);
        }
        for (const auto &alias : {"q", "quit"}) {
            activate(window);
            command(window, alias);
            QVERIFY(!window.isVisible());
        }
    }
    void quitRespectsUnsavedAnnotations() {
        const QString path = directory_.filePath("unsaved.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        const auto original = contents(path);
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        // Block sidecar creation without relying on platform-specific permissions.
        QVERIFY(QDir().mkdir(path + ".lucubra.json"));
        action(window, "Highlight")->trigger();
        drag(*window.findChild<DocumentView *>()->pageCanvas(0), {50, 70}, {200, 140});
        bool askedToDiscard = false;
        command(window, "q", [&] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            askedToDiscard = dialog && dialog->button(QMessageBox::Cancel);
            if (askedToDiscard) QTest::mouseClick(dialog->button(QMessageBox::Cancel), Qt::LeftButton);
            else if (dialog) dialog->reject();
        });
        QVERIFY(askedToDiscard);
        QVERIFY(window.isVisible());
        command(window, "quit", [&] {
            if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                QTest::mouseClick(dialog->button(QMessageBox::Discard), Qt::LeftButton);
        });
        QVERIFY(!window.isVisible());
        QCOMPARE(contents(path), original);
    }
    void writeAliasesAndSaveBeforeQuit() {
        const QString path = directory_.filePath("write-commands.pdf");
        QVERIFY(QFile::copy(pdf_, path));
        const auto original = contents(path);
        ReaderWindow window;
        activate(window);
        QVERIFY(window.openDocument(path));
        QVERIFY(QDir().mkdir(path + ".lucubra.json"));
        action(window, "Highlight")->trigger();
        drag(*window.findChild<DocumentView *>()->pageCanvas(0), {50, 70}, {200, 140});
        command(window, "wq");
        QVERIFY(window.isVisible());
        QVERIFY(window.findChild<QLineEdit *>("pageCommand")->isVisible());
        QVERIFY(window.statusBar()->currentMessage().contains("Could not save"));
        QVERIFY(QDir().rmdir(path + ".lucubra.json"));
        Document document;
        QString error;
        QVERIFY(document.open(path, error));
        AnnotationStore saved;
        for (const auto &alias : {"s", "save", "w", "write"}) {
            command(window, alias);
            QVERIFY(saved.load(path, document.fingerprint(), 3, error));
            QCOMPARE(saved.items.size(), 1);
            QCOMPARE(saved.items[0].kind, Annotation::Kind::Highlight);
            QVERIFY(window.isVisible());
            QVERIFY(!window.findChild<QLineEdit *>("pageCommand")->isVisible());
            QVERIFY(QFile::remove(path + ".lucubra.json"));
        }
        // Explicit save writes even when autosave has already cleared the dirty flag.
        command(window, "write");
        QVERIFY(QFile::exists(path + ".lucubra.json"));
        command(window, "w " + path);
        QVERIFY(window.findChild<QLineEdit *>("pageCommand")->isVisible());
        QCOMPARE(contents(path), original);
        command(window, "wq");
        QVERIFY(!window.isVisible());
        QVERIFY(saved.load(path, document.fingerprint(), 3, error));
        QCOMPARE(saved.items.size(), 1);
        QCOMPARE(contents(path), original);
        ReaderWindow empty;
        activate(empty);
        command(empty, "wq");
        QVERIFY(empty.isVisible());
        QVERIFY(empty.statusBar()->currentMessage().contains("Open a document"));
    }

};
QTEST_MAIN(ReaderTests)
#include "reader_tests.moc"
