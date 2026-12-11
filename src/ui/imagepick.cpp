#include "imagepick.h"

#include "icons.h"

#include <QCloseEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QWidget>

namespace imagepick {
namespace {

Source& source()
{
    static Source s;
    return s;
}

class Overlay : public QWidget {
public:
    Overlay(QWidget* owner, std::function<void(QPoint)> picked, std::function<void()> ended)
        : QWidget(owner, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint), picked_(std::move(picked)), ended_(std::move(ended))
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_DeleteOnClose);
        setCursor(QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
        setGeometry(source().viewRect ? source().viewRect() : QRect());
    }
    ~Overlay() override { end(); }
    void end()
    {
        // Une seule fois : à la fermeture (la destruction vient plus tard), ou avec la boîte qui la porte
        if (!ended_) return;
        const auto e = std::move(ended_);
        ended_ = nullptr;
        e();
    }
    void pickAt(QPoint global)
    {
        // La vue a pu bouger (panneau ouvert, fenêtre redimensionnée) : la fenêtre de prise la suit
        const QRect view = source().viewRect ? source().viewRect() : QRect();
        if (view != geometry() && !view.isEmpty()) setGeometry(view);
        if (!view.contains(global)) {
            close();
            return;
        }
        if (const auto p = source().docPoint ? source().docPoint(global) : std::nullopt) picked_(*p);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        // Presque transparente : certains gestionnaires de fenêtres ne donnent pas les clics aux pixels vides
        QPainter(this).fillRect(rect(), QColor(0, 0, 0, 1));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) pickAt(e->globalPosition().toPoint());
        else close();
    }
    void closeEvent(QCloseEvent* e) override
    {
        end();
        QWidget::closeEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Escape) close();
        else QWidget::keyPressEvent(e);
    }

private:
    std::function<void(QPoint)> picked_;
    std::function<void()> ended_;
};

QPointer<Overlay>& current()
{
    static QPointer<Overlay> o;
    return o;
}

} // namespace

void setSource(Source s) { source() = std::move(s); }

int sampleSize() { return source().sampleSize ? std::max(1, source().sampleSize()) : 1; }

void start(QWidget* owner, std::function<void(QPoint)> picked, std::function<void()> ended)
{
    stop();
    if (!source().viewRect || source().viewRect().isEmpty()) {
        if (ended) ended();
        return;
    }
    auto* o = new Overlay(owner, std::move(picked), std::move(ended));
    current() = o;
    o->show();
}

void stop()
{
    if (Overlay* o = current()) o->close();
    current() = nullptr;
}

bool active() { return current() != nullptr; }

void clickAt(QPoint global)
{
    if (Overlay* o = current()) o->pickAt(global);
}

} // namespace imagepick
