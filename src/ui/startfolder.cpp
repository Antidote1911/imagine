#include "startfolder.h"

#include <QDir>
#include <QFileInfo>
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

QString startFile(const QString& dir, const QString& name)
{
    const QString folder = startFolder(dir);
    return folder.isEmpty() ? name : QDir(folder).filePath(name);
}
