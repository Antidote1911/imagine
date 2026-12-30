#include "common.h"

#include "actionspanel.h"
#include "core/base64.h"
#include "core/pathsymmetry.h"
#include "core/psd/atn.h"
#include "core/psd/descriptor.h"
#include "core/shapes.h"

class UiTest458ObjetsA : public UiTests {
    Q_OBJECT
    using Descriptor = img::psd::Descriptor;
    using Value = img::psd::Value;

    static std::optional<img::ActionStep> through(const img::ActionStep& step)
    {
        img::atn::Report report, back;
        const auto bytes = img::atn::write({{"Ensemble", {{.name = "Script", .steps = {step}}}}}, report);
        if (!report.own.empty()) return {};
        const auto sets = img::atn::read(bytes, back);
        if (sets.size() != 1 || sets[0].actions.size() != 1 || sets[0].actions[0].steps.size() != 1) return {};
        return sets[0].actions[0].steps[0];
    }
    // La ligne cochée du menu de symétrie de l'outil courant ; vide s'il n'y en a pas exactement une
    static QString ticked(MainWindow& w)
    {
        QStringList on;
        w.findChild<OptionsBar*>()->refresh();
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("symmetry")))
            if (b->isVisible())
                for (QAction* a : b->menu()->actions())
                    if (a->isChecked()) on << a->text();
        return on.size() == 1 ? on[0] : QString();
    }

private slots:
    // Un essai qui change une préférence la rend au suivant : Preferences::save() seul n'écrit rien d'une copie intacte
    void preferencesAreRestored458()
    {
        const Preferences initial = Preferences::load();
        Preferences changed = initial;
        changed.largeTabs = !changed.largeTabs;
        changed.typeUnit = changed.typeUnit == 1 ? 2 : 1;
        changed.save();
        QCOMPARE(Preferences::load(), changed);
        restorePreferences(initial);
        QCOMPARE(Preferences::load(), initial);
    }

    // Dispersion d'une action : Juxtaposer et Boucler se jouent et se réécrivent aussi
    void displaceStepForms458()
    {
        QTemporaryDir dir;
        // Une carte moitié blanche, moitié neutre : étirée ou juxtaposée, elle ne décale pas les mêmes colonnes
        QImage map(20, 20, QImage::Format_RGB32);
        map.fill(qRgb(128, 128, 128));
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 10; ++x) map.setPixel(x, y, qRgb(255, 255, 255));
        const QString path = dir.filePath(QStringLiteral("carte.png"));
        QVERIFY(map.save(path));
        MainWindow w;
        w.show();
        auto* panel = w.findChild<ActionsPanel*>();
        QMap<QString, QImage> results;
        for (const char* fit : {"StrF", "Tile"})
            for (const char* edges : {"RptE", "WrpA"}) {
                Descriptor d;
                d.with("HrzS", Value::integer(-10)).with("VrtS", Value::integer(0)).with("DspM", Value::enumeration("DspM", fit)).with("UndA", Value::enumeration("UndA", edges));
                d.with("DspF", file(path));
                const auto step = event("displace", d);
                QCOMPARE(QString::fromStdString(step.command), QStringLiteral("filter.distort.displace"));
                const auto back = through({.command = step.command, .values = step.values});
                QVERIFY(back);
                QCOMPARE(back->values, step.values);
                Session* s = w.newDocument(40, 20, true)->session();
                s->doc().activeLayer()->pixels.fillRect({0, 0, 12, 20}, {255, 0, 0, 255}); // le bord n'est pas celui de la carte étirée
                s->doc().activeLayer()->pixels.fillRect({12, 0, 28, 20}, {0, 0, 255, 255});
                const auto start = s->render();
                QVERIFY(panel->playSteps({step}));
                results[QLatin1String(fit) + QLatin1String(edges)] = s->render();
                QVERIFY(s->render() != start);
                s->setUnsaved(false);
            }
        const QStringList forms = results.keys();
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < i; ++j) QVERIFY2(results[forms[i]] != results[forms[j]], qPrintable(forms[i] + forms[j]));
        // Répéter garde la couleur de chaque bord, Boucler amène celle du bord opposé
        const auto ends = [&](const char* form) { return std::pair{qRed(results[QLatin1String(form)].pixel(0, 10)), qRed(results[QLatin1String(form)].pixel(39, 10))}; };
        QCOMPARE(ends("StrFRptE"), (std::pair{255, 0}));
        QVERIFY(ends("StrFWrpA") != (std::pair{255, 0}));
    }

    // Camera Raw et Point de fuite rouvrent à la taille laissée ; la première fois, à leur taille d'origine
    void workWindowsKeepTheirSize458()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, true)->session();
        for (const auto& [id, key] : {std::pair{"filter.cameraRaw", "cameraRaw/geometry"}, std::pair{"filter.vanishingPoint", "vanishingPoint/geometry"}}) {
            QSettings().remove(QLatin1String(key));
            QList<QSize> sizes;
            for (int i = 0; i < 2; ++i) {
                QTimer::singleShot(200, &w, [&] {
                    QWidget* d = QApplication::activeModalWidget();
                    if (!d) return;
                    sizes << d->size();
                    d->resize(d->width(), d->height() - 40);
                    static_cast<QDialog*>(d)->reject();
                });
                w.command(QLatin1String(id))->trigger();
            }
            QCOMPARE(sizes.size(), 2);
            QCOMPARE(sizes[1].height(), sizes[0].height() - 40); // la largeur, elle, est bornée par le petit écran des essais
            QSettings().remove(QLatin1String(key));
        }
        s->setUnsaved(false);
    }

    // Symétrie : le menu coche aussi le type courbe en vigueur, et le .imagine le garde ; celle d'un calque s'y garde de même
    void symmetryTypeIsKept458()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(200, 200, true)->session();
        w.setTool(Tool::Brush);
        QCOMPARE(ticked(w), QString());
        QTemporaryDir dir;
        const auto reopened = [&](const QString& name) {
            const QString path = dir.filePath(name);
            return w.writeSessionFile(s, path, true) && w.openFile(path) ? w.currentSession() : nullptr;
        };
        const QStringList names{QStringLiteral("Ondulation"), QStringLiteral("Cercle"), QStringLiteral("Spirale"), QStringLiteral("Lignes parallèles")};
        for (int i = 0; i < names.size(); ++i) {
            w.chooseSymmetry(recorder::Op::SymmetryCurves + i, -1, false);
            QCOMPARE(ticked(w), names[i]);
        }
        Session* back = reopened(QStringLiteral("courbe.imagine"));
        QVERIFY(back && back != s);
        QVERIFY(back->doc().paths == s->doc().paths);
        QCOMPARE(ticked(w), names.last());
        back->setUnsaved(false);
        w.documentArea()->tabs()->setCurrentIndex(0);
        QCOMPARE(w.currentSession(), s);
        w.chooseSymmetry(static_cast<int>(img::SymmetryMode::Vertical), 1, false);
        QCOMPARE(ticked(w), QStringLiteral("Vertical"));

        // D'après le tracé d'un calque de forme ; aucune ligne du menu n'est la sienne
        s->newShapeLayer(img::rectShape(40, 40, 60, 60), {90, 90, 90, 255}, QStringLiteral("Rectangle"), std::nullopt);
        QVERIFY(s->makeSymmetryPath(Session::kLayerPath));
        QCOMPARE(ticked(w), QString());
        back = reopened(QStringLiteral("calque.imagine"));
        QVERIFY(back && back != s && back->symmetry());
        QCOMPARE(back->symmetry()->layer, back->doc().activeLayer()->uid);
        QVERIFY(back->symmetry()->axis == s->symmetry()->axis);
        QVERIFY(back->disableSymmetry());
        back->setUnsaved(false);
        s->setUnsaved(false);
    }

