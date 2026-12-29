#include "common.h"

#include "actionspanel.h"
#include "artboardexport.h"
#include "core/artboard.h"
#include "exportdialog.h"
#include "imageio.h"
#include "layercompspanel.h"
#include "core/layercomps.h"
#include "newdocdialog.h"
#include "preferences.h"
#include "psdfiles.h"

#include <QInputDialog>
#include <zlib.h>

// Nouveau document, ouverture des images animées, coupées et OpenEXR, préréglages d'Exporter sous, plans de travail, lignes glissées
// du panneau Actions, tracés vers Illustrator : quatorzième passage
class UiTest421Fichiers : public UiTests {
    Q_OBJECT

    // Ouvre la commande id et agit dans sa boîte ; act la ferme, sinon elle est annulée
    static void open(MainWindow& w, const char* id, const std::function<void(QDialog*)>& act)
    {
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            act(dlg);
            seen = true;
        });
        w.command(QLatin1String(id))->trigger();
        QVERIFY(seen);
    }
    static QComboBox* combo(QDialog* dlg, const char* name) { return dlg->findChild<QComboBox*>(QLatin1String(name)); }
    static QStringList texts(const QComboBox* box) // « — » : un filet
    {
        QStringList out;
        for (int i = 0; i < box->count(); ++i) out << (box->itemData(i, Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator") ? QStringLiteral("—") : box->itemText(i));
        return out;
    }
    static void capture(QWidget* d, const char* name)
    {
        QApplication::processEvents();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QLatin1Char('/') + QLatin1String(name));
    }

    static QString put(const QTemporaryDir& dir, const char* name, const QByteArray& bytes)
    {
        const QString path = dir.filePath(QLatin1String(name));
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() ? path : QString();
    }
    static std::optional<NewDocumentSpec> newDocument(const std::function<void(QDialog*, QTabBar*, QListWidget*)>& act)
    {
        QTimer::singleShot(0, qApp, [act] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([d] {
                if (d->isVisible()) d->reject();
            });
            act(d, d->findChild<QTabBar*>(QStringLiteral("newDocCategories")), d->findChild<QListWidget*>(QStringLiteral("newDocPresets")));
        });
        return askNewDocument(nullptr, QStringLiteral("Essai"), Qt::white, std::nullopt);
    }

