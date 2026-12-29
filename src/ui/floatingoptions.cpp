// Barre d'options flottante : sa poignée la détache ; lâchée juste sous la barre de menus, elle reprend sa place. Chaque
// espace de travail garde la sienne (PhotoCraft #19792, #31319, #32017).
#include "mainwindow.h"

#include "optionsbar.h"
#include "titlebar.h"

#include <QLayout>
#include <QRubberBand>
#include <QSettings>

namespace {
const QString kPlaces = QStringLiteral("workspace/optionsPlace"); // par espace : flottante, x, y
constexpr int kFloatingWidth = 1000; // fixe : elle ne change pas de largeur avec l'outil
} // namespace

// Le bas de la barre de menus, sous lequel la barre d'options s'ancre
int MainWindow::optionsTop() const { return titleBar_->isVisible() ? titleBar_->geometry().bottom() + 1 : 0; }

void MainWindow::placeOptions()
{
    if (!optionsFloating_) return;
    const QSize size(std::min(width(), kFloatingWidth), optionsBar_->height());
    const int top = optionsTop();
    const QPoint at(std::clamp(optionsAt_.x(), 0, std::max(0, width() - size.width())), std::clamp(optionsAt_.y(), top, std::max(top, height() - size.height())));
    optionsBar_->setGeometry(QRect(at, size));
    optionsBar_->raise();
}

// at : le coin de la barre dans la fenêtre, quand elle flotte
void MainWindow::setOptionsPlace(bool floating, std::optional<QPoint> at)
{
    if (at) optionsAt_ = *at;
    if (floating != optionsFloating_) {
        const bool hidden = optionsBar_->isHidden();
        optionsFloating_ = floating;
        if (floating) removeToolBar(optionsBar_); // reste une enfant de la fenêtre, posée sur l'image
        else addToolBar(Qt::TopToolBarArea, optionsBar_);
        optionsBar_->setVisible(!hidden);
        optionsBar_->setGripEnabled(floating || !workspaceLocked_);
        layout()->activate();
        placeDocuments();
    }
    placeOptions();
    QSettings s;
    QVariantMap places = s.value(kPlaces).toMap();
    places[workspace_] = QVariantList{floating, optionsAt_.x(), optionsAt_.y()};
    s.setValue(kPlaces, places);
}

void MainWindow::restoreOptionsPlace()
{
    const QVariantList place = QSettings().value(kPlaces).toMap().value(workspace_).toList();
    if (place.size() == 3) setOptionsPlace(place[0].toBool(), QPoint(place[1].toInt(), place[2].toInt()));
    else if (optionsFloating_) setOptionsPlace(false);
}

void MainWindow::forgetOptionsPlace(const QString& workspace)
{
    QSettings s;
    QVariantMap places = s.value(kPlaces).toMap();
    if (places.remove(workspace)) s.setValue(kPlaces, places);
}

// La poignée se tire : une barre qui flotte suit le pointeur, une barre ancrée montre d'abord où elle irait
void MainWindow::dragOptions(QPoint global, QPoint held, bool dropped)
{
    const QPoint pointer = mapFromGlobal(global);
    const QPoint at = pointer - held;
    if (!dropped) {
        if (optionsFloating_) {
            if (!optionsFrom_) optionsFrom_ = optionsAt_;
            optionsAt_ = at;
            return placeOptions();
        }
        if (!optionsGhost_) optionsGhost_ = new QRubberBand(QRubberBand::Rectangle, this);
        optionsGhost_->setGeometry(QRect(at, QSize(std::min(width(), kFloatingWidth), optionsBar_->height())));
        optionsGhost_->show();
        return;
    }
    if (optionsGhost_) optionsGhost_->hide();
    // Seule la bande juste sous la barre de menus, haute d'une demi-barre, l'ancre
    const auto from = std::exchange(optionsFrom_, std::nullopt); // ancrée, elle retient où elle flottait
    if (pointer.y() < optionsTop() + optionsBar_->height() / 2) setOptionsPlace(false, from);
    else {
        setOptionsPlace(true, at);
        setOptionsPlace(true, optionsBar_->pos()); // la place tenue dans la fenêtre
    }
}