private:
    static Value file(const QString& path)
    {
        Value v;
        v.type = Value::Type::Path;
        v.raw.assign({'t', 'x', 't', 'u'});
        const auto count = static_cast<uint32_t>(path.size() + 1);
        for (const uint32_t n : {12 + 2 * count, count})
            for (int k = 0; k < 4; ++k) v.raw.push_back(static_cast<uint8_t>(n >> 8 * k));
        for (const QChar c : path + QChar(0)) v.raw.push_back(static_cast<uint8_t>(c.unicode())), v.raw.push_back(static_cast<uint8_t>(c.unicode() >> 8));
        return v;
    }
    // L'étape que donne un évènement de Photoshop, nommé
    static img::ActionStep event(const char* name, const Descriptor& d)
    {
        img::psd::Writer raw;
        for (const int b : {0, 1, 0, 0}) raw.u8(uint8_t(b));
        raw.tag("TEXT");
        for (int i = 0; i < 2; ++i) {
            raw.u32(uint32_t(std::strlen(name)));
            raw.tag(name);
        }
        raw.i32(-1);
        img::psd::writeDescriptor(raw, d);
        img::ActionStep kept{.command = img::kActionPhotoshopStep};
        kept.photoshop = img::base64Encode(raw.out);
        return through(kept).value_or(img::ActionStep{});
    }
};

static const UiTestsIn<UiTest458ObjetsA> registered;
#include "test_458_objetsa.moc"
