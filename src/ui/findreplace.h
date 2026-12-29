// Edition › Rechercher et remplacer du texte… : la boîte de Photoshop, règles de PhotoCraft
// (crates/engine-core/src/cmd/edit_menu_cmds/find_replace.rs). Les calques de texte sont parcourus dans l'ordre de
// la pile, du bas vers le haut (vers l'avant), une fois chacun à partir du calque actif. En atteignant un calque masqué
// ou entièrement verrouillé, la boîte demande de le passer (Passer, Annuler, Tout passer pour ce genre de calque
// jusqu'à la fin du parcours) ; Annuler ferme la boîte et reprend ses remplacements. Tous les remplacements d'une
// ouverture font un seul état d'historique, « Rechercher et remplacer ». L'occurrence est choisie dans la saisie de son
// calque, ouverte pour elle et refermée sans étape si rien n'y est tapé (PhotoCraft #14667) ; à la fermeture, les calques
// choisis à l'ouverture le sont de nouveau.
// Pendant la saisie d'un texte : ce texte seul, depuis le point d'insertion et sans revenir au début. L'occurrence
// devient la sélection de la saisie, et les remplacements en sont des pas.
// La fenêtre n'est pas modale : elle reste ouverte pendant le travail et se ferme avec son document ou quand un autre
// passe devant. Ses champs et ses cases sont retenus, même après un redémarrage (PhotoCraft #18271). Entrée dans un champ
// passe au calque de texte suivant (#18261) ; au bout de la recherche un message compte les remplacements, et son OK
// ferme la fenêtre (#14665).
#pragma once

#include <QDialog>
#include <QList>
#include <QPair>
#include <QPointer>

#include <functional>

class CanvasWidget;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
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
    bool nextLayer();     // Entrée dans un champ : la première occurrence du calque de texte suivant
    int foundLayer() const { return indexOf(layer_); }
    CanvasWidget* canvas() const { return canvas_; }
    void focusFind(); // la commande choisie de nouveau
    std::function<bool(int layer)> openEdit; // ouvre la saisie du calque, avec l'outil Texte ; sans elle, la vue seule

protected:
    void keyPressEvent(QKeyEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    bool event(QEvent* e) override;

private:
    enum class Pass { None, Hidden, Locked };
    enum class Action { Find, NextLayer, Change, ChangeAll, ChangeFind };
    struct Candidate {
        int layer;
        Pass blocked;
    };
    QList<Candidate> layers() const; // calques de texte à chercher, du bas vers le haut, et ce qui en empêche
    QList<QPair<int, int>> matches(const QString& text) const;
    QList<QPair<int, int>> matches(int layer) const;
    bool passes(const Candidate& c); // la question d'un calque masqué ou verrouillé ; faux : Annuler
    void show(int layer);            // l'occurrence dans l'image ; -1 : plus aucune
    void leaveEdit();                // ferme la saisie ouverte pour la montrer ; ce qui y a été tapé reste
    void endRound();
    bool findInEdit(int from, int to);
    void done(int result) override;
    void run(Action action); // un bouton ou Entrée : l'action, puis la suite dans la fenêtre
    void endMessage();
    bool editing() const; // la saisie d'un texte est ouverte dans l'image, et pas pour montrer l'occurrence
    bool allLayers() const { return !editing() && allLayers_; }
    int indexOf(uint64_t uid) const; // -1 : le calque n'est plus là
    bool matchStands() const;        // l'occurrence trouvée est toujours là
    bool joinsHistory() const;       // le dernier état est celui des remplacements de la fenêtre
    void syncButtons();
    void checkMatch(); // le document a changé
    void remember() const;
    bool replaceIn(int layer, const QList<QPair<int, int>>& ranges);

    QPointer<Session> session_;
    QLineEdit *find_ = nullptr, *change_ = nullptr;
    QCheckBox *all_ = nullptr, *forward_ = nullptr, *case_ = nullptr, *whole_ = nullptr, *accents_ = nullptr;
    QLabel* status_ = nullptr;
    QPushButton *next_ = nullptr, *one_ = nullptr, *everything_ = nullptr, *both_ = nullptr;
    QPointer<CanvasWidget> canvas_;
    bool allLayers_ = true; // la case, que la saisie d'un texte montre décochée
    bool found_ = false;   // l'occurrence start_, end_ est là
    bool inEdit_ = false;  // choisie dans la saisie ouverte pour elle
    bool closed_ = false;
    bool working_ = false; // ses propres changements du document
    uint64_t origin_ = 0, active_ = 0; // uid du premier calque du parcours, du calque actif à l'ouverture
    QList<int> skipAll_; // Pass passés par Tout passer
    uint64_t state_ = 0; // l'état d'historique des remplacements
    QList<uint64_t> scope_; // calques choisis à l'ouverture (« Rechercher dans tous les calques » décoché)
    uint64_t layer_ = 0; // occurrence trouvée
    int start_ = 0, end_ = 0;
    QString searched_; // le texte de ce calque quand on l'a cherché : changé d'ailleurs, le parcours recommence
    int states_ = 0;       // états d'historique que la fenêtre a commencés
    int replacements_ = 0; // depuis l'ouverture
};

// La fenêtre, sur ce document ; détruite à sa fermeture
FindReplaceDialog* openFindReplace(QWidget* parent, CanvasWidget* canvas, std::function<bool(int layer)> openEdit = {});
