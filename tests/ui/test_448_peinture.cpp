#include "common.h"

#include "mainwindow_p.h"

#include "adjustdialogs.h"
#include "colordialogs.h"
#include "colorpicker.h"
#include "core/colormanage.h"
#include "core/smartadjustment.h"

// Règles reprises de PhotoCraft : Annuler et Rétablir dans les réglages
class UiTest448Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width = 200, int height = 150)
    {
        w.resize(1500, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1., QRectF(c->rect()).center());
        return c;
    }

    // Lance la commande et fait agir body sur sa boîte, une fois les valeurs d'ouverture posées ; faux si elle n'est pas venue
    static bool withDialog(MainWindow& w, const char* id, const std::function<void(AdjustDialog*)>& body)
    {
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (!stepsKept(dlg)) return dlg->reject();
            body(dlg);
            seen = true;
            if (dlg->isVisible()) dlg->reject();
        });
        w.command(QLatin1String(id))->trigger();
        return seen;
    }

    static QDoubleSpinBox* number(QDialog* dlg, const char* label)
    {
        for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
            if (f->accessibleName() == QString::fromUtf8(label)) return f;
        return nullptr;
    }
    template <class T> static T* named(QDialog* dlg, const char* name) { return dlg->findChild<T*>(QLatin1String(name)); }

    static ColorSwatch* swatchOf(QWidget* in)
    {
        for (auto* b : in->findChildren<QPushButton*>())
            if (auto* s = dynamic_cast<ColorSwatch*>(b)) return s;
        return nullptr;
    }
    // Ouvre le sélecteur de cette pastille, y montre la couleur, appelle during, puis valide ou annule
    static bool pick(QAbstractButton* swatch, const QColor& c, bool ok, const std::function<void()>& during)
    {
        bool seen = false;
        QTimer::singleShot(0, swatch, [&] {
            auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            seen = true;
            dlg->setColor(c);
            during();
            ok ? dlg->accept() : dlg->reject();
        });
        swatch->click();
        return seen;
    }

    // Plusieurs tours de la boucle : un calcul d'aperçu peut remplir le premier
    static void rest()
    {
        for (int i = 0; i < 6; ++i) QTest::qWait(5);
    }
    static void key(QWidget* w, bool back)
    {
        QTest::keyClick(w, Qt::Key_Z, back ? Qt::KeyboardModifiers(Qt::ControlModifier) : Qt::ControlModifier | Qt::ShiftModifier);
    }

