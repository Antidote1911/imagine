// Edition › Rechercher… (Ctrl+F) : la recherche des fonctions de Photoshop, dans un volet ancré au bord droit de la fenêtre qui
// laisse le document et les panneaux utilisables (PhotoCraft #26535). Un champ, et la liste des commandes de menu, des panneaux,
// des outils et des paramètres prédéfinis (formes, formes personnalisées, dégradés, motifs, styles, nuancier, outils prédéfinis)
// qui contiennent tous les mots tapés (casse et accents ignorés). Entrée montre tous les résultats, ou prend le premier avec la
// Sélection rapide (#26540) ; un clic lance la fonction choisie, ou choisit le paramètre comme dans son panneau. Sans rien de
// tapé, les dernières commandes lancées depuis l'ouverture d'Imagine (#1824).
#pragma once

#include <QIcon>
#include <QPersistentModelIndex>
#include <QWidget>

#include <functional>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QStackedWidget;
class QToolButton;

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
    QString id{};                       // identifiant de la commande, de l'outil ou du paramètre
};

// Texte comparé : minuscules, sans accents, sans « … »
QString searchKey(const QString& text);
// Les entrées qui contiennent tous les mots de query, dans l'ordre : celles dont le titre commence par la
// recherche, puis les autres ; les entrées grisées après les autres
std::vector<int> searchMatches(const std::vector<SearchEntry>& entries, const QString& query);
// Ce que le volet propose : quatre commandes ou outils au plus, puis tous les paramètres prédéfinis (PhotoCraft #26536)
std::vector<int> suggestions(const std::vector<SearchEntry>& entries, const QString& query);

class SearchPanel : public QWidget {
    Q_OBJECT
public:
    static constexpr int kWidth = 312; // celle de PhotoCraft
    // source : ce qui se cherche, relu à chaque recherche, car l'application change à côté du volet
    explicit SearchPanel(std::function<std::vector<SearchEntry>()> source, QWidget* parent = nullptr);
    static constexpr int kRecents = 8;
    void setRecents(const QStringList& ids); // identifiants, la dernière en tête
    void setQuery(const QString& text);
    QString query() const;
    int resultCount() const; // sans la ligne « voir tous les résultats »
    bool showsAll() const { return all_; } // tous les résultats, non les propositions
    bool runCurrent(); // Entrée : la ligne choisie

    static bool quickSelect();
    static bool locationMarks();

signals:
    void picked(const QString& id);        // une entrée lancée d'ici
    void closeRequested();                 // son bouton, ou juste avant de lancer l'entrée choisie
    void pointed(const SearchEntry& entry); // le pointeur vient sur un résultat

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void fitDock();
    void describeResults(bool moved = false);
    void refresh();
    void setAll(bool all);
    void setPreferences(bool shown);

    std::function<std::vector<SearchEntry>()> source_;
    std::vector<SearchEntry> entries_;
    QStringList recents_;
    std::vector<int> shown_; // par ligne ; -1 : « voir tous les résultats »
    bool all_ = false, hidden_ = false;
    QStackedWidget* pages_ = nullptr;
    QLabel *title_ = nullptr, *heading_ = nullptr;
    QToolButton *back_ = nullptr, *settings_ = nullptr;
    QLineEdit* field_ = nullptr;
    QListWidget* list_ = nullptr;
};
