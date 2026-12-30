// Les commandes du programme jouées sans écran (imagine-cli run, batch, droplet, commands) : une fenêtre principale jamais
// montrée, dont le panneau Actions joue les étapes. Rien ne peut attendre une réponse : une boîte reçoit les réglages de
// l'étape et se valide, un message d'erreur fait échouer l'étape, et une boîte qui reste ouverte est refusée.
#pragma once

#include "core/actions.h"
#include "files.h"
#include "core/json.h"
#include "mainwindow.h"
#include "namedparams.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

class QDialog;

namespace cli {

// L'étape d'une commande et de ses réglages JSON : rien ({} ou null), ses réglages par leur nom (namedparams.h), la liste des
// valeurs de sa boîte, ou {"values": […]}. place : où elle se jouera
img::ActionStep stepFor(const QString& id, const img::json::Value& params, const Place& place = {});
// La même étape, mais ses réglages nommés ne sont lus qu'au moment de la jouer, d'après le document où elle arrive (un
// traitement par lots en rencontre de tous les modes) ; ils sont vérifiés tout de suite
img::ActionStep laterStepFor(const QString& id, const img::json::Value& params);
// Enregistrer et affichage : sautées par un traitement, qui enregistre lui-même (PhotoCraft, shell_save_command)
bool shellStep(const std::string& command);
// Le document neuf que décrivent les paramètres nommés de file.new (run.cpp) ; Error s'ils ne conviennent pas
class Player;
void newDocument(Player& player, const img::json::Value& params);
// Une commande de « commands --json » : id, label, menu, shortcut, enabled, disabledReason, needsDocument (run.cpp)
img::json::Value commandEntry(const MainWindow::CommandInfo& c);

struct Outcome {
    bool ok = true;
    bool nothing = false;     // étape sans effet possible : Désélectionner sans sélection… (PhotoCraft, noop_step)
    QString why, step;        // l'échec, et la commande où il a eu lieu
    QStringList warnings;     // messages d'information et questions auxquelles il a été répondu
    img::json::Value result = img::json::Value::object();
};

class Player : public QObject {
public:
    Player();
    // Les commandes du pilotage externe (src/remote) dans une fenêtre déjà ouverte, celle de l'utilisateur : ses gestes ne sont pas
    // touchés, et une question sur des modifications non enregistrées fait échouer la commande
    explicit Player(MainWindow& live);
    ~Player() override;
    // Refuse une étape, dont celles des actions jouées par une autre : la raison, ou vide
    std::function<QString(const img::ActionStep&)> allow;

    MainWindow& window() { return *window_; }
    const img::Document* document() const; // celui au premier plan ; nullptr : aucun
    QString path() const;                  // son fichier
    Stamp known(const QString& path) const; // ce qu'il en a lu ou écrit, si path est ce fichier (save)
    Place place() const;                   // ce document et les couleurs des outils

    bool knows(const QString& id);
    const MainWindow::CommandInfo* command(const QString& id);
    const std::vector<MainWindow::CommandInfo>& commands();

    Outcome play(const img::ActionStep& step);
    // Une action du panneau, comme un traitement par lots : sans ses étapes Enregistrer et d'affichage
    Outcome playAction(int set, int action);
    Outcome playSteps(const std::vector<img::ActionStep>& steps);
    // Ce que fait work, sous la garde des boîtes de dialogue ; les questions du panneau gardent leurs réponses
    Outcome guarded(const std::function<void()>& work);
    // Les champs de la boîte d'une commande, sans la valider : leurs valeurs de départ et leurs libellés
    struct Fields {
        std::vector<std::string> values, details;
    };
    std::optional<Fields> fields(const QString& id);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    Outcome run(const std::function<bool()>& work);
    bool nothingToDo(const img::ActionStep& step) const;
    void fail(const QString& why);
    void answer(QDialog* d);
    void watch(QDialog* d);
    QString mismatch(QDialog* d) const; // pourquoi les réglages donnés ne vont pas à cette boîte

    void attach();

    std::unique_ptr<MainWindow> own_;
    QPointer<MainWindow> window_;
    std::vector<MainWindow::CommandInfo> commands_;
    QHash<QString, size_t> index_;
    img::ActionStep current_; // l'étape en cours : les valeurs que sa boîte doit recevoir
    bool active_ = false, valuesPending_ = false;
    QString failure_, status_;
    QStringList warnings_;
    std::optional<Fields>* describing_ = nullptr;
};

} // namespace cli
