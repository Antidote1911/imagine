// Édition › Orthographe… : la boîte de Photoshop, règles de PhotoCraft (panels/type_panels_ui/spelling.rs,
// cmd/type_spell_cmds.rs). À gauche « Absent du dictionnaire », « Remplacer par », les suggestions, la langue du mot et
// « Vérifier tous les calques » ; à droite Terminer, Ignorer, Tout ignorer, Remplacer, Tout remplacer, Ajouter.
//
// - Vérifier tous les calques : les calques de texte à partir du calque actif, vers le haut, puis depuis le bas (sans
//   calque de texte actif : de haut en bas) ; décochée, les calques de texte choisis à l'ouverture, dans le même ordre.
//   Ouverte pendant la saisie d'un texte : ce texte seul, de son point d'insertion à la fin, ou sa sélection.
// - Un calque de texte masqué ou entièrement verrouillé n'est pas vérifié : en l'atteignant, la boîte demande de le
//   passer (Passer, Annuler, Tout passer). Au bout : « Vérification de l'orthographe terminée. »
// - Le mot montré est sélectionné dans le texte en cours de saisie ; hors saisie, son calque devient le calque actif.
// - Tout ignorer ne vaut que dans le calque du mot ; Tout remplacer ne remplace que dans ce calque ; Ajouter va dans le
//   dictionnaire de l'utilisateur (préférences). Toutes les corrections d'une ouverture font un état d'historique,
//   « Orthographe ».
#pragma once

#include "spellcheck.h"

#include <QDialog>
#include <QList>
#include <QPair>
#include <QSet>
#include <QStringList>

class CanvasWidget;
class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class Session;

class SpellingDialog : public QDialog {
    Q_OBJECT
public:
    SpellingDialog(QWidget* parent, Session* session, CanvasWidget* canvas);
    // Lance la vérification : les questions des calques passés avant le premier mot, puis la boîte ; faux si elle s'est
    // terminée avant de s'ouvrir (aucun mot mal écrit)
    bool start();

    struct Item {
        int layer = -1;
        int start = 0, end = 0; // en unités de QString, dans le texte du calque
        QString word;
        QStringList suggestions;
        spell::Language language = spell::Language::English;
    };
    const QList<Item>& items() const { return items_; }
    int position() const { return index_; }
    const Item* current() const { return index_ < items_.size() ? &items_[index_] : nullptr; }
    QLineEdit* changeToField() const { return changeTo_; }
    QListWidget* suggestionList() const { return suggestions_; }
    QCheckBox* allLayersBox() const { return allLayers_; }
    QPushButton* button(const char* name) const; // spellingIgnore, spellingIgnoreAll, spellingChange, spellingChangeAll, spellingAdd, spellingDone

    // Les boutons
    void ignore();
    void ignoreAll();
    void change();
    void changeAll();
    void addWord();
    void setAllLayers(bool on);
    void finish(); // Terminer

    static QStringList userWords(); // dictionnaire de l'utilisateur
    static void setUserWords(const QStringList& words);
    static void addUserWord(const QString& word);
    static QSet<QString> acceptedWords();

private:
    enum class Pass { Hidden, Locked };
    struct Passed {
        int layer;
        Pass why;
        int at; // mots relevés avant que le parcours l'atteigne
    };
    QString textOf(int layer) const;
    void relist();
    void advance(); // questions, fin de la vérification, ou le mot suivant
    void follow();  // montre le mot
    void leaveEdit(); // referme la saisie ouverte par follow(), sans étape d'historique
    void refresh();
    bool replaceIn(int layer, const QList<QPair<int, int>>& ranges, const QString& with);
    bool done_ = false;
    bool shownInEdit_ = false; // la saisie du calque est ouverte sur le mot, par la boîte

    Session* session_;
    CanvasWidget* canvas_;
    bool editing_ = false; // ouverte pendant la saisie d'un texte
    int editStart_ = 0, editAfter_ = 0; // plage vérifiée : du début, et le nombre de caractères après elle
    int from_ = -1, openedActive_ = -1;
    QList<int> selected_;
    QList<Item> items_;
    int index_ = 0;
    QList<Passed> passed_;
    QSet<int> answered_;
    QSet<int> skipAll_; // Pass passés par Tout passer
    QList<QPair<int, QString>> ignored_; // Tout ignorer : le mot, dans son calque seulement
    bool committed_ = false;

    QLabel* wordLabel_ = nullptr;
    QLineEdit *word_ = nullptr, *changeTo_ = nullptr;
    QListWidget* suggestions_ = nullptr;
    QLabel *language_ = nullptr, *complete_ = nullptr;
    QCheckBox* allLayers_ = nullptr;
};

void runSpelling(QWidget* parent, Session* session, CanvasWidget* canvas, std::optional<bool> allLayers = {}); // allLayers : ce que dit une étape d'action
