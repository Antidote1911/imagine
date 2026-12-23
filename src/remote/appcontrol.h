// Le port de contrôle de la fenêtre ouverte (« imagine --control PORT ») : éteint sans cette option, sur 127.0.0.1 seulement, avec
// un jeton (PhotoCraft crates/ui-egui/src/control).
#pragma once

#include "access.h"
#include "desk.h"
#include "wire.h"

#include <QObject>

class MainWindow;

namespace remote {

class AppControl : public QObject {
public:
    explicit AppControl(MainWindow& window);
    // Lit les dossiers et le jeton, puis écoute ; faux avec error, sans rien ouvrir. announce : les lignes pour qui l'a lancé
    bool start(quint16 port, const Access& access, QString& announce, QString& error);
    quint16 port() const { return server_ ? server_->port() : 0; }
    Server* server() const { return server_.get(); }
    static const std::vector<std::string>& methods();
    Value handle(const std::string& method, const Value& params);

private:
    Value inspect() const;
    Value set(const Value& params);
    Value pointer(const Value& params);
    Value screenshot(const Value& params);
    Value menus() const;
    Value invoke(const QString& id);
    Value quit(const Value& params);

    MainWindow& window_;
    cli::Player player_;
    std::unique_ptr<Desk> desk_;
    std::unique_ptr<Server> server_;
};

} // namespace remote
