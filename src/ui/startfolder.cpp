#include "startfolder.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>

#include <future>
#include <memory>
#include <system_error>
#include <thread>
#include <utility>

bool answersWithin(std::chrono::milliseconds limit, std::function<bool()> ask)
{
    auto answer = std::make_shared<std::promise<bool>>();
    std::future<bool> answered = answer->get_future();
    try {
        std::thread([answer, ask = std::move(ask)] { answer->set_value(ask()); }).detach();
    } catch (const std::system_error&) { // plus de fil disponible
        return false;
    }
    return answered.wait_for(limit) == std::future_status::ready && answered.get();
}

QString startFolder(const QString& dir)
{
    if (dir.isEmpty()) return {};
    return answersWithin(std::chrono::milliseconds(500), [dir] { return QFileInfo(dir).isDir(); }) ? dir : QString();
}

QString lastFolder() { return startFolder(QSettings().value(QStringLiteral("files/lastDir")).toString()); }

QString exportFolder(const QString& saved, const QString& path)
{
    for (const QString& dir : {QSettings().value(QStringLiteral("export/lastFolder")).toString(), saved, path.isEmpty() ? QString() : QFileInfo(path).path()})
        if (const QString folder = startFolder(dir); !folder.isEmpty()) return folder;
    return lastFolder();
}

void rememberExportFolder(const QString& dir) { QSettings().setValue(QStringLiteral("export/lastFolder"), dir); }

QString startFile(const QString& dir, const QString& name)
{
    const QString folder = startFolder(dir);
    return folder.isEmpty() ? name : QDir(folder).filePath(name);
}

bool mayReplace(QWidget* parent, const QString& answered, const QString& written)
{
    if (written == answered || !QFileInfo::exists(written)) return true;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"),
                    QCoreApplication::translate("MainWindow", "Un fichier nommé « %1 » existe déjà. Voulez-vous le remplacer ?").arg(QFileInfo(written).fileName()), QMessageBox::Yes | QMessageBox::Cancel, parent);
    box.setObjectName(QStringLiteral("replaceFile"));
    box.button(QMessageBox::Yes)->setText(QCoreApplication::translate("MainWindow", "Remplacer"));
    box.button(QMessageBox::Cancel)->setText(QCoreApplication::translate("MainWindow", "Annuler"));
    box.setDefaultButton(QMessageBox::Cancel);
    return box.exec() == QMessageBox::Yes;
}
