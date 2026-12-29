#include "common.h"

#include "colorpanel.h"
#include "savewebdialog.h"
#include "titlebar.h"
#include "toolbox.h"

// Préférences d'interface de PhotoCraft qui manquaient, et règles de fichiers du même passage
class UiTest431Reglages : public UiTests {
    Q_OBJECT

    // Une case de Préférences › Interface, cochée ou non, puis OK
    static bool choose(MainWindow& w, const char* name, bool on)
    {
        bool found = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (auto* box = dlg->findChild<QCheckBox*>(QLatin1String(name))) {
                found = box->isEnabled() && !box->toolTip().isEmpty();
                box->setChecked(on);
            }
            dlg->accept();
        });
        w.command(QStringLiteral("edit.preferences.interface"))->trigger();
        return found;
    }
    // TIFF non compressé, gris 8 bits, de 1 × 1 pixel et samples couches
    static QByteArray tiff(int samples)
    {
        QByteArray out("II\x2a\0\x08\0\0\0", 8);
        const auto u16 = [&](int v) { out.append(char(v & 255)).append(char(v >> 8)); };
        const auto u32 = [&](int v) { u16(v & 0xffff), u16(v >> 16); };
        const int tags = 10, pixels = 8 + 2 + tags * 12 + 4, kinds = pixels + samples + samples % 2, depths = kinds + 2 * (samples - 1);
        u16(tags);
        const auto tag = [&](int id, int type, int count, int value) { u16(id), u16(type), u32(count), u32(value); };
        tag(256, 3, 1, 1), tag(257, 3, 1, 1), tag(258, 3, samples, depths), tag(259, 3, 1, 1), tag(262, 3, 1, 1);
        tag(273, 4, 1, pixels), tag(277, 3, 1, samples), tag(278, 3, 1, 1), tag(279, 4, 1, samples), tag(338, 3, samples - 1, kinds);
        u32(0);
        for (int i = 0; i < samples + samples % 2; ++i) out.append(char(i));
        for (int i = 1; i < samples; ++i) u16(0); // sans rôle dit
        for (int i = 0; i < samples; ++i) u16(8);
        return out;
    }

