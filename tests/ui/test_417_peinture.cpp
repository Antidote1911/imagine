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

    // Teinte/Saturation : sept pastilles choisissent la plage, son centre s'écrit au-dessus de Teinte (PhotoCraft #14753)
    void hueRangeSwatches()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Rouge"));
        bool seen = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* range = dlg->findChild<QComboBox*>("range");
            auto* centre = dlg->findChild<QLabel*>("hueCentre");
            auto* disc = dlg->findChild<QToolButton*>("hueColorize");
            std::vector<QToolButton*> swatches;
            for (int i = 0; i < 7; ++i) swatches.push_back(dlg->findChild<QToolButton*>(QStringLiteral("hueRange%1").arg(i)));
            QVERIFY(range && centre && disc && std::ranges::all_of(swatches, [](auto* b) { return b && b->isVisible(); }));
            QVERIFY(!range->isVisible() && !disc->isVisible() && !centre->isVisible() && swatches[0]->isChecked());
            // Moitié gauche et moitié droite de la pastille, puis le point sous elle
            const auto at = [](QToolButton* b, int x, int y) {
                const QPixmap shot = b->grab();
                return shot.toImage().pixelColor(qRound(x * shot.devicePixelRatio()), qRound(y * shot.devicePixelRatio()));
            };
            const auto near = [](const QColor& a, const QColor& b) { return std::abs(a.red() - b.red()) < 6 && std::abs(a.green() - b.green()) < 6 && std::abs(a.blue() - b.blue()) < 6; };
            QVERIFY(near(at(swatches[1], 8, 11), Qt::red) && near(at(swatches[1], 14, 11), Qt::red));
            swatches[5]->click();
            QCOMPARE(range->currentIndex(), 5);
            QVERIFY(swatches[5]->isChecked() && !swatches[0]->isChecked() && centre->isVisible());
            QCOMPARE(centre->text(), QStringLiteral("240°"));
            swatches[1]->click();
            QCOMPARE(centre->text(), QStringLiteral("0°"));
            auto fields = dlg->findChildren<QDoubleSpinBox*>();
            QVERIFY(centre->mapTo(dlg, QPoint()).y() < fields[0]->mapTo(dlg, QPoint()).y());
            const QColor under = at(swatches[1], 11, 24);
            fields[0]->setValue(30);
            QCOMPARE(centre->text(), QStringLiteral("0° / 30°"));
            QVERIFY(near(at(swatches[1], 8, 11), Qt::red) && near(at(swatches[1], 14, 11), QColor(255, 128, 0)));
            QVERIFY(at(swatches[1], 11, 24) != under);
            fields[0]->setValue(-30);
            QCOMPARE(centre->text(), QStringLiteral("0° / 330°"));
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/teinte-pastilles.png"));
            // Redéfinir : une seule pastille, dans sa couleur
            dlg->findChild<QCheckBox*>("colorize")->setChecked(true);
            QVERIFY(disc->isVisible() && !centre->isVisible() && std::ranges::none_of(swatches, [](auto* b) { return b->isVisible(); }));
            fields[0]->setValue(120);
            fields[1]->setValue(100);
            const QColor green = at(disc, 11, 11);
            QVERIFY(green.green() > green.red() + 64 && green.green() > green.blue() + 64);
            dlg->findChild<QCheckBox*>("colorize")->setChecked(false);
            QVERIFY(swatches[0]->isVisible() && swatches[0]->isChecked() && !disc->isVisible());
            seen = true;
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        QVERIFY(seen);
    }

    // Gomme magique en CMJN et Lab 8 bits : la Tolérance se compare sur les couches du document (PhotoCraft #18066, #23972)
    void magicEraserStoredLevels()
    {
        const auto erased = [](img::ColorMode mode, const std::vector<std::array<int, 4>>& patches, int tolerance) {
            const int n = static_cast<int>(patches.size());
            img::Document doc(n, 1);
            doc.color.format = {mode, img::SampleType::U8};
            doc.addLayer("Image");
            img::Layer& layer = doc.layer(0);
            layer.pixels.setColor(std::make_shared<const img::DocumentColor>(doc.color));
            std::vector<float> px;
            for (const auto& p : patches) {
                for (int c = 0; c < doc.color.format.colors(); ++c) px.push_back(static_cast<float>(p[static_cast<size_t>(c)]) / 255);
                px.push_back(1);
            }
            img::writeNative(layer.pixels, doc.color, {0, 0, n, 1}, px.data());
            Session s(std::move(doc), QStringLiteral("Image"));
            s.magicEraser({0, 0}, tolerance, false, false, false, 100, {255, 255, 255, 255});
            QString out;
            for (int x = 0; x < n; ++x) out += s.doc().layer(0).pixels.pixel(x, 0).a < 128 ? QLatin1Char('1') : QLatin1Char('0');
            return out;
        };
        // Encres autour de (100, 80, 60, 40) : une encre seule, 58 est pris et 62 ne l'est pas à 50
        QCOMPARE(erased(img::ColorMode::Cmyk, {{100, 80, 60, 40}, {100, 94, 60, 40}}, 10), QStringLiteral("10"));
        QCOMPARE(erased(img::ColorMode::Cmyk, {{100, 80, 60, 40}, {158, 80, 60, 40}, {162, 80, 60, 40}, {42, 80, 60, 40}, {38, 80, 60, 40}, {100, 138, 60, 40}, {100, 142, 60, 40},
                                               {100, 80, 118, 40}, {100, 80, 122, 40}, {100, 80, 2, 40}}, 50), QStringLiteral("1101010101"));
        // Lab : 10 niveaux de clarté pris à 10, 11 non ; deux couches opposées comptent par leur demi-écart
        QCOMPARE(erased(img::ColorMode::Lab, {{128, 128, 128, 0}, {138, 128, 128, 0}, {139, 128, 128, 0}, {128, 134, 122, 0}, {128, 132, 124, 0}}, 10), QStringLiteral("11001"));
    }
};

static const UiTestsIn<UiTest417Peinture> registered;

#include "test_417_peinture.moc"
