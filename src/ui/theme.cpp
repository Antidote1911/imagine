#include "theme.h"

#include <QApplication>
#include <QPalette>
#include <QString>
#include <QStyleFactory>

namespace theme {

namespace {
const QColor kWindow(0x2b, 0x2b, 0x2e);
const QColor kPanel(0x33, 0x33, 0x37);
const QColor kBase(0x24, 0x24, 0x27);
const QColor kText(0xdc, 0xdc, 0xde);
const QColor kDim(0x8a, 0x8a, 0x90);
const QColor kAccent(0x3d, 0x8b, 0xfd);
} // namespace

void apply(QApplication& app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QPalette p;
    p.setColor(QPalette::Window, kWindow);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, kBase);
    p.setColor(QPalette::AlternateBase, kPanel);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Button, kPanel);
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::ToolTipBase, kPanel);
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::PlaceholderText, kDim);
    p.setColor(QPalette::Highlight, kAccent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, kAccent);
    for (QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, kDim);
    app.setPalette(p);
    app.setStyleSheet(QStringLiteral(
        "QToolTip { border: 1px solid #55555a; padding: 3px; }"
        "QToolBar { border: none; spacing: 2px; padding: 3px; }"
        "QToolBar QToolButton { padding: 5px 8px; border-radius: 4px; }"
        "QToolBar QToolButton:checked { background: #3d8bfd; color: white; }"
        "QStatusBar QLabel { color: #8a8a90; padding: 0 8px; }"
        "QSplitter::handle { background: #1c1c1e; }"
        "QTabWidget::pane { border: none; }"
        "QTabBar { qproperty-drawBase: 0; }"));
}

QString dockStyleSheet()
{
    return QStringLiteral(
        "ads--CDockAreaWidget { background: #2b2b2e; }"
        "ads--CDockAreaTitleBar { background: #242427; border-bottom: 1px solid #1c1c1e; }"
        "ads--CDockWidgetTab { background: #242427; padding: 0 6px; }"
        "ads--CDockWidgetTab[activeTab=\"true\"] { background: #333337; }"
        "ads--CDockWidgetTab QLabel { color: #8a8a90; }"
        "ads--CDockWidgetTab[activeTab=\"true\"] QLabel { color: #dcdcde; }"
        "ads--CDockWidget { background: #2b2b2e; border: none; }"
        "ads--CDockContainerWidget > QSplitter { padding: 0; }"
        "ads--CAutoHideSideBar { background: #2b2b2e; border: none; }"
        "ads--CAutoHideTab { background: #2b2b2e; color: #8a8a90; border: none; padding: 4px 2px; }"
        "ads--CAutoHideTab:hover { color: #dcdcde; }"
        "ads--CAutoHideDockContainer { background: #2b2b2e; border: 1px solid #1c1c1e; }"
        "ads--CDockContainerWidget ads--CDockSplitter::handle { background: #1c1c1e; }"
        "ads--CDockContainerWidget ads--CDockSplitter::handle:hover { background: #3d8bfd; }");
}

} // namespace theme