private slots:
    // « Curseurs de couleur dynamiques » décochée : des pistes unies
    void dynamicSliders()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([saved] {
            restorePreferences(saved);
            ColorPanel::dynamicSliders = saved.dynamicColorSliders;
        });
        QVERIFY(Preferences().dynamicColorSliders);
        MainWindow w;
        w.show();
        w.showPanel(QStringLiteral("color"));
        auto* panel = w.findChild<ColorPanel*>();
        panel->setMode(ColorPanel::RgbSliders);
        panel->setColor(QColor(0, 0, 0));
        const auto ends = [&] {
            const QImage track = panel->findChild<QWidget*>(QStringLiteral("colorTrack0"))->grab().toImage();
            return std::pair{track.pixelColor(8, 5), track.pixelColor(track.width() - 9, 5)};
        };
        QVERIFY(ends().second.red() > 200 && ends().first.red() < 40);
        QVERIFY(choose(w, "prefsDynamicColorSliders", false));
        QCOMPARE(ends().first, ends().second);
        QVERIFY(choose(w, "prefsDynamicColorSliders", true));
        QVERIFY(ends().first != ends().second);
    }

    // « Afficher le nom du fichier dans la barre de titre » décochée : l'application seule, et le point d'un document modifié
    void fileNameInTitle()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([saved] { restorePreferences(saved); });
        QVERIFY(Preferences().showFileNameInTitle);
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        QVERIFY2(w.windowTitle().contains(s->title()), qPrintable(w.windowTitle()));
        QVERIFY(choose(w, "prefsFileNameInTitle", false));
        QVERIFY2(w.windowTitle().startsWith(QStringLiteral("Imagine")) && !w.windowTitle().contains(s->title()), qPrintable(w.windowTitle()));
        s->doc().activeLayer()->pixels.fillRect({0, 0, 5, 5}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Remplir"));
        QTRY_COMPARE(w.windowTitle(), QStringLiteral("Imagine  \u2022"));
        QVERIFY(choose(w, "prefsFileNameInTitle", true));
        QVERIFY(w.windowTitle().contains(s->title()));
    }

    // « Utiliser la barre de titre du système » : au lancement suivant, le cadre du système, et la barre ne garde que les menus
    void systemTitleBar()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([saved] { restorePreferences(saved); });
        {
            MainWindow w;
            w.show();
            QVERIFY(w.windowFlags() & Qt::FramelessWindowHint);
            QVERIFY(w.findChild<CaptionButton*>()->isVisible());
            QVERIFY(choose(w, "prefsSystemTitleBar", true));
            QVERIFY(w.windowFlags() & Qt::FramelessWindowHint);
        }
        MainWindow w;
        w.show();
        w.newDocument(20, 20, true);
        QVERIFY(!(w.windowFlags() & Qt::FramelessWindowHint));
        for (auto* b : w.findChildren<CaptionButton*>()) QVERIFY(!b->isVisible());
        auto* bar = w.findChild<TitleBar*>();
        QVERIFY(bar->isVisible() && bar->menus()->isVisible());
        for (auto* l : bar->findChildren<QLabel*>()) QVERIFY(!l->isVisible());
        QVERIFY(!w.windowTitle().isEmpty()); // pour la barre du système
    }

    // Enregistrer pour le web commence dans le dossier de la dernière exportation réussie, sinon à côté du document
    void saveForWebFolder()
    {
        QTemporaryDir home, other;
        const QVariant last = QSettings().value(QStringLiteral("export/lastFolder"));
        const auto restore = qScopeGuard([last] { last.isValid() ? QSettings().setValue(QStringLiteral("export/lastFolder"), last) : QSettings().remove(QStringLiteral("export/lastFolder")); });
        QSettings().remove(QStringLiteral("export/lastFolder"));
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(20, 10, true);
        QVERIFY(w.writeFile(canvas, home.filePath(QStringLiteral("photo.imagine"))));
        canvas->session()->setSaveFolder({});
        const auto start = [&](const QString& target) {
            QString dir;
            QTimer::singleShot(0, &w, [&] {
                auto* d = qobject_cast<SaveForWebDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                QTimer::singleShot(0, d, [&] {
                    if (auto* files = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) dir = files->directory().absolutePath(), files->reject();
                });
                QMetaObject::invokeMethod(d, [d] { d->findChild<QPushButton*>(QStringLiteral("webSave"))->click(); });
                if (target.isEmpty()) d->reject();
                else d->save(target);
            });
            w.command(QStringLiteral("file.export.saveForWebLegacy"))->trigger();
            return dir;
        };
        QCOMPARE(start(other.filePath(QStringLiteral("a.gif"))), home.path());
        QCOMPARE(QSettings().value(QStringLiteral("export/lastFolder")).toString(), other.path());
        QCOMPARE(start({}), other.path());
    }

    // Un TIFF de plus de 53 couches supplémentaires dit combien il en laisse
    void tiffExtraSamples()
    {
        QTemporaryDir dir;
        const auto read = [&](int samples) {
            const QByteArray b = tiff(samples);
            img::FlatImage out;
            std::string why;
            const bool ok = img::decodeTiff(std::vector<uint8_t>(b.begin(), b.end()), out, why);
            return ok ? std::pair{int(out.extras.size()), out.warnings} : std::pair{-1, std::vector<std::string>{why}};
        };
        QCOMPARE(read(54).first, 53);
        QVERIFY(read(54).second.empty());
        QCOMPARE(read(55).first, 53);
        QCOMPARE(read(55).second, (std::vector<std::string>{img::translate("core", "Une couche supplémentaire du TIFF n'a pas été importée : un document en garde 53.")}));
        const auto many = read(60).second;
        QCOMPARE(many.size(), size_t(1));
        QVERIFY(QString::fromStdString(many[0]).startsWith(QLatin1Char('6')));
    }

    // Rechercher : la commande dont c'est le nom même passe devant, son nom anglais compris
    void exactNameFirst()
    {
        std::vector<SearchEntry> entries;
        const auto add = [&](const char* title, const char* english, bool enabled = true) {
            SearchEntry e;
            e.title = QString::fromUtf8(title), e.english = QString::fromUtf8(english), e.enabled = enabled;
            entries.push_back(std::move(e));
        };
        add("Fill", "Autre chose");
        add("Fillet", "Un nom");
        add("Remplir…", "Fill…");
        add("Zone", "Fill Opacity");
        const auto first = [&](const char* q) { return searchMatches(entries, QString::fromUtf8(q)).at(0); };
        QCOMPARE(searchMatches(entries, QStringLiteral("fill")), (std::vector<int>{0, 2, 1, 3}));
        QCOMPARE(first("remplir"), 2);
        entries[0].enabled = false; // une commande grisée reste après les autres
        QCOMPARE(searchMatches(entries, QStringLiteral("fill")), (std::vector<int>{2, 1, 3, 0}));
        MainWindow w;
        w.newDocument(20, 20, true);
        const auto all = w.searchEntries();
        for (const auto& [query, id] : {std::pair{"levels", "image.adjustments.levels"}, {"curves", "image.adjustments.curves"}, {"canvas size", "image.canvasSize"}}) {
            const auto m = searchMatches(all, QString::fromUtf8(query));
            QVERIFY(!m.empty());
            QCOMPARE(all[size_t(m[0])].id, QString::fromUtf8(id));
        }
    }
};

static const UiTestsIn<UiTest431Reglages> registered;
#include "test_431_reglages.moc"
