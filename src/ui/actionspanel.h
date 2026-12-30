// Panneau Actions (Fenêtre › Actions), comme celui de Photoshop : les ensembles, leurs actions et les étapes de
// chaque action (core/actions.h). La colonne de gauche active ou désactive une étape, la suivante sa commande de
// boîte de dialogue ; en bas Arrêter, Commencer l'enregistrement, Exécuter la sélection, Créer un ensemble, Créer
// une action, Supprimer. Le menu du panneau (clic droit) reprend celui de Photoshop, Mode Bouton compris.
//
// Enregistrement : la fenêtre principale annonce chaque commande de menu lancée (beginCommand / endCommand) ; une
// boîte de dialogue ouverte par la commande est relevée quand on la valide (ses champs, dans leur ordre), et une
// commande annulée n'est pas enregistrée. Lecture : chaque étape relance sa commande ; sa boîte reçoit les réglages
// relevés et se valide seule, sauf si la commande de boîte de dialogue de l'étape est activée.
#pragma once

#include "core/actions.h"
#include "actionrecorder.h"
#include "core/psd/atn.h"

#include <QDialog>
#include <QPointer>
#include <QSet>
#include <QWidget>
#include <functional>
#include <optional>

class QLabel;
class QSpinBox;
class QStackedWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
class QGridLayout;

class ActionsPanel : public QWidget {
    Q_OBJECT
public:
    explicit ActionsPanel(QWidget* parent = nullptr);
    ~ActionsPanel() override;

    // Fournis par la fenêtre principale : lancer une commande de menu (faux si elle n'existe pas ou est grisée)
    std::function<bool(const QString& id)> runCommand;
    // Vrai (la raison est dite) : aucune action ne se joue pour l'instant ; et pourquoi une étape seule est retenue (vide : non)
    std::function<bool()> playHeld;
    std::function<QString(const img::ActionStep& step)> stepHeld;
    // Étape dont les réglages ne viennent pas d'une boîte (« x:… », fichier .atn) ; rien : elle se joue avec runCommand
    std::function<std::optional<bool>(const img::ActionStep& step)> runRecorded;
    // Les valeurs d'une étape au moment de les poser dans sa boîte (sans lui : celles de l'étape)
    std::function<std::vector<std::string>(const img::ActionStep& step)> stepValues;
    // Réponse à une erreur pendant la lecture (vrai : continuer) ; par défaut une boîte Continuer / Arrêter
    std::function<bool(const QString& message)> askContinue;
    // Étape « Arrêter » pendant la lecture (vrai : continuer) ; par défaut une boîte avec le message
    std::function<bool(const QString& message, bool allowContinue)> stopMessage;
    std::function<bool()> stepStopped; // l'étape qui vient de se jouer a été abandonnée : l'action s'arrête
    // Étapes sautées pendant la lecture (Traitement par lots : priorité sur « Ouvrir », « Enregistrer sous »)
    std::function<bool(const img::ActionStep& step)> skipStep;
    std::vector<img::ActionSet> library; // les actions qu'emporte le droplet qui se joue
    std::function<bool(const std::string& condition)> conditionHolds; // Insérer une condition, pour le document actif
    // Une étape dont les réglages dépendent du document où elle se joue : l'étape à jouer à sa place (rien : la même)
    std::function<std::optional<img::ActionStep>(const img::ActionStep& step)> resolveStep;
    // Le tracé choisi dans le panneau Tracés, pour « Insérer des tracés » ; nullptr : aucun
    std::function<const img::Path*()> chosenPath;

    // Annonces de la fenêtre principale autour d'une commande de menu ; beginCommand rend faux si la commande ne doit
    // pas s'exécuter (Insérer une commande de menu… la relève seulement)
    bool beginCommand(const QString& id, const QString& label);
    void endCommand();
    // Un geste d'un panneau ou d'un outil devient une étape (actionrecorder.h) ; listening : c'est le moment d'en relever
    bool listening() const { return recording_ && !playing_ && depth_ == 0 && !insertDialog_; }
    bool recordingStep() const { return pendingRecord_ || listening(); }
    // Le journal détaillé de l'historique : les réglages d'une commande sont relevés même sans enregistrement
    void noteValues(bool on) { noting_ = on; }
    const img::ActionStep* notedStep() const { return pendingRecord_ ? &pending_ : nullptr; }
    void addStep(const img::ActionStep& step, recorder::Merge merge = recorder::Merge::None);
    void replaceCommand(const img::ActionStep& step); // la commande en cours s'enregistre comme cette étape
    void dropCommand() { pendingCancelled_ = true; }  // elle n'a rien fait : pas d'étape
    static bool toolRecording(); // « Permettre l'enregistrement d'outil »
    static void setToolRecording(bool on);

