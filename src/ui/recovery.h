// Copies de secours des documents non enregistrés (règles de PhotoCraft : crates/format/src/autosave.rs, prefs_ui/save.rs et
// startup.rs, craft-libs platform/autosave). À chaque intervalle, un instantané de chaque document modifié est écrit dans un
// dossier à part, hors du fil de l'interface ; au lancement suivant, les copies d'un programme disparu se rouvrent.
#pragma once

#include "core/copyfile.h"
#include "core/document.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class MainWindow;
class Session;
struct Preferences;

// Le dossier des copies. Chacune a deux fichiers : <clé>.imagine (core/copyfile.h, avec d'où vient le document) et <clé>.lock,
// tenu par le programme qui la garde ; le système le lâche avec lui, même tué. Une copie que personne ne tient est donc à
// reprendre. Les premières versions écrivaient à chaque fois un fichier Imagine entier, et sa provenance dans <clé>.json : relus aussi.
// Un seul fil à la fois.
class RecoveryStore {
public:
    // Hors des dossiers de réglages (souvent synchronisés) et des caches (vidés par les outils de nettoyage)
    static QString folder();

    struct Info {
        QString name, path;             // path vide : jamais enregistré
        qint64 size = -1, modified = 0; // le fichier path tel que le document l'a lu ou écrit ; size -1 : inconnu
        qint64 saved = 0;               // date de la copie (ms)
        bool upright = false;           // Session::upright
        // Les contenus d'objets dynamiques de ce document ouverts à part et modifiés : la clé de leur copie, et le rang du
        // premier calque qui montre ce contenu (l'identifiant d'un contenu change à chaque lecture)
        QList<std::pair<QString, int>> contents;
        bool raw = false; // Session::rawOriginal
    };
    struct Entry {
        QString key;
        Info info;
    };

    explicit RecoveryStore(QString dir);
    ~RecoveryStore();

    QString newKey();
    // N'écrit que ce qui a changé depuis la copie d'avant, qui reste entière en cas d'échec
    bool write(const QString& key, const img::Document& doc, const Info& info, QString& error, img::CopyStats* stats = nullptr);
    std::vector<Entry> claim(); // les copies que personne ne tient, la plus récente d'abord ; elles sont alors à ce programme
    bool read(const QString& key, img::Document& doc, QString& error) const;
    // Avant de relire une copie : faux si le programme a disparu deux fois de suite juste après l'avoir reprise. Elle est alors
    // laissée de côté pour ce lancement, sans quoi un document qui fait planter empêcherait de démarrer
    bool attempt(const QString& key);
    void survived(const QString& key); // le programme tourne encore avec elle
    void release(const QString& key); // rend une copie sans y toucher
    void discard(const QString& key); // le document est enregistré ou fermé
    QString copyPath(const QString& key) const { return file(key, "imagine"); }

private:
    class Lock;
    QString file(const QString& key, const char* suffix) const;
    Lock* held(const QString& key) const;
    bool hold(const QString& key, QString& error);
    Info infoOf(const QString& key) const;
    void sweep();

    const QString dir_, session_;
    int count_ = 0;
    QStringList unsure_; // le disque n'a pas confirmé leur dernière écriture : la suivante refait tout le fichier
    std::vector<std::pair<QString, std::unique_ptr<Lock>>> locks_;
};

class Recovery : public QObject {
    Q_OBJECT
public:
    Recovery(MainWindow* window, const QString& dir);
    ~Recovery() override; // attend l'écriture en cours

    void configure(const Preferences& prefs);
    void reopen(); // les copies laissées par un programme disparu
    void watch(Session* s);
    void closed(Session* s); // fermé par l'utilisateur : sa copie s'en va
    void saveNow();          // l'intervalle est écoulé
    bool working() const { return jobs_ > 0 || due_ || !loaded_.empty(); }

private:
    struct Track {
        QPointer<Session> session;
        QString key;
        uint64_t saved = 0, writing = 0; // révisions ; 0 : aucune
        bool exact = false;              // l'état du document même, pas celui d'avant un aperçu
        QStringList contents;            // Info::contents de la dernière copie
        std::optional<std::pair<qint64, QDateTime>> stamp; // la version du fichier que cette copie connaît
        std::shared_ptr<std::atomic<bool>> cancel;
    };
    struct Loaded {
        RecoveryStore::Entry entry;
        std::shared_ptr<img::Document> doc;
    };
    void run();
    void work(std::function<void()> job);
    std::vector<Session*> sessions() const;
    Track* find(const Session* s);
    bool quiet(const Session* s) const;
    QStringList contentsOf(const Session* s) const; // les clés de ses contenus ouverts à part et modifiés
    void save(Track& t, bool exact);
    void link();
    void finished(const QString& key, const QString& error);
    void admit(const Loaded& l);
    void reportUnreadable();

    MainWindow* w_;
    RecoveryStore store_; // dans le fil de pool_ seulement, sauf newKey
    std::vector<Track> tracks_;
    std::deque<Loaded> loaded_; // lus, en attente d'un moment calme pour paraître
    struct Link {
        QPointer<Session> parent;
        QString child;
        uint64_t contentsId;
    };
    std::vector<Link> links_; // d'après les copies relues ; un contenu peut revenir avant ou après son parent
    QStringList unreadable_;
    QStringList fresh_; // repris depuis trop peu de temps pour être sûr qu'ils ne font pas planter
    QTimer timer_, retry_;
    std::atomic<bool> stop_ = false;
    int jobs_ = 0;
    int held_ = 0; // essais pendant qu'un bouton de la souris est tenu
    bool due_ = false, failed_ = false;
    QThreadPool pool_;
};
