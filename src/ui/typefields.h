// Champs communs au panneau Caractère et à la barre d'options des outils Texte.
#pragma once

#include <QString>

#include <functional>
#include <optional>

class QComboBox;
class QFontComboBox;
class QWidget;

namespace TypeFields {

struct SizeEntry {
    std::optional<double> points;
    QString warning;
    void warn(QWidget* parent) const;
};

// Les mesures de texte restent en points. L'unité ne change que leur affichage et la saisie sans suffixe.
struct Units {
    int kind = 0; // 0 points, 1 pixels, 2 millimètres
    double dpi = 72;
    double scale() const;
    QString suffix() const;
    QString format(double points) const;
    void choices(QComboBox* box, int first, double maximum) const;
    std::optional<double> readLength(const QComboBox* box) const;
    // cents : au centième de point avant le contrôle des bornes, comme le montre la barre d'options (PhotoCraft #28398)
    SizeEntry readSize(const QComboBox* box, bool cents = false) const;
    SizeEntry outOfRange(double points = 0, double low = 0.01, double high = 1296) const; // la borne la plus proche et son alerte
    bool operator==(const Units&) const = default;
};

QString rangeWarning(const QString& low, const QString& high); // « Une valeur comprise entre… »

// Le survol ne valide rien. Une famille vide met fin à l'aperçu.
void watchFamily(QFontComboBox* box, std::function<void()> restore, std::function<void(const QString&)> preview);

} // namespace TypeFields