    QTreeWidget* tree() const { return tree_; }
    std::vector<img::ActionSet>& sets() { return sets_; }
    bool recording() const { return recording_; }
    bool playing() const { return playing_; }
    bool stopping() const { return stopRequested_; }
    // Une action par son nom, comme l'étape Exécuter la trouve : son ensemble et elle
    std::optional<std::pair<std::string, img::Action>> actionNamed(const std::string& target) const;
    void playingFrom(const std::string& set, const std::function<void()>& what); // les actions appelées se cherchent d'abord dans set
    bool buttonMode() const { return buttonMode_; }

    // Sélection : ensemble, action, étape (-1 : aucune)
    struct Pos {
        int set = -1, action = -1, step = -1;
    };
    Pos selected() const;
    void select(Pos p);

    // Les commandes du panneau et de son menu
    bool newSet();               // boîte « Nouvel ensemble »
    bool newAction();            // boîte « Nouvelle action », puis l'enregistrement commence
    void startRecording();
    void stop();
    void play();                 // la sélection : un ensemble, une action, ou une action depuis une étape
    bool playAction(int set, int action, int fromStep = 0); // faux : lecture arrêtée (erreur, arrêt)
    // Fichier › Scripts › Parcourir… : les étapes d'un script, comme celles d'une action (non enregistrées) ; faux :
    // lecture arrêtée. Déjà en lecture (un script lancé par une action ou un script), les étapes suivent la même lecture.
    bool playSteps(const std::vector<img::ActionStep>& steps);
    // Une commande sans boîte relevée garde ses réglages dans l'étape enregistrée (le fichier d'un script)…
    void recordValues(std::vector<std::string> values, std::vector<std::string> details);
    // … et les retrouve à la lecture de cette étape (rien hors lecture)
    std::optional<std::vector<std::string>> takeStepValues();
    bool stepValuesTaken() const { return valuesTaken_; } // la commande de l'étape les a lus sans ouvrir de boîte
    // Les réglages d'un évènement de Photoshop (valeurs « x:… », core/psd/atn.h) : à l'enregistrement, ils remplacent les
    // champs relevés dans la boîte de la commande ; à la lecture d'une étape dont la boîte s'ouvre, la boîte les montre
    void recordSettings(std::vector<std::string> values);
    // Une boîte annulée après avoir changé le document (Appliquer) garde son étape
    void keepCommand() { pendingCancelled_ = false; }
    // Pourquoi l'étape en cours de lecture n'a rien fait, à la place du message général
    void setStepRefusal(const QString& why) { stepRefusal_ = why; }
    const QString& stepRefusal() const { return stepRefusal_; }
    bool stepAsks() const { return applyInteractive_; } // l'étape en cours ouvre sa boîte
    std::vector<std::string> takeSettings(); // vide : la boîte garde ses propres réglages
    void moveSelected(Pos to); // l'action avant l'action to.action de to.set, l'étape avant l'étape to.step de son action
    void deleteSelected();
    void duplicateSelected();
    bool actionOptions();        // boîte « Options d'action »
    bool playbackOptions();      // boîte « Options d'exécution »
    void insertMenuItem();       // boîte « Insérer une commande de menu »
    bool insertStop();           // boîte « Enregistrer un point d'arrêt »
    bool insertPath();           // « Insérer des tracés » : la forme du tracé choisi, qui deviendra le tracé de travail
    void insertStep(const img::ActionStep& step); // après l'étape choisie, ou à la fin de l'action
    void clearAll();
    void resetActions(bool append);
    void setSets(std::vector<img::ActionSet> sets); // remplace la liste, l'enregistre et la montre
    // .json (Imagine) ou .atn (Photoshop, core/psd/atn.h) ; report : les étapes sans équivalent d'un .atn
    bool loadActions(const QString& path, bool replace, img::atn::Report* report = nullptr);
    bool saveActions(const QString& path, int set, img::atn::Report* report = nullptr) const;
    // Les mêmes, avec leurs messages
    bool loadFile(const QString& path, bool replace);
    bool saveFile(const QString& path, int set);
    void setButtonMode(bool on);
    void toggleEnabled(Pos p);
    void toggleDialog(Pos p);

