// Edition › Remplir › Motif avec « Script » coché : la boîte du script choisi, à son nom (PhotoCraft,
// dialogs/fill_script_ui.rs, #17428). À gauche l'aperçu du motif posé sur 256 × 256 pixels, puis Préréglage (Par défaut ou
// Personnalisé ; charger, enregistrer et supprimer sont grisés, comme dans PhotoCraft), un champ et son curseur par
// réglage, et OK, Réinitialiser (les valeurs d'ouverture) et Annuler. Les valeurs sont retenues par script après un
// remplissage réussi.
#pragma once

#include "core/scriptedpattern.h"

#include <QDialog>
#include <QMap>

#include <functional>
#include <vector>

class QComboBox;
class QLabel;

class ScriptedFillDialog : public QDialog {
public:
    static QString tr(const char* text);
    static QString scriptName(img::PatternScript script);

    // onPath : un tracé est sélectionné ; l'aperçu montre alors une courbe d'exemple, pas le tracé même
    ScriptedFillDialog(QWidget* parent, img::PatternScript script, const img::Pattern& pattern, bool onPath,
                       const std::map<std::string, double, std::less<>>* given = nullptr); // given : les réglages d'une étape d'action

    std::map<std::string, double, std::less<>> values() const;
    void remember() const; // pour la prochaine ouverture

private:
    struct Row {
        img::ScriptControl control;
        std::function<double()> get;
        std::function<void(double)> set;
        std::vector<QWidget*> widgets;
    };
    img::PatternScript script_;
    img::Pattern pattern_;
    bool onPath_, setting_ = false;
    std::vector<Row> rows_;
    QComboBox* preset_;
    QLabel* preview_;

    QString key(std::string_view control) const;
    void changed();
    void setAll(const std::function<double(const Row&)>& value);
    void refresh();
};
