#include "titlebar.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QWindow>

namespace {
constexpr int kBarHeight = 34;
constexpr int kEdge = 5; // largeur des bords qui redimensionnent la fenêtre
} // namespace

CaptionButton::CaptionButton(Kind kind, QWidget* parent) : QAbstractButton(parent), kind_(kind)
{
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(sizeHint());
    setToolTip(kind == Minimize ? tr("Réduire") : kind == Maximize ? tr("Agrandir") : tr("Fermer"));
}

void CaptionButton::setRestore(bool restore)
{
    restore_ = restore;
    setToolTip(kind_ != Maximize ? toolTip() : restore ? tr("Restaurer") : tr("Agrandir"));
    update();
}

void CaptionButton::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const bool hot = underMouse();
    if (hot) p.fillRect(rect(), kind_ == Close ? QColor(196, 43, 28) : QColor(66, 66, 66));
    if (isDown() && kind_ != Close) p.fillRect(rect(), QColor(78, 78, 78));
    p.setPen(QPen(hot && kind_ == Close ? Qt::white : QColor(222, 222, 222), 1.2));
    p.setRenderHint(QPainter::Antialiasing, kind_ == Close);
    const QPointF c = QRectF(rect()).center();
    const double h = 5; // demi-côté du glyphe
    switch (kind_) {
    case Minimize: p.drawLine(QPointF(c.x() - h, c.y() + 0.5), QPointF(c.x() + h, c.y() + 0.5)); break;
    case Maximize:
        if (restore_) {
            p.drawRect(QRectF(c.x() - h + 0.5, c.y() - h + 2.5, 2 * h - 2, 2 * h - 2));
            p.drawPolyline(QPolygonF{{c.x() - h + 2.5, c.y() - h + 0.5}, {c.x() + h + 0.5, c.y() - h + 0.5}, {c.x() + h + 0.5, c.y() + h - 2.5}});
        } else {
            p.drawRect(QRectF(c.x() - h + 0.5, c.y() - h + 0.5, 2 * h, 2 * h));
        }
        break;
    case Close:
        p.drawLine(QPointF(c.x() - h, c.y() - h), QPointF(c.x() + h, c.y() + h));
        p.drawLine(QPointF(c.x() - h, c.y() + h), QPointF(c.x() + h, c.y() - h));
        break;
    }
}

TitleBar::TitleBar(QWidget* window, QMenuBar* menus, bool system) : QWidget(window), window_(window), menus_(menus), system_(system)
{
    setObjectName(QStringLiteral("titleBar"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral("#titleBar { background: #323232; border-bottom: 1px solid #1e1e1e; }"));
    setFixedHeight(kBarHeight);

    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(8, 0, 0, 0);
    l->setSpacing(4);
    auto* icon = new QLabel;
    icon->setPixmap(QApplication::windowIcon().pixmap(20, 20));
    icon->setAttribute(Qt::WA_TransparentForMouseEvents);
    l->addWidget(icon);
    menus_->setParent(this);
    menus_->setNativeMenuBar(false); // dans la barre, même avec un menu global (KDE, macOS)
    menus_->installEventFilter(this);
    l->addWidget(menus_, 0, Qt::AlignVCenter);
    l->addStretch(1);
    minimize_ = new CaptionButton(CaptionButton::Minimize);
    maximize_ = new CaptionButton(CaptionButton::Maximize);
    auto* close = new CaptionButton(CaptionButton::Close);
    for (CaptionButton* b : {minimize_, maximize_, close}) l->addWidget(b);
    connect(minimize_, &QAbstractButton::clicked, window_, &QWidget::showMinimized);
    connect(maximize_, &QAbstractButton::clicked, this, &TitleBar::toggleMaximized);
    connect(close, &QAbstractButton::clicked, window_, &QWidget::close); // closeEvent demande d'enregistrer

    // Titre au centre de la barre, au-dessus des autres éléments, sans capter la souris
    title_ = new QLabel(this);
    title_->setAlignment(Qt::AlignCenter);
    title_->setStyleSheet(QStringLiteral("color: #dedede;"));
    title_->setAttribute(Qt::WA_TransparentForMouseEvents);
    connect(window_, &QWidget::windowTitleChanged, this, [this] { placeTitle(); });
    if (system_)
        for (QWidget* w : std::initializer_list<QWidget*>{icon, title_, minimize_, maximize_, close}) w->hide();
}

QString TitleBar::title() const
{
    return window_->windowTitle();
}

void TitleBar::windowStateChanged()
{
    maximize_->setRestore(window_->isMaximized() || window_->isFullScreen());
}

void TitleBar::toggleMaximized()
{
    if (window_->isMaximized()) window_->showNormal();
    else window_->showMaximized();
}

// Le titre est centré sur la barre ; s'il touche les menus ou les boutons, il se centre dans la place libre,
// raccourci au besoin.
void TitleBar::placeTitle()
{
    if (isRightToLeft()) {
        // Qt déduit la largeur voulue de la largeur en cours quand les titres se lisent de droite à gauche : elle ne grandit jamais
        QRect titles;
        for (QAction* a : menus_->actions()) titles |= menus_->actionGeometry(a);
        const int wanted = titles.width() + 2 * menus_->style()->pixelMetric(QStyle::PM_MenuBarHMargin, nullptr, menus_) + 12;
        if (menus_->minimumWidth() != wanted) menus_->setMinimumWidth(wanted);
    }
    if (system_) return;
    const QString text = title();
    const QFontMetrics fm(title_->font());
    const bool rtl = isRightToLeft();
    const int left = rtl ? minimize_->geometry().right() + 16 : menus_->geometry().left() + menus_->sizeHint().width() + 16;
    const int right = rtl ? menus_->geometry().right() - menus_->minimumWidth() - 16 : minimize_->geometry().left() - 16;
    const int full = fm.horizontalAdvance(text) + 2; // marge : la largeur arrondie peut couper le dernier caractère
    QRect r(0, 0, std::min(full, std::max(0, right - left)), height());
    r.moveCenter(rect().center());
    if (r.left() < left) r.moveLeft(left);
    if (r.right() > right) r.moveRight(right);
    title_->setGeometry(r);
    title_->setText(fm.elidedText(text, Qt::ElideMiddle, r.width()));
    title_->raise();
}

void TitleBar::resizeEvent(QResizeEvent*)
{
    placeTitle();
}

void TitleBar::mousePressEvent(QMouseEvent* e)
{
    if (!system_ && e->button() == Qt::LeftButton && window_->windowHandle()) window_->windowHandle()->startSystemMove();
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (!system_ && e->button() == Qt::LeftButton) toggleMaximized();
}

// La partie vide de la barre de menus déplace aussi la fenêtre
bool TitleBar::eventFilter(QObject* watched, QEvent* event)
{
    if (!system_ && watched == menus_ && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)) {
        auto* e = static_cast<QMouseEvent*>(event);
        if (e->button() == Qt::LeftButton && !menus_->actionAt(e->position().toPoint())) {
            if (event->type() == QEvent::MouseButtonDblClick) toggleMaximized();
            else if (window_->windowHandle()) window_->windowHandle()->startSystemMove();
            return true;
        }
    }
    if (watched == menus_ && event->type() == QEvent::LayoutRequest) placeTitle();
    return QWidget::eventFilter(watched, event);
}

