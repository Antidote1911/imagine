// Edition › Rechercher… (Ctrl+F) : la recherche des fonctions de Photoshop. Un champ, les onglets Tout, Imagine,
// Apprentissage et Stock (les deux derniers grisés), et la liste des commandes de menu et des outils qui contiennent
// tous les mots tapés (casse et accents ignorés). Entrée ou un double-clic lance la fonction choisie.
#pragma once

#include <QDialog>
#include <QIcon>

#include <functional>
#include <vector>

class QLineEdit;
class QListWidget;

struct SearchEntry {
    QString title;    // libellé de la commande ou nom de l'outil
    QString where;    // « Fichier › Exportation », « Outils »
    QString shortcut; // texte du raccourci
    QIcon icon;
    bool enabled = true;
    std::function<void()> run;
};

// Texte comparé : minuscules, sans accents, sans « … »
QString searchKey(const QString& text);
// Les entrées qui contiennent tous les mots de query, dans l'ordre : celles dont le titre commence par la
// recherche, puis les autres ; les entrées grisées après les autres
std::vector<int> searchMatches(const std::vector<SearchEntry>& entries, const QString& query);

class SearchDialog : public QDialog {
    Q_OBJECT
public:
    SearchDialog(QWidget* parent, std::vector<SearchEntry> entries);
    void setQuery(const QString& text);
    int resultCount() const;
    bool runCurrent(); // lance l'entrée choisie et ferme la boîte

signals:
    void queryChanged(const QString& text);

private:
    void refresh();
    std::vector<SearchEntry> entries_;
    std::vector<int> shown_;
    QLineEdit* field_ = nullptr;
    QListWidget* list_ = nullptr;
};
