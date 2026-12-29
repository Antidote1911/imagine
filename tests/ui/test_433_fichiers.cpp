#include "common.h"

#include "core/colormode.h"
#include "core/numexpr.h"
#include "core/psd/psd.h"
#include "core/psd/psdfile.h"
#include "fieldcalc.h"
#include "i18n.h"
#include "menukeys.h"
#include "recordedstate.h"
#include "scaledslider.h"
#include "unitspin.h"
#include "variablesdialogs.h"

// Nouveautés de PhotoCraft de la fin décembre : entrée transparente, image fusionnée d'un PSD, variables, lettres d'accès
class UiTest433Fichiers : public UiTests {
    Q_OBJECT

    // Une ligne de pixels à droite d'un trou, en Couleurs indexées avec un cache
    static img::Document indexed(std::array<float, 3> matte)
    {
        img::Document d(4, 1);
        d.addLayer("Calque");
        d.layer(0).pixels.fillRect({1, 0, 1, 1}, {255, 0, 0, 255});
        d.layer(0).pixels.fillRect({2, 0, 1, 1}, {0, 0, 255, 255});
        d.layer(0).pixels.fillRect({3, 0, 1, 1}, {60, 60, 60, 60}); // blanc à moitié montré
        img::IndexedOptions o;
        o.palette = img::PaletteKind::Exact;
        o.forced = img::ForcedColors::None;
        o.dither = img::DitherKind::None;
        o.matte = matte;
        if (!img::convertToIndexed(d, o, "Index", "Fond")) return img::Document(1, 1);
        return d;
    }
    // La vraie image fusionnée est-elle dans ce fichier ?
    static std::optional<bool> merged(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        const QByteArray b = file.readAll();
        const auto f = img::psd::parseFile({reinterpret_cast<const uint8_t*>(b.constData()), size_t(b.size())});
        const auto* version = f.resource(1057);
        return version && version->data->size() > 4 ? std::optional((*version->data)[4] != 0) : std::nullopt;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // L'entrée transparente a la couleur du cache, blanche sans lui, et un pixel opaque ne la prend plus (PhotoCraft #29063)
    void transparentEntryIsTheMatte()
    {
        img::Document d = indexed({0.6f, 0.6f, 0.6f});
        QVERIFY(d.color.table && d.color.table->transparent >= 0);
        const int clear = d.color.table->transparent;
        const img::Rgb8 gray{153, 153, 153};
        QCOMPARE(d.color.table->colors[size_t(clear)], gray);
        QVERIFY(img::opaqueEntry(*d.color.table, gray) != std::optional(gray));
        // Le panneau Infos
        img::Document painted = d;
        painted.layer(0).pixels.fillRect({1, 0, 1, 1}, {153, 153, 153, 255});
        QVERIFY(img::entryAt(painted, 1, 0) != std::optional(clear));
        QCOMPARE(img::entryAt(painted, 0, 0), std::optional(clear));
        // Table des couleurs
        img::ColorTable table = *painted.color.table;
        table.colors[0] = {1, 2, 3};
        QVERIFY(img::setColorTable(painted, table));
        QCOMPARE(int(painted.layer(0).pixelAt(1, 0).a), 255);
        QCOMPARE(int(painted.layer(0).pixelAt(0, 0).a), 0);
        // Sans cache
        img::Document plain(2, 1);
        plain.addLayer("Calque");
        plain.layer(0).pixels.fillRect({1, 0, 1, 1}, {255, 0, 0, 255});
        QVERIFY(img::convertToIndexed(plain, img::IndexedOptions{}, "Index", "Fond"));
        QCOMPARE(plain.color.table->colors[size_t(plain.color.table->transparent)], (img::Rgb8{255, 255, 255}));
    }

    // La Forme d'historique : ni l'entrée transparente de la source, ni celle de la table d'aujourd'hui
    void historySourceKeepsOffTheTransparentEntry()
    {
        img::Document d = indexed({0.6f, 0.6f, 0.6f});
        const int clear = d.color.table->transparent;
        d.layer(0).pixels.fillRect({1, 0, 1, 1}, {153, 153, 153, 255});
        const img::IndexedSource same(d.layer(0), d.color, nullptr);
        QVERIFY(same.entry(1, 0) && *same.entry(1, 0) != clear);
        auto today = std::make_shared<img::ColorTable>(*d.color.table);
        const int blue = img::entryAt(d, 2, 0).value();
        today->transparent = blue;
        const img::IndexedSource source(d.layer(0), d.color, today);
        QVERIFY(source.entry(2, 0) && *source.entry(2, 0) != blue);
        img::DocumentColor color = d.color;
        color.table = today;
        img::recordPaintedIndices(color, d.bounds(), d.layer(0), img::Layer(), same, [](int, int) { return true; }, d.bounds());
        QVERIFY(color.indices->at(2, 0) != blue);
    }

    // Un trou reste un trou quand la Table des couleurs perd une entrée transparente noire, aussi après .imagine
    void blackMatteKeepsTheHole()
    {
        img::Document d = indexed({0, 0, 0});
        QCOMPARE(d.color.table->colors[size_t(d.color.table->transparent)], (img::Rgb8{0, 0, 0}));
        QTemporaryDir dir;
        MainWindow w;
        Session* s = w.newDocument(4, 1, false)->session();
        s->doc() = d;
        QString error;
        QVERIFY2(s->writeNative(dir.filePath(QStringLiteral("trou.imagine")), error, false), qPrintable(error));
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("trou.imagine"))));
        for (img::Document* doc : {&d, &w.currentSession()->doc()}) {
            img::ColorTable table = *doc->color.table;
            table.transparent = -1;
            QVERIFY(img::setColorTable(*doc, table));
            QCOMPARE(int(doc->layer(0).pixelAt(0, 0).a), 0);
            QCOMPARE(int(doc->layer(0).pixelAt(1, 0).a), 255);
            // Un pixel que la table seule cache revient avec elle
            const int red = img::entryAt(*doc, 1, 0).value();
            table.transparent = red;
            QVERIFY(img::setColorTable(*doc, table));
            QCOMPARE(int(doc->layer(0).pixelAt(1, 0).a), 0);
            table.transparent = -1;
            QVERIFY(img::setColorTable(*doc, table));
            QCOMPARE(int(doc->layer(0).pixelAt(1, 0).a), 255);
            QCOMPARE(int(doc->layer(0).pixelAt(0, 0).a), 0);
        }
    }

    // Enregistrer garde l'image fusionnée que le PSD a, ou s'en passe comme lui ; Enregistrer sous suit la préférence (PhotoCraft #28449)
    void psdKeepsItsMergedImage()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([saved] { restorePreferences(saved); });
        const auto prefer = [](int choice) {
            Preferences p = Preferences::load();
            p.maximizePsd = choice;
            p.imagePreviews = 0;
            p.save();
        };
        QTemporaryDir dir;
        MainWindow w;
        int asked = 0;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) ++asked, box->button(QMessageBox::Yes)->click();
        });
        watch.start(5);
        for (const bool own : {true, false}) {
            const QString path = dir.filePath(own ? QStringLiteral("avec.psd") : QStringLiteral("sans.psd"));
            CanvasWidget* made = w.newDocument(20, 10, true);
            made->session()->addLayer();
            QString error;
            QVERIFY(psdfiles::write(path, made->session()->doc(), error, nullptr, own));
            QCOMPARE(merged(path), std::optional(own));
            for (const int choice : {0, 1, 2}) {
                prefer(choice);
                QVERIFY(w.openFile(path));
                CanvasWidget* c = w.currentCanvas();
                Session* s = c->session();
                QCOMPARE(s->doc().psdMerged, std::optional(own));
                s->addLayer();
                asked = 0;
                w.command(QStringLiteral("file.save"))->trigger();
                QVERIFY(!s->isModified());
                QCOMPARE(asked, 0);
                QCOMPARE(merged(path), std::optional(own));
                // Une copie ailleurs suit la préférence et ne change pas le choix du document
                const QString copy = dir.filePath(QStringLiteral("copie.psd"));
                QVERIFY(w.writeFile(c, copy, true));
                QCOMPARE(merged(copy), std::optional(choice != 1));
                QCOMPARE(asked, choice == 2 ? 1 : 0);
                QCOMPARE(s->doc().psdMerged, std::optional(own));
                // Sous un autre nom, la préférence, que les enregistrements suivants gardent, après Annuler aussi
                const QString other = dir.filePath(QStringLiteral("autre%1%2.psd").arg(own).arg(choice));
                s->addLayer();
                imageio::WriteOptions as;
                QVERIFY(w.writeFile(c, other, false, nullptr, &as));
                QCOMPARE(merged(other), std::optional(choice != 1));
                prefer(choice == 1 ? 0 : 1);
                s->undo();
                w.command(QStringLiteral("file.save"))->trigger();
                QVERIFY(!s->isModified());
                QCOMPARE(merged(other), std::optional(choice != 1));
                // Un enregistrement qui échoue ne change rien
                QString why;
                QVERIFY(!w.writeFile(c, dir.filePath(QStringLiteral("absent/x.psd")), false, &why, &as));
                QCOMPARE(s->doc().psdMerged, std::optional(choice != 1));
            }
        }
        // Un PSD sans calque a toujours son image ; un PSB suit la préférence
        prefer(1);
        CanvasWidget* flat = w.newDocument(20, 10, true);
        QVERIFY(w.writeFile(flat, dir.filePath(QStringLiteral("plat.psd")), false));
        QCOMPARE(flat->session()->doc().psdMerged, merged(dir.filePath(QStringLiteral("plat.psd"))));
        QVERIFY(w.writeFile(flat, dir.filePath(QStringLiteral("plat.psb")), false));
        QVERIFY(!flat->session()->doc().psdMerged);
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("plat.psb"))));
        QVERIFY(!w.currentSession()->doc().psdMerged);
    }

    // Développement RAW : Annuler, Rétablir et la réinitialisation changent l'image montrée, pas seulement les curseurs (PhotoCraft #33325)
    void rawUndoChangesThePicture()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 60, 40}, {90, 90, 90, 255});
        CameraRawDialog d(&w, s);
        d.show();
        const auto level = [&] { return d.image().isNull() ? -1 : d.image().pixelColor(d.image().width() / 2, d.image().height() / 2).green(); };
        QTRY_VERIFY_WITH_TIMEOUT(level() >= 0, 20000);
        const int before = level();
        img::CameraRaw p;
        p.exposure = 1.5f;
        d.setSettings(p);
        QTRY_VERIFY_WITH_TIMEOUT(level() > before + 20, 20000);
        QVERIFY(d.undo());
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(level() - before) <= 1, 20000);
        QVERIFY(d.redo());
        QTRY_VERIFY_WITH_TIMEOUT(level() > before + 20, 20000);
        d.resetToOpen();
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(level() - before) <= 1, 20000);
    }

    // Variables › Ensembles de données : la ligne choisie le reste sous un autre nom et sans une autre variable
    void variableRowStaysChosen()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 40, true)->session();
        for (int i = 0; i < 2; ++i) s->addLayer();
        VariablesDialog d(&w, s, VariablesDialog::Page::Define, {});
        const char* names[] = {"Zoé", "Marc", "Anne"};
        for (int i = 0; i < 3; ++i) {
            d.selectLayer(i);
            d.setKind(img::VarKind::Visibility, true);
            d.setName(img::VarKind::Visibility, QString::fromUtf8(names[i]));
        }
        auto* table = d.findChild<QTreeWidget*>(QStringLiteral("variablesTable"));
        const auto chosen = [&] { return table->currentItem() ? table->currentItem()->text(0) : QString(); };
        d.setPage(VariablesDialog::Page::DataSets);
        d.newSet();
        QCOMPARE(chosen(), QStringLiteral("Anne")); // la première ligne de la table
        table->setCurrentItem(table->findItems(QStringLiteral("Marc"), Qt::MatchExactly).value(0));
        QCOMPARE(chosen(), QStringLiteral("Marc"));
        d.setPage(VariablesDialog::Page::Define);
        d.selectLayer(1);
        d.setName(img::VarKind::Visibility, QStringLiteral("Yves"));
        d.setPage(VariablesDialog::Page::DataSets);
        QCOMPARE(chosen(), QStringLiteral("Yves"));
        d.setPage(VariablesDialog::Page::Define);
        d.selectLayer(0);
        d.setKind(img::VarKind::Visibility, false);
        d.setPage(VariablesDialog::Page::DataSets);
        QCOMPARE(chosen(), QStringLiteral("Yves"));
        QCOMPARE(d.findChild<QComboBox*>(QStringLiteral("variablesValueName"))->currentText(), QStringLiteral("Yves"));
        // Sa valeur est bien celle que la boîte change
        d.findChild<QRadioButton*>(QStringLiteral("variablesValueInvisible"))->click();
        QVERIFY(!d.state().dataSets[0].get("Yves")->visible && d.state().dataSets[0].get("Anne")->visible);
        d.setPage(VariablesDialog::Page::Define);
        d.selectLayer(1);
        d.setKind(img::VarKind::Visibility, false);
        d.setPage(VariablesDialog::Page::DataSets);
        QCOMPARE(chosen(), QStringLiteral("Anne"));
    }

    // Tout fermer sur plusieurs documents dont un seul modifié offre la case ; sur un seul document, non (PhotoCraft #29990)
    void applyToAllForASingleChangedDocument()
    {
        MainWindow w;
        w.show();
        QStringList offers;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            offers << (box->checkBox() ? QStringLiteral("+") : QStringLiteral("-"));
            box->button(QMessageBox::Discard)->click();
        });
        watch.start(5);
        const auto change = [](CanvasWidget* c) {
            c->session()->doc().layer(0).pixels.fillRect({0, 0, 5, 5}, {255, 0, 0, 255});
            c->session()->commit(QStringLiteral("Remplir"));
        };
        const auto run = [&](const char* id, int documents) {
            for (int i = 0; i < documents; ++i) {
                CanvasWidget* c = w.newDocument(20, 20, true);
                if (i == 0) change(c);
            }
            offers.clear();
            w.command(QLatin1String(id))->trigger();
            const QString out = offers.join(QString());
            offers.clear();
            w.command(QStringLiteral("file.closeAll"))->trigger();
            return out;
        };
        QCOMPARE(run("file.closeAll", 3), QStringLiteral("+"));
        QCOMPARE(run("file.closeAll", 1), QStringLiteral("-"));
        QCOMPARE(run("file.closeOthers", 3), QStringLiteral("+"));
        QCOMPARE(run("file.closeOthers", 2), QStringLiteral("-"));
        QCOMPARE(w.documentArea()->count(), 0);
    }

    // Nouvel espace de travail : revenir au champ Nom par Tab prend tout son texte, un clic y pose le point d'insertion
    // (PhotoCraft #29141) ; Supprimer l'espace de travail : Alt et une lettre pour la liste et le bouton (#30180)
    void workspaceDialogsFromTheKeyboard()
    {
        MainWindow w;
        w.show();
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("workspaceName"));
            QVERIFY(name && !name->text().isEmpty());
            const auto focus = [](QWidget* to, Qt::FocusReason why) {
                QFocusEvent in(QEvent::FocusIn, why);
                QApplication::sendEvent(to, &in);
            };
            name->deselect();
            focus(name, Qt::TabFocusReason);
            QCOMPARE(name->selectedText(), name->text());
            QTest::mouseClick(name, Qt::LeftButton, {}, QPoint(8, name->height() / 2));
            QVERIFY(!name->hasSelectedText());
            QCOMPARE(name->cursorPosition() <= 1, true);
            seen = true;
        });
        w.command(QStringLiteral("workspace.new"))->trigger();
        QVERIFY(seen);
        for (const char* language : {"fr", "en", "de"}) {
            const auto back = qScopeGuard([] { i18n::setLanguage(QStringLiteral("fr")); });
            i18n::setLanguage(QLatin1String(language));
            QString label, button;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* list = dlg->findChild<QComboBox*>(QStringLiteral("workspaceList"));
                for (auto* l : dlg->findChildren<QLabel*>())
                    if (l->buddy() == list) label = l->text();
                button = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->text();
                dlg->reject();
            });
            w.command(QStringLiteral("workspace.delete"))->trigger();
            if (language == std::string_view("fr")) QVERIFY(label.startsWith(QStringLiteral("&Espace")) && button == QStringLiteral("&Supprimer"));
            else QVERIFY(!label.isEmpty() && (language != std::string_view("de") || !label.contains(QLatin1Char('&'))));
        }
        const auto back = qScopeGuard([] { i18n::setLanguage(QStringLiteral("fr")); });
        i18n::setLanguage(QStringLiteral("en"));
        QCOMPARE(i18n::withAccessKey(QStringLiteral("Workspace:"), 'E', 'W'), QStringLiteral("&Workspace:"));
        QCOMPARE(i18n::withAccessKey(QStringLiteral("Delete"), 'S', 'D'), QStringLiteral("&Delete"));
        QCOMPARE(i18n::withAccessKey(QStringLiteral("Black & White…"), 'R', 'K'), QStringLiteral("Blac&k && White…"));
    }

    // Calque › Nouveau calque de réglage : une lettre par ligne, sans répétition en français (PhotoCraft #28268)
    void adjustmentLayerAccessKeys()
    {
        MainWindow w;
        w.newDocument(20, 20, true);
        QStringList letters;
        int rows = 0;
        const QMenu* menu = nullptr;
        for (QObject* o : w.command(QStringLiteral("layer.newAdjustmentLayer.levels"))->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
        QVERIFY(menu);
        for (const QAction* a : menu->actions()) {
            if (a->isSeparator()) continue;
            ++rows;
            const QKeySequence key = QKeySequence::mnemonic(a->text());
            QVERIFY2(!key.isEmpty(), qPrintable(a->text()));
            letters << key.toString();
        }
        QCOMPARE(rows, 19);
        letters.removeDuplicates();
        QCOMPARE(letters.size(), 19);
        QCOMPARE(QKeySequence::mnemonic(w.command(QStringLiteral("layer.newAdjustmentLayer.curves"))->text()), QKeySequence(Qt::ALT | Qt::Key_O));
    }

    // Un calcul se tape dans un champ numérique et s'applique à Entrée, à Tab ou au clic ailleurs (PhotoCraft #2252, #10729, #28392)
    void fieldsTakeCalculations()
    {
        const std::pair<const char*, double> sums[] = {{"1920/2", 960}, {"30+15", 45}, {"2+3*4", 14}, {"(2+3)*4", 20}, {"-2^2", -4}, {"2^3^2", 512},
                                                       {"2^-2", 0.25}, {"-12 + .5", -11.5}, {"10-5-2", 3}, {"+50", 50}};
        for (const auto& [text, value] : sums) QVERIFY2(img::evaluateArithmetic(text) == std::optional(value), text);
        for (const char* text : {"", "1/0", "2+", "(2*3", "2 3", "2)", "inf", "nan+1", "pi*2", "1e999"}) QVERIFY2(!img::evaluateArithmetic(text), text);
        QVERIFY(!img::evaluateArithmetic(std::string(1000, '(')));

        FieldCalc::install();
        QWidget box;
        QHBoxLayout row(&box);
        QDoubleSpinBox real;
        real.setRange(0, 5000);
        QSpinBox whole;
        whole.setRange(1, 100);
        whole.setSuffix(QStringLiteral(" %"));
        UnitSpin length(2);
        length.setRange(0, 100000);
        length.setUnit(0);
        length.resolution = [] { return 100.0; };
        for (QWidget* f : {static_cast<QWidget*>(&real), static_cast<QWidget*>(&whole), static_cast<QWidget*>(&length)}) row.addWidget(f);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        const QLocale comma(QLocale::French, QLocale::France), dot(QLocale::English, QLocale::UnitedStates);
        const auto typed = [&](auto& field, const QLocale& region, const char* text, Qt::Key end = Qt::Key_Return) {
            field.setLocale(region);
            field.setValue(7);
            field.setFocus();
            field.selectAll();
            QTest::keyClicks(&field, QString::fromLatin1(text));
            QTest::keyClick(&field, end);
            return double(field.value());
        };
        QCOMPARE(typed(real, dot, "1920/2"), 960.0);
        QCOMPARE(typed(real, comma, "1,5+2.0"), 3.5);
        QCOMPARE(typed(real, comma, "10/4", Qt::Key_Tab), 2.5);
        QCOMPARE(typed(real, dot, "4000*2"), 5000.0); // la limite la plus proche
        QCOMPARE(typed(real, dot, "3+abc4"), 7.0); // les lettres se perdent
        QCOMPARE(typed(whole, dot, "50/4"), 13.0);
        QCOMPARE(typed(whole, dot, "50+10"), 60.0);
        QCOMPARE(typed(whole, dot, "50-90"), 1.0);
        QCOMPARE(typed(length, dot, "1in+20"), 2100.0); // un nombre ajouté prend l'unité du premier
        // Le champ garde le calcul jusqu'à sa validation, et rend sa valeur s'il ne se calcule pas
        real.setValue(7);
        real.setFocus();
        real.selectAll();
        QTest::keyClicks(&real, QStringLiteral("5/2"));
        QCOMPARE(real.text(), QStringLiteral("5/2"));
        whole.setFocus();
        QCOMPARE(real.value(), 2.5);
        QCOMPARE(typed(real, dot, "8/0"), 8.0);
    }

    // Un double-clic sur le curseur d'un réglage, d'un filtre ou d'un masque remet la valeur d'origine (PhotoCraft #3099)
    void doubleClickBringsASliderHome()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 40, true);
        const auto home = [&](const char* command, double away, double expected) {
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* slider = dlg->findChild<ScaledSlider*>();
                auto* field = dlg->findChild<QDoubleSpinBox*>();
                if (slider && field) {
                    field->setValue(away);
                    const double moved = field->value();
                    QTest::mouseDClick(slider, Qt::LeftButton, {}, QPoint(2, slider->height() / 2));
                    QTest::mouseRelease(slider, Qt::LeftButton, {}, QPoint(2, slider->height() / 2));
                    seen = moved == away && field->value() == expected && !slider->isSliderDown();
                    if (!seen) qWarning() << command << moved << field->value();
                }
                dlg->reject();
            });
            w.command(QLatin1String(command))->trigger();
            return seen;
        };
        QVERIFY(home("image.adjustments.posterize", 90, 4));
        QVERIFY(home("image.adjustments.exposure", 3, 0));
        QVERIFY(home("filter.blur.surfaceBlur", 40, 5));

        // La densité d'un masque : une seule étape d'historique, comme un glissement
        Session* s = canvas->session();
        auto* panel = w.propertiesPanel();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        if (!s->chosenMask()) w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QCOMPARE(panel->kind(), QStringLiteral("Réglage"));
        auto* tabs = panel->findChild<QTabBar*>(QStringLiteral("invertTabs"));
        QVERIFY(tabs);
        tabs->setCurrentIndex(1);
        s->setMaskProperties(0.3f, 0, true);
        panel->kind();
        auto* density = panel->findChild<ScaledSlider*>(QStringLiteral("maskDensity"));
        QVERIFY(density);
        QTRY_COMPARE(density->value(), 30);
        const int steps = s->history().count();
        QTest::mouseDClick(density, Qt::LeftButton, {}, QPoint(2, density->height() / 2));
        QTest::mouseRelease(density, Qt::LeftButton, {}, QPoint(2, density->height() / 2));
        QCOMPARE(s->chosenMask()->density, 1.0f);
        QVERIFY(s->history().count() <= steps + 1);
    }

    // Fluidité : Ctrl+Z et Ctrl+Maj+Z défont et refont la déformation depuis un champ de nombre (PhotoCraft #4134)
    void liquifyUndoFromANumberField()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        canvas->session()->addLayer();
        canvas->session()->fill({200, 0, 0, 255}, {}, QStringLiteral("Remplir"));
        bool undone = false, redone = false, kept = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* view = dlg->findChild<QWidget*>(QStringLiteral("liquifyView"));
            auto* recorded = dynamic_cast<RecordedState*>(dlg);
            auto* field = dlg->findChild<QDoubleSpinBox*>();
            auto* whole = dlg->findChild<QSpinBox*>();
            QAbstractSpinBox* number = field ? static_cast<QAbstractSpinBox*>(field) : whole;
            if (view && recorded && number) {
                const std::string rest = recorded->recordedState();
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("liquifySize"))->setValue(60);
                const QPoint middle = view->rect().center();
                QTest::mousePress(view, Qt::LeftButton, {}, middle);
                for (int k = 1; k <= 10; ++k) QTest::mouseMove(view, middle + QPoint(6 * k, 0));
                QTest::mouseRelease(view, Qt::LeftButton, {}, middle + QPoint(60, 0));
                const std::string warped = recorded->recordedState();
                number->setFocus();
                const QString text = number->text();
                QTest::keyClick(number, Qt::Key_Z, Qt::ControlModifier);
                undone = warped != rest && recorded->recordedState() == rest;
                if (!undone) qWarning() << "déformé" << (warped != rest);
                QTest::keySequence(number, QKeySequence::Redo);
                redone = recorded->recordedState() == warped;
                kept = number->text() == text;
            }
            dlg->reject();
        });
        w.command(QStringLiteral("filter.liquify"))->trigger();
        QVERIFY(undone);
        QVERIFY(redone && kept);
    }

    // Aplatir l'image agit aussi sur un seul calque qui n'est pas l'Arrière-plan : le blanc prend la place du vide (PhotoCraft #1238)
    void flattenImageWithASingleLayer()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(20, 20, false);
        Session* s = canvas->session();
        QVERIFY(!s->doc().hasBackground());
        s->doc().layer(0).pixels.fillRect({0, 0, 10, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Moitié"));
        const int steps = s->history().count();
        w.command(QStringLiteral("layer.flattenImage"))->trigger();
        QVERIFY(s->doc().layerCount() == 1 && s->doc().hasBackground());
        QCOMPARE(s->doc().layer(0).pixelAt(5, 5), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(s->doc().layer(0).pixelAt(15, 5), (img::Rgba8{255, 255, 255, 255}));
        QCOMPARE(s->history().count(), steps + 1);
        w.command(QStringLiteral("layer.flattenImage"))->trigger(); // l'Arrière-plan seul reste tel quel
        QCOMPARE(s->history().count(), steps + 1);
    }

    // Les menus au clavier : Alt et la lettre d'un titre l'ouvrent, la lettre d'une ligne la lance (PhotoCraft #4988), et Alt
    // relâché après un zoom à la molette ne donne pas le clavier à la barre (#8679)
    void menusFromTheKeyboard()
    {
        QMenu some;
        QAction* open = some.addAction(QStringLiteral("Ouvrir"));
        QAction* go = some.addAction(QStringLiteral("Sortir"));
        QAction* marked = some.addAction(QStringLiteral("Ro&uvrir\tCtrl+O"));
        QAction* ideograms = some.addAction(QStringLiteral("文件"));
        const auto letters = MenuKeys::letters(some.actions());
        QCOMPARE(letters.value(open), QChar('O'));
        QCOMPARE(letters.value(go), QChar('S'));
        QCOMPARE(letters.value(marked), QChar('U'));
        QVERIFY(letters.value(ideograms).isNull());
        QCOMPARE(MenuKeys::marked(QStringLiteral("Tout ouvrir\tCtrl+O"), QChar('O')), QStringLiteral("Tout &ouvrir\tCtrl+O"));
        QCOMPARE(MenuKeys::marked(marked->text(), QChar('U')), marked->text());

        MainWindow w;
        CanvasWidget* canvas = w.newDocument(20, 20, false);
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QMenuBar* bar = w.findChild<QMenuBar*>();
        QVERIFY(bar && MenuKeys::of(bar));
        const auto titles = MenuKeys::letters(bar->actions());
        QSet<QChar> once(titles.cbegin(), titles.cend());
        QCOMPARE(int(once.size()), int(titles.size()));
        QCOMPARE(int(titles.size()), int(bar->actions().size()));
        QAction* rulers = w.command(QStringLiteral("view.rulers"));
        QAction* view = nullptr;
        for (QAction* a : bar->actions())
            if (a->menu() && a->menu()->actions().contains(rulers)) view = a;
        QVERIFY(view);
        const auto key = [](QChar c) { return Qt::Key(c.unicode()); };
        canvas->setFocus();
        QVERIFY(!MenuKeys::of(bar)->underlines());
        QTest::keyPress(canvas, Qt::Key_Alt, Qt::AltModifier);
        QVERIFY(MenuKeys::of(bar)->underlines());
        QTest::keyClick(canvas, key(titles.value(view)), Qt::AltModifier);
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QTRY_COMPARE(QApplication::activePopupWidget(), view->menu());
        const bool shown = rulers->isChecked();
        const QChar letter = MenuKeys::letters(view->menu()->actions()).value(rulers);
        QVERIFY(!letter.isNull());
        QTest::keyClick(view->menu(), key(letter));
        QTRY_VERIFY(!QApplication::activePopupWidget());
        QCOMPARE(rulers->isChecked(), !shown);
        // F10, puis Échap
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_F10);
        QTRY_VERIFY(bar->hasFocus());
        QTest::keyClick(bar, Qt::Key_Escape);
        QTRY_VERIFY(!bar->hasFocus());
        // Un appui bref sur Alt, puis Alt + molette
        canvas->setFocus();
        QTest::keyPress(canvas, Qt::Key_Alt, Qt::AltModifier);
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QTRY_VERIFY(bar->hasFocus());
        QTest::keyClick(bar, Qt::Key_Escape);
        QTRY_VERIFY(!bar->hasFocus());
        canvas->setFocus();
        QTest::keyPress(canvas, Qt::Key_Alt, Qt::AltModifier);
        const QPointF at = canvas->rect().center();
        QWheelEvent turn(at, canvas->mapToGlobal(at), {}, {0, 120}, Qt::NoButton, Qt::AltModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(canvas, &turn);
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QVERIFY(!bar->hasFocus());
    }
};

static const UiTestsIn<UiTest433Fichiers> registered;
#include "test_433_fichiers.moc"
