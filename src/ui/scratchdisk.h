// Disque de travail (Préférences › Disques de travail et Performances) : quand le programme tient plus de mémoire que permis, les
// tuiles que seuls d'anciens états d'historique tiennent (sélections et objets dynamiques compris) passent dans un fichier d'échange (core/tilescratch.h). Règles de
// PhotoCraft : crates/engine-core/src/scratch.rs, crates/raster/src/spill.rs.
//
// Le fil de l'interface choisit les tuiles, par tranches de 2 ms et jamais pendant un geste ; un autre fil les compresse et les
// écrit ; au retour, celles que rien n'a reprises perdent leurs pixels. Un état les relit avant de servir (img::History).
#pragma once

#include "core/history.h"
#include "core/memory.h"

#include <QDeadlineTimer>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

class MainWindow;
class Session;
struct Preferences;

class ScratchDisk : public QObject {
    Q_OBJECT
public:
    explicit ScratchDisk(MainWindow* window);
    ~ScratchDisk() override; // attend la fin de l'écriture en cours, à une tuile près, mais pas un dossier qui ne répond pas à l'ouverture

    void configure(const Preferences& prefs);
    void watch(Session* s);
    bool busy() const { return busy_; }
    bool working() const; // des tuiles partent, ou vont être cherchées

    // Le dossier temporaire du système ; s'il est gardé en mémoire (tmpfs), /var/tmp ou le dossier de cache de l'utilisateur
    static QString systemFolder();
    static QStringList foldersOf(const Preferences& prefs); // les disques cochés, dans l'ordre où ils servent

    struct Stats {
        size_t moved = 0;       // octets sortis de la mémoire
        size_t written = 0;     // tuiles écrites
        int refusals = 0;       // messages montrés
        qint64 longest = 0;     // la plus longue tranche dans l'interface (µs)
        uint64_t used = 0;      // octets occupés dans les fichiers
        intptr_t handle = -1;   // du dernier fichier qui a servi, pour les essais
    };
    const Stats& stats() const { return stats_; }
    std::shared_ptr<img::SharedScratch> shared() const { return scratch_; } // pour l'historique d'un fichier qu'on ouvre
    // Pour les essais : ce que le programme tient, et ce que le disque a de libre
    std::function<img::MemorySample()> measure = img::measureMemory;
    void setCeiling(uint64_t bytes); // à la place du pourcentage ; IMAGINE_MEMORY_MB fait de même

private:
    struct Job {
        QPointer<Session> session;
        std::vector<img::History::ColdTile> tiles;
        std::vector<std::shared_ptr<const img::SpilledTile>> places;
        img::LoosePixels loose;
        size_t written = 0;
        uint64_t used = 0;
        intptr_t handle = -1;
        img::ScratchStore::Refusal refusal = img::ScratchStore::Refusal::None;
        QString error, folder;
        qint64 retry = 0;
    };
    void check(Session* s); // son historique a changé
    void run();
    void finished(const std::shared_ptr<Job>& job);
    std::vector<Session*> sessions() const; // le document au premier plan en dernier

    MainWindow* w_;
    std::shared_ptr<img::SharedScratch> scratch_ = std::make_shared<img::SharedScratch>(); // jamais pris dans le fil de l'interface
    QStringList folders_;
    int percent_ = 70;
    uint64_t limit_ = 0, ceiling_ = 0;
    QSet<Session*> searched_; // plus rien à y prendre pour l'instant
    bool busy_ = false, leaving_ = false;
    bool told_ = false; // un refus ne se dit qu'une fois, jusqu'à un autre réglage
    QDeadlineTimer retry_; // après un refus du disque
    int held_ = 0; // essais pendant qu'un bouton de la souris est tenu
    std::atomic<bool> stop_ = false;
    Stats stats_;
    QTimer timer_;
    QThreadPool pool_;
};
