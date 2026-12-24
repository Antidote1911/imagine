// Le disque derrière core/filestream.h : fichiers lus et écrits par morceaux, sans passer entiers en mémoire.
#pragma once

#include "core/filestream.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QString>

#include <functional>
#include <mutex>

namespace filebands {

// Un fichier ouvert en lecture ; plusieurs fils peuvent lire sa source à la fois
class Input {
public:
    explicit Input(const QString& path) : file(path) {}
    bool open(QString& error);
    img::FileSource source(); // vit aussi longtemps que cet objet
    QString failure() const { return failure_; } // la première lecture refusée par le disque ; vide : aucune

    QFile file;

private:
    std::mutex mutex_;
    QString failure_;
};

// Écrit path d'un coup : fill remplit un fichier temporaire, qui ne prend la place de l'ancien qu'une fois complet. En cas
// d'échec l'ancien reste entier ; error garde ce que fill a dit, sinon ce que dit le disque
// ownerOnly : lisible par l'utilisateur seul, dès sa création
bool save(const QString& path, QString& error, const std::function<bool(const img::FileSink&)>& fill, bool ownerOnly = false);

// Un fichier existant, lu et modifié sur place (core/copyfile.h) ; faux s'il ne s'ouvre pas. Rien n'y change avant use
bool edit(const QString& path, QString& error, const std::function<bool(const img::FileSource&, const img::FileSink&, const std::function<bool()>& sync)>& use);

// Un puits qui remplit un tampon de Qt
img::FileSink memorySink(QByteArray& to);

// Un puits dont les size premiers octets passent par edit, qui peut les allonger (un profil, un paquet XMP) ; edit rend
// vide pour refuser. Le reste suit, décalé d'autant
class HeadEditor {
public:
    HeadEditor(const img::FileSink& to, qsizetype size, std::function<QByteArray(const QByteArray&)> edit) : to_(to), size_(size), edit_(std::move(edit)) {}
    img::FileSink sink();
    bool finish() { return done_ || flush(); } // après la dernière écriture

private:
    bool flush();
    const img::FileSink& to_;
    qsizetype size_;
    std::function<QByteArray(const QByteArray&)> edit_;
    QByteArray head_;
    uint64_t shift_ = 0;
    bool done_ = false;
};

// Un puits vu comme un appareil de Qt, pour ses écrivains d'images qui écrivent à la suite
class SinkDevice : public QIODevice {
public:
    explicit SinkDevice(const img::FileSink& to) : to_(to) { open(QIODevice::WriteOnly); }
    bool isSequential() const override { return true; }

protected:
    qint64 readData(char*, qint64) override { return -1; }
    qint64 writeData(const char* data, qint64 size) override;

private:
    const img::FileSink& to_;
    uint64_t at_ = 0;
};

} // namespace filebands
