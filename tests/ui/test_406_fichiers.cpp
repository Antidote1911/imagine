#include "common.h"

#include "batchdialog.h"
#include "core/colormode.h"
#include "core/zip.h"
#include "fileinfodialog.h"
#include "imageio.h"
#include "lensbatch.h"
#include "lensprofile.h"
#include "lenssearch.h"
#include "preferences.h"
#include "shortcutsdialog.h"

// Fichiers, boîtes de dialogue, réglages : règles de PhotoCraft, quatrième passage
class UiTest406Fichiers : public UiTests {
    Q_OBJECT

    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }

private slots:
    // Correction de l'objectif par lots : les sources RVB et gris 16 bits gardent mode, profondeur et profil ; le CMJN reste
    // refusé (PhotoCraft #13990)
    void lensBatchDepth()
    {
        const auto read = [](const QString& path, img::Document& d) {
            QString why;
            return psdfiles::matches(path) ? psdfiles::read(path, d, why) : imageio::read(path, {}, d, why);
        };
        const auto native = [](const img::Document& d, int x, int y) {
            std::vector<float> px(static_cast<size_t>(d.color.format.channels()));
            img::readNative(d.layer(0).pixels, d.color, {x - d.layer(0).x, y - d.layer(0).y, 1, 1}, px.data());
            return px;
        };
        const QByteArray database = "<lensdatabase version=\"2\"><lens><maker>XYZ</maker><model>Autre 35 mm</model><cropfactor>1</cropfactor>"
                                    "<calibration><distortion model=\"poly3\" focal=\"35\" k1=\"-0.2\"/></calibration></lens></lensdatabase>";
        img::ZipWriter zip;
        zip.add("lensfun-master/data/db/test.xml", {database.begin(), database.end()});
        const auto packed = zip.finish();
        const auto lenses = lensfun::catalog(QByteArray(reinterpret_cast<const char*>(packed.data()), qsizetype(packed.size())));
        QCOMPARE(lenses.size(), size_t(1));
        for (const img::ColorMode mode : {img::ColorMode::Rgb, img::ColorMode::Grayscale}) {
            QTemporaryDir in;
            img::Document doc(64, 48);
            img::Layer& l = doc.layer(doc.addLayer("Fond"));
            for (int x = 0; x < 64; ++x) l.pixels.fillRect({x, 0, 1, 48}, {uint8_t(60 + x), uint8_t(60 + x), uint8_t(60 + x), 255});
            l.background = true;
            doc.color.setProfile(img::IccProfile::builtin("srgb"));
            QVERIFY(mode == img::ColorMode::Rgb || img::convertMode(doc, mode, false, {}));
            QVERIFY(img::convertDepth(doc, img::SampleType::U16, false, {}, {}));
            // Une valeur que 8 bits par couche ne savent pas dire
            std::vector<float> fine(static_cast<size_t>(doc.color.format.channels()), 0.3021f);
            fine.back() = 1;
            std::vector<float> area;
            for (int i = 0; i < 16; ++i) area.insert(area.end(), fine.begin(), fine.end());
            img::writeNative(doc.layer(0).pixels, doc.color, {30, 22, 4, 4}, area.data());
            QString error;
            QVERIFY2(psdfiles::write(in.filePath(QStringLiteral("a.psd")), doc, error), qPrintable(error));
            for (const char* format : {"psd", "tif", "png", "jpg"})
                for (const bool corrected : {false, true}) {
                    QTemporaryDir out;
                    LensBatchSettings st;
                    st.input = in.path();
                    st.output = out.path();
                    st.format = QLatin1String(format);
                    st.matchBest = false;
                    st.autoScale = false;
                    if (corrected) st.lensfunProfile = lenses.front().xml;
                    QStringList written, errors;
                    runLensBatch(st, written, errors);
                    QVERIFY2(errors.isEmpty() && written.size() == 1, qPrintable(errors.join(QLatin1Char(' '))));
                    img::Document d;
                    QVERIFY(read(written.first(), d));
                    const bool eight = st.format == QLatin1String("jpg");
                    QCOMPARE(d.color.format.mode, mode);
                    QCOMPARE(d.color.format.sample, eight ? img::SampleType::U8 : img::SampleType::U16);
                    QVERIFY(img::embeddedProfile(d.color));
                    QCOMPARE(QSize(d.width(), d.height()), QSize(64, 48));
                    if (eight) continue;
                    const float centre = native(d, 31, 23)[0];
                    QVERIFY2(std::abs(centre - 0.3021f) < 1e-3f, qPrintable(QString::number(centre)));
                    // La déformation déplace les colonnes loin du centre
                    const float side = native(d, 58, 24)[0], was = native(doc, 58, 24)[0];
                    QVERIFY2(corrected == (std::abs(side - was) > 1e-3f), qPrintable(QStringLiteral("%1 %2").arg(side).arg(was)));
                }
        }
        QTemporaryDir in, out;
        img::Document cmyk(16, 16);
        cmyk.addLayer("Fond");
        QVERIFY(img::convertMode(cmyk, img::ColorMode::Cmyk, false, {}));
        QVERIFY(img::convertDepth(cmyk, img::SampleType::U16, false, {}, {}));
        QString error;
        QVERIFY(psdfiles::write(in.filePath(QStringLiteral("c.psd")), cmyk, error));
        LensBatchSettings st;
        st.input = in.path();
        st.output = out.path();
        QStringList written, errors;
        runLensBatch(st, written, errors);
        QVERIFY(written.isEmpty() && errors.size() == 1 && errors.first().contains(QStringLiteral("CMJN")));
    }

    // Raccourcis : une touche déjà prise attend dans sa case, avec son avertissement (PhotoCraft #14310, #14309, #14835)
    void pendingShortcut()
    {
        QSettings settings;
        const QStringList ids{QStringLiteral("view.rulers"), QStringLiteral("edit.copy")};
        const auto clean = [&] {
            for (const QString& id : ids) {
                settings.remove(QStringLiteral("shortcuts/") + id);
                settings.remove(QStringLiteral("alternateShortcuts/") + id);
            }
            settings.remove(QStringLiteral("keyboard/set"));
        };
        clean();
        const auto restore = qScopeGuard(clean);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(60, 40, true);
        QAction *rulers = w.command(ids[0]), *copy = w.command(ids[1]);
        const QKeySequence ctrlC(QStringLiteral("Ctrl+C")), ctrlR(QStringLiteral("Ctrl+R")), f3(QStringLiteral("F3"));
        bool seen = false;
        const auto open = [&](const std::function<void(QDialog*, QTreeWidgetItem*, QTreeWidgetItem*)>& act) {
            seen = false;
            QTimer::singleShot(0, &w, [&, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] {
                    if (dlg->isVisible()) dlg->reject();
                });
                auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
                dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"))->setCurrentIndex(0);
                const auto row = [tree](const char* name) { return tree->findItems(QString::fromUtf8(name), Qt::MatchExactly | Qt::MatchRecursive).value(0); };
                QTreeWidgetItem *r = row("Règles"), *c = row("Copier");
                QVERIFY(r && c);
                tree->setCurrentItem(r, 1);
                act(dlg, r, c);
                seen = true;
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        };
        const auto part = [](QDialog* dlg, const char* name) { return dlg->findChild<QWidget*>(QLatin1String(name)); };
        const auto click = [](QDialog* dlg, const char* name) { dlg->findChild<QPushButton*>(QLatin1String(name))->click(); };
        const QString c3 = ctrlC.toString(QKeySequence::NativeText);
        open([&](QDialog* dlg, QTreeWidgetItem* r, QTreeWidgetItem* c) {
            auto* bar = part(dlg, "shortcutPending");
            auto* warning = dlg->findChild<QLabel*>(QStringLiteral("shortcutWarning"));
            QVERIFY(!bar->isVisible() && part(dlg, "shortcutInstructions")->isVisible());
            r->setText(1, c3);
            QVERIFY(bar->isVisible() && r->text(1) == c3 && c->text(1) == c3); // l'autre la garde encore
            QVERIFY2(warning->text().contains(QStringLiteral("est déjà utilisé et sera retiré de")) && warning->text().contains(QStringLiteral(" > Copier")), qPrintable(warning->text()));
            // Échap rend la case sans fermer la boîte
            QTest::keyClick(dlg, Qt::Key_Escape);
            QVERIFY(dlg->isVisible() && !bar->isVisible() && warning->text().isEmpty());
            QCOMPARE(r->text(1), ctrlR.toString(QKeySequence::NativeText));
            r->setText(1, c3);
            click(dlg, "shortcutRevert");
            QCOMPARE(r->text(1), ctrlR.toString(QKeySequence::NativeText));
            QVERIFY(!dlg->findChild<QPushButton*>(QStringLiteral("shortcutUndo"))->isEnabled()); // rien n'a changé
            // Entrée la prend, sans valider la boîte ; Annuler la modification rend les deux
            r->setText(1, c3);
            QTest::keyClick(dlg, Qt::Key_Return);
            QVERIFY(dlg->isVisible() && !bar->isVisible());
            QVERIFY(r->text(1) == c3 && c->text(1) == f3.toString(QKeySequence::NativeText));
            click(dlg, "shortcutUndo");
            QCOMPARE(c->text(1), c3);
            // Une autre ligne la prend aussi ; Accepter et aller au conflit y mène
            r->setText(1, c3);
            r->treeWidget()->setCurrentItem(c, 1);
            QVERIFY(!bar->isVisible() && c->text(1) != c3);
            click(dlg, "shortcutUndo");
            r->treeWidget()->setCurrentItem(r, 1);
            r->setText(1, c3);
            click(dlg, "shortcutAcceptGo");
            QCOMPARE(r->treeWidget()->currentItem(), c);
            QVERIFY(c->text(1) != c3);
            // Utiliser par défaut : la touche par défaut est à une autre commande, elle attend aussi
            click(dlg, "shortcutDefault");
            QVERIFY(bar->isVisible() && c->text(1) == c3 && r->text(1) == c3 && warning->text().contains(QStringLiteral(" > Règles")));
            click(dlg, "shortcutAccept");
            QVERIFY(c->text(1) == c3 && r->text(1).isEmpty());
            // Une touche libre est prise aussitôt ; une touche F avec Ctrl peut servir à une action
            r->setText(1, QStringLiteral("Ctrl+F11"));
            QVERIFY(!bar->isVisible() && warning->text().contains(QStringLiteral("une action peut aussi la recevoir")));
        });
        QVERIFY(seen);
        QCOMPARE(rulers->shortcut(), ctrlR);
        // OK prend la touche qui attend
        open([&](QDialog* dlg, QTreeWidgetItem* r, QTreeWidgetItem*) {
            r->setText(1, c3);
            dlg->accept();
        });
        QVERIFY(seen);
        QCOMPARE(rulers->shortcut(), ctrlC);
        QCOMPARE(copy->shortcuts(), (QList<QKeySequence>{f3, QKeySequence(QStringLiteral("Ctrl+Ins"))}));
    }

    // Résumer… : Alt, Maj, Ctrl puis la touche hors du Mac (PhotoCraft #14882)
    void summaryModifierOrder()
    {
        ShortcutEntry e;
        e.id = QStringLiteral("a");
        e.path = QStringLiteral("Edition");
        e.label = QStringLiteral("Raccourcis");
        e.keys = QStringLiteral("Ctrl+Alt+Shift+K");
        e.alternates = {QStringLiteral("Ctrl++"), QStringLiteral("F5")};
        const QString page = shortcutsSummary({e});
        const auto name = [](const char* keys) { return QKeySequence(QLatin1String(keys)).toString(QKeySequence::NativeText); };
#ifndef Q_OS_MACOS
        const QString k = name("Alt+K").chopped(1) + name("Shift+K").chopped(1) + name("Ctrl+K");
        QVERIFY2(page.contains(QStringLiteral("<td>%1 · %2 · F5</td>").arg(k, name("Ctrl++"))), qPrintable(page));
#else
        QVERIFY(page.contains(name("Ctrl+Alt+Shift+K")));
#endif
    }

    // Traitement par lots : les options de Source (PhotoCraft #13668) et le fichier du droplet (#13710)
    void batchSourceOptions()
    {
        const QStringList kept{QStringLiteral("batch"), QStringLiteral("droplet"), QStringLiteral("dialogs/batchOverrideOpenSkip")};
        const auto clean = [&] {
            for (const QString& key : kept) QSettings().remove(key);
        };
        clean();
        const auto restore = qScopeGuard(clean);
        QSettings().setValue(QStringLiteral("batch/inputDir"), QDir::tempPath());
        QSettings().setValue(QStringLiteral("batch/subfolders"), true); // d'une version précédente
        QSettings().setValue(QStringLiteral("droplet/path"), QStringLiteral("/tmp/ancien.imaginedroplet"));
        const auto sets = ActionsPanel::defaultSets();
        BatchDialog dlg(nullptr, sets, true);
        dlg.show();
        auto* open = dlg.findChild<QCheckBox*>(QStringLiteral("batchOverrideOpen"));
        auto* sub = dlg.findChild<QCheckBox*>(QStringLiteral("batchSubfolders"));
        QVERIFY(!open->isChecked() && !sub->isChecked());
        const auto labels = [&] {
            QStringList out;
            for (QLabel* l : dlg.findChildren<QLabel*>()) out << l->text();
            return out;
        };
        const QString shown = QDir::toNativeSeparators(QDir::tempPath()) + QDir::separator();
        QVERIFY(labels().contains(shown));
        // Le message de la première case, à chaque fois jusqu'à « Ne plus afficher », jamais en la décochant
        int asked = 0;
        const auto tick = [&](bool never) {
            QTimer::singleShot(0, &dlg, [&, never] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box || box->objectName() != QLatin1String("batchOverrideOpenMessage")) return;
                ++asked;
                box->checkBox()->setChecked(never);
                box->button(QMessageBox::Ok)->click();
            });
            open->click();
            QCoreApplication::processEvents();
        };
        tick(false);
        QCOMPARE(asked, 1);
        tick(false); // décochée
        QCOMPARE(asked, 1);
        tick(true);
        QCOMPARE(asked, 2);
        tick(false);
        tick(false);
        QVERIFY(asked == 2 && open->isChecked());
        sub->setChecked(true);
        // Fichiers ouverts : ni dossier ni options ; revenir à Dossier ne les rend pas
        auto* source = dlg.findChild<QComboBox*>(QStringLiteral("batchSource"));
        source->setCurrentIndex(2);
        QVERIFY(!open->isVisible() && !sub->isVisible() && !labels().contains(shown));
        source->setCurrentIndex(0);
        QVERIFY(open->isVisible() && !open->isChecked() && !sub->isChecked() && dlg.settings().inputDir.isEmpty());

        BatchDialog droplet(nullptr, sets, false, true);
        QVERIFY(droplet.settings().dropletPath.isEmpty());
        QVERIFY(!droplet.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
    }

    // Priorité sur « Ouvrir » : seule une étape Ouvrir ouvre les fichiers ; le journal n'écrase pas le droplet (PhotoCraft #13713)
    void overrideOpenNeedsOpenStep()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("in")));
        QVERIFY(cliImage().save(dir.filePath(QStringLiteral("in/a.png"))));
        MainWindow w;
        const img::ActionStep invert{"image.adjustments.invert", "Négatif"};
        img::ActionStep opening{"file.open", "Ouvrir"};
        const auto run = [&](std::vector<img::ActionStep> steps, const char* out, QStringList* errors) {
            BatchSettings st;
            st.source = BatchSettings::Source::Folder;
            st.inputDir = dir.filePath(QStringLiteral("in"));
            st.overrideOpen = true;
            st.destination = BatchSettings::Destination::Folder;
            st.outputDir = dir.filePath(QLatin1String(out));
            st.naming = {{img::BatchName::DocName, {}}};
            st.logErrors = true;
            st.droplet = img::Action{.name = "A", .steps = std::move(steps)};
            return w.runBatch(st, errors);
        };
        QStringList errors;
        QCOMPARE(run({invert}, "sans", &errors), 0);
        QVERIFY2(errors.size() == 1 && errors.first().contains(QStringLiteral("« Ouvrir »")), qPrintable(errors.join(QLatin1Char(' '))));
        QVERIFY(QDir(dir.filePath(QStringLiteral("sans"))).entryList(QDir::Files).isEmpty());
        QCOMPARE(run({opening, invert}, "avec", &errors), 1);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char(' '))));
        QCOMPARE(QDir(dir.filePath(QStringLiteral("avec"))).entryList(QDir::Files).size(), 1);

        const QString droplet = dir.filePath(QStringLiteral("d.imaginedroplet"));
        QVERIFY(put(droplet, "contenu"));
        BatchSettings st;
        st.source = BatchSettings::Source::Files;
        st.files = {dir.filePath(QStringLiteral("in/a.png"))};
        st.dropletPath = st.logFile = droplet;
        st.logErrors = true;
        st.droplet = img::Action{.name = "A", .steps = {img::ActionStep{"nope", "nope"}}};
        QCOMPARE(w.runBatch(st, &errors), 0);
        QFile f(droplet);
        QVERIFY(errors.size() == 1 && f.open(QIODevice::ReadOnly) && f.readAll() == "contenu");
    }

    // Informations : la boîte porte le nom du document sans son extension (PhotoCraft #13824) ; les préférences d'espace de
    // travail s'expliquent (#26015)
    void titlesAndTips()
    {
        const img::Document doc(4, 4);
        QCOMPARE(FileInfoDialog(nullptr, doc, QStringLiteral("plage.v2.psd")).windowTitle(), QStringLiteral("plage.v2"));
        QCOMPARE(FileInfoDialog(nullptr, doc, QStringLiteral("Sans titre-1")).windowTitle(), QStringLiteral("Sans titre-1"));
        QCOMPARE(FileInfoDialog(nullptr, doc, QStringLiteral(".psd")).windowTitle(), QStringLiteral(".psd"));
        bool seen = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            for (const char* name : {"prefsAutoCollapse", "prefsAutoShowPanels", "prefsOpenAsTabs", "prefsDockFloating", "prefsLargeTabs", "prefsNarrowOptions"}) {
                auto* box = dlg->findChild<QCheckBox*>(QLatin1String(name));
                QVERIFY2(box && !box->toolTip().isEmpty(), name);
            }
            seen = true;
        });
        Preferences prefs = Preferences::load();
        QVERIFY(!askPreferences(nullptr, prefs, 0, {}, {}));
        QVERIFY(seen);
    }
};

static const UiTestsIn<UiTest406Fichiers> registered;
#include "test_406_fichiers.moc"
