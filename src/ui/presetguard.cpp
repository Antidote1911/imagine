#include "presetguard.h"
#include "appfolders.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

namespace presetguard {
namespace {

QSet<QString> blocked; // ce qui n'a pas pu être copié
QStringList pending;
std::function<void(const QString&)> notify_;

void tell(const QString& text)
{
    qWarning("%s", qPrintable(text));
    if (notify_) notify_(text);
    else pending << text;
}

QString target(const QString& name, const QByteArray& hash, const QString& ext)
{
    return folder() + QLatin1Char('/') + QString(name).replace(QLatin1Char('/'), QLatin1Char('-')) + QLatin1Char('-') +
           QString::fromLatin1(hash.toHex().left(12)) + QLatin1Char('.') + ext;
}

// Le résultat d'une copie, annoncé
bool settle(const QString& keyOrPath, const QString& what, const QString& copy, bool written)
{
    const auto native = [](const QString& path) { return QDir::toNativeSeparators(path); };
    if (written) {
        blocked.remove(keyOrPath);
        tell(QCoreApplication::translate("PresetGuard", "%1 : une partie de ce qui est enregistré est illisible (réglages abîmés, ou écrits par une version plus récente d'Imagine). L'original est gardé dans « %2 » ; Imagine reprend ce qui a pu être lu.")
                 .arg(what, native(copy)));
        return true;
    }
    if (!blocked.contains(keyOrPath)) {
        blocked.insert(keyOrPath);
        tell(QCoreApplication::translate("PresetGuard", "%1 : une partie de ce qui est enregistré est illisible, et l'original n'a pas pu être copié dans « %2 ». Il reste en place : vos modifications ne seront pas enregistrées.")
                 .arg(what, native(folder())));
    }
    return false;
}

} // namespace

QString folder() { return appfolders::writable(QStandardPaths::AppDataLocation) + QStringLiteral("/Unreadable"); }

bool keep(const QString& key, const QString& what, bool json)
{
    const QVariant raw = QSettings().value(key);
    QByteArray bytes = json ? raw.toByteArray() : QByteArray();
    if (!json) {
        QDataStream out(&bytes, QIODevice::WriteOnly);
        out << raw;
    }
    if (json && bytes.isEmpty()) return true;
    const QString copy = target(key, QCryptographicHash::hash(bytes, QCryptographicHash::Sha1), json ? QStringLiteral("json") : QStringLiteral("ini"));
    if (QFileInfo::exists(copy)) return true;
    bool written = QDir().mkpath(folder());
    if (written && json) {
        QSaveFile file(copy);
        written = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    } else if (written) {
        QSettings file(copy, QSettings::IniFormat);
        file.setValue(key, raw);
        file.sync();
        written = file.status() == QSettings::NoError && QFileInfo::exists(copy);
    }
    return settle(key, what, copy, written);
}

bool keepFile(const QString& path, const QString& what)
{
    const QFileInfo info(path);
    if (!info.exists() || info.size() == 0) return true;
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha1);
    const bool read = file.open(QIODevice::ReadOnly) && hash.addData(&file);
    const QString copy = target(info.completeBaseName(), hash.result(), info.suffix());
    if (read && QFileInfo::exists(copy)) return true;
    file.close();
    // Sous un autre nom d'abord : une copie interrompue ne doit pas passer pour complète
    const QString part = copy + QStringLiteral(".part");
    QFile::remove(part);
    const bool written = read && QDir().mkpath(folder()) && QFile::copy(path, part) && QFile::rename(part, copy);
    if (!written) QFile::remove(part);
    return settle(path, what, copy, written);
}

bool mayWrite(const QString& keyOrPath) { return !blocked.contains(keyOrPath); }

void setNotify(std::function<void(const QString&)> notify)
{
    notify_ = std::move(notify);
    if (!notify_) return;
    const QStringList waiting = std::exchange(pending, {});
    for (const QString& text : waiting) notify_(text);
}

void showWith(QWidget* parent)
{
    setNotify([parent = QPointer(parent), box = QPointer<QMessageBox>()](const QString& text) mutable {
        if (box && box->isVisible()) {
            box->setText(box->text() + QStringLiteral("\n\n") + text);
            return;
        }
        box = new QMessageBox(QMessageBox::Warning, QCoreApplication::translate("PresetGuard", "Préréglages illisibles"), text, QMessageBox::Ok, parent);
        box->setObjectName(QStringLiteral("unreadablePresets"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setTextFormat(Qt::PlainText);
        box->setModal(false);
        box->show();
    });
}

} // namespace presetguard
