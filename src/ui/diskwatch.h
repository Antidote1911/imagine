// Documents ouverts dont une autre application change le fichier (PhotoCraft doc_watch.rs, #21594 et #25927) : avec Préférences ›
// Général › « Mettre à jour automatiquement les documents ouverts », coupée au départ, un document sans modification est relu
// comme par Version précédente ; un document modifié pose la question quand il est devant. Coupée : aucun fichier n'est regardé.
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <optional>
#include <utility>
#include <vector>

class MainWindow;
class Session;

class DiskWatch : public QObject {
    Q_OBJECT
public:
    using Stamp = std::pair<qint64, QDateTime>; // taille et date
    explicit DiskWatch(MainWindow* window);
    ~DiskWatch() override; // attend la lecture en cours

    void setOn(bool on);
    void setInterval(int ms) { timer_.setInterval(ms); }

private:
    struct Track {
        QPointer<Session> session;
        QString path;
        std::optional<Stamp> known;  // la version lue ou écrite par Imagine, dont voici l'empreinte
        QByteArray digest;
        std::optional<Stamp> last;    // vue au dernier passage : une version doit rester la même d'un passage à l'autre
        std::optional<Stamp> settled; // sans suite : mêmes octets, illisible, ou l'utilisateur garde ses modifications
        std::optional<Stamp> changed; // à relire, ou à demander
    };
    struct Look;
    void tick();
    void looked(const std::vector<Look>& looks);
    void act();
    bool quiet() const;
    void reload(Track t);

    MainWindow* w_;
    std::vector<Track> tracks_;
    QTimer timer_;
    QThreadPool pool_; // un fil : les fichiers peuvent être lents à répondre
    bool looking_ = false, acting_ = false;
};
