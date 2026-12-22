// Edition › Rechercher et remplacer du texte… : la boîte de Photoshop, règles de PhotoCraft
// (crates/engine-core/src/cmd/edit_menu_cmds/find_replace.rs). Les calques de texte sont parcourus dans l'ordre de
// la pile, du bas vers le haut (vers l'avant), une fois chacun à partir du calque actif. En atteignant un calque masqué
// ou entièrement verrouillé, la boîte demande de le passer (Passer, Annuler, Tout passer pour ce genre de calque
// jusqu'à la fin du parcours) ; Annuler ferme la boîte et reprend ses remplacements. Tous les remplacements d'une
// ouverture font un seul état d'historique, « Rechercher et remplacer ». L'occurrence est surlignée dans l'image ; à la
// fermeture, les calques choisis à l'ouverture le sont de nouveau.
// Pendant la saisie d'un texte : ce texte seul, depuis le point d'insertion et sans revenir au début. L'occurrence
// devient la sélection de la saisie, et les remplacements en sont des pas.
#pragma once

#include <QDialog>
#include <QList>
#include <QPair>

class CanvasWidget;
class QCheckBox;
class QLabel;
class QLineEdit;
class Session;

// Occurrences de find dans text (début, fin, en unités de QString) : casse respectée ou non, mot entier, accents
// ignorés (une lettre trouve ses formes accentuées)
QList<QPair<int, int>> findTextMatches(const QString& text, const QString& find, bool caseSensitive, bool wholeWord, bool ignoreAccents);

class FindReplaceDialog : public QDialog {
    Q_OBJECT
public:
    FindReplaceDialog(QWidget* parent, Session* session, CanvasWidget* canvas = nullptr);
    bool findNext();      // Rechercher le suivant ; faux s'il n'y a plus rien
    bool replace();       // Remplacer l'occurrence trouvée
    int replaceAll();     // Tout remplacer ; le nombre de remplacements
    bool replaceFind();   // Rechercher/Remplacer : remplace puis cherche la suivante
    int foundLayer() const { return layer_; }

private:
    enum class Pass { None, Hidden, Locked };
    struct Candidate {
        int layer;
        Pass blocked;
    };
    QList<Candidate> layers() const; // calques de texte à chercher, du bas vers le haut, et ce qui en empêche
    QList<QPair<int, int>> matches(const QString& text) const;
    QList<QPair<int, int>> matches(int layer) const;
    bool passes(const Candidate& c); // la question d'un calque masqué ou verrouillé ; faux : Annuler
    void show(int layer);            // l'occurrence dans l'image ; -1 : plus aucune
    void endRound();
    bool findInEdit(int from, int to);
    void done(int result) override;
    bool replaceIn(int layer, const QList<QPair<int, int>>& ranges);

    Session* session_;
    QLineEdit *find_ = nullptr, *change_ = nullptr;
    QCheckBox *all_ = nullptr, *forward_ = nullptr, *case_ = nullptr, *whole_ = nullptr, *accents_ = nullptr;
    QLabel* status_ = nullptr;
    CanvasWidget* canvas_ = nullptr;
    bool editing_ = false; // ouverte pendant la saisie d'un texte
    bool found_ = false;   // l'occurrence start_, end_ est là
    bool closed_ = false;
    int origin_ = -1, active_ = -1; // premier calque du parcours, calque actif à l'ouverture
    QList<int> skipAll_; // Pass passés par Tout passer
    uint64_t state_ = 0; // l'état d'historique des remplacements
    QList<int> scope_; // calques choisis à l'ouverture (« Rechercher dans tous les calques » décoché)
    int layer_ = -1, start_ = 0, end_ = 0; // occurrence trouvée
    bool committed_ = false;
};

bool runFindReplace(QWidget* parent, Session* session, CanvasWidget* canvas = nullptr);
