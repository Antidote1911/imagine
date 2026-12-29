#include "common.h"

#include "gradienteditor.h"
#include "gradientpicker.h"
#include "preferences.h"
#include "propertiespanel.h"
#include "savewebdialog.h"

// Couleurs, Appliquer une image et Opérations, nom de fichier hors de l'Unicode, couleur d'une disposition de repères, dégradé
// prédéfini dans Propriétés, tranche trop grande pour le Web : treizième passage
class UiTest420Fichiers : public UiTests {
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

private slots:
    // Couleurs : la désaturation du moniteur, son champ et ses jeux ; le menu Réglages en groupes (PhotoCraft #14244, #14229)
    void monitorDesaturation()
    {
        const img::ColorSettings was = img::colorSettings();
        const auto back = qScopeGuard([was] {
            img::colorSettings() = was;
            colorui::saveSettings();
        });
        img::colorSettings() = {};
        QTimer::singleShot(0, qApp, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([d] { d->accept(); });
            auto* on = d->findChild<QCheckBox*>(QStringLiteral("desaturateOn"));
            auto* percent = d->findChild<QSpinBox*>(QStringLiteral("desaturate"));
            auto* preset = combo(d, "preset");
            QVERIFY(on && !on->isChecked() && percent->isEnabled() && percent->value() == 20 && d->focusWidget() == percent);
            const QStringList names = texts(preset);
            QCOMPARE(names.mid(0, 3), (QStringList{QStringLiteral("Personnalisé"), QStringLiteral("—"), QStringLiteral("Autre")}));
            QCOMPARE(names.count(QStringLiteral("—")), 3);
            QVERIFY(!(preset->model()->flags(preset->model()->index(2, 0)) & Qt::ItemIsEnabled));
            QCOMPARE(names[names.indexOf(QStringLiteral("Europe - Usage général 3")) - 1], QStringLiteral("—"));
            QCOMPARE(names[names.indexOf(QStringLiteral("Japon - Couleurs pour journaux")) - 1], QStringLiteral("—"));
            QVERIFY(names.contains(QStringLiteral("Japon - Couleurs pour publicité de magazine")));
            percent->setValue(35); // une valeur saisie coche la case
            QVERIFY(on->isChecked());
            QCOMPARE(preset->currentIndex(), 0);
            preset->setCurrentIndex(preset->findData(QStringLiteral("Europe Prepress 3")));
            QVERIFY(!on->isChecked() && percent->value() == 20);
            percent->setValue(60);
            capture(d, "420-couleurs.png");
        });
        const auto chosen = colorui::askColorSettings(nullptr);
        QVERIFY(chosen && chosen->desaturateOn && chosen->desaturate == 60);
        img::colorSettings() = *chosen;
        colorui::saveSettings();
        img::colorSettings() = {};
        colorui::loadSettings();
        QVERIFY(img::colorSettings().desaturateOn && img::colorSettings().desaturate == 60);
    }

    // Appliquer une image : un calque seul sans Fusionné, l'arrière-plan sans transparence, un filet avant les couches alpha,
    // les documents dans leur ordre d'ouverture (PhotoCraft #14484)
    void applyImageSources()
    {
        MainWindow w;
        Session* s = w.newDocument(30, 20, true)->session();
        const QStringList colors{QStringLiteral("RVB"), QStringLiteral("Rouge"), QStringLiteral("Vert"), QStringLiteral("Bleu")};
        open(w, "image.applyImage", [&](QDialog* d) {
            QCOMPARE(texts(combo(d, "applyLayer")), QStringList{QStringLiteral("Arrière-plan")});
            QCOMPARE(texts(combo(d, "applyChannel")), colors);
            QCOMPARE(combo(d, "applyChannel")->currentIndex(), 0);
        });
        s->addLayer();
        s->doc().layer(1).name = "Haut";
        s->doc().channels.emplace_back().name = "Ciel";
        s->addMask(Session::MaskKind::RevealAll);
        s->setEditingMask(false);
        const QStringList alpha{QStringLiteral("—"), QStringLiteral("Ciel")};
        open(w, "image.applyImage", [&](QDialog* d) {
            auto* layer = combo(d, "applyLayer");
            QCOMPARE(texts(layer), (QStringList{QStringLiteral("Fusionné"), QStringLiteral("Haut"), QStringLiteral("Arrière-plan")}));
            QCOMPARE(texts(combo(d, "applyChannel")), colors + alpha);
            QCOMPARE(combo(d, "applyChannel")->currentIndex(), 0); // pas le filet
            layer->setCurrentIndex(1);
            QCOMPARE(texts(combo(d, "applyChannel")), (colors + QStringList{QStringLiteral("Masque de fusion"), QStringLiteral("Transparence")} + alpha));
            layer->setCurrentIndex(2);
            QCOMPARE(texts(combo(d, "applyChannel")), colors + alpha);
            d->findChild<QCheckBox*>(QStringLiteral("channelMask"))->setChecked(true);
            QCOMPARE(texts(combo(d, "channelMaskLayer")).value(1), QStringLiteral("—"));
            capture(d, "420-appliquer.png");
        });
        // Sans arrière-plan, Fusionné garde sa transparence
        w.newDocument(30, 20, false)->session()->addLayer();
        w.tools();
        auto* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        QVERIFY(tabs);
        open(w, "image.applyImage", [&](QDialog* d) { QVERIFY(texts(combo(d, "applyChannel")).contains(QStringLiteral("Transparence"))); });
    }

    // Opérations : Nouveau document en tête, Nouvelle couche au départ ; les sources ont la profondeur du document
    void calculationsSources()
    {
        MainWindow w;
        w.newDocument(30, 20, true)->session()->doc().color.format.sample = img::SampleType::U16;
        w.newDocument(30, 20, true);
        Session* s = w.newDocument(30, 20, true)->session();
        s->addLayer();
        open(w, "image.calculations", [&](QDialog* d) {
            QCOMPARE(combo(d, "calcSource1")->count(), 2); // sans le document en 16 bits
            auto* result = combo(d, "calcResult");
            QCOMPARE(texts(result), (QStringList{QStringLiteral("Nouveau document"), QStringLiteral("Nouvelle couche"), QStringLiteral("Sélection")}));
            QCOMPARE(result->currentIndex(), 1);
            QCOMPARE(texts(combo(d, "calcLayer1")).value(1), QStringLiteral("—"));
            result->setCurrentIndex(2);
            combo(d, "calcLayer2")->setCurrentIndex(0); // le calque actif est vide
            capture(d, "420-operations.png");
            d->accept();
        });
        QVERIFY(s->doc().hasSelection() && s->doc().channels.empty());
        open(w, "image.calculations", [&](QDialog* d) { QCOMPARE(combo(d, "calcResult")->currentIndex(), 2); }); // la destination revient
    }

    // Un nom que l'Unicode ne sait pas écrire : ni ouvert ni écrit sous un autre nom (PhotoCraft #6601)
    void namesOutsideUnicode()
    {
        QTemporaryDir dir;
        const QString lost = dir.filePath(QStringLiteral("a") + QChar(QChar::ReplacementCharacter) + QStringLiteral(".png"));
        MainWindow w;
        QString said;
        QTimer::singleShot(0, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            said = box->text();
            box->accept();
        });
        QVERIFY(!w.openFile(lost));
        QVERIFY2(said.contains(QStringLiteral("renommez le fichier")), qPrintable(said));
        CanvasWidget* c = w.newDocument(20, 20, true);
        QString why;
        QVERIFY(!w.writeFile(c, lost, false, &why));
        QVERIFY2(why.contains(QStringLiteral("sous un autre nom")), qPrintable(why));
        QVERIFY(QDir(dir.path()).entryList(QDir::Files).isEmpty());
        // Un fichier dont le nom contient vraiment ce caractère s'ouvre
        QImage im(8, 8, QImage::Format_RGB32);
        im.fill(Qt::red);
        QVERIFY(im.save(lost));
        QVERIFY(w.openFile(lost));
    }

    // Une disposition de repères prend la couleur choisie, qui devient celle des préférences ; les autres repères la gardent
    void guideLayoutColor()
    {
        const auto forget = qScopeGuard([kept = QSettings().value(QStringLiteral("prefs/guideColor"))] {
            QSettings().remove(QStringLiteral("dialogs/guideLayout"));
            if (kept.isValid()) QSettings().setValue(QStringLiteral("prefs/guideColor"), kept);
            else QSettings().remove(QStringLiteral("prefs/guideColor"));
        });
        QSettings().remove(QStringLiteral("dialogs/guideLayout"));
        MainWindow w;
        Session* s = w.newDocument(400, 300, true)->session();
        s->setGuides({{.vertical = true, .position = 33, .color = img::Rgba8{0, 0, 0, 255}}}, QStringLiteral("Repère"));
        open(w, "view.newGuideLayout", [&](QDialog* d) {
            combo(d, "guidePreset")->setCurrentIndex(2);
            auto* color = combo(d, "guideColor");
            QVERIFY(color);
            const int red = color->findText(QStringLiteral("Rouge"));
            QVERIFY(red > 0);
            color->setCurrentIndex(red);
            emit color->activated(red);
            QCOMPARE(s->doc().guides.back().color, (std::optional<img::Rgba8>{img::Rgba8{255, 0, 0, 255}})); // l'aperçu aussi
            capture(d, "420-reperes.png");
            d->accept();
        });
        QVERIFY(s->doc().guides.size() > 2);
        QCOMPARE(s->doc().guides.front().color, (std::optional<img::Rgba8>{img::Rgba8{0, 0, 0, 255}}));
        QCOMPARE(s->doc().guides.back().color, (std::optional<img::Rgba8>{img::Rgba8{255, 0, 0, 255}}));
        QCOMPARE(QSettings().value(QStringLiteral("prefs/guideColor")).value<QColor>(), QColor(255, 0, 0));
    }

    // Courbe de transfert de dégradé dans Propriétés : un dégradé prédéfini a son propre état ; Annuler n'en laisse pas (#20598)
    void gradientPresetIsItsOwnStep()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 40, true)->session();
        img::Adjustment map{.kind = img::Adjustment::Kind::GradientMap};
        img::setGradientMapColors(map, {0, 0, 0}, {1, 1, 1});
        s->newAdjustmentLayer(map, QStringLiteral("Dégradé 1"), QStringLiteral("Dégradé"));
        auto* panel = w.findChild<PropertiesPanel*>();
        QVERIFY(panel);
        QTRY_VERIFY(panel->findChild<QWidget*>(QStringLiteral("gradientStrip")));
        const auto now = [&] { return img::encodeAdjustment(*s->doc().activeLayer()->adjustment); };
        const int before = s->history().count();
        panel->findChild<QCheckBox*>(QStringLiteral("reverse"))->click();
        QTRY_COMPARE(s->history().count(), before + 1);
        const auto reversed = now();
        const auto edit = [&](bool keep) {
            QTimer::singleShot(0, &w, [&, keep] {
                auto* editor = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(editor && editor->objectName() == QStringLiteral("gradientEditor"));
                const auto& groups = GradientStore::instance().groups();
                const img::GradientPreset* pick = nullptr;
                const std::function<void(const std::vector<img::GradientGroup>&)> find = [&](const std::vector<img::GradientGroup>& all) {
                    for (const img::GradientGroup& g : all) {
                        find(g.subgroups);
                        for (const img::GradientPreset& p : g.items)
                            if (!pick && p.colors.size() >= 3 && std::ranges::all_of(p.colors, [](const auto& c) { return c.source == img::GradientPreset::Source::Rgb; })) pick = &p;
                    }
                };
                find(groups);
                QVERIFY(pick);
                emit editor->findChild<GradientPicker*>(QStringLiteral("gradientPresets"))->chosen(*pick);
                QTRY_VERIFY(now() != reversed); // en direct
                QTest::qWait(600);              // plus que le délai de l'historique
                QCOMPARE(s->history().count(), before + 1);
                if (keep) editor->accept();
                else editor->reject();
            });
            QTest::mouseClick(panel->findChild<QWidget*>(QStringLiteral("gradientStrip")), Qt::LeftButton);
        };
        edit(false);
        QTRY_VERIFY(now() == reversed);
        QTest::qWait(600);
        QCOMPARE(s->history().count(), before + 1);
        edit(true);
        QTRY_COMPARE(s->history().count(), before + 2);
        QVERIFY(now() != reversed);
        s->undo();
        QVERIFY(now() == reversed);
    }

    // Enregistrer pour le Web : une tranche plus grande que son format se dit avant d'écrire la première (PhotoCraft #12213)
    void webSliceTooLarge()
    {
        MainWindow w;
        Session* s = w.newDocument(120, 8, true)->session();
        s->addSlice(QRect(0, 0, 10, 8), QStringLiteral("Tranche"));
        QTemporaryDir dir;
        SaveForWebDialog d(&w, s);
        img::web::Settings webp = d.settings();
        webp.format = img::web::Format::Webp;
        d.setSettings(webp);
        d.setOutputSize(18000, 8); // 1500 puis 16500 pixels de large
        QString why;
        QVERIFY(!d.saveTo(dir.filePath(QStringLiteral("page.webp")), &why));
        QVERIFY2(why.contains(QStringLiteral("16383")) && why.contains(QStringLiteral("2")), qPrintable(why));
        QVERIFY(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
        webp.format = img::web::Format::Jpeg; // sa limite est plus haute
        d.setSettings(webp);
        QVERIFY(d.saveTo(dir.filePath(QStringLiteral("page.jpg")), &why));
    }
};

static const UiTestsIn<UiTest420Fichiers> registered;
#include "test_420_fichiers.moc"