private slots:
    // L'onglet Récents : sans document récent, la seule taille par défaut ; sinon les récents, même pareils (PhotoCraft #14038)
    void newDocumentRecents()
    {
        QSettings().remove(QStringLiteral("new"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("new")); });
        const auto create = [](int count) {
            return newDocument([count](QDialog* d, QTabBar*, QListWidget* list) {
                QCOMPARE(list->count(), count);
                d->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->setValue(640);
                d->findChild<QDoubleSpinBox*>(QStringLiteral("newDocHeight"))->setValue(480);
                d->accept();
            });
        };
        QVERIFY(create(1));
        QVERIFY(create(1));
        newDocument([](QDialog*, QTabBar*, QListWidget* list) {
            QCOMPARE(list->count(), 2);
            QVERIFY(list->item(0)->text().contains(QStringLiteral("640")) && list->item(1)->text().contains(QStringLiteral("640")));
        });
    }

    // Une orientation choisie tourne les formats fournis, pas les carrés (PhotoCraft #4668)
    void newDocumentOrientation()
    {
        QSettings().remove(QStringLiteral("new"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("new")); });
        const auto spec = newDocument([](QDialog* d, QTabBar* tabs, QListWidget* list) {
            tabs->setCurrentIndex(3); // Impression
            const auto a4 = [list] {
                for (int i = 0; i < list->count(); ++i)
                    if (list->item(i)->text().startsWith(QLatin1String("A4\n"))) return i;
                return -1;
            };
            QVERIFY(a4() >= 0);
            const QString before = list->item(a4())->text();
            // 1920 × 1080 est déjà un paysage : le bouton ne tourne que les formats
            d->findChild<QToolButton*>(QStringLiteral("newDocLandscape"))->click();
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->value(), 1920.);
            QVERIFY(list->item(a4())->text() != before);
            list->setCurrentRow(a4());
            capture(d, "421-orientation.png");
            d->accept();
        });
        QVERIFY(spec);
        QCOMPARE(QSize(spec->width, spec->height), QSize(3508, 2480));
        newDocument([](QDialog* d, QTabBar* tabs, QListWidget* list) {
            tabs->setCurrentIndex(6);
            QStringList was;
            for (int i = 0; i < list->count(); ++i) was << list->item(i)->text();
            d->findChild<QToolButton*>(QStringLiteral("newDocPortrait"))->click();
            for (int i = 0; i < list->count(); ++i) {
                list->setCurrentRow(i);
                const double w = d->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->value(), h = d->findChild<QDoubleSpinBox*>(QStringLiteral("newDocHeight"))->value();
                QVERIFY(h >= w);
                if (w == h) QCOMPARE(list->item(i)->text(), was[i]);
            }
        });
    }

    // Une animation dit combien d'images elle a, un JPEG coupé qu'il lui en manque (PhotoCraft #518, #523)
    void importWarnings()
    {
        QTemporaryDir dir;
        const auto read = [](const QString& path, QString* why = nullptr) {
            img::Document doc(1, 1);
            QString error;
            QStringList notes;
            const bool ok = imageio::read(path, {}, doc, error, nullptr, &notes);
            if (why) *why = error;
            return ok ? notes : QStringList{QStringLiteral("refus")};
        };
        const QByteArray head = QByteArray::fromHex("47494638396101000100800000ff000000ff00"), frame = QByteArray::fromHex("2c000000000100010000020244010000").chopped(1);
        QCOMPARE(read(put(dir, "un.gif", head + frame + ';')), QStringList());
        const QString three = MainWindow::tr("Seule la première des %1 images de l'animation a été importée.").arg(3);
        QCOMPARE(read(put(dir, "trois.gif", head + frame + frame + frame + ';')), QStringList{three});

        QImage image(64, 64, QImage::Format_RGB32);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) image.setPixel(x, y, qRgb(x * 4, y * 4, (x * 37 + y * 91) % 256));
        const auto encoded = [&](const char* format) {
            QBuffer b;
            b.open(QIODevice::WriteOnly);
            image.save(&b, format);
            return b.data();
        };
        // acTL : deux images dans l'animation, plus l'image par défaut, qu'aucun fcTL ne précède
        const QByteArray png = encoded("PNG"), control = QByteArray::fromHex("000000086163544c0000000200000000");
        const quint32 crc = qToBigEndian(quint32(crc32(0, reinterpret_cast<const Bytef*>(control.constData()) + 4, 12)));
        QCOMPARE(read(put(dir, "fixe.png", png)), QStringList());
        QCOMPARE(read(put(dir, "anime.png", QByteArray(png).insert(33, control + QByteArray(reinterpret_cast<const char*>(&crc), 4)))), QStringList{three});

        const QByteArray jpeg = encoded("JPG");
        QCOMPARE(read(put(dir, "entier.jpg", jpeg + "suite")), QStringList());
        const QStringList cut = read(put(dir, "coupe.jpg", jpeg.first(jpeg.size() * 2 / 3)));
        QVERIFY2(cut.size() == 1 && cut[0].contains(QStringLiteral("JPEG")), qPrintable(cut.join(QLatin1Char('|'))));
        QString why;
        QCOMPARE(read(put(dir, "vide.jpg", jpeg.first(40)), &why), QStringList{QStringLiteral("refus")});
        QCOMPARE(why, MainWindow::tr("Le fichier s'arrête avant les données de l'image."));
    }

    // Un OpenEXR sans espace colorimétrique : sRVB linéaire, ou ACEScg avec la préférence (PhotoCraft #4908)
    void exrAsAcesCg()
    {
        const QString key = QStringLiteral("prefs/exrAcesCg");
        QSettings().remove(key);
        const auto clean = qScopeGuard([key] { QSettings().remove(key); });
        QTemporaryDir dir;
        QImage image(4, 4, QImage::Format_RGB32);
        image.fill(qRgb(180, 90, 30));
        const img::Document source = Session::documentFromImage(image);
        QString error;
        const QString path = put(dir, "rendu.exr", imageio::write(source, QStringLiteral("exr"), {}, error));
        const auto profile = [&] {
            img::Document doc(1, 1);
            return imageio::read(path, {}, doc, error) && doc.color.profile ? doc.color.profile->hash() : 0;
        };
        QCOMPARE(profile(), img::IccProfile::builtin("linear-srgb")->hash());
        MainWindow w;
        w.show();
        open(w, "edit.preferences.fileHandling", [](QDialog* d) {
            auto* box = d->findChild<QCheckBox*>(QStringLiteral("prefsExrAcesCg"));
            QVERIFY(box && !box->isChecked());
            box->setChecked(true);
            capture(d, "421-preferences.png");
            d->accept();
        });
        QVERIFY(Preferences::load().exrAcesCg);
        QCOMPARE(profile(), img::IccProfile::builtin("aces-cg")->hash());
    }

    // Exporter sous : des réglages nommés, enregistrés, repris, renommés, supprimés (PhotoCraft #5344)
    void exportPresets()
    {
        const QString key = QStringLiteral("exportAs/presets");
        QSettings().remove(key);
        const auto clean = qScopeGuard([key] { QSettings().remove(key); });
        MainWindow w;
        Session* s = w.newDocument(400, 200, true)->session();
        const auto named = [](QDialog* d, const char* action, const QString& name) {
            QTimer::singleShot(0, d, [name] {
                auto* ask = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(ask);
                ask->setTextValue(name);
                ask->accept();
            });
            d->findChild<QAction*>(QLatin1String(action))->trigger();
        };
        const auto number = [](QDialog* d, const char* name) { return d->findChild<QSpinBox*>(QLatin1String(name)); };
        {
            ExportAsDialog d(&w, s);
            QCOMPARE(combo(&d, "exportPreset")->count(), 1);
            combo(&d, "exportFormat")->setCurrentIndex(1);
            number(&d, "exportQuality")->setValue(3);
            d.findChild<QDoubleSpinBox*>(QStringLiteral("exportScale"))->setValue(50);
            named(&d, "exportPresetSave", QStringLiteral("  Moitié "));
            combo(&d, "exportFormat")->setCurrentIndex(0);
            number(&d, "exportWidth")->setValue(120);
            named(&d, "exportPresetSave", QStringLiteral("Vignette"));
            QCOMPARE(texts(combo(&d, "exportPreset")), (QStringList{ExportAsDialog::tr("Aucun"), QStringLiteral("Moitié"), QStringLiteral("Vignette")}));
            QCOMPARE(combo(&d, "exportPreset")->currentIndex(), 2);
        }
        // Un préréglage abîmé est laissé de côté, pas les autres
        QJsonArray list = QJsonDocument::fromJson(QSettings().value(key).toByteArray()).array();
        QCOMPARE(list.size(), 2);
        QVERIFY(!list[0].toObject().value(QStringLiteral("settings")).toObject().contains(QStringLiteral("target")));
        list.insert(1, QJsonObject{{QStringLiteral("name"), QStringLiteral("Abîmé")}});
        QSettings().setValue(key, QJsonDocument(list).toJson());
        Session* wide = w.newDocument(1000, 500, true)->session();
        ExportAsDialog d(&w, wide);
        auto* preset = combo(&d, "exportPreset");
        QCOMPARE(preset->count(), 3);
        preset->setCurrentIndex(2);
        QCOMPARE(d.suffix(), QStringLiteral("png"));
        QCOMPARE(QSize(number(&d, "exportWidth")->value(), number(&d, "exportHeight")->value()), QSize(120, 60)); // des pixels
        preset->setCurrentIndex(1);
        QCOMPARE(d.suffix(), QStringLiteral("jpg"));
        QCOMPARE(number(&d, "exportQuality")->value(), 3);
        QCOMPARE(QSize(number(&d, "exportWidth")->value(), number(&d, "exportHeight")->value()), QSize(500, 250)); // une échelle
        QCOMPARE(number(&d, "exportCanvasWidth")->value(), 500);
        d.show();
        capture(&d, "421-exporter-sous.png");
        named(&d, "exportPresetRename", QStringLiteral("Demi"));
        QCOMPARE(preset->currentText(), QStringLiteral("Demi"));
        d.findChild<QAction*>(QStringLiteral("exportPresetDelete"))->trigger();
        QCOMPARE(texts(preset), (QStringList{ExportAsDialog::tr("Aucun"), QStringLiteral("Vignette")}));
        QVERIFY(!d.findChild<QAction*>(QStringLiteral("exportPresetDelete"))->isEnabled());
    }

    // Plans de travail vers fichiers : le profil de l'espace de travail d'un document sans profil (PhotoCraft #19312)
    void untaggedArtboards()
    {
        QTemporaryDir dir;
        img::Document boards(100, 80);
        img::makeArtboard(boards, {0, 0, 60, 40}, {}, "Plan", false);
        QVERIFY(!boards.color.profile);
        Session s(std::move(boards), QStringLiteral("Test"));
        ArtboardExportOptions o;
        o.dir = dir.path();
        for (const bool icc : {true, false})
            for (const char* format : {"png", "psd"}) {
                o.icc = icc;
                o.format = QLatin1String(format);
                QString error;
                const QStringList files = exportArtboardsToFiles(&s, o, &error);
                QVERIFY2(files.size() == 1, qPrintable(error));
                img::Document back(1, 1);
                QVERIFY(o.format == QLatin1String("psd") ? psdfiles::read(files[0], back, error) : imageio::read(files[0], {}, back, error));
                QCOMPARE(bool(back.color.profile), icc);
                if (icc) QCOMPARE(back.color.profile->hash(), img::workingProfile(img::ColorMode::Rgb)->hash());
            }
        QVERIFY(!s.doc().color.profile);
    }

    // Panneau Actions : une ligne glissée sur la corbeille, sur Créer une action, ou entre deux autres (PhotoCraft #12373)
    void actionRowDrag()
    {
        MainWindow w;
        w.show();
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        const auto before = panel->sets();
        const auto back = qScopeGuard([&] { panel->setSets(before); });
        ActionsPanel box; // seul dans sa fenêtre : ses boutons se voient
        const auto step = [](const char* id) {
            img::ActionStep s;
            s.command = id;
            return s;
        };
        img::ActionSet one, two;
        one.name = "Un";
        two.name = "Deux";
        for (const char* n : {"A", "B"}) {
            img::Action a;
            a.name = n;
            a.steps = {step("select.all"), step("select.deselect"), step("image.adjustments.invert")};
            one.actions.push_back(a);
        }
        box.setSets({one, two});
        box.resize(320, 420);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        QWidget* view = box.tree()->viewport();
        const auto rowPoint = [&](ActionsPanel::Pos p, bool below) {
            box.select(p);
            const QRect r = box.tree()->visualItemRect(box.tree()->currentItem());
            return QPoint(150, // sur le nom, pas sur les deux coches
                           below ? r.bottom() - 1 : r.top() + 1);
        };
        const auto drag = [&](ActionsPanel::Pos from, const QPoint& to) {
            const QPoint at = rowPoint(from, false) + QPoint(0, 5);
            QTest::mousePress(view, Qt::LeftButton, {}, at);
            QTest::mouseMove(view, at + QPoint(0, 30));
            QTest::mouseMove(view, to);
            if (to.y() > view->height()) capture(&box, "421-actions.png");
            QTest::mouseRelease(view, Qt::LeftButton, {}, to);
        };
        const auto on = [&](const char* name) {
            auto* b = box.findChild<QToolButton*>(QLatin1String(name));
            return view->mapFromGlobal(b->mapToGlobal(b->rect().center()));
        };
        const auto names = [&](size_t set) {
            QStringList out;
            for (const img::Action& a : box.sets()[set].actions) out << QString::fromStdString(a.name);
            return out;
        };
        drag({0, 0, -1}, on("actionNew"));
        QCOMPARE(names(0), (QStringList{QStringLiteral("A"), QStringLiteral("A") + ActionsPanel::tr(" copie"), QStringLiteral("B")}));
        QCOMPARE(box.selected().action, 1);
        drag({0, 1, -1}, on("actionDelete"));
        QCOMPARE(names(0), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
        // Une étape change de place dans son action, pas d'action
        const auto steps = [&] { return box.sets()[0].actions[0].steps; };
        const QPoint last = rowPoint({0, 0, 2}, true);
        drag({0, 0, 0}, last);
        QCOMPARE(steps()[2].command, std::string("select.all"));
        QCOMPARE(box.selected().step, 2);
        drag({0, 0, 0}, on("actionDelete"));
        QCOMPARE(steps().size(), size_t(2));
        const QPoint other = rowPoint({0, 1, -1}, true);
        drag({0, 0, 0}, other);
        QCOMPARE(steps().size(), size_t(2));
        QCOMPARE(box.sets()[0].actions[1].steps.size(), size_t(3));
        // Une action passe après une autre, puis dans l'autre ensemble
        const QPoint after = rowPoint({0, 1, -1}, true);
        drag({0, 0, -1}, after);
        QCOMPARE(names(0), (QStringList{QStringLiteral("B"), QStringLiteral("A")}));
        const QPoint second = rowPoint({1, -1, -1}, true);
        drag({0, 0, -1}, second);
        QCOMPARE(names(0), QStringList{QStringLiteral("A")});
        QCOMPARE(names(1), QStringList{QStringLiteral("B")});
        QCOMPARE(box.selected().set, 1);
    }

    // Une composition appliquée s'enregistre par son nom et se rejoue dans un autre document (PhotoCraft #7181)
    void recordedComp()
    {
        MainWindow w;
        w.show();
        ActionsPanel* panel = w.actionsPanel();
        const auto before = panel->sets();
        const auto back = qScopeGuard([&] { panel->setSets(before); });
        auto* comps = w.findChild<LayerCompsPanel*>();
        QVERIFY(panel && comps);
        const auto fresh = [&](int others) { // la composition « Seul » cache le calque du haut
            Session* s = w.newDocument(20, 20, true)->session();
            s->addLayer();
            img::Document& d = s->doc();
            for (int i = 0; i < others; ++i) img::newLayerComp(d, "Autre " + std::to_string(i), {}, true, true, true);
            d.layer(1).visible = false;
            img::newLayerComp(d, "Seul", {}, true, true, true);
            d.layer(1).visible = true;
            return s;
        };
        Session* s = fresh(0);
        img::ActionSet set;
        set.name = "Essai";
        set.actions.push_back({});
        set.actions[0].name = "Composition";
        panel->setSets({set});
        panel->select({0, 0, -1});
        panel->startRecording();
        comps->applyComp(s->doc().comps.list.front().id);
        panel->stop();
        QVERIFY(!s->doc().layer(1).visible);
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(1));
        QCOMPARE(panel->sets()[0].actions[0].steps[0].label, ActionsPanel::tr("Appliquer la composition de calques").toStdString());
        s = fresh(2); // un autre rang et un autre identifiant
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(!s->doc().layer(1).visible);
        // Gardée dans un .atn comme étape d'Imagine
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("a.atn"));
        QVERIFY(panel->saveActions(file, 0));
        QVERIFY(panel->loadActions(file, true));
        s->doc().layer(1).visible = true;
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(!s->doc().layer(1).visible);
    }

    // Tracés vers Illustrator : un filet sous les limites et sous Tous les tracés ; sans tracé, les limites seules (PhotoCraft #13776)
    void illustratorEntries()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(100, 50, true)->session();
        open(w, "file.export.pathsToIllustrator", [](QDialog* d) {
            QCOMPARE(texts(combo(d, "illustratorPath")), QStringList{MainWindow::tr("Limites du document")});
            QCOMPARE(combo(d, "illustratorPath")->currentIndex(), 0);
        });
        img::Path path;
        path.subpaths.push_back({});
        path.subpaths[0].closed = true;
        path.subpaths[0].knots = {img::Knot::corner(10, 10), img::Knot::corner(20, 10), img::Knot::corner(20, 20)};
        QVERIFY(s->workPathFromPath(path, QStringLiteral("Plume")));
        open(w, "file.export.pathsToIllustrator", [](QDialog* d) {
            auto* box = combo(d, "illustratorPath");
            QCOMPARE(texts(box), (QStringList{MainWindow::tr("Limites du document"), QStringLiteral("—"), MainWindow::tr("Tous les tracés"), QStringLiteral("—"), QStringLiteral("Tracé de travail")}));
            QCOMPARE(box->currentData().toInt(), 2); // le tracé choisi dans le panneau
            capture(d, "421-illustrator.png");
        });
    }
};

static const UiTestsIn<UiTest421Fichiers> registered;
#include "test_421_fichiers.moc"
