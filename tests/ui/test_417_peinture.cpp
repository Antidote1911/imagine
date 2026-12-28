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

    // Doigt sous 100 % : le transport mesuré ne vaut que pour une pointe ronde simple et toutes les couches (PhotoCraft #12956)
    void smudgeDecayOnlyWhereMeasured()
    {
        const auto smear = [](const std::function<void(img::BrushSettings&, img::RetouchSettings&)>& change) {
            img::Document doc(120, 60);
            doc.addLayer("Image");
            doc.layer(0).pixels.fillRect({0, 0, 50, 60}, {220, 40, 20, 255});
            doc.layer(0).pixels.fillRect({50, 0, 70, 60}, {20, 60, 210, 255});
            img::BrushSettings b;
            b.size = 20;
            b.pressureSize = false;
            img::RetouchSettings r{.kind = img::RetouchKind::Smudge, .strength = 0.6f};
            change(b, r);
            img::RetouchStroke s(doc.layer(0), b, r, {0, 0, 120, 60});
            s.begin(40, 30, 1);
            s.lineTo(90, 30, 1);
            std::vector<img::Rgba8> out;
            for (int x = 0; x < 120; ++x) out.push_back(doc.layer(0).pixels.pixel(x, 30));
            return out;
        };
        const auto plain = smear([](auto&, auto&) {});
        QVERIFY(plain == smear([](auto&, auto&) {}));
        QVERIFY(plain != smear([](auto&, auto& r) { r.someChannels = true; }));
        const auto old = smear([](auto&, auto& r) { r.someChannels = true; });
        QVERIFY(old == smear([](auto& b, auto&) { b.wetEdges = true; }));
        QVERIFY(old == smear([](auto& b, auto&) { b.buildUp = true; }));
        QVERIFY(plain != smear([](auto& b, auto&) { b.noise = true; }));
        QVERIFY(plain != smear([](auto& b, auto&) { b.aliased = true; }));
        QVERIFY(plain != smear([](auto& b, auto&) { b.pressureOpacity = true; }));
    }

    // Le nom d'une forme définie s'arrête à 240 unités UTF-16 (PhotoCraft #18231)
    void brushNameLimit()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({10, 10, 10, 10}, {0, 0, 0, 255});
        int length = 0;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (auto* edit = dlg->findChild<QLineEdit*>()) {
                edit->clear();
                QTest::keyClicks(edit, QString(300, QLatin1Char('a')));
                length = int(edit->text().size());
            }
            dlg->reject();
        });
        w.command(QStringLiteral("edit.defineBrushPreset"))->trigger();
        QCOMPARE(length, 240);
    }
};

static const UiTestsIn<UiTest417Peinture> registered;

#include "test_417_peinture.moc"
