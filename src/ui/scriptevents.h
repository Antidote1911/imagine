// Fichier › Scripts › Gestionnaire d'événements de script… (règle de PhotoCraft, boîte de Photoshop) : des scripts ou
// des actions liés à des événements (démarrer l'application, nouveau, ouvrir, enregistrer, fermer, imprimer, exporter,
// tout), lancés quand l'événement arrive si la case « Activer les événements » est cochée. Gardé dans les réglages.
#pragma once

#include "core/actions.h"

#include <QDialog>
#include <QString>
#include <vector>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QListWidget;
class QRadioButton;

struct ScriptBinding {
    QString event;  // identifiant de PhotoCraft (« openDocument »…)
    QString script; // fichier script, ou vide
    QString set, action; // action d'un ensemble du panneau Actions (si pas de script)
    QString name;   // nom montré dans la liste
    bool operator==(const ScriptBinding&) const = default;
};

struct ScriptEvents {
    bool enabled = false;
    std::vector<ScriptBinding> bindings;
    static ScriptEvents load();
    void save() const;
    // Les liaisons qu'un événement lance (les siennes et celles de « Tout »)
    std::vector<ScriptBinding> forEvent(const QString& event) const;
};

// Les événements, dans l'ordre de PhotoCraft : identifiant et libellé français
const std::vector<std::pair<QString, QString>>& scriptEventList();

class ScriptEventsDialog : public QDialog {
    Q_OBJECT
public:
    ScriptEventsDialog(QWidget* parent, const std::vector<img::ActionSet>& sets);
    // Pour les tests : les commandes de la boîte
    bool add(); // Ajouter : la liaison décrite par les champs ; faux si elle est incomplète
    void removeSelected();
    void removeAll();
    QListWidget* list() const { return list_; }

private:
    void refreshList();
    void refreshActions();
    void refreshState();

    const std::vector<img::ActionSet>& sets_;
    ScriptEvents events_;
    QCheckBox* enabled_ = nullptr;
    QListWidget* list_ = nullptr;
    QComboBox *event_ = nullptr, *set_ = nullptr, *action_ = nullptr;
    QRadioButton *useScript_ = nullptr, *useAction_ = nullptr;
    QLineEdit* script_ = nullptr;
};
