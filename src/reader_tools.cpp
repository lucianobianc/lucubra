#include "reader_window.h"
#include "reader_popups.h"
#include "tabbed_reader_window.h"
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QMenu>
#include <QSettings>
#include <QStatusBar>
#include <QToolButton>
#include <QWidgetAction>
using namespace ReaderPopups;

void ReaderWindow::createActions()
{
    auto *copy = new QAction(QStringLiteral("Copy selected text"), view_);
    copy->setShortcut(QKeySequence::Copy);
    copy->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    view_->addAction(copy);
    connect(copy, &QAction::triggered, this, [this] {
        const auto text = view_->selectedText();
        if (!text.isEmpty()) QApplication::clipboard()->setText(text);
    });
    twoPageAction_ = new QAction(QStringLiteral("Two-page view"), this);
    twoPageAction_->setCheckable(true);
    connect(twoPageAction_, &QAction::toggled, view_, &DocumentView::setTwoPageView);
    connect(twoPageAction_, &QAction::triggered, this, [this] { annotationMenu_->hide(); });
    helpAction_ = new QAction(QStringLiteral("Help [?]"), this);
    addAction(helpAction_);
    connect(helpAction_, &QAction::triggered, this, &ReaderWindow::showHelp);
}

void ReaderWindow::createAnnotationTools()
{
    annotationMenu_ = new QMenu(this);
    annotationMenu_->setObjectName("annotationMenu");
    auto *body = new QFrame(annotationMenu_);
    body->setObjectName("annotationToolbox");
    auto *layout = new QGridLayout(body);
    layout->setContentsMargins(8, 8, 8, 8);
    auto addButton = [this, body, layout](QAction *action, ReaderIcon icon, int row, int column) {
        iconActions_.append({action, icon});
        auto *button = new QToolButton(body);
        button->setDefaultAction(action);
        button->setAutoRaise(true);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setIconSize(QSize(24, 24));
        button->setMinimumSize(38, 38);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setAccessibleName(action->text());
        layout->addWidget(button, row, column);
    };
    auto *tools = new QActionGroup(this);
    auto addTool = [this, tools, addButton](const QString &label, PageCanvas::Tool tool,
                       ReaderIcon icon, int row, int column) {
        auto *action = new QAction(label, this);
        action->setCheckable(true);
        tools->addAction(action);
        addAction(action);
        addButton(action, icon, row, column);
        if (tool != PageCanvas::Tool::Navigate) annotationActions_.append(action);
        connect(action, &QAction::triggered, this, [this, tool] {
            annotationMenu_->hide();
            view_->setTool(tool);
            scroll_->setFocus();
        });
        return action;
    };
    navigateAction_ = addTool(QStringLiteral("Navigate [Esc]"), PageCanvas::Tool::Navigate, ReaderIcon::Navigate, 0, 0);
    navigateAction_->setChecked(true);
    addTool(QStringLiteral("Highlight"), PageCanvas::Tool::Highlight, ReaderIcon::Highlight, 0, 1);
    addTool(QStringLiteral("Draw"), PageCanvas::Tool::Ink, ReaderIcon::Draw, 0, 2);
    addTool(QStringLiteral("Text"), PageCanvas::Tool::Text, ReaderIcon::Text, 0, 3);
    addTool(QStringLiteral("Eraser"), PageCanvas::Tool::Eraser, ReaderIcon::Eraser, 0, 4);
    auto *color = new QAction(QStringLiteral("Color…"), this);
    addButton(color, ReaderIcon::Color, 1, 0);
    annotationActions_.append(color);
    connect(color, &QAction::triggered, this, [this] {
        annotationMenu_->hide();
        const auto selected = QColorDialog::getColor(annotationColor_, this, QStringLiteral("Annotation color"));
        if (selected.isValid()) { annotationColor_ = selected; view_->setColor(selected); }
    });
    strokeSelector_ = new QComboBox(body);
    strokeSelector_->setObjectName("strokeWidth");
    for (const auto &name : {QStringLiteral("Thin stroke"), QStringLiteral("Medium stroke"), QStringLiteral("Thick stroke")}) {
        strokeSelector_->addItem(QString{});
        const int index = strokeSelector_->count() - 1;
        strokeSelector_->setItemData(index, name, Qt::ToolTipRole);
        strokeSelector_->setItemData(index, name, Qt::AccessibleTextRole);
    }
    strokeSelector_->setAccessibleName(QStringLiteral("Stroke thickness"));
    strokeSelector_->setToolTip(QStringLiteral("Stroke thickness"));
    strokeSelector_->setIconSize(QSize(24, 24));
    strokeSelector_->setCurrentIndex(1);
    layout->addWidget(strokeSelector_, 1, 1, 1, 2);
    connect(strokeSelector_, &QComboBox::currentIndexChanged, this, [this](int index) {
        view_->setPenWidth(index == 0 ? 0.002 : index == 1 ? 0.004 : 0.008);
        const auto name = strokeSelector_->itemData(index, Qt::AccessibleTextRole).toString();
        strokeSelector_->setToolTip(name);
        strokeSelector_->setAccessibleDescription(name);
    });
    auto *undoAction = new QAction(QStringLiteral("Undo"), this);
    undoAction->setShortcut(QKeySequence::Undo);
    addAction(undoAction);
    addButton(undoAction, ReaderIcon::Undo, 1, 3);
    annotationActions_.append(undoAction);
    connect(undoAction, &QAction::triggered, this, [this] { annotationMenu_->hide(); undo(); });
    auto *save = new QAction(QStringLiteral("Save"), this);
    save->setShortcut(QKeySequence::Save);
    addAction(save);
    addButton(save, ReaderIcon::Save, 1, 4);
    annotationActions_.append(save);
    connect(save, &QAction::triggered, this, [this] { annotationMenu_->hide(); saveAnnotations(true); });
    auto *contents = new QWidgetAction(annotationMenu_);
    contents->setDefaultWidget(body);
    annotationMenu_->addAction(contents);
    updateToolIcons(palette().color(QPalette::WindowText));
}

