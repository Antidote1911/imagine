// Les repères d'ancrage d'ADS sont deux fenêtres transparentes posées sur les panneaux. Sous X11 sans compositeur, elles seraient
// noires et cacheraient tout : chacune est réduite à ce qu'elle dessine.
#pragma once

#include <DockOverlay.h>

#include <QEvent>
#include <QGuiApplication>
#include <QTimer>
#include <QWidget>

class DropMarks final : public QObject {
public:
    explicit DropMarks(ads::CDockOverlay* place) : QObject(place), place_(place)
    {
        const QString on = QGuiApplication::platformName();
        if (on != QLatin1String("xcb") && on != QLatin1String("offscreen")) return;
        place->installEventFilter(this);
        // La croix de chacun est à côté de lui, sous le même parent
        for (auto* cross : place->parent()->findChildren<ads::CDockOverlayCross*>()) cross->installEventFilter(this);
    }

    // Le rectangle bleu du dépôt ; un point quand il n'y en a pas (une fenêtre sans masque serait entière)
    static QRegion shownPlace(ads::CDockOverlay* place)
    {
        const bool aimed = place->dropPreviewEnabled() && place->dropAreaUnderCursor() != ads::InvalidDockWidgetArea;
        const QRect r = aimed ? place->dropOverlayRect() & place->rect() : QRect();
        return r.isEmpty() ? QRegion(0, 0, 1, 1) : QRegion(r);
    }
    static QRegion shownCross(const QWidget* cross)
    {
        QRegion r;
        for (const QWidget* icon : cross->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
            if (!icon->isHidden()) r += icon->geometry();
        return r.isEmpty() ? QRegion(0, 0, 1, 1) : r;
    }

protected:
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        if (e->type() == QEvent::Paint || e->type() == QEvent::Show)
            QTimer::singleShot(0, watched, [this, w = static_cast<QWidget*>(watched)] { // une fois dessinée : ADS y décide de la place
                const QRegion r = w == place_ ? shownPlace(place_) : shownCross(w);
                if (w->mask() == r) return;
                w->setMask(r);
                w->update();
            });
        return false;
    }

private:
    ads::CDockOverlay* place_;
};
