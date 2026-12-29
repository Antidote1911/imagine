// Un seul Imagine par utilisateur (PhotoCraft #3708) : un fichier ouvert du bureau arrive dans la fenêtre déjà là, au lieu d'un
// second exemplaire du programme. Le premier lancé écoute sur une prise locale réservée à l'utilisateur ; les suivants lui
// donnent leurs fichiers et s'arrêtent. Rien n'écoute sur le réseau.
#pragma once

#include <QObject>
#include <QStringList>

#include <functional>
#include <memory>

class QLocalServer;
class QLocalSocket;
class QLockFile;

class SingleInstance : public QObject {
    Q_OBJECT
public:
    enum class Launch {
        First,     // cet exemplaire écoute, tant que l'objet vit
        Forwarded, // celui qui tourne a les fichiers : s'arrêter
        Alone      // ni l'un ni l'autre : continuer sans écouter
    };
    // dir : un dossier privé de l'utilisateur, le même pour tous ses exemplaires
    explicit SingleInstance(QString dir, QObject* parent = nullptr);
    ~SingleInstance() override;
    Launch claim(const QStringList& files, int waitMs = 10000);
    // Reçoit les fichiers d'un autre lancement, aucun s'il n'en donnait pas ; ceux d'avant attendent qu'il soit posé
    void setOpener(std::function<void(const QStringList&)> open);

    static QString folder(); // le dossier privé de cette session ; vide : aucun
    static constexpr int kMaxFiles = 4096, kMaxBytes = 8 << 20, kMaxClients = 8, kRequestMs = 5000;

private:
    bool hand(const QStringList& files, int waitMs, bool& sent);
    void accept();
    void read(QLocalSocket* from);
    QString dir_, name_;
    std::unique_ptr<QLockFile> lock_;
    std::unique_ptr<QLocalServer> server_;
    std::function<void(const QStringList&)> open_;
    QList<QStringList> waiting_;
    int clients_ = 0;
};
