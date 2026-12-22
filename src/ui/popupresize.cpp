#include "popupresize.h"

#include <QLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QStyleOptionSizeGrip>
#include <QWidgetAction>

namespace {

constexpr int kCorner = 12;

class Edge : public QWidget {
public:
    Edge(PopupResizer* owner, bool wide, bool high) : QWidget(owner->content()), owner_(owner), wide_(wide), high_(high)
    {
        setObjectName(wide && high ? QStringLiteral("popupCorner") : wide ? QStringLiteral("popupRightEdge") : QStringLiteral("popupBottomEdge"));
        setCursor(wide && high ? Qt::SizeFDiagCursor : wide ? Qt::SizeHorCursor : Qt::SizeVerCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* e) override { from_ = e->globalPosition().toPoint(), size_ = owner_->content()->size(); }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const QPoint d = e->globalPosition().toPoint() - from_;
        owner_->resizeTo(size_ + QSize(wide_ ? d.x() : 0, high_ ? d.y() : 0));
    }
    void mouseReleaseEvent(QMouseEvent*) override { owner_->remember(); }
    void paintEvent(QPaintEvent*) override
    {
        if (!wide_ || !high_) return;
        QStyleOptionSizeGrip opt;
        opt.initFrom(this);
        opt.corner = Qt::BottomRightCorner;
        QPainter p(this);
        style()->drawControl(QStyle::CE_SizeGrip, &opt, &p, this);
    }

private:
    PopupResizer* owner_;
    bool wide_, high_;
    QPoint from_;
    QSize size_;
};

} // namespace

PopupResizer::PopupResizer(QMenu* menu, QWidgetAction* action, QWidget* content, const QString& key, QSize start, QSize least)
    : QObject(menu), action_(action), content_(content), key_(key), start_(start), least_(least)
{
    edges_[0] = new Edge(this, true, false);
    edges_[1] = new Edge(this, false, true);
    edges_[2] = new Edge(this, true, true);
    content->installEventFilter(this);
    place();
}

void PopupResizer::restore() { resizeTo(QSettings().value(key_, start_).toSize()); }

void PopupResizer::setEnabled(bool on)
{
    for (QWidget* e : edges_) e->setVisible(on);
}

void PopupResizer::remember() const { QSettings().setValue(key_, content_->size()); }

void PopupResizer::resizeTo(QSize size)
{
    const QRect screen = content_->screen()->availableGeometry();
    // Ouvert, il grandit à partir de son coin haut gauche ; fermé, il tiendra dans l'écran
    const QPoint corner = content_->isVisible() ? content_->mapToGlobal(QPoint(0, 0)) : screen.topLeft();
    const QSize room(screen.right() - corner.x(), screen.bottom() - corner.y());
    QSize least = least_;
    if (content_->layout()) least = least.expandedTo(content_->layout()->minimumSize());
    content_->setFixedSize(size.boundedTo(room).expandedTo(least));
    action_->setData(content_->size()); // le menu suit la taille de son contenu
}

bool PopupResizer::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::Resize || event->type() == QEvent::Show) place();
    return QObject::eventFilter(object, event);
}

void PopupResizer::place()
{
    const int w = content_->width(), h = content_->height();
    edges_[0]->setGeometry(w - kEdge, 0, kEdge, h - kCorner);
    edges_[1]->setGeometry(0, h - kEdge, w - kCorner, kEdge);
    edges_[2]->setGeometry(w - kCorner, h - kCorner, kCorner, kCorner);
    for (QWidget* e : edges_) e->raise();
}
