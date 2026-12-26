// La taille d'un panneau qui vient de s'ancrer à côté des documents ou dessous (PhotoCraft #28298). ADS lui donne la moitié de
// la place, ou une part égale à celle des autres ; ici il commence petit, une fenêtre qui flottait déjà garde sa largeur, et
// ce sont les documents qui font la place : les autres colonnes ne bougent pas.
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>

#include <vector>

namespace ads {
class CDockAreaWidget;
class CDockManager;
} // namespace ads

class DockSizes : public QObject {
public:
    explicit DockSizes(ads::CDockManager* manager); // une fois les panneaux de départ en place
    void note();                                     // les panneaux ancrés, les largeurs des colonnes et des fenêtres flottantes

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void placed();
    void fit(ads::CDockAreaWidget* area, const std::vector<ads::CDockAreaWidget*>& fresh, int floated);
    ads::CDockManager* manager_;
    std::vector<QPointer<ads::CDockAreaWidget>> docked_;
    QHash<const QWidget*, int> sizes_, floats_; // selon l'axe de leur séparateur ; largeur de la fenêtre de chaque panneau flottant
};
