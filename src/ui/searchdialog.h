// Edition › Rechercher… (Ctrl+F) : la recherche des fonctions de Photoshop. Un champ, les onglets Tout, Imagine,
// Apprentissage et Stock (les deux derniers grisés), et la liste des commandes de menu, des panneaux, des outils et des
// paramètres prédéfinis (formes, formes personnalisées, dégradés, motifs, styles) qui contiennent tous les mots tapés (casse
// et accents ignorés). Entrée ou un clic lance la fonction choisie, ou choisit le paramètre comme dans son panneau.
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
    QString english{};                  // nom anglais de la commande, trouvé aussi (PhotoCraft)
    bool preset = false;                // après les commandes et les outils, à rang égal
    std::function<QIcon()> thumbnail{}; // vignette d'un paramètre prédéfini, dessinée quand sa ligne se montre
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
    bool ran_ = false; // un clic peut activer la ligne deux fois
    QLineEdit* field_ = nullptr;
    QListWidget* list_ = nullptr;
};
