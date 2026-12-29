// Les touches des espaces de travail en pleine fenêtre, Sélectionner et masquer et Remplissage d'après le contenu : la
// catégorie « Espaces de travail » de Raccourcis clavier (PhotoCraft #25170). Une touche n'y vaut que dans son espace.
// Elles se gardent comme les autres raccourcis (shortcuts/<id>, alternateShortcuts/<id>).
#pragma once

#include <QHash>
#include <QKeyCombination>
#include <QStringList>

#include <utility>
#include <vector>

namespace taskspaces {

struct Key {
    const char* id;    // celui de PhotoCraft
    const char* scope; // l'espace : selectMask ou fill
    const char* label; // à traduire dans le contexte « ShortcutsDialog »
    const char* keys;  // touches d'origine, séparées par des espaces
    bool tool = false;
    int same = -1; // le même outil dans la barre d'outils (Tool)
};
const std::vector<Key>& all();
const Key* find(const QString& id);
QStringList defaults(const Key& key);
// « Espaces de travail/Sélectionner et masquer/Outils »
QString path(const Key& key);

// Les touches d'un espace, lues à son ouverture
class Keymap {
public:
    explicit Keymap(const char* scope);
    // Les commandes de cette frappe ; Maj sans touche à elle vaut la touche seule
    QStringList commands(int key, Qt::KeyboardModifiers mods) const;
    // La première touche de la commande, comme le système l'écrit ; vide : aucune
    QString shown(const char* id) const;
    // « Outil Main (H) »
    QString caption(const QString& text, const char* id) const;

private:
    std::vector<std::pair<QKeyCombination, QString>> keys_;
    QHash<QString, QString> first_;
};

} // namespace taskspaces
