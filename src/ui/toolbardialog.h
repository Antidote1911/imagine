// Edition › Barre d'outils… : la boîte « Personnaliser la barre d'outils » de Photoshop. À gauche la barre d'outils
// (un élément par groupe, ses autres outils en dessous), à droite les outils supplémentaires ; on glisse les
// outils d'une liste à l'autre, sur un outil pour l'ajouter à son groupe ou entre deux pour en faire un groupe.
#pragma once

#include "toolbox.h"

#include <QDialog>
#include <QHash>

#include <array>
#include <map>

class QCheckBox;
class QToolButton;
class QTreeWidget;

class ToolbarDialog : public QDialog {
    Q_OBJECT
public:
    ToolbarDialog(const ToolbarLayout& layout, QWidget* parent);
    ToolbarLayout toolbarLayout() const;
    void setToolbarLayout(const ToolbarLayout& layout);
    // Lettres affichées : celles des outils et les changements faits ici
    const std::map<Tool, char>& letters() const { return letters_; }
    // Donne une lettre à un outil ; vide : aucune. Refusée si ce n'en est pas une ou si une commande la tient (message)
    QString setLetter(Tool tool, const QString& text);
    QHash<char, QString> taken; // lettres des commandes de menu, et leur nom
    bool savePreset(const QString& file) const;
    bool loadPreset(const QString& file); // remplace les listes et les lettres ; faux si le fichier n'est pas lisible
    QTreeWidget* toolsList() const { return bar_; }
    QTreeWidget* extrasList() const { return extras_; }

signals:
    // Un bouton de la rangée « Afficher », ou Restaurer : la barre suit tout de suite. Un préréglage chargé attend Terminé
    void shownChanged(ToolbarLayout::Shown shown);

private:
    void normalize(); // après un dépôt : un groupe par élément de premier niveau, pas plus de deux niveaux
    std::map<Tool, char> letters_;
    QTreeWidget *bar_ = nullptr, *extras_ = nullptr;
    void setShown(ToolbarLayout::Shown shown);
    ToolbarLayout::Shown shown() const;
    QCheckBox* keysOff_ = nullptr;
    bool ownKeysOff_ = false; // sa valeur à elle, quand le bouton « … » masqué la tient cochée
    std::array<QToolButton*, 4> show_{};
};