FrameEdges::FrameEdges(QWidget* window) : QObject(window), window_(window) {}

Qt::Edges FrameEdges::edgesAt(QPointF pos) const
{
    if (window_->isMaximized() || window_->isFullScreen()) return {};
    Qt::Edges edges;
    if (pos.x() < kEdge) edges |= Qt::LeftEdge;
    if (pos.x() >= window_->width() - kEdge) edges |= Qt::RightEdge;
    if (pos.y() < kEdge) edges |= Qt::TopEdge;
    if (pos.y() >= window_->height() - kEdge) edges |= Qt::BottomEdge;
    return edges;
}

void FrameEdges::setCursorFor(Qt::Edges edges)
{
    Qt::CursorShape shape = Qt::ArrowCursor;
    if (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge)) shape = Qt::SizeFDiagCursor;
    else if (edges == (Qt::RightEdge | Qt::TopEdge) || edges == (Qt::LeftEdge | Qt::BottomEdge)) shape = Qt::SizeBDiagCursor;
    else if (edges & (Qt::LeftEdge | Qt::RightEdge)) shape = Qt::SizeHorCursor;
    else if (edges & (Qt::TopEdge | Qt::BottomEdge)) shape = Qt::SizeVerCursor;
    if (edges && !overridden_) {
        QApplication::setOverrideCursor(shape);
        overridden_ = true;
    } else if (edges && overridden_) {
        QApplication::changeOverrideCursor(shape);
    } else if (!edges && overridden_) {
        QApplication::restoreOverrideCursor();
        overridden_ = false;
    }
}

// Filtre posé sur la QWindow de la fenêtre : elle reçoit tous les mouvements, même au-dessus des panneaux
bool FrameEdges::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
    case QEvent::MouseMove: {
        auto* e = static_cast<QMouseEvent*>(event);
        if (e->buttons() == Qt::NoButton) setCursorFor(edgesAt(e->position()));
        break;
    }
    case QEvent::MouseButtonPress: {
        auto* e = static_cast<QMouseEvent*>(event);
        const Qt::Edges edges = edgesAt(e->position());
        if (e->button() == Qt::LeftButton && edges) {
            static_cast<QWindow*>(watched)->startSystemResize(edges);
            return true;
        }
        break;
    }
    case QEvent::Leave: setCursorFor({}); break;
    default: break;
    }
    return QObject::eventFilter(watched, event);
}
