// Les documents d'une fenêtre pilotés de l'extérieur : les méthodes que « imagine-cli serve » et « mcp » servent sans écran, et
// celles que la fenêtre ouverte partage avec elles (PhotoCraft crates/automation/src/headless.rs et rpc.rs).
#pragma once

#include "imageio.h"
#include "player.h"
#include "workspace.h"

#include <functional>

class CanvasWidget;

namespace remote {

class Desk {
public:
    // live : la fenêtre de l'utilisateur ; sinon une fenêtre cachée, propre à ce pilotage
    Desk(cli::Player& player, Workspace files, bool live = false);

    static const std::vector<std::string>& methods();
    Value handle(const std::string& method, const Value& params); // Refusal ou cli::Error
    // Des étapes à la suite ; one joue la sienne. escaped : la réponse ira dans un texte JSON
    Value batch(const Value& params, const std::function<Value(const Value& step)>& one, bool escaped = false);

    const Workspace& files() const { return files_; }
    cli::Player& player() { return player_; }
    Value execute(const QString& id, const Value& params);
    Value sessions() const;
    Value inspect(const Value& params) const;
    Value open(const Value& params);
    Value save(const Value& params);
    QByteArray preview(const Value& params, const char* side = "maxSide") const; // PNG
    // Remplit aussi answer : path, bytes, et warnings si le dossier n'a pas pu être mis sur disque
    void writePng(const QString& path, const QByteArray& png, img::json::Value& answer) const;
    // Les commandes ouvertes au pilotage ; id seule : avec les champs de sa boîte
    Value commands(const QString& filter, const QString& id = {}, bool compact = false, bool enabledOnly = false);

private:
    CanvasWidget* canvas(const Value& params) const; // « index », ou le document au premier plan
    template <class Work> Value onDocument(const Value& params, Work work); // au premier plan le temps de work
    Value close(const Value& params);
    Value exportLayers(const Value& params);
    Value exportDataSets(const Value& params);
    Value importDataSets(const Value& params);
    Value placed(const Value& params, bool replace);
    Value jobs(const std::string& method, const Value& params) const;

    cli::Player& player_;
    Workspace files_;
    bool live_;
    std::optional<imageio::OwnFilesOnly> closed_; // sans écran, pour toute la vie du programme
};

// Les membres d'un objet JSON, de types exacts ; un membre inconnu est refusé, jamais ignoré
class Fields {
public:
    Fields(const Value& v, std::initializer_list<const char*> names);
    const Value* get(const char* name) const; // nul : absent, ou null
    QString string(const char* name) const;
    QString needed(const char* name) const;
    bool flag(const char* name, bool other) const;
    std::optional<double> number(const char* name) const;
    std::optional<int> whole(const char* name, int lo, int hi) const;
    static Refusal wrong(const char* name, const QString& expected);

private:
    const Value& v_;
};

} // namespace remote
