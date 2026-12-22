#include "fullwindow.h"

#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QLabel>
#include <QLayout>
#include <QLocale>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace fullwindow {

namespace {

// Suit la fenêtre d'Imagine et recopie le titre de la boîte dans la ligne de titre
class Cover : public QObject {
public:
    Cover(QDialog* dialog, QWidget* window, QLabel* title) : QObject(dialog), dialog_(dialog), window_(window), title_(title)
    {
        dialog->installEventFilter(this);
        if (window) window->installEventFilter(this);
        place();
    }
    void place()
    {
        if (!window_ || !window_->isVisible()) {
            dialog_->resize(1200, 800);
            return;
        }
        // Même si la fenêtre est minuscule, l'espace de travail garde de quoi travailler
        const QRect g = window_->geometry();
        dialog_->setGeometry(QRect(g.topLeft(), g.size().expandedTo(QSize(640, 480))));
    }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (o == window_ && (e->type() == QEvent::Resize || e->type() == QEvent::Move)) place();
        else if (o == dialog_ && e->type() == QEvent::WindowTitleChange) title_->setText(dialog_->windowTitle());
        return false;
    }

private:
    QDialog* dialog_;
    QWidget* window_;
    QLabel* title_;
};

} // namespace

void cover(QDialog* dialog)
{
    dialog->setWindowFlag(Qt::FramelessWindowHint);
    dialog->setMinimumSize(640, 480);
    auto* title = new QLabel(dialog->windowTitle(), dialog);
    title->setObjectName(QStringLiteral("fullWindowTitle"));
    title->setTextFormat(Qt::PlainText);
    title->setMinimumWidth(1); // un long nom de calque n'élargit pas la boîte
    title->setContentsMargins(12, 6, 12, 6);
    QFont f = title->font();
    f.setBold(true);
    title->setFont(f);
    dialog->layout()->setMenuBar(title);
    new Cover(dialog, dialog->parentWidget() ? dialog->parentWidget()->window() : nullptr, title);
}

QString percent(double zoom)
{
    const double v = std::round(zoom * 10000) / 100;
    int decimals = 2;
    while (decimals > 0 && std::abs(v * std::pow(10, decimals - 1) - std::round(v * std::pow(10, decimals - 1))) < 1e-6) --decimals;
    return QCoreApplication::translate("FullWindow", "%1 %").arg(QLocale().toString(v, 'f', decimals));
}

QString title(QString name, const QString& subject, double zoom)
{
    while (name.endsWith(QChar(0x2026)) || name.endsWith(u'.') || name.endsWith(u' ')) name.chop(1);
    if (subject.isEmpty()) return QCoreApplication::translate("FullWindow", "%1 (%2)").arg(name, percent(zoom));
    return QCoreApplication::translate("FullWindow", "%1 (%2, %3)").arg(name, subject, percent(zoom));
}

double wheel(const QWheelEvent* e, bool wheelZooms, QPointF& pan)
{
    // Avec Alt, Qt range le mouvement dans l'axe horizontal : on prend l'axe qui a bougé
    const QPoint d = e->angleDelta();
    const int steps = d.y() != 0 ? d.y() : d.x();
    if (bool(e->modifiers() & Qt::AltModifier) != wheelZooms) return std::pow(1.2, steps / 120.0);
    pan = (e->modifiers() & Qt::ControlModifier) ? QPointF(steps, 0) : QPointF(d);
    return 1;
}

} // namespace fullwindow