private slots:
    // Ctrl+Z et Maj+Ctrl+Z dans les réglages dont une partie vit hors des champs : les autres couches, plages de teintes, tons,
    // couleurs et le tracé (PhotoCraft #4697)
    void undoAdjustmentState448()
    {
        using Edit = std::function<void(AdjustDialog*)>;
        const auto row = [](const char* list, int at) { return [=](AdjustDialog* d) { named<QComboBox>(d, list)->setCurrentIndex(at); }; };
        const auto value = [](const char* label, double v) { return [=](AdjustDialog* d) { number(d, label)->setValue(v); }; };
        const auto toggle = [](const char* name) { return [=](AdjustDialog* d) { named<QAbstractButton>(d, name)->click(); }; };
        const auto level = [](int at, int v) { return [=](AdjustDialog* d) { d->findChildren<QSpinBox*>()[at]->setValue(v); }; };
        const auto both = [](Edit a, Edit b) { return [=](AdjustDialog* d) { a(d), b(d); }; };
        const auto color = [](QRgb c) { return [=](AdjustDialog* d) { swatchOf(d)->setColor(QColor(c)); }; };
        const auto tone = [](const char* text) {
            return [=](AdjustDialog* d) {
                for (auto* r : d->findChildren<QRadioButton*>())
                    if (r->text() == QString::fromUtf8(text)) r->click();
            };
        };
        const auto drag = [](AdjustDialog* d) {
            auto* curve = named<QWidget>(d, "curve");
            QTest::mouseClick(curve, Qt::LeftButton, {}, {curve->width() / 2, curve->height() / 4});
        };
        const std::vector<std::pair<const char*, std::vector<Edit>>> cases{
            {"image.adjustments.levels", {level(0, 20), both(row("channel", 1), level(0, 40)), both(row("channel", 3), level(1, 200)), toggle("levelsAuto")}},
            {"image.adjustments.curves", {drag, both(row("channel", 2), drag), toggle("curvePencilMode"), toggle("curvesAuto")}},
            {"image.adjustments.hueSaturation", {value("Teinte :", 30), both(row("range", 1), value("Saturation :", 40)), both(row("range", 4), value("Teinte :", -20)),
                                                 toggle("colorize"), row("huePreset", 2)}},
            {"image.adjustments.colorBalance", {level(0, 20), both(tone("Tons foncés"), level(1, -30)), both(tone("Tons clairs"), level(2, 40)), toggle("colorBalanceLuminosity")}},
            {"image.adjustments.blackWhite", {value("Rouges :", 90), toggle("tint"), color(0xff3060c0), row("bwPreset", 3)}},
            {"image.adjustments.channelMixer", {value("Vert :", 50), both(row("output", 2), value("Rouge :", -30)), toggle("monochrome"), value("Bleu :", 25)}},
            {"image.adjustments.photoFilter", {row("filter", 3), value("Densité :", 60), both(tone("Couleur :"), color(0xff204060)), color(0xffe01020), toggle("photoFilterLuminosity")}},
            {"image.adjustments.selectiveColor", {value("Cyan :", 30), both(row("colors", 4), value("Noir :", -50)), toggle("absolute"), both(row("colors", 8), value("Jaune :", 10))}},
            {"image.adjustments.gradientMap", {toggle("reverse"), toggle("dither"), row("gradientMethod", 1)}},
        };
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({20, 20, 60, 60}, {200, 90, 40, 255});
        s->doc().layer(0).pixels.fillRect({90, 20, 60, 60}, {60, 90, 140, 255});
        s->commit(QStringLiteral("Pinceau"));
        const int state = s->history().index();
        for (const auto& [id, edits] : cases) {
            if (!w.command(QLatin1String(id))) qWarning() << "commande absente" << id;
            const bool seen = withDialog(w, id, [&, id = id](AdjustDialog* dlg) {
                const auto now = [dlg] { return img::smartAdjustmentValue(*dlg->adjustment()); };
                const auto shown = [dlg] {
                    QStringList out;
                    for (auto* f : dlg->findChildren<QAbstractSpinBox*>()) out << f->text();
                    for (auto* f : dlg->findChildren<QComboBox*>(QRegularExpression(QStringLiteral("Preset$")))) out << f->currentText();
                    return out;
                };
                std::vector<std::string> states{now()};
                std::vector<QStringList> fields{shown()};
                for (const Edit& edit : edits) {
                    edit(dlg);
                    rest();
                    QVERIFY2(now() != states.back(), qPrintable(QStringLiteral("%1 : réglage %2 sans effet").arg(QLatin1String(id)).arg(states.size())));
                    states.push_back(now());
                    fields.push_back(shown());
                }
                const auto at = [&](size_t i) { return QStringLiteral("%1 : pas %2").arg(QLatin1String(id)).arg(i); };
                for (size_t i = states.size() - 1; i-- > 0;) {
                    key(dlg, true);
                    rest();
                    QVERIFY2(now() == states[i], qPrintable(at(i)));
                }
                QCOMPARE(shown(), fields[0]);
                key(dlg, true); // plus rien à défaire
                QVERIFY2(now() == states[0], qPrintable(at(0)));
                for (size_t i = 1; i < states.size(); ++i) {
                    key(dlg, false);
                    rest();
                    QVERIFY2(now() == states[i], qPrintable(at(i)));
                }
                QCOMPARE(shown(), fields.back());
            });
            QVERIFY2(seen, id);
        }
        QCOMPARE(s->history().index(), state);
        s->setUnsaved(false);
    }

    // La Galerie de filtres a son propre historique : celui des boîtes de réglage ne s'y ajoute pas
    void galleryKeepsItsOwnSteps448()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 60, 40);
        QVERIFY(c);
        c->session()->doc().layer(0).pixels.fillRect({5, 5, 30, 20}, {240, 20, 20, 255});
        QVERIFY(withDialog(w, "filter.filterGallery", [](AdjustDialog* dlg) { QVERIFY(!named<QObject>(dlg, "dialogSteps")); }));
        QVERIFY(withDialog(w, "image.adjustments.levels", [](AdjustDialog* dlg) { QVERIFY(named<QObject>(dlg, "dialogSteps")); }));
        c->session()->setUnsaved(false);
    }

    // La couleur du sélecteur ouvert se voit dans le réglage ; Annuler le rend exact, sans état d'historique (PhotoCraft #8725)
    void swatchTrials448()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({20, 20, 60, 60}, {200, 90, 40, 255});
        s->commit(QStringLiteral("Pinceau"));
        QVERIFY(withDialog(w, "image.adjustments.blackWhite", [](AdjustDialog* dlg) {
            named<QAbstractButton>(dlg, "tint")->click();
            const auto now = [dlg] { return img::smartAdjustmentValue(*dlg->adjustment()); };
            const std::string before = now();
            QVERIFY(pick(swatchOf(dlg), Qt::blue, false, [&] { QCOMPARE(dlg->adjustment()->tintColor[2], 1.f); }));
            QVERIFY(now() == before);
            QVERIFY(pick(swatchOf(dlg), Qt::blue, true, [] {}));
            QCOMPARE(dlg->adjustment()->tintColor[2], 1.f);
        }));
        // Propriétés d'un calque Filtre photo : rien n'entre dans l'historique tant que le sélecteur est ouvert
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::PhotoFilter}, QStringLiteral("Filtre"), QStringLiteral("Filtre photo"));
        QTest::qWait(50);
        ColorSwatch* swatch = nullptr;
        QTRY_VERIFY((swatch = swatchOf(w.panel(QStringLiteral("properties")))));
        for (auto* r : w.panel(QStringLiteral("properties"))->findChildren<QRadioButton*>())
            if (r->text() == QStringLiteral("Couleur :")) r->click();
        QTest::qWait(600);
        const int states = s->history().count();
        const auto color = [&] { return s->doc().activeLayer()->adjustment->filterColor; };
        const auto start = color();
        const auto wait = [&] {
            QTest::qWait(600);
            QCOMPARE(color()[2], 1.f);
            QCOMPARE(s->history().count(), states);
        };
        QVERIFY(pick(swatch, Qt::blue, false, wait));
        QTest::qWait(600);
        QVERIFY(color() == start);
        QCOMPARE(s->history().count(), states);
        s->setUnsaved(false);
    }

    // Une boîte de réglage déplacée se rouvre au même endroit, et chacune a le sien (PhotoCraft #1822)
    void movedDialogReopensInPlace448()
    {
        QSettings().remove(QStringLiteral("dialogPlaces"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogPlaces")); });
        MainWindow w;
        QVERIFY(open(w));
        const auto opened = [&](const char* id, const std::function<void(AdjustDialog*)>& body = {}) {
            QPoint at;
            withDialog(w, id, [&](AdjustDialog* dlg) {
                QTest::qWait(300);
                at = dlg->pos();
                if (body) body(dlg);
            });
            return at;
        };
        const QPoint usual = opened("image.adjustments.hueSaturation"), other = opened("image.adjustments.levels");
        QCOMPARE(opened("image.adjustments.hueSaturation"), usual);
        const QPoint moved = usual + QPoint(-60, 40);
        opened("image.adjustments.hueSaturation", [&](AdjustDialog* dlg) { dlg->move(moved); });
        QCOMPARE(opened("image.adjustments.hueSaturation"), moved);
        QCOMPARE(opened("image.adjustments.levels"), other);
        currentClean(w);
    }

    // Pied du panneau Calques : le clic droit ouvre aussi les menus fx et Nouveau calque de réglage (PhotoCraft #1680)
    void footerMenusByRightClick448()
    {
        MainWindow w;
        QVERIFY(open(w));
        int seen = 0;
        for (auto* b : w.panel(QStringLiteral("layers"))->findChildren<QToolButton*>()) {
            if (b->contextMenuPolicy() != Qt::CustomContextMenu || !b->menu()) continue;
            QVERIFY2(b->menu()->actions().size() >= 12, qPrintable(b->objectName())); // le menu fx n'avait qu'un filet
            bool shown = false;
            QTimer look;
            connect(&look, &QTimer::timeout, b, [&, b] {
                if (!b->menu()->isVisible()) return;
                shown = true;
                b->menu()->close();
            });
            look.start(20);
            emit b->customContextMenuRequested({4, 4});
            QTRY_VERIFY(shown);
            ++seen;
        }
        QCOMPARE(seen, 2);
        currentClean(w);
    }

    // Le sélecteur ouvert depuis une boîte prélève aussi sur l'image, sauf là où la boîte la couvre (PhotoCraft #21906)
    void everyPickerSamplesTheImage448()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 400, 300);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 400, 300}, {10, 200, 30, 255});
        s->commit(QStringLiteral("Pinceau"));
        const auto global = [&](QPointF p) { return c->mapToGlobal(c->fromDoc(p).toPoint()); };
        int tried = 0;
        QVERIFY(withDialog(w, "image.adjustments.photoFilter", [&](AdjustDialog* dlg) {
            // La boîte couvre le bas de l'image, et le sélecteur s'ouvre à côté
            dlg->move(global({5, 150}));
            QVERIFY(pick(swatchOf(dlg), Qt::blue, false, [&] {
                auto* d = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                d->move(w.mapToGlobal(QPoint(5, 5)));
                auto* over = d->findChild<QWidget*>(QStringLiteral("canvasPick"));
                QVERIFY(over);
                QTRY_VERIFY(over->isVisible());
                const QPoint shown = over->mapFromGlobal(global({380.5, 20.5})), hidden = over->mapFromGlobal(dlg->mapToGlobal(QPoint(30, 30)));
                if (!over->mask().isEmpty()) {
                    QTRY_VERIFY(!over->mask().contains(hidden));
                    QVERIFY(over->mask().contains(shown));
                }
                QTest::mouseClick(over, Qt::LeftButton, {}, shown);
                QCOMPARE(d->color().name(), s->pickColor({380, 20}, 1)->name());
                ++tried;
            }));
        }));
        QCOMPARE(tried, 1);
        s->setUnsaved(false);
    }

    // « Mémoriser ce choix » : la réponse devient la règle du mode, et la question ne revient plus (PhotoCraft #5208)
    void rememberProfileChoice448()
    {
        const img::ColorSettings was = img::colorSettings();
        const auto back = qScopeGuard([&] {
            img::colorSettings() = was;
            colorui::saveSettings();
        });
        img::colorSettings() = {};
        MainWindow w;
        img::Document doc;
        const auto ask = [&](const char* choice, bool remember) { // faux si rien n'a été demandé
            doc = img::Document(8, 8);
            doc.color.setProfile(img::IccProfile::builtin("adobe-rgb-compat"));
            bool asked = false;
            QTimer::singleShot(0, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                asked = true;
                d->findChild<QRadioButton*>(QLatin1String(choice))->setChecked(true);
                d->findChild<QCheckBox*>(QStringLiteral("openRemember"))->setChecked(remember);
                d->accept();
            });
            const bool opened = colorui::askOpenProfile(&w, QStringLiteral("a.png"), doc);
            QCoreApplication::processEvents();
            return opened && asked;
        };
        const QByteArray convert = QByteArrayLiteral("open") + QByteArray::number(int(img::OpenAction::Convert));
        QVERIFY(ask(convert, false));
        QVERIFY(img::colorSettings().askMismatch && img::colorSettings().policyRgb == img::ColorPolicy::Preserve);
        QVERIFY(ask(convert, true));
        QVERIFY(!img::colorSettings().askMismatch && img::colorSettings().policyRgb == img::ColorPolicy::Convert);
        QVERIFY(img::colorSettings().policyCmyk == img::ColorPolicy::Preserve);
        QVERIFY(!QSettings().value(QStringLiteral("color/askMismatch"), true).toBool());
        QVERIFY(!ask(convert, false));
        QVERIFY(img::sameColors(img::documentProfile(doc.color), img::workingProfile(img::ColorMode::Rgb)));
    }

private:
    static void currentClean(MainWindow& w)
    {
        for (auto* c : w.findChildren<CanvasWidget*>()) c->session()->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest448Peinture> registered;
#include "test_448_peinture.moc"
