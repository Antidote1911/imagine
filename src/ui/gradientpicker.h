// Dégradés prédéfinis : liste par groupes (panneau Dégradés et sélecteur de l'outil Dégradé) et aperçu d'un dégradé.
#pragma once

#include "core/gradientpresets.h"

#include <QIcon>
#include <QTreeWidget>

// Aperçu d'un dégradé (damier sous les parties transparentes)
QIcon gradientPresetIcon(const img::GradientStops& stops, QSize size);

// Groupes repliables de dégradés ; un clic sur un dégradé émet chosen(preset)
class GradientPicker : public QTreeWidget {
    Q_OBJECT
public:
    explicit GradientPicker(QWidget* parent = nullptr);
    // Redessine les aperçus (les dégradés qui suivent les couleurs de premier plan et d'arrière-plan)
    void setColors(const QColor& foreground, const QColor& background);
    const std::vector<img::GradientGroup>& groups() const { return groups_; }
    // Pour les tests : choisit le dégradé du groupe g, rang i
    void choose(int group, int index);

signals:
    void chosen(const img::GradientPreset& preset);

private:
    void rebuildIcons();
    std::vector<img::GradientGroup> groups_;
    QColor foreground_ = Qt::black, background_ = Qt::white;
};
