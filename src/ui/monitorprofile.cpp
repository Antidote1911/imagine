#include "monitorprofile.h"
#include "core/colormanage.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QPromise>
#include <QScreen>
#include <QThreadPool>
#include <QWidget>
#include <QWindow>
#ifdef IMAGINE_COLORD
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#endif

#include <cstdint>
#include <memory>
#include <utility>

namespace monitorprofile {

namespace {

constexpr qint64 kRereadMs = 30'000; // une lecture par retour au premier plan, pas plus souvent (PhotoCraft)

#ifdef IMAGINE_COLORD
constexpr int kTimeoutMs = 2000;
constexpr qint64 kMaxIcc = 64ll << 20;

QVariant call(const QDBusConnection& bus, const QString& service, const QString& path, const QString& interface, const QString& method, const QVariantList& args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, interface, method);
    m.setArguments(args);
    const QDBusMessage reply = bus.call(m, QDBus::Block, kTimeoutMs);
    return reply.type() == QDBusMessage::ReplyMessage ? reply.arguments().value(0) : QVariant();
}

QVariant property(const QDBusConnection& bus, const QString& service, const QString& path, const QString& kind, const QString& name)
{
    const QVariant v = call(bus, service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"),
                            {QStringLiteral("org.freedesktop.ColorManager.") + kind, name});
    return v.canConvert<QDBusVariant>() ? v.value<QDBusVariant>().variant() : v;
}
#endif

class Watcher : public QObject {
public:
    Watcher(QWidget* window, std::function<void()> changed) : QObject(window), window_(window), changed_(std::move(changed))
    {
        window->installEventFilter(this);
        connect(&reading_, &QFutureWatcherBase::finished, this, [this] {
            if (reading_.future().resultCount() && img::setScreenProfile(reading_.result()) && changed_) changed_();
        });
    }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (o == window_ && e->type() == QEvent::Show && !hooked_ && window_->windowHandle()) {
            hooked_ = true;
            connect(window_->windowHandle(), &QWindow::screenChanged, this, [this] { read(); });
            read();
        } else if (o == window_ && e->type() == QEvent::WindowActivate && hooked_ && since_.hasExpired(kRereadMs)) read();
        return false;
    }

private:
    void read()
    {
#ifdef IMAGINE_COLORD
        // Une fenêtre ouverte par Xwayland appartient au bureau Wayland, qui corrige déjà ses couleurs
        if (QGuiApplication::platformName() != QLatin1String("xcb") || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") || !window_->screen()) return;
        since_.start();
        auto promise = std::make_shared<QPromise<img::IccProfilePtr>>();
        promise->start();
        reading_.setFuture(promise->future());
        // colord peut mettre deux secondes à ne pas répondre
        QThreadPool::globalInstance()->start([promise, output = window_->screen()->name(), link = QStringLiteral("imagine-colord-%1").arg(++order_)] {
            img::IccProfilePtr found;
            if (const QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SystemBus, link); bus.isConnected())
                found = fromColord(bus, QStringLiteral("org.freedesktop.ColorManager"), output);
            QDBusConnection::disconnectFromBus(link);
            promise->addResult(std::move(found));
            promise->finish();
        });
#endif
    }
    QWidget* window_;
    std::function<void()> changed_;
    QFutureWatcher<img::IccProfilePtr> reading_;
    QElapsedTimer since_;
    bool hooked_ = false;
    int order_ = 0;
};

} // namespace

#ifdef IMAGINE_COLORD
img::IccProfilePtr fromColord(const QDBusConnection& bus, const QString& service, const QString& output)
{
    const QVariant devices = call(bus, service, QStringLiteral("/org/freedesktop/ColorManager"), QStringLiteral("org.freedesktop.ColorManager"),
                                  QStringLiteral("GetDevicesByKind"), {QStringLiteral("display")});
    img::IccProfilePtr found;
    for (const QDBusObjectPath& device : qdbus_cast<QList<QDBusObjectPath>>(devices)) {
        const auto about = qdbus_cast<QMap<QString, QString>>(property(bus, service, device.path(), QStringLiteral("Device"), QStringLiteral("Metadata")));
        if (output.isEmpty() || about.value(QStringLiteral("XRANDR_name")) != output) continue;
        const auto path = call(bus, service, device.path(), QStringLiteral("org.freedesktop.ColorManager.Device"), QStringLiteral("GetProfileForQualifiers"),
                               {QStringList{QStringLiteral("*")}}).value<QDBusObjectPath>();
        if (path.path().isEmpty()) continue;
        QFile file(property(bus, service, path.path(), QStringLiteral("Profile"), QStringLiteral("Filename")).toString());
        if (file.fileName().isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > kMaxIcc) continue;
        const QByteArray bytes = file.readAll();
        img::IccProfilePtr p = img::IccProfile::parse({bytes.begin(), bytes.end()});
        if (!p) continue;
        if (found && found->bytes() != p->bytes()) return {};
        found = std::move(p);
    }
    return found;
}
#endif

QString name()
{
    const img::IccProfilePtr p = img::screenProfile();
    return p ? QString::fromStdString(p->description()) : QString();
}

void watch(QWidget* window, std::function<void()> changed) { new Watcher(window, std::move(changed)); }

} // namespace monitorprofile
