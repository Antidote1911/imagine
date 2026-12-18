// Champs communs au panneau Caractère et à la barre d'options des outils Texte.
#pragma once

#include <QString>

#include <functional>
#include <optional>

class QFontComboBox;
class QWidget;

namespace TypeFields {

struct SizeEntry {
    std::optional<double> points;
    QString warning;
    void warn(QWidget* parent) const;
};

// La saisie suit la région. Les pixels suivent la résolution du document.
SizeEntry readSize(QString text, double dpi);
// Le survol ne valide rien. Une famille vide met fin à l'aperçu.
void watchFamily(QFontComboBox* box, std::function<void()> restore, std::function<void(const QString&)> preview);

} // namespace TypeFields