void ReaderWindow::showAnnotationTools(QPoint globalPosition)
{
    if (document_.pageCount() == 0) return;
    annotationMenu_->popup(globalPosition);
    auto *body = annotationMenu_->findChild<QFrame *>("annotationToolbox");
    moveToolboxFocus(qobject_cast<QGridLayout *>(body->layout()), 0);
}

void ReaderWindow::applyTheme(int index)
{
    if (index < 0 || index > 3) return;
    readingTheme_ = index;
    view_->setTheme(static_cast<PageCanvas::Theme>(index), filterIntensities_[index], filterContrasts_[index], filterSaturations_[index]);
    const auto colors = themePalette();
    if (tabs_) tabs_->updateTheme(*this);
    setPalette(colors);
    annotationMenu_->setPalette(colors);
    scroll_->viewport()->setPalette(colors);
    highlightOutlinePage(page_);
    updateToolIcons(palette().color(QPalette::WindowText));
}

void ReaderWindow::adjustFilter(FilterControl control, int amount)
{
    if (readingTheme_ == 0) {
        statusBar()->showMessage(QStringLiteral("Light uses original document colors. Choose a filter with t/T."), 3000);
        return;
    }
    auto &values = control == FilterControl::Intensity ? filterIntensities_ :
        control == FilterControl::Contrast ? filterContrasts_ : filterSaturations_;
    const auto key = control == FilterControl::Intensity ? QStringLiteral("filterIntensity") :
        control == FilterControl::Contrast ? QStringLiteral("filterContrast") : QStringLiteral("filterSaturation");
    const auto label = control == FilterControl::Intensity ? QStringLiteral("Intensity") :
        control == FilterControl::Contrast ? QStringLiteral("Contrast") : QStringLiteral("Saturation");
    auto &value = values[readingTheme_];
    value = qBound(0, value + amount, control == FilterControl::Intensity ? 100 : 200);
    QSettings().setValue(QStringLiteral("%1/%2").arg(key).arg(readingTheme_), value);
    view_->setTheme(static_cast<PageCanvas::Theme>(readingTheme_), filterIntensities_[readingTheme_],
        filterContrasts_[readingTheme_], filterSaturations_[readingTheme_]);
    statusBar()->showMessage(QStringLiteral("%1: %2%").arg(label).arg(value), 3000);
}

QPalette ReaderWindow::themePalette() const
{
    if (readingTheme_ == 0) return {};
    const QColor backgrounds[] = {QColor("#17191e"), QColor("#d4c3a3"), QColor("#21141d")};
    const QColor foregrounds[] = {QColor("#dadde3"), QColor("#463627"), QColor("#e4bcc5")};
    const QColor background = backgrounds[readingTheme_ - 1];
    const QColor foreground = foregrounds[readingTheme_ - 1];
    QPalette colors;
    for (auto role : {QPalette::Window, QPalette::Base, QPalette::Button, QPalette::ToolTipBase})
        colors.setColor(role, background);
    colors.setColor(QPalette::AlternateBase, background.lighter(110));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText})
        colors.setColor(role, foreground);
    colors.setColor(QPalette::Light, background.lighter(130));
    colors.setColor(QPalette::Midlight, background.lighter(115));
    colors.setColor(QPalette::Mid, background.darker(115));
    colors.setColor(QPalette::Dark, background.darker(145));
    colors.setColor(QPalette::Shadow, background.darker(180));
    colors.setColor(QPalette::Highlight, QColor("#335f92"));
    colors.setColor(QPalette::HighlightedText, Qt::white);
    auto placeholder = foreground;
    placeholder.setAlpha(170);
    colors.setColor(QPalette::PlaceholderText, placeholder);
    return colors;
}

void ReaderWindow::updateToolIcons(QColor foreground)
{
    if (toolIconForeground_ == foreground) return;
    toolIconForeground_ = foreground;
    for (const auto &entry : iconActions_) entry.first->setIcon(readerIcon(entry.second, foreground));
    const ReaderIcon strokes[] = {ReaderIcon::ThinStroke, ReaderIcon::MediumStroke, ReaderIcon::ThickStroke};
    for (int i = 0; i < 3; ++i) strokeSelector_->setItemIcon(i, readerIcon(strokes[i], foreground));
}