    enum class Speed { Accelerated, StepByStep, Pause };
    Speed speed() const { return speed_; }
    int pauseSeconds() const { return pauseSeconds_; }

    static std::vector<img::ActionSet> defaultSets(); // l'ensemble vide du premier lancement
    // « Réinitialiser les actions » : les ensembles livrés avec PhotoCraft (library_commands.rs), traduits
    std::vector<img::ActionSet> libraryDefaults() const;
    std::function<QString(const QString& id)> commandLabel; // libellé de menu d'une commande
    // Relevé et réglage des champs d'une boîte (ordre de création ; boutons à cocher, listes, champs numériques, textes)
    // Propriété d'un champ : la valeur que la boîte a proposée d'elle-même. Laissée telle quelle, l'étape ne la garde pas
    static constexpr const char* kProposedValue = "proposedValue";
    static bool keepsProposed(const QWidget* field);
    static void captureDialog(QDialog* d, std::vector<std::string>& values, std::vector<std::string>& details);
    static void applyDialog(QDialog* d, const std::vector<std::string>& values);
    // Pose une valeur enregistrée. Un champ qui porte kRecordedLimit s'ouvre jusque-là pour la garder telle quelle
    static constexpr const char* kRecordedLimit = "recordedLimit";
    static constexpr const char* kRecordedValue = "recordedValue";
    static constexpr const char* kRecordedDecimals = "recordedDecimals"; // les décimales qu'une valeur enregistrée peut montrer
    static void setRecorded(QSpinBox* field, int value);
    static void accept(QDialog* d); // le bouton OK de la boîte, sinon accept()

signals:
    void recordingChanged(bool on);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void refresh();
    void refreshButtons();
    void save() const;
    void showMenu(const QPoint& pos);
public:
    void fillMenu(QMenu& menu); // lignes du menu du panneau
private:
    void showSteps(const QString& message, QStringList steps);
    bool editAction(img::Action& a, int* set, bool isNew);
    std::optional<int> playOther(const std::string& target); // action appelée par une étape, comme playStep ; rien : introuvable
    int playStep(const img::ActionStep& s); // 0 : suite, 1 : arrêt demandé, 2 : erreur arrêtée
    void stepAdded();
    QTreeWidgetItem* itemFor(Pos p) const;
    // Où tombe la ligne choisie, glissée en at (à l'écran) : la corbeille, Créer une action, ou entre deux lignes
    struct Drop {
        QToolButton* on = nullptr;
        Pos to;
        int line = -1; // ordonnée du trait dans la liste, -1 : nulle part
    };
    Drop dropAt(const QPoint& at) const;
    void updateShortcutFilter();

    std::vector<img::ActionSet> sets_;
    QTreeWidget* tree_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QWidget* buttonsPage_ = nullptr;
    QGridLayout* buttonsGrid_ = nullptr;
    QToolButton *stop_ = nullptr, *record_ = nullptr, *play_ = nullptr, *newSet_ = nullptr, *newAction_ = nullptr, *delete_ = nullptr;
    QWidget* bottom_ = nullptr;
    bool recording_ = false, playing_ = false, stopRequested_ = false, buttonMode_ = false, rerecord_ = false;
    Pos recordAt_;           // action enregistrée, et l'étape après laquelle on insère (-1 : à la fin)
    int calls_ = 0;          // actions appelées par une action, l'une dans l'autre
    std::string callingSet_; // ensemble de l'action en cours
    bool mergeable_ = false; // la dernière étape ajoutée peut recevoir la suivante (recorder::Merge)
    int depth_ = 0;          // commandes imbriquées : seule la première est enregistrée
    bool pendingRecord_ = false, noting_ = false;
    img::ActionStep pending_;
    bool pendingCancelled_ = false;
    QString stepRefusal_;
    QPointer<QDialog> watchedDialog_;
    // Lecture d'une étape : réglages à poser sur la première boîte ouverte
    bool applyPending_ = false, applyInteractive_ = false, valuesTaken_ = false;
    std::vector<std::string> applyValues_;
    // Insérer une commande de menu… : la boîte attend une commande
    QPointer<QDialog> insertDialog_;
    QLabel* insertLabel_ = nullptr;
    QString insertId_, insertText_;
    Speed speed_ = Speed::Accelerated;
    int pauseSeconds_ = 1;
    void rememberSet(int set, bool collapsed); // replie ou ouvre un ensemble, et le retient
    QStringList collapsed_; // noms des ensembles repliés
    QSet<QString> expanded_; // actions ouvertes, gardées d'une mise à jour à l'autre
};
