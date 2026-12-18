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
void cancelFamilyOnEscape(QFontComboBox* box, std::function<void()> restore);

} // namespace TypeFields
