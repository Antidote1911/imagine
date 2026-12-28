#include "common.h"

#include "actionspanel.h"
#include "core/gradientpresets.h"
#include "core/nativepixels.h"
#include "gradientpicker.h"
#include "mainwindow_p.h"

class UiTest417Peinture : public UiTests {
    Q_OBJECT

    static QStringList names(const Session& s)
    {
        QStringList out;
        for (const img::AlphaChannel& c : s.doc().channels) out << QString::fromStdString(c.name);
        return out;
    }
    static int row(const Session& s, const char* name) { return img::alphaBase(s.doc()) + int(names(s).indexOf(QLatin1String(name))); }
    static std::unique_ptr<Session> alpha()
    {
        img::Document doc(20, 20);
        doc.addLayer("Image");
        doc.layer(0).pixels.fillRect({0, 0, 20, 20}, {200, 100, 50, 255});
        auto s = std::make_unique<Session>(std::move(doc), QStringLiteral("Image"));
        s->newChannel(QString());
        s->selectChannel(-1, false);
        return s;
    }

private slots:
    // Dispersion : une carte lue d'un fichier doit être en 8 bits par couche (PhotoCraft #29512)
    void displaceMapDepth()
    {
        QTemporaryDir dir;
        const auto file = [&](QImage::Format format, const char* name) {
            QImage im(32, 32, format);
            im.fill(Qt::white);
            const QString path = dir.filePath(QLatin1String(name));
            return im.save(path) ? path : QString();
        };
        const QString deep = file(QImage::Format_RGBA64, "seize.png"), eight = file(QImage::Format_ARGB32, "huit.png");
        QVERIFY(!deep.isEmpty() && !eight.isEmpty());
        MainWindow w;
        w.show();
        Session* s = w.newDocument(32, 32, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 16, 32}, {200, 100, 50, 255});
        s->commit(QStringLiteral("Pixels"));
        const int steps = s->history().count();
        QString said;
        QTimer::singleShot(0, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) said = box->text(), box->accept();
        });
        QVERIFY(!w.displaceWith(deep));
        QVERIFY2(said.contains(QStringLiteral("8 bits par couche")), qPrintable(said));
        QCOMPARE(s->history().count(), steps);
        bool dispersion = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dispersion = !qobject_cast<QMessageBox*>(dlg);
            dlg->reject();
        });
        w.displaceWith(eight);
        QVERIFY(dispersion);
    }

    // Remplir un masque à 50 % : la moitié exacte descend (PhotoCraft #17486)
    void maskFillHalfRoundsDown()
    {
        const auto s = alpha();
        s->selectChannel(row(*s, qPrintable(names(*s)[0])), false);
        QVERIFY(s->fill(img::Rgba8{255, 255, 255, 255}, {}, QStringLiteral("Remplir")));
        img::FillOptions half;
        half.opacity = 0.5f;
        QVERIFY(s->fill(img::Rgba8{0, 0, 0, 255}, half, QStringLiteral("Remplir")));
        float dose = 0;
        img::readMaskRow(s->doc().channels[0].plane, 5, 5, 1, &dose);
        QCOMPARE(qRound(dose * 255), 127);
    }
};

static const UiTestsIn<UiTest417Peinture> registered;

#include "test_417_peinture.moc"
