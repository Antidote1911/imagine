#include "common.h"

#include "../../src/core/actions.h"
#include "../../src/ui/toolpresets.h"
#include "../rawfixture.h"

#include <QDataStream>
#ifdef Q_OS_LINUX
#include <sys/inotify.h>
#include <unistd.h>

// Pilotage externe : les deux accès du lot 431 écartés par lecture, tentés pour de bon, lot 432
class UiTest432Pilotage : public UiTests {
    Q_OBJECT

    static QStringList opened(int fd)
    {
        QStringList out;
        alignas(inotify_event) char buffer[65536];
        for (ssize_t n; (n = ::read(fd, buffer, sizeof buffer)) > 0;)
            for (ssize_t at = 0; at < n;) {
                const auto* e = reinterpret_cast<const inotify_event*>(buffer + at);
                if (e->len > 0) out << QFile::decodeName(e->name);
                at += ssize_t(sizeof(inotify_event) + e->len);
            }
        return out;
    }
    static QJsonObject step(img::atn::Op op)
    {
        return {{QStringLiteral("command"), QLatin1String(img::kActionPhotoshopStep)}, {QStringLiteral("params"), QJsonArray{QString::fromStdString(img::atn::value(op))}}};
    }

private slots:
    // Un trait enregistré porte des réglages libres : un chemin mis à chacun d'eux n'est jamais ouvert
    void aStrokeStepOpensNoFile()
    {
        QTemporaryDir outside, granted;
        QImage(20, 10, QImage::Format_RGB32).save(outside.filePath(QStringLiteral("pointe.png")));
        const QString file = outside.filePath(QStringLiteral("pointe.png"));
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-write-root"), granted.path()});
        s.result("doc.new", {{QStringLiteral("width"), 40}, {QStringLiteral("height"), 30}});
        const int fd = inotify_init1(IN_NONBLOCK);
        const auto shut = qScopeGuard([&] { ::close(fd); });
        inotify_add_watch(fd, QFile::encodeName(outside.path()).constData(), IN_OPEN | IN_CREATE | IN_MODIFY | IN_DELETE);
        ToolState tools;
        int texts = 0, played = 0;
        for (const Tool tool : {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::PatternStamp, Tool::Healing, Tool::MixerBrush, Tool::ArtHistoryBrush, Tool::Dodge}) {
            for (const bool replaced : {false, true}) {
                QVariantMap options = captureToolOptions(tools, tool);
                if (replaced) {
                    for (auto it = options.begin(); it != options.end(); ++it)
                        if (it->typeId() == QMetaType::QString || it->typeId() == QMetaType::QByteArray) *it = file, ++texts;
                    for (const char* key : {"file", "path", "brush", "tip", "texture", "pattern", "preset"}) options.insert(QLatin1String(key), file);
                }
                QByteArray bytes;
                QDataStream out(&bytes, QIODevice::WriteOnly);
                out.setVersion(QDataStream::Qt_6_0);
                out << qint32(1) << qint32(tool) << false << options << QColor(Qt::red) << QColor(Qt::white) << qint32(2);
                for (const QPointF at : {QPointF(5, 5), QPointF(30, 20)}) out << at << 1.f << 0.f << 0.f << 0.f << 0.f << false;
                const QJsonObject r = s.ask("engine.execute", step({.kind = img::atn::Op::Kind::PaintStroke, .v = {double(tool)}, .text = qCompress(bytes).toBase64().toStdString()}));
                played += r.value(QLatin1String("ok")).toBool();
                QCOMPARE(opened(fd), QStringList());
            }
        }
        QVERIFY(played >= 6); // les traits ont bien été joués
        QVERIFY(s.code("doc.save", {{QStringLiteral("path"), QStringLiteral("a.imagine")}}).isEmpty());
        QCOMPARE(opened(fd), QStringList());
    }

    // « Ouvrir sous » en RAW : ni la commande, ni l'étape d'action, ni un format donné à doc.open n'atteignent une photo d'ailleurs
    void openAsRawStaysInTheFolder()
    {
        QTemporaryDir outside, granted;
        const QString photo = outside.filePath(QStringLiteral("photo.dng"));
        const auto raw = bayerDng();
        for (const QString& path : {photo, granted.filePath(QStringLiteral("permise.dng"))}) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(reinterpret_cast<const char*>(raw.data()), qsizetype(raw.size())) == qsizetype(raw.size()));
        }
        QVERIFY(QFile::link(photo, granted.filePath(QStringLiteral("lien.dng"))));
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-read-root"), granted.path(), QStringLiteral("--automation-write-root"), granted.path()});
        s.result("doc.new", {{QStringLiteral("width"), 40}, {QStringLiteral("height"), 30}});
        const int fd = inotify_init1(IN_NONBLOCK);
        const auto shut = qScopeGuard([&] { ::close(fd); });
        inotify_add_watch(fd, QFile::encodeName(outside.path()).constData(), IN_OPEN | IN_CREATE | IN_MODIFY | IN_DELETE);
        for (const char* id : {"file.openAs", "file.open", "file.openAsSmartObject"})
            for (const QJsonValue& params : {QJsonValue(QJsonObject{{QStringLiteral("path"), photo}, {QStringLiteral("format"), QStringLiteral("raw")}}), QJsonValue(QJsonArray{photo, QStringLiteral("raw")}), QJsonValue(QJsonObject{})})
                QCOMPARE(s.code("engine.execute", {{QStringLiteral("command"), QLatin1String(id)}, {QStringLiteral("params"), params}}), QStringLiteral("path_not_authorized"));
        for (const double as : {0.0, 1.0}) QCOMPARE(s.code("engine.execute", step({.kind = img::atn::Op::Kind::Open, .v = {as}, .text = photo.toStdString()})), QStringLiteral("path_not_authorized"));
        for (const QString& path : {photo, granted.filePath(QStringLiteral("../") + QFileInfo(outside.path()).fileName() + QStringLiteral("/photo.dng")), granted.filePath(QStringLiteral("lien.dng"))})
            for (const char* format : {"raw", "dng", ""})
                QVERIFY2(!s.code("doc.open", {{QStringLiteral("path"), path}, {QStringLiteral("format"), QLatin1String(format)}, {QStringLiteral("as"), QLatin1String(format)}}).isEmpty(), qPrintable(path));
        for (const QString& path : {photo, granted.filePath(QStringLiteral("lien.dng"))}) QCOMPARE(s.code("doc.open", {{QStringLiteral("path"), path}}), QStringLiteral("path_not_authorized"));
        QCOMPARE(opened(fd), QStringList());
        s.result("doc.open", {{QStringLiteral("path"), granted.filePath(QStringLiteral("permise.dng"))}}); // celle du dossier permis s'ouvre
    }
};

static const UiTestsIn<UiTest432Pilotage> registered;
#include "test_432_pilotage.moc"
#endif
