#include "common.h"

#include "batchdialog.h"
#include "colordialogs.h"
#include "colormenu.h"
#include "exportdialog.h"

// Fichiers, boîtes de dialogue, menus et préférences : règles de PhotoCraft
class UiTest403Fichiers : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }
    static void dirty(CanvasWidget* c)
    {
        c->session()->addLayer();
        QVERIFY(c->session()->isModified());
    }

private slots:
    // « Ne plus afficher » n'est retenu qu'après la conversion (PhotoCraft #23482)
    void skipDiscardAfterConversion()
    {
        const QString key = QStringLiteral("color/skipDiscard");
        QSettings().remove(key);
        const auto clean = qScopeGuard([key, wait = Session::wholeWaitMs] {
            QSettings().remove(key);
            Session::wholeWaitMs = wait;
        });
        MainWindow w;
        show(w);
        int asked = 0;
        const auto toGray = [&](bool accept) {
            QTimer::singleShot(0, &w, [&, accept] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                ++asked;
                box->checkBox()->setChecked(true);
                if (accept) box->defaultButton()->click();
                else box->button(QMessageBox::Cancel)->click();
            });
            w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        };
        Session* s = w.newDocument(40, 30, true)->session();
        toGray(false);
        QCOMPARE(asked, 1);
        QVERIFY(!QSettings().contains(key));
        // Un calcul long abandonné : rien n'est converti, rien n'est retenu
        Session::wholeWaitMs = 0;
        Session* big = w.newDocument(1500, 1200, true)->session();
        const auto stop = connect(big, &Session::wholeStarted, big, [big] { big->cancelLate(); });
        toGray(true);
        QCOMPARE(asked, 2);
        big->finishLate();
        disconnect(stop);
        QCOMPARE(QSettings().contains(key), big->doc().color.format.mode == img::ColorMode::Grayscale);
        QCOMPARE(big->doc().color.format.mode, img::ColorMode::Rgb);
        big->markSaved(QStringLiteral("/tmp/x.png"));
        Session::wholeWaitMs = 5000;
        w.documentArea()->tabs()->setCurrentIndex(0);
        QCOMPARE(w.currentSession(), s);
        toGray(true);
        QCOMPARE(asked, 3);
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Grayscale);
        QVERIFY(QSettings().value(key).toBool());
    }

    // Un trait entre les profils fournis et ceux de l'ordinateur (PhotoCraft #9851)
    void profileSeparator()
    {
        const QString dir = QDir::homePath() + QStringLiteral("/.local/share/icc");
        QVERIFY(QDir().mkpath(dir));
        QFile file(dir + QStringLiteral("/essai-403.icc"));
        const auto& bytes = img::IccProfile::builtin("srgb")->bytes();
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(reinterpret_cast<const char*>(bytes.data()), qint64(bytes.size()));
        file.close();
        const auto clean = qScopeGuard([&] { file.remove(); });
        if (colorui::installedProfiles().empty()) QSKIP("Les profils ont été lus avant l'essai.");
        const auto separators = [](const QComboBox& b) {
            QList<int> at;
            for (int i = 0; i < b.count(); ++i)
                if (b.itemData(i, Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator")) at << i;
            return at;
        };
        const auto all = [](const colorui::InstalledProfile&) { return true; };
        QComboBox both, none, installed;
        colorui::addProfiles(&both, {"srgb", "display-p3"}, all);
        QCOMPARE(separators(both), QList<int>{2});
        QCOMPARE(both.count(), 3 + int(colorui::installedProfiles().size()));
        colorui::addProfiles(&none, {"srgb", "display-p3"}, [](const colorui::InstalledProfile&) { return false; });
        QVERIFY(separators(none).isEmpty() && none.count() == 2);
        colorui::addProfiles(&installed, {}, all);
        QVERIFY(separators(installed).isEmpty());
    }

    // Fermer, Enregistrer, Quitter, Menus… ne se masquent pas ; leur couleur se choisit (PhotoCraft #14335)
    void menusAlwaysShown()
    {
        const QStringList kept{QStringLiteral("file.close"), QStringLiteral("file.save"), QStringLiteral("file.saveAs"), QStringLiteral("file.saveACopy"),
                               QStringLiteral("file.exit"), QStringLiteral("file.openRecent.clear"), QStringLiteral("edit.menus")};
        QSettings().setValue(QStringLiteral("menus/hidden"), QStringList(kept) << QStringLiteral("image.duplicate"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("menus")); });
        MainWindow w;
        show(w);
        for (const QString& id : kept) QVERIFY2(!w.command(id)->property(ColorMenu::kHidden).toBool(), qPrintable(id));
        QVERIFY(w.command(QStringLiteral("image.duplicate"))->property(ColorMenu::kHidden).toBool());
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            QVERIFY(dlg->findChild<QLabel*>(QStringLiteral("menuColorsNote")));
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree"));
            const auto row = [&](const QString& id) {
                const auto found = tree->findItems(w.command(id)->text().remove(QLatin1Char('&')), Qt::MatchExactly | Qt::MatchRecursive);
                return found.isEmpty() ? nullptr : found.first();
            };
            QTreeWidgetItem *save = row(QStringLiteral("file.save")), *copy = row(QStringLiteral("image.duplicate"));
            QVERIFY(save && copy);
            QVERIFY(!save->data(1, Qt::CheckStateRole).isValid());
            QCOMPARE(copy->checkState(1), Qt::Unchecked);
            save->setText(2, ColorMenu::colorNames()[1]);
            seen = true;
        });
        w.command(QStringLiteral("edit.menus"))->trigger();
        QVERIFY(seen);
        QCOMPARE(w.command(QStringLiteral("file.save"))->property(ColorMenu::kColor).toInt(), 1);
        QCOMPARE(QSettings().value(QStringLiteral("menus/hidden")).toStringList(), QStringList{QStringLiteral("image.duplicate")});
    }

    // Préférences › Interface › Afficher les couleurs des menus (PhotoCraft #25065)
    void showMenuColors()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([saved] {
            restorePreferences(saved);
            ColorMenu::showColors = saved.showMenuColors;
        });
        QVERIFY(Preferences().showMenuColors);
        MainWindow w;
        show(w);
        const auto choose = [&](bool on) {
            bool found = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                if (auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("prefsShowMenuColors"))) {
                    found = true;
                    box->setChecked(on);
                }
                dlg->accept();
            });
            w.command(QStringLiteral("edit.preferences.interface"))->trigger();
            return found;
        };
        ColorMenu menu(QStringLiteral("Essai"));
        QAction* a = menu.addAction(QStringLiteral("Commande"));
        menu.ensurePolished();
        menu.resize(menu.sizeHint());
        const QImage plain = menu.grab().toImage();
        a->setProperty(ColorMenu::kColor, 1);
        QVERIFY(menu.grab().toImage() != plain);
        QVERIFY(choose(false));
        QVERIFY(!Preferences::load().showMenuColors);
        QCOMPARE(menu.grab().toImage(), plain);
        QCOMPARE(a->property(ColorMenu::kColor).toInt(), 1);
        QVERIFY(choose(true));
        QVERIFY(menu.grab().toImage() != plain);
    }

    // Une copie d'un document jamais enregistré propose son nom, sans « copie » (PhotoCraft #14169)
    void copyOfUnsavedName()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir dir;
        MainWindow w;
        show(w);
        CanvasWidget* c = w.newDocument(40, 30, true);
        const auto suggested = [&] {
            QString name;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                name = QFileInfo(dlg->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->text()).completeBaseName();
                dlg->reject();
            });
            w.command(QStringLiteral("file.saveACopy"))->trigger();
            return name;
        };
        QCOMPARE(suggested(), c->session()->title());
        QVERIFY(w.writeFile(c, dir.filePath(QStringLiteral("photo.imagine"))));
        QCOMPARE(suggested(), QStringLiteral("photo copie"));
    }

    // Exporter sous : Entrée valide le champ sans exporter, Échap annule (PhotoCraft #13740)
    void exportAsEnter()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(100, 80, true)->session();
        ExportAsDialog dlg(&w, s);
        dlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dlg));
        auto* width = dlg.findChild<QSpinBox*>(QStringLiteral("exportWidth"));
        QVERIFY(width);
        width->setFocus();
        width->selectAll();
        QTest::keyClicks(width, QStringLiteral("50"));
        for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Enter}) {
            QTest::keyClick(width, key);
            QVERIFY(dlg.isVisible());
            QTest::keyClick(&dlg, key);
            QVERIFY(dlg.isVisible());
        }
        QCOMPARE(width->value(), 50);
        QTest::keyClick(&dlg, Qt::Key_Escape);
        QVERIFY(!dlg.isVisible());
        QCOMPARE(dlg.result(), int(QDialog::Rejected));
    }

    // Extras décoché cache les repères des échantillonnages ; les points restent (PhotoCraft #11741)
    void samplersFollowExtras()
    {
        MainWindow w;
        show(w);
        CanvasWidget* c = w.newDocument(200, 150, true);
        const QImage bare = c->grab().toImage();
        c->session()->setSamplers({QPoint(100, 75)});
        QVERIFY(c->grab().toImage() != bare);
        QAction* extras = w.command(QStringLiteral("view.extras"));
        extras->trigger();
        QCOMPARE(c->grab().toImage(), bare);
        QCOMPARE(c->session()->samplers().size(), size_t(1));
        extras->trigger();
        QVERIFY(c->grab().toImage() != bare);
    }

    // Traitement par lots : OK dit quel dossier manque, et la boîte reste ouverte (PhotoCraft #13669)
    void batchMissingFolders()
    {
        QSettings().remove(QStringLiteral("batch"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("batch")); });
        const std::vector<img::ActionSet> sets{img::ActionSet{"Essai", {img::Action{.name = "Copie"}}}};
        const auto refused = [&] {
            BatchDialog dlg(nullptr, sets, false);
            dlg.findChild<QComboBox*>(QStringLiteral("batchDestination"))->setCurrentIndex(2);
            dlg.show();
            auto* ok = dlg.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            QString text;
            QTimer::singleShot(0, &dlg, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                text = box->text();
                box->accept();
            });
            if (!ok->isEnabled()) return QStringLiteral("grisé");
            ok->click();
            return dlg.isVisible() ? text : QStringLiteral("fermée");
        };
        QCOMPARE(refused(), QStringLiteral("Vous devez choisir un dossier source."));
        QSettings().setValue(QStringLiteral("batch/inputDir"), QDir::tempPath());
        QCOMPARE(refused(), QStringLiteral("Vous devez choisir un dossier de destination."));
    }

    // « Appliquer à tous » : Tout fermer et Fermer les autres, jamais Quitter (PhotoCraft #8983, #29991)
    void closeApplyToAll()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir dir;
        MainWindow w;
        show(w);
        QStringList offers; // « + » : la case est offerte
        int files = 0;
        QMessageBox::StandardButton answer = QMessageBox::Discard;
        bool tick = false;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            if (auto* pick = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                ++files;
                answer = QMessageBox::Cancel; // la question qui revient
                pick->reject();
                return;
            }
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            QCheckBox* all = box->checkBox();
            offers << (all ? QStringLiteral("+") : QStringLiteral("-"));
            if (all) all->setChecked(tick);
            box->button(answer)->click();
        });
        watch.start(5);
        const auto open = [&](int n) {
            for (int i = 0; i < n; ++i) dirty(w.newDocument(20, 20, true));
        };
        const auto run = [&](const char* id, QMessageBox::StandardButton with, bool ticked) {
            offers.clear();
            answer = with;
            tick = ticked;
            w.command(QLatin1String(id))->trigger();
            return offers.join(QString());
        };
        // Sans la case, chaque document se demande, et l'offre jusqu'au dernier (PhotoCraft #29990)
        open(3);
        QCOMPARE(run("file.closeAll", QMessageBox::Discard, false), QStringLiteral("+++"));
        QCOMPARE(w.documentArea()->count(), 0);
        open(3);
        QCOMPARE(run("file.closeAll", QMessageBox::Discard, true), QStringLiteral("+"));
        QCOMPARE(w.documentArea()->count(), 0);
        // Annuler ne s'applique à rien
        open(3);
        QCOMPARE(run("file.closeAll", QMessageBox::Cancel, true), QStringLiteral("+"));
        QCOMPARE(w.documentArea()->count(), 3);
        // Enregistrer pour tous, puis Annuler dans Enregistrer sous : le document se redemande
        QCOMPARE(run("file.closeAll", QMessageBox::Save, true), QStringLiteral("++"));
        QCOMPARE(files, 1);
        QCOMPARE(w.documentArea()->count(), 3);
        // Quitter : un document à la fois
        offers.clear();
        answer = QMessageBox::Cancel;
        QVERIFY(!w.close());
        QCOMPARE(offers.join(QString()), QStringLiteral("-"));
        // Fermer les autres
        QCOMPARE(run("file.closeOthers", QMessageBox::Discard, true), QStringLiteral("+"));
        QCOMPARE(w.documentArea()->count(), 1);
        QCOMPARE(run("file.closeAll", QMessageBox::Discard, true), QStringLiteral("-"));
    }

    // Le plein écran montre un document : grisé sans lui, et rendu au mode standard avec le dernier (PhotoCraft #9349)
    void fullScreenNeedsDocument()
    {
        QSettings().setValue(QStringLiteral("dialogs/fullScreenSkip"), true);
        const Preferences saved = Preferences::load();
        const auto clean = qScopeGuard([saved] {
            QSettings().remove(QStringLiteral("dialogs/fullScreenSkip"));
            restorePreferences(saved);
        });
        for (const bool home : {true, false}) {
            Preferences p = saved;
            p.autoShowHome = home;
            p.save();
            MainWindow w;
            show(w);
            const auto enabled = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
            const auto check = [&](bool on) {
                QVERIFY(enabled("view.screenMode.standard"));
                QCOMPARE(enabled("view.screenMode.fullScreen"), on);
                QCOMPARE(enabled("view.screenMode.fullScreenWithMenuBar"), on);
            };
            check(false);
            QTest::keyClick(&w, Qt::Key_F);
            w.chooseScreenMode(1);
            QCOMPARE(w.screenMode(), 0);
            for (const int mode : {1, 2}) {
                w.newDocument(40, 30, true);
                check(true);
                w.chooseScreenMode(mode);
                QCOMPARE(w.screenMode(), mode);
                w.currentSession()->markSaved(QStringLiteral("/tmp/x.png"));
                w.command(QStringLiteral("file.close"))->trigger();
                QCOMPARE(w.documentArea()->count(), 0);
                QCOMPARE(w.screenMode(), 0);
                check(false);
                QCOMPARE(w.findChild<HomeScreen*>()->isVisible(), home);
            }
        }
    }

    // Taille de la zone de travail, Gris : 128 en couleurs indexées, en 16 bits et en 32 bits (PhotoCraft #14543, #25481)
    void canvasGrayInEveryFormat()
    {
        QSettings().remove(QStringLiteral("canvasSize"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("canvasSize")); });
        MainWindow w;
        show(w);
        for (const char* mode : {"rgb", "16", "32", "gray32", "indexed"}) {
            Session* s = w.newDocument(40, 30, true)->session();
            const QString which = QLatin1String(mode);
            s->changeWhole(which, [&](img::Document& d) {
                if (which == QLatin1String("indexed")) return img::convertMode(d, img::ColorMode::Indexed, true, "Fond");
                if (which == QLatin1String("gray32")) img::convertMode(d, img::ColorMode::Grayscale, true, "Fond");
                if (which != QLatin1String("rgb")) img::convertDepth(d, which == QLatin1String("16") ? img::SampleType::U16 : img::SampleType::F32, true, "Fond", "Fond");
                return true;
            }, [&](img::Document d) { s->replaceColors(std::move(d), which); });
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QComboBox*>(QStringLiteral("canvasUnit"))->setCurrentIndex(1);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth"))->setValue(200);
                dlg->findChild<QComboBox*>(QStringLiteral("canvasColor"))->setCurrentIndex(4);
                dlg->accept();
            });
            w.command(QStringLiteral("image.canvasSize"))->trigger();
            QVERIFY(s->doc().width() > 40);
            QCOMPARE(s->render().pixelColor(0, 0), QColor(128, 128, 128));
            if (img::linearLight(s->doc().color.format)) {
                std::vector<float> px(size_t(s->doc().color.format.channels()));
                const img::Layer& l = s->doc().layer(0);
                img::readNative(l.pixels, s->doc().color, img::Rect{-l.x, -l.y, 1, 1}, px.data());
                if (which == QLatin1String("32")) QVERIFY2(std::abs(px[0] - 0.2159f) < 0.001f, qPrintable(QString::number(px[0])));
            }
            s->markSaved(QStringLiteral("/tmp/x.png"));
        }
    }
};

static const UiTestsIn<UiTest403Fichiers> registered;

#include "test_403_fichiers.moc"
