// Edition › Rechercher et remplacer du texte… : la boîte de Photoshop, règles de PhotoCraft
// (crates/engine-core/src/cmd/edit_menu_cmds/find_replace.rs). Les calques de texte sont parcourus dans l'ordre de
// la pile, du bas vers le haut (vers l'avant) ; les calques masqués ou entièrement verrouillés sont sautés. Tous
// les remplacements d'une ouverture de la boîte font un seul état d'historique, « Rechercher et remplacer ».
#pragma once

#include <QDialog>
#include <QList>
#include <QPair>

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
    FindReplaceDialog(QWidget* parent, Session* session);
    bool findNext();      // Rechercher le suivant ; faux s'il n'y a plus rien
    bool replace();       // Remplacer l'occurrence trouvée
    int replaceAll();     // Tout remplacer ; le nombre de remplacements
    bool replaceFind();   // Rechercher/Remplacer : remplace puis cherche la suivante
    int foundLayer() const { return layer_; }

private:
    QList<int> layers() const; // calques de texte cherchés, du bas vers le haut
    QList<QPair<int, int>> matches(int layer) const;
    bool replaceIn(int layer, const QList<QPair<int, int>>& ranges);

    Session* session_;
    QLineEdit *find_ = nullptr, *change_ = nullptr;
    QCheckBox *all_ = nullptr, *forward_ = nullptr, *case_ = nullptr, *whole_ = nullptr, *accents_ = nullptr;
    QLabel* status_ = nullptr;
    QList<int> scope_; // calques choisis à l'ouverture (« Rechercher dans tous les calques » décoché)
    int layer_ = -1, start_ = 0, end_ = 0; // occurrence trouvée
    bool committed_ = false;
};

bool runFindReplace(QWidget* parent, Session* session);
