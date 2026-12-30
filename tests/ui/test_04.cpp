#include "common.h"

class UiTest04 : public UiTests {
    Q_OBJECT
private slots:
    void openTypeByLanguage()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(480, 280, true);
        Session* s = canvas->session();
        const auto command = [&w](const char* key) { return w.command(QStringLiteral("type.openType.") + QLatin1String(key)); };
        const auto menuOf = [](QAction* row) -> QMenu* {
            for (auto* object : row->associatedObjects())
                if (auto* menu = qobject_cast<QMenu*>(object)) return menu;
            return nullptr;
        };
        QAction* frac = command("fractions");
        QAction* swash = command("swash");
        QMenu* menu = menuOf(frac);
        QMenu* numerals = menuOf(command("numerals.default"));
        QMenu* sets = menuOf(command("stylisticSets.set1"));
        QVERIFY(menu && numerals && sets);
        QVERIFY(!menu->isEnabled());
        img::TextContent t;
        t.family = "Imagine Language Test";
        t.style = "Regular";
        t.text = "AB 1";
        t.size = 28;
        t.language = "en-US";
        t.m = {1, 0, 0, 1, 10, 70};
        const int english = s->newTextLayer(t);
        s->commitText(QStringLiteral("AB"));
        QTRY_VERIFY(swash->isEnabled()); // famille encore absente, pas de filtrage
        const int id = QFontDatabase::addApplicationFont(QStringLiteral(IMAGINE_TEST_FIXTURES "/opentype.ttf"));
        QVERIFY(id >= 0);
        const auto remove = qScopeGuard([id] { QFontDatabase::removeApplicationFont(id); });
        QTRY_VERIFY(!swash->isEnabled());
        QVERIFY(menu->isEnabled() && numerals->isEnabled() && sets->isEnabled());
        QVERIFY(frac->isEnabled() && command("ordinals")->isEnabled()); // GSUB et GPOS
        QVERIFY(command("standardLigatures")->isEnabled()); // clig sans liga
        QVERIFY(command("stylisticSets.set1")->isEnabled() && !command("stylisticSets.set2")->isEnabled());
        QVERIFY(command("numerals.default")->isEnabled() && command("numerals.proportionalLining")->isEnabled());
        QVERIFY(!command("numerals.tabularLining")->isEnabled() && !command("numerals.proportionalOldstyle")->isEnabled());
        t.language = "nl";
        t.m[5] = 160;
        const int dutch = s->newTextLayer(t);
        s->commitText(QStringLiteral("AB"));
        QTRY_VERIFY(!menu->isEnabled());
        QVERIFY(!numerals->isEnabled() && !sets->isEnabled());
        QVERIFY(!frac->isEnabled() && !command("numerals.default")->isEnabled());
        const int before = s->history().index();
        frac->trigger();
        QCOMPARE(s->history().index(), before);
        // Le calque néerlandais actif n'empêche pas celui en anglais d'offrir les fractions.
        s->setActiveLayer(english);
        s->toggleLayerSelected(dutch);
        QTRY_VERIFY(frac->isEnabled() && menu->isEnabled());
        frac->trigger();
        for (int i : {english, dutch}) QVERIFY(s->doc().layer(i).text->hasFeature(img::CharStyle::Frac));
        s->toggleLayerSelected(english);
        QTRY_VERIFY(!frac->isEnabled());
        // Le néerlandais choisi le premier : lui seul compte. Une suite de calques n'a pas d'ordre (PhotoCraft #32342)
        QCOMPARE(s->firstClickedLayer(), dutch);
        s->toggleLayerSelected(english);
        QApplication::processEvents();
        QCOMPARE(s->firstClickedLayer(), dutch);
        QVERIFY(!frac->isEnabled());
        s->setActiveLayer(0);
        s->setActiveLayer(dutch);
        s->selectLayerRange(english, {dutch, english});
        QCOMPARE(s->firstClickedLayer(), -1);
        QTRY_VERIFY(frac->isEnabled());
        s->setActiveLayer(0);
        s->setActiveLayer(dutch);
        QTRY_VERIFY(!frac->isEnabled());
        t.text = "AB AB";
        t.restyle(3, 5, [](img::CharStyle& st) { st.language = "en"; });
        s->setLayerText(dutch, t);
        s->commitText(QStringLiteral("Deux langues"));
        QTRY_VERIFY(frac->isEnabled());
        w.setTool(Tool::Type);
        QVERIFY(canvas->editTextLayer(dutch));
        canvas->setTextSelection(0, 2);
        QVERIFY(!frac->isEnabled());
        canvas->setTextSelection(5, 3);
        QVERIFY(frac->isEnabled());
        canvas->setTextCaret(1); // sans sélection, la commande vise tout le texte
        QVERIFY(frac->isEnabled());
        canvas->commitText();

        // Deux écritures dans une même plage. Le chiffre emprunte l'écriture précédente.
        t.text = "A1α";
        t.runs.clear();
        t.language = "en";
        s->setLayerText(dutch, t);
        s->commitText(QStringLiteral("Deux écritures"));
        QVERIFY(canvas->editTextLayer(dutch));
        QVERIFY(frac->isEnabled() && swash->isEnabled());
        canvas->setTextSelection(1, 2);
        QVERIFY(frac->isEnabled() && !swash->isEnabled());
        canvas->setTextSelection(2, 3);
        QVERIFY(swash->isEnabled() && !frac->isEnabled());
        QVERIFY(numerals->isEnabled() && !sets->isEnabled());
        canvas->commitText();
        // Une plage sans langue offre tout ce que la police sait faire, et rien d'autre (PhotoCraft #32343) ; un caractère que la
        // police ne couvre pas laisse les lignes disponibles.
        for (const bool language : {false, true}) {
            t.text = language ? "AЖ" : "AB";
            t.runs.clear();
            t.language = "nl";
            if (!language) t.restyle(1, 2, [](img::CharStyle& st) { st.language.clear(); });
            s->setLayerText(dutch, t);
            s->commitText(QStringLiteral("Repli"));
            QTRY_VERIFY(swash->isEnabled() && frac->isEnabled() && sets->isEnabled());
            QCOMPARE(command("titlingAlternates")->isEnabled(), language);
        }
    }

    void openTypeMenu()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 200, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "fifl ffi 1/2";
        t.family = "DejaVu Serif";
        t.size = 40;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const auto pixels = [&] {
            const img::Layer& l = s->doc().layer(layer);
            const img::Rect b = img::contentBounds(l);
            std::vector<uint8_t> v(size_t(b.w) * b.h * 4);
            l.pixels.readRect(b.translated(-l.x, -l.y), v.data(), std::ptrdiff_t(b.w) * 4);
            return std::pair{b, v};
        };
        const auto withLigatures = pixels();
        // Ligatures standard : actives par défaut, cochées ; les couper change le dessin (fi, fl, ffi séparés)
        QAction* liga = w.command(QStringLiteral("type.openType.standardLigatures"));
        QApplication::processEvents();
        QVERIFY(liga->isEnabled() && liga->isChecked());
        // Métrique proportionnelle cochée et grisée ; Kana et les formes japonaises grisées sans texte japonais (PhotoCraft)
        QAction* proportional = w.command(QStringLiteral("type.openType.proportionalMetrics"));
        {
            // Les formes japonaises suivent le séparateur, avant Métrique proportionnelle, Kana et Italiques romains
            QMenu* menu = nullptr;
            for (QObject* o : proportional->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
            QVERIFY(menu);
            const QList<QAction*> rows = menu->actions();
            const qsizetype first = rows.indexOf(w.command(QStringLiteral("type.openType.japanese78")));
            QVERIFY(first > 0 && rows[first - 1]->isSeparator());
            QCOMPARE(rows.indexOf(w.command(QStringLiteral("type.openType.japaneseTraditional"))), first + 2);
            QCOMPARE(rows.indexOf(proportional), first + 3);
            QCOMPARE(rows.indexOf(w.command(QStringLiteral("type.openType.romanItalics"))), first + 5);
        }
        QVERIFY(proportional->isChecked() && !proportional->isEnabled());
        for (const char* id : {"type.openType.kana", "type.openType.romanItalics", "type.openType.japanese78"})
            QVERIFY2(!w.command(QLatin1String(id))->isEnabled() && !w.command(QLatin1String(id))->isChecked(), id);
        const int states = s->history().count();
        liga->trigger();
        QVERIFY(!s->doc().layer(layer).text->hasFeature(img::TextContent::Liga));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Définir le style de caractère")); // PhotoCraft #27153
        QVERIFY(pixels() != withLigatures);
        liga->trigger();
        QVERIFY(pixels() == withLigatures);
        // Plusieurs calques : un seul sans la fonction l'active partout, le suivant la coupe partout (PhotoCraft #32340)
        {
            const int other = s->newTextLayer(t);
            s->commitText(QStringLiteral("Autre"));
            const auto has = [&](int i) { return s->doc().layer(i).text->hasFeature(img::TextContent::Liga); };
            for (const auto& [without, first] : {std::pair{layer, layer}, {layer, other}, {other, layer}, {other, other}}) {
                s->setActiveLayer(0); // un calque déjà choisi garderait les autres
                s->setActiveLayer(without);
                QApplication::processEvents();
                liga->trigger(); // ce calque seul ne l'a plus
                QVERIFY(has(layer) != has(other) && !has(without));
                s->setActiveLayer(first);
                s->toggleLayerSelected(first == layer ? other : layer);
                QApplication::processEvents();
                liga->trigger();
                QVERIFY(has(layer) && has(other));
                QApplication::processEvents();
                liga->trigger();
                QVERIFY(!has(layer) && !has(other));
                QApplication::processEvents();
                liga->trigger();
                QVERIFY(has(layer) && has(other));
            }
            // Mélangée dans un calque : son premier caractère décide, comme la coche du menu
            for (const bool first : {true, false}) {
                img::TextContent part = t;
                part.restyle(first ? 2 : 0, first ? part.text.size() : 2, [](img::CharStyle& c) { c.openType &= ~uint32_t(img::TextContent::Liga); });
                s->setActiveLayer(0);
                s->setLayerText(other, part);
                s->commitText(QStringLiteral("Moitié"));
                s->setActiveLayer(other);
                QApplication::processEvents();
                QCOMPARE(liga->isChecked(), first);
                liga->trigger();
                for (const auto& r : s->doc().layer(other).text->charRuns()) QCOMPARE((r.style.openType & img::TextContent::Liga) != 0, !first);
            }
            s->setActiveLayer(other);
            s->removeLayer();
            s->setActiveLayer(layer);
            QApplication::processEvents();
        }
        // Chiffres : un choix parmi neuf, qui remplace le précédent. La police, que le poste n'a pas, laisse toutes les lignes
        {
            img::TextContent absent = *s->doc().layer(layer).text;
            absent.family = "Imagine Police Absente";
            s->setLayerText(layer, absent);
            s->commitText(QStringLiteral("Police absente"));
            QApplication::processEvents();
        }
        w.command(QStringLiteral("type.openType.numerals.tabularOldstyle"))->trigger();
        QCOMPARE(s->doc().layer(layer).text->openType & ~uint32_t(img::TextContent::Liga | img::TextContent::Calt), uint32_t(img::TextContent::Tnum | img::TextContent::Onum));
        w.command(QStringLiteral("type.openType.numerals.lining"))->trigger();
        QCOMPARE(s->doc().layer(layer).text->openType, uint32_t(img::TextContent::Liga | img::TextContent::Calt | img::TextContent::Lnum));
        // « Style ancien » du menu OpenType est la même fonction que les chiffres elzéviriens
        w.command(QStringLiteral("type.openType.oldstyle"))->trigger();
        QVERIFY(s->doc().layer(layer).text->hasFeature(img::TextContent::Onum));
        // Jeux stylistiques et boutons du panneau Caractère
        w.command(QStringLiteral("type.openType.stylisticSets.set3"))->trigger();
        QCOMPARE(s->doc().layer(layer).text->stylisticSets, 4u);
        w.command(QStringLiteral("window.panel.character"))->trigger();
        CharacterPanel* panel = w.characterPanel();
        QVERIFY(panel->openTypeButton(8)->isChecked() && !panel->openTypeButton(8)->isEnabled());
        QVERIFY(panel->openTypeButton(8)->toolTip().contains(QStringLiteral("toujours activée")));
        for (int k : {9, 10}) {
            QVERIFY(!panel->openTypeButton(k)->isEnabled() && !panel->openTypeButton(k)->isChecked());
            QVERIFY(panel->openTypeButton(k)->toolTip().contains(QStringLiteral("japonais")));
        }
        QVERIFY(panel->openTypeButton(0)->isChecked());
        panel->openTypeButton(7)->click(); // Fractions
        QVERIFY(s->doc().layer(layer).text->hasFeature(img::TextContent::Frac));
        QApplication::processEvents();
        QVERIFY(w.command(QStringLiteral("type.openType.fractions"))->isChecked());
        // La fonction jalt est conservée dans le texte, sa ligne reste grisée et décochée (#18313).
        QAction* jalt = w.command(QStringLiteral("type.openType.justificationAlternates"));
        QVERIFY(!jalt->isEnabled() && !jalt->isChecked());
        img::TextContent withJalt = *s->doc().layer(layer).text;
        withJalt.openType |= img::CharStyle::Jalt;
        s->setLayerText(layer, withJalt);
        s->commitText(QStringLiteral("Variantes de justification"));
        QApplication::processEvents();
        QVERIFY(!jalt->isEnabled() && !jalt->isChecked());
        QVERIFY(s->doc().layer(layer).text->hasFeature(img::CharStyle::Jalt));
        // Langue du panneau Caractère (59 langues de PhotoCraft) : le japonais sur une police latine laisse Kana et les formes
        // japonaises grisés
        QComboBox* language = panel->languageBox();
        QCOMPARE(language->count(), 59);
        QVERIFY(language->isEnabled());
        language->setCurrentIndex(language->findData(QStringLiteral("ja")));
        emit language->activated(language->currentIndex());
        QCOMPARE(s->doc().layer(layer).text->language, std::string("ja"));
        QApplication::processEvents();
        QCOMPARE(language->currentData().toString(), QStringLiteral("ja"));
        for (const char* id : {"type.openType.kana", "type.openType.japanese78"}) QVERIFY2(!w.command(QLatin1String(id))->isEnabled(), id);
        // Une police japonaise (Noto Sans CJK JP, si elle est installée) : chaque ligne suit les fonctions de la police ; une
        // forme japonaise remplace l'autre et revient à la forme par défaut ; Kana bascule hkna
        img::CharStyle cjk;
        cjk.family = "Noto Sans CJK JP";
        if (QFontDatabase::hasFamily(QStringLiteral("Noto Sans CJK JP")) && fontHasFeature(cjk, "jp78")) {
            img::TextContent jp = *s->doc().layer(layer).text;
            jp.family = cjk.family;
            jp.style.clear();
            s->setLayerText(layer, jp);
            s->commitText(QStringLiteral("Police"));
            QApplication::processEvents();
            QAction* jp78 = w.command(QStringLiteral("type.openType.japanese78"));
            QAction* expert = w.command(QStringLiteral("type.openType.japaneseExpert"));
            QAction* kana = w.command(QStringLiteral("type.openType.kana"));
            QTRY_VERIFY(jp78->isEnabled());
            QCOMPARE(expert->isEnabled(), fontHasFeature(cjk, "expt"));
            QCOMPARE(kana->isEnabled(), fontHasFeature(cjk, "hkna"));
            jp78->trigger();
            QCOMPARE(s->doc().layer(layer).text->openType & img::TextContent::JapaneseForms, uint32_t(img::TextContent::Jp78));
            QApplication::processEvents();
            QVERIFY(jp78->isChecked() && !expert->isChecked());
            jp78->trigger();
            QCOMPARE(s->doc().layer(layer).text->openType & img::TextContent::JapaneseForms, 0u);
            QCOMPARE(panel->openTypeButton(9)->isEnabled(), kana->isEnabled());
            QCOMPARE(panel->openTypeButton(10)->isEnabled(), w.command(QStringLiteral("type.openType.romanItalics"))->isEnabled());
            if (kana->isEnabled()) {
                panel->openTypeButton(9)->click();
                QVERIFY(s->doc().layer(layer).text->hasFeature(img::TextContent::Hkna));
                QTRY_VERIFY(kana->isChecked() && panel->openTypeButton(9)->isChecked());
                QMenu menu;
                panel->fillMenu(menu);
                for (QAction* row : menu.actions())
                    if (row->text() == QStringLiteral("OpenType")) row->menu()->actions()[9]->trigger();
                QVERIFY(!s->doc().layer(layer).text->hasFeature(img::TextContent::Hkna));
                // Parmi des pixels, le menu Texte et son raccourci se grisent, le panneau reste utilisable (#32344).
                s->addLayer();
                const int pixels = s->doc().active();
                s->setLayerSelection({layer, pixels}, layer);
                QTRY_VERIFY(!kana->isEnabled() && panel->openTypeButton(9)->isEnabled());
                panel->openTypeButton(9)->click();
                QVERIFY(s->doc().layer(layer).text->hasFeature(img::TextContent::Hkna));
                s->setLayerSelection({pixels}, pixels);
                s->removeLayer();
                s->setActiveLayer(layer);
                QTRY_VERIFY(kana->isEnabled() && kana->isChecked());
            }
        }
        // Une autre langue : Kana grisé
        language->setCurrentIndex(language->findData(QStringLiteral("fr")));
        emit language->activated(language->currentIndex());
        QApplication::processEvents();
        QVERIFY(!w.command(QStringLiteral("type.openType.kana"))->isEnabled());
        // Sans calque de texte, le menu est grisé
        s->setActiveLayer(0);
        QApplication::processEvents();
        QVERIFY(!liga->isEnabled());
    }

    // Un calque de pixels choisi avec le texte grise Texte › OpenType ; l'Arrière-plan, non (PhotoCraft #32344)
    void openTypeGreyedByPixelLayer()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(640, 360, true);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        const auto text = [&](const char* letters, double y) {
            img::TextContent t;
            t.text = letters;
            t.size = 30;
            t.m = {1, 0, 0, 1, 40, y};
            const int k = s->newTextLayer(t);
            s->commitText(QStringLiteral("Texte"));
            return k;
        };
        const int layer = text("fifl", 100);
        s->addLayer();
        const int pixels = s->doc().active();
        const uint64_t uid = s->doc().layer(layer < pixels ? layer : layer + 1).uid;
        const auto at = [&](uint64_t u) {
            for (int k = 0; k < s->doc().layerCount(); ++k)
                if (s->doc().layer(k).uid == u) return k;
            return -1;
        };
        QAction* liga = w.command(QStringLiteral("type.openType.standardLigatures"));
        s->setActiveLayer(at(uid));
        QApplication::processEvents();
        QVERIFY(liga->isEnabled());
        s->toggleLayerSelected(0);
        s->toggleLayerSelected(0);
        s->setActiveLayer(pixels);
        s->toggleLayerSelected(at(uid));
        QApplication::processEvents();
        QVERIFY(s->doc().activeLayer()->text && s->doc().selectedLayers().size() == 2);
        QVERIFY(!liga->isEnabled() && !liga->isChecked());
        QVERIFY(!w.command(QStringLiteral("type.openType.numerals.default"))->isEnabled());
        s->setActiveLayer(0);
        QVERIFY(s->doc().layer(0).background);
        s->toggleLayerSelected(at(uid));
        QApplication::processEvents();
        QVERIFY(s->doc().selectedLayers().size() == 2 && liga->isEnabled());
        s->setUnsaved(false);
        s->markSaved(QStringLiteral("/tmp/opentype.imagine"));
    }

    void paragraphPanel()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(600, 400, true));
        Session* s = w.currentSession();
        // Texte de paragraphe de trois lignes au moins, dans un cadre de 300 px
        img::TextContent t;
        t.text = "Un texte assez long pour revenir plusieurs fois a la ligne dans son cadre\nDeux";
        t.size = 24;
        t.box = true;
        t.boxW = 300;
        t.boxH = 300;
        t.m = {1, 0, 0, 1, 50, 50};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const auto lines = [&] { return layoutText(*s->doc().layer(layer).text); };
        // Aligné à gauche : la première ligne n'atteint pas le bord droit
        auto info = lines();
        QVERIFY(info->lines.size() >= 3);
        const double natural = info->lines[0].carets.back();
        QVERIFY(natural < 290);
        w.command(QStringLiteral("window.panel.paragraph"))->trigger();
        ParagraphPanel* panel = w.paragraphPanel();
        QVERIFY(panel && panel->isVisible());
        QVERIFY(panel->alignButton(0)->isChecked());
        // Justifier, dernière ligne au centre : les lignes pleines vont jusqu'au bord, la dernière est centrée
        panel->alignButton(4)->click();
        QCOMPARE(s->doc().layer(layer).text->justify, img::TextContent::Justify::LastCenter);
        info = lines();
        QVERIFY(info->lines[0].carets.back() > 295);
        const auto& last = info->lines.back();
        QVERIFY(last.origin > 100); // « Deux », centré
        // Retrait de gauche et de première ligne, espace avant
        const double secondParagraph = info->lines.back().base;
        panel->field(0)->setValue(20);
        panel->field(2)->setValue(15);
        panel->field(3)->setValue(30);
        const img::TextContent& p = *s->doc().layer(layer).text;
        QCOMPARE(p.indentLeft, 20.f);
        QCOMPARE(p.indentFirst, 15.f);
        info = lines();
        QVERIFY(std::abs(info->lines[0].origin - 35) < 0.5);  // 20 + 15
        QVERIFY(std::abs(info->lines[1].origin - 20) < 0.5);
        QVERIFY(info->lines.back().base > secondParagraph + 25); // espace avant le 2e paragraphe
        // La barre d'options : un alignement simple retire la justification
        w.setTool(Tool::Type);
        auto* left = w.findChild<QToolButton*>(QStringLiteral("textAlign0")); // même effet sur les deux pages Texte
        QVERIFY(left);
        left->click();
        QCOMPARE(s->doc().layer(layer).text->justify, img::TextContent::Justify::None);
        QVERIFY(panel->alignButton(0)->isChecked());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) panel->grab().save(out + QStringLiteral("/paragraphe.png"));
    }

    // Pendant la saisie, les réglages vont aux paragraphes de la sélection ou à celui du point d'insertion
    void paragraphSettingsPerParagraph()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(600, 400, true);
        QVERIFY(c);
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Un\nDeux\nTrois";
        t.size = 24;
        t.box = true;
        t.boxW = 300;
        t.boxH = 300;
        t.m = {1, 0, 0, 1, 50, 50};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        w.command(QStringLiteral("window.panel.paragraph"))->trigger();
        ParagraphPanel* panel = w.paragraphPanel();
        QVERIFY(c->editTextLayer(layer));
        c->setTextCaret(5);
        panel->alignButton(1)->click();
        using A = img::ParaStyle::Align;
        const auto para = [&](size_t i) { return c->editedContent()->paraAt(i); };
        QVERIFY(para(0).align == A::Left && para(1).align == A::Center && para(2).align == A::Left);
        QVERIFY(panel->alignButton(1)->isChecked());
        c->setTextCaret(0);
        QVERIFY(panel->alignButton(0)->isChecked()); // le panneau suit le point d'insertion
        const auto lines = [&] { return layoutText(*c->editedContent()); };
        auto info = lines();
        QVERIFY(info->lines[0].origin < 1 && info->lines[1].origin > 90 && info->lines[2].origin < 1);
        // Sélection à cheval sur deux paragraphes : valeurs différentes, champ vide et aucun bouton ; chaque réglage choisi s'y pose
        panel->field(0)->setValue(10);
        c->setTextSelection(1, 5);
        for (int k = 0; k < 7; ++k) QVERIFY(!panel->alignButton(k)->isChecked());
        QVERIFY(panel->field(0)->text().trimmed().isEmpty());
        panel->field(3)->setValue(30);
        QVERIFY(para(0).spaceBefore == 30 && para(1).spaceBefore == 30 && para(2).spaceBefore == 0);
        QVERIFY(para(0).indentLeft == 10 && para(1).indentLeft == 0 && para(1).align == A::Center);
        const double gap = info->lines[2].base - info->lines[1].base;
        info = lines();
        QVERIFY(std::abs(info->lines[1].base - info->lines[0].base - gap - 30) < 0.01 && std::abs(info->lines[2].base - info->lines[1].base - gap) < 0.01);
        panel->alignButton(0)->click(); // la valeur du premier paragraphe, pourtant déjà la sienne
        QVERIFY(para(0).align == A::Left && para(1).align == A::Left);
        // Césure (Alt + Maj + Ctrl + H) : posée, puis retirée quand tous l'ont
        const Qt::KeyboardModifiers all = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier;
        QTest::keyClick(c, Qt::Key_H, all);
        QVERIFY(para(0).hyphenate && para(1).hyphenate && !para(2).hyphenate);
        c->selectAllText();
        QTest::keyClick(c, Qt::Key_H, all);
        QVERIFY(para(2).hyphenate);
        QTest::keyClick(c, Qt::Key_H, all);
        QVERIFY(!para(0).hyphenate && !para(2).hyphenate);
        // Copié et collé avec ses réglages ; converti en texte de point, chaque paragraphe garde les siens
        c->setTextSelection(3, 7);
        panel->alignButton(2)->click();
        c->copyText(false);
        c->setTextCaret(static_cast<int>(c->editedText().size()));
        QTest::keyClick(c, Qt::Key_Return);
        c->pasteStyledText();
        QCOMPARE(c->editedText(), QStringLiteral("Un\nDeux\nTrois\nDeux"));
        QVERIFY(para(3).align == A::Right && para(2).align == A::Left);
        const img::TextContent point = toPointText(*c->editedContent());
        QVERIFY(point.paraAt(1).align == A::Right && point.paraAt(0).indentLeft == 10);
        c->commitText();
        QVERIFY(s->doc().layer(layer).text->paraAt(3).align == A::Right);
        // Sans saisie : tout le calque
        panel->alignButton(1)->click();
        for (const img::ParaStyle& p : s->doc().layer(layer).text->paraStyles()) QVERIFY(p.align == A::Center);
        QVERIFY(s->doc().layer(layer).text->paraAt(0).indentLeft == 10);
    }

    // Réinitialiser le paragraphe : celui du point d'insertion, ceux de la sélection, ou les calques de texte choisis en un état ;
    // les caractères, l'interlignage automatique et le style restent (PhotoCraft #31471)
    void paragraphReset()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(600, 400, true);
        QVERIFY(c);
        Session* s = w.currentSession();
        using P = img::ParaStyle;
        using L = img::TextContent::List;
        img::TextContent t;
        t.text = "Un\nDeux\nTrois";
        t.size = 24;
        t.tracking = 120;
        t.align = P::Align::Center;
        t.indentLeft = 6, t.indentRight = 7, t.indentFirst = 5, t.spaceBefore = 8, t.spaceAfter = 9;
        t.autoLeading = 150;
        t.direction = P::Direction::Rtl;
        t.hyphenate = true;
        t.hyphenation.wordSize = 9;
        t.paraStyle = "Titre";
        t.lists = {L::Star, L::Star, L::Star};
        t.m = {1, 0, 0, 1, 50, 50};
        P reset;
        reset.autoLeading = 150;
        reset.paraStyle = "Titre";
        const auto run = [&](bool possible) {
            QMenu menu;
            w.panelMenuRows(QStringLiteral("paragraph"), menu);
            const auto rows = menu.actions();
            const auto row = std::ranges::find_if(rows, [](const QAction* a) { return a->text() == QStringLiteral("Réinitialiser le paragraphe"); });
            if (row == rows.end() || (*row)->isEnabled() != possible) return false;
            if (possible) (*row)->trigger();
            return true;
        };
        const int first = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const int second = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const img::CharStyle characters = s->doc().layer(second).text->firstStyle();
        w.setTool(Tool::Type);
        QVERIFY(c->editTextLayer(second));
        c->setTextCaret(5); // dans « Deux »
        QVERIFY(run(true));
        const P styled = t.firstPara();
        QVERIFY(c->editedContent()->paraAt(0) == styled && c->editedContent()->paraAt(1) == reset && c->editedContent()->paraAt(2) == styled);
        QVERIFY(c->editedContent()->listAt(0) == L::Star && c->editedContent()->listAt(1) == L::None && c->editedContent()->listAt(2) == L::Star);
        c->setTextSelection(1, 5);
        QVERIFY(run(true));
        QVERIFY(c->editedContent()->paraAt(0) == reset && c->editedContent()->paraAt(2) == styled && c->editedContent()->listAt(0) == L::None);
        c->commitText();
        s->setActiveLayer(first);
        s->toggleLayerSelected(second);
        const int before = s->history().index();
        QVERIFY(run(true));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(QString::fromStdString(s->history().label(before + 1)), QStringLiteral("Effacer les remplacements de paragraphe"));
        for (const int i : {first, second}) {
            const img::TextContent& now = *s->doc().layer(i).text;
            for (size_t k = 0; k < 3; ++k) QVERIFY(now.paraAt(k) == reset && now.listAt(k) == L::None);
            QVERIFY(now.firstStyle() == characters);
        }
        // Sans calque de texte : grisé
        s->setActiveLayer(0);
        QVERIFY(run(false));
    }

    // Outil Déplacement : un calque, des pixels sélectionnés ou l'arrière-plan seul, tirés d'un document à l'autre (PhotoCraft
    // #589, #27054)
    void moveToolDragsToAnotherDocument()
    {
        MainWindow w;
        w.resize(1900, 850); // les quatre onglets se voient
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* a = w.newDocument(300, 200, true);
        Session* from = a->session();
        from->layerFromBackground(QStringLiteral("Fond"));
        const int blue = from->doc().addLayer("Bleu");
        from->doc().layer(blue).pixels.fillRect({40, 50, 30, 20}, {0, 0, 200, 255});
        from->setActiveLayer(blue);
        from->commitLayerOpacity();
        CanvasWidget* b = w.newDocument(400, 300, true);
        Session* to = b->session();
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        w.tools().move.transformControls = false;
        auto* tabs = w.documentArea()->tabs();
        const auto tabAt = [&](CanvasWidget* c) {
            const QRect r = tabs->tabBar()->tabRect(w.documentArea()->indexOf(c));
            return tabs->tabBar()->mapToGlobal(r.center());
        };
        const auto at = [](CanvasWidget* c, QPointF doc) { return c->fromDoc(doc).toPoint(); };
        // Un évènement de souris de la fenêtre, qui la garde pendant le passage
        const auto send = [&](QWidget* to_, QEvent::Type type, QPoint global, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QMouseEvent e(type, to_->mapFromGlobal(global), global, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(to_, &e);
        };
        const auto show = [&](CanvasWidget* c) {
            tabs->setCurrentIndex(w.documentArea()->indexOf(c));
            QCoreApplication::processEvents();
            c->fitToWindow();
            QCoreApplication::processEvents();
        };
        // Tiré depuis from jusqu'au point end de dest, par son onglet
        const auto drag = [&](CanvasWidget* source, QPointF start, CanvasWidget* dest, QPointF end, Qt::KeyboardModifiers mods = Qt::NoModifier, Qt::KeyboardModifiers press = Qt::NoModifier) {
            show(dest);
            show(source);
            send(source, QEvent::MouseButtonPress, source->mapToGlobal(at(source, start)), press);
            send(source, QEvent::MouseMove, source->mapToGlobal(at(source, start + QPointF(12, 9))), press);
            send(source, QEvent::MouseMove, tabAt(dest), press);
            QCOMPARE(w.currentCanvas(), dest);
            auto* ghost = w.findChild<QLabel*>(QStringLiteral("layerDragGhost"));
            QVERIFY(ghost && ghost->isVisible());
            QCoreApplication::processEvents();
            const QPoint over = dest->mapToGlobal(at(dest, end));
            send(&w, QEvent::MouseMove, over);
            send(&w, QEvent::MouseButtonRelease, over, mods);
            QCoreApplication::processEvents();
            QVERIFY(!w.findChild<QLabel*>(QStringLiteral("layerDragGhost")) && !QApplication::overrideCursor() && !QWidget::mouseGrabber());
        };
        const int sourceSteps = from->history().count(), steps = to->history().count();
        drag(a, {50, 60}, b, {150, 160});
        QCOMPARE(to->doc().layerCount(), 2);
        QCOMPARE(to->doc().activeLayer()->name, std::string("Bleu"));
        const img::Rect placed = img::contentBounds(*to->doc().activeLayer());
        QVERIFY(std::abs(placed.x - 140) <= 1 && std::abs(placed.y - 150) <= 1 && placed.w == 30 && placed.h == 20); // le point tiré sous le pointeur
        QCOMPARE(to->history().count(), steps + 1);
        QCOMPARE(from->history().count(), sourceSteps); // rien n'a bougé dans l'original
        QCOMPARE(img::contentBounds(from->doc().layer(blue)), (img::Rect{40, 50, 30, 20}));
        QVERIFY(!from->isTransforming());
        to->undo();
        QCOMPARE(to->doc().layerCount(), 1);
        // Maj au relâchement : au centre, les documents n'ayant pas la même taille
        drag(a, {50, 60}, b, {30, 30}, Qt::ShiftModifier);
        QCOMPARE(img::contentBounds(*to->doc().activeLayer()), (img::Rect{185, 140, 30, 20}));
        to->undo();
        // Alt : l'original n'est pas dupliqué chez lui
        drag(a, {50, 60}, b, {150, 160}, Qt::NoModifier, Qt::AltModifier);
        QCOMPARE(from->doc().layerCount(), 2);
        QCOMPARE(to->doc().layerCount(), 2);
        to->undo();
        // Tiré depuis l'extérieur de la sélection, le calque part entier, et la sélection de l'original reste (PhotoCraft #27053)
        for (const auto press : {Qt::NoModifier, Qt::AltModifier}) {
            from->doc().setSelection(img::Mask::rect(300, 200, {55, 50, 5, 20}));
            drag(a, {45, 60}, b, {150, 160}, Qt::NoModifier, press);
            QCOMPARE(to->doc().layerCount(), 2);
            const img::Rect all = img::contentBounds(*to->doc().activeLayer());
            QVERIFY(all.w == 30 && all.h == 20);
            QVERIFY(from->doc().layerCount() == 2 && from->doc().selection().bounds() == (img::Rect{55, 50, 5, 20}));
            QCOMPARE(img::contentBounds(from->doc().layer(blue)), (img::Rect{40, 50, 30, 20}));
            from->doc().clearSelection();
            to->undo();
        }
        // Revenu sur un cadre de son propre document, le calque en devient l'image
        {
            const uint64_t uid = from->doc().layer(blue).uid;
            QVERIFY(from->editLayers([](img::Document& doc) { return img::makeFrame(doc, img::rectShape(200, 100, 60, 60), {}, "Cadre") >= 0; }, QStringLiteral("Cadre")));
            for (int i = 0; i < from->doc().layerCount(); ++i)
                if (from->doc().layer(i).uid == uid) from->setActiveLayer(i);
            const int before = from->history().count();
            show(b);
            show(a);
            send(a, QEvent::MouseButtonPress, a->mapToGlobal(at(a, {50, 60})));
            send(a, QEvent::MouseMove, a->mapToGlobal(at(a, {62, 69})));
            send(a, QEvent::MouseMove, tabAt(b));
            QCOMPARE(w.currentCanvas(), b);
            send(&w, QEvent::MouseMove, tabAt(a));
            QCOMPARE(w.currentCanvas(), a);
            QCoreApplication::processEvents();
            const QPoint over = a->mapToGlobal(at(a, {230, 130}));
            send(&w, QEvent::MouseMove, over);
            send(&w, QEvent::MouseButtonRelease, over);
            QCoreApplication::processEvents();
            const int frame = img::frameAt(from->doc(), 230, 130);
            QVERIFY(frame >= 0);
            const int inside = img::frameContent(from->doc(), frame);
            QVERIFY(inside >= 0);
            QCOMPARE(from->doc().layer(inside).uid, uid);
            QCOMPARE(from->history().count(), before + 1);
            from->undo();
            from->undo();
        }
        // Échap pendant le passage : rien
        show(a);
        send(a, QEvent::MouseButtonPress, a->mapToGlobal(at(a, {50, 60})));
        send(a, QEvent::MouseMove, tabAt(b));
        QCOMPARE(w.currentCanvas(), b);
        QTest::keyClick(&w, Qt::Key_Escape);
        QCOMPARE(to->doc().layerCount(), 1);
        QVERIFY(!QWidget::mouseGrabber() && !QApplication::overrideCursor());
        QCOMPARE(img::contentBounds(from->doc().layer(blue)), (img::Rect{40, 50, 30, 20}));
        // Pixels sélectionnés : eux seuls, en un calque ; la sélection et l'original restent
        from->combineSelection(img::Mask::rect(300, 200, {40, 50, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        drag(a, {45, 55}, b, {105, 105});
        {
            const img::Rect r = img::contentBounds(*to->doc().activeLayer());
            QVERIFY(std::abs(r.x - 100) <= 1 && std::abs(r.y - 100) <= 1 && r.w == 10 && r.h == 10);
            QCOMPARE(img::contentBounds(from->doc().layer(blue)), (img::Rect{40, 50, 30, 20}));
            QVERIFY(from->doc().selection().bounds() == (img::Rect{40, 50, 10, 10}));
        }
        to->undo();
        from->deselect();

        // L'arrière-plan seul : copié en calque ordinaire ; relâché chez lui, il propose sa conversion
        CanvasWidget* lone = w.newDocument(120, 80, true);
        QVERIFY(lone->session()->doc().layer(0).background);
        for (const bool autoSelect : {false, true}) {
            w.tools().move.autoSelect = autoSelect;
            const int before = lone->session()->history().count();
            const QString next = to->nextLayerName();
            drag(lone, {60, 40}, b, {200, 150}, Qt::NoModifier, autoSelect ? Qt::ShiftModifier : Qt::NoModifier);
            const img::Layer& got = *to->doc().activeLayer();
            QVERIFY(!got.background && !got.locks);
            QCOMPARE(QString::fromStdString(got.name), next);
            const img::Rect r = img::contentBounds(got);
            QVERIFY(std::abs(r.x - 140) <= 1 && std::abs(r.y - 110) <= 1 && r.w == 120 && r.h == 80);
            QCOMPARE(lone->session()->history().count(), before);
            QVERIFY(lone->session()->doc().layer(0).background);
            QCOMPARE(lone->session()->doc().selectedLayers(), std::vector<int>{0});
            to->undo();
        }
        w.tools().move.autoSelect = false;
        int asked = 0;
        QObject::disconnect(lone, &CanvasWidget::convertBackgroundRequested, nullptr, nullptr);
        connect(lone, &CanvasWidget::convertBackgroundRequested, this, [&] { ++asked; });
        show(b);
        show(lone);
        send(lone, QEvent::MouseButtonPress, lone->mapToGlobal(at(lone, {60, 40})));
        send(lone, QEvent::MouseMove, tabAt(b));
        QCOMPARE(w.currentCanvas(), b);
        send(&w, QEvent::MouseMove, tabAt(lone));
        QCOMPARE(w.currentCanvas(), lone);
        send(&w, QEvent::MouseButtonRelease, lone->mapToGlobal(at(lone, {80, 50})));
        QCOMPARE(asked, 1);
        QCOMPARE(to->doc().layerCount(), 1);

        // Relâché sur l'onglet, entre deux documents de même taille : à la même place
        CanvasWidget* twin = w.newDocument(300, 200, true);
        show(a);
        send(a, QEvent::MouseButtonPress, a->mapToGlobal(at(a, {50, 60})));
        send(a, QEvent::MouseMove, a->mapToGlobal(at(a, {70, 80})));
        send(a, QEvent::MouseButtonRelease, tabAt(twin));
        QCOMPARE(w.currentCanvas(), twin);
        QCOMPARE(img::contentBounds(*twin->session()->doc().activeLayer()), (img::Rect{40, 50, 30, 20}));

        // Deux vues côte à côte : relâché sur l'autre, sans passer par un onglet
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        twin->session()->undo();
        tabs->setCurrentIndex(w.documentArea()->indexOf(a));
        QCoreApplication::processEvents();
        QVERIFY(twin->isVisible() && a->isVisible());
        QPoint free(-1, -1); // un point de l'image de a que la fenêtre flottante ne couvre pas
        for (int x = 42; x < 68 && free.x() < 0; ++x)
            for (int y = 52; y < 68 && free.x() < 0; ++y)
                if (w.childAt(w.mapFromGlobal(a->mapToGlobal(at(a, QPointF(x, y))))) == a) free = {x, y};
        if (free.x() < 0) {
            w.documentArea()->floatingFrame(twin)->move(w.documentArea()->mapToGlobal(QPoint()));
            free = {55, 60};
        }
        const QPoint middle = twin->rect().center();
        const QPointF target = twin->toDoc(middle);
        send(a, QEvent::MouseButtonPress, a->mapToGlobal(at(a, free)));
        send(a, QEvent::MouseMove, a->mapToGlobal(at(a, free) + QPoint(6, 6)));
        send(a, QEvent::MouseButtonRelease, twin->mapToGlobal(middle));
        QCOMPARE(twin->session()->doc().layerCount(), 2);
        {
            const img::Rect r = img::contentBounds(*twin->session()->doc().activeLayer());
            QVERIFY(std::abs(r.x - (40 + target.x() - free.x())) <= 1.5 && std::abs(r.y - (50 + target.y() - free.y())) <= 1.5);
        }
        QCOMPARE(img::contentBounds(from->doc().layer(blue)), (img::Rect{40, 50, 30, 20}));
    }

    // Des calques reçus d'un document d'un autre profil, d'un autre mode ou d'une autre profondeur gardent leur aspect
    void receivedLayersTakeTheColors()
    {
        const auto shownAt = [](const img::Document& d, int x, int y) {
            const auto px = img::flattenedPixels(d);
            return px[static_cast<size_t>(y) * static_cast<size_t>(d.width()) + static_cast<size_t>(x)];
        };
        const auto make = [](const char* profile, img::SampleType depth) {
            img::Document d(40, 30);
            const int i = d.addLayer("Teinte");
            d.layer(i).pixels.fillRect({0, 0, 40, 30}, {200, 90, 40, 255});
            d.color.setProfile(img::IccProfile::builtin("srgb"));
            d.setActive(i);
            if (std::string_view(profile) != "srgb") img::convertToProfile(d, img::IccProfile::builtin(profile), {});
            img::convertDepth(d, depth, false, "", "");
            return d;
        };
        using D = img::SampleType;
        struct Case { const char* from; D fromDepth; const char* to; D toDepth; };
        for (const Case& c : {Case{"srgb", D::U8, "display-p3", D::U8}, Case{"display-p3", D::U16, "srgb", D::U8}, Case{"srgb", D::U8, "srgb", D::U16},
                              Case{"srgb", D::U8, "srgb", D::F32}, Case{"srgb", D::F32, "srgb", D::U8}}) {
            const img::Document source = make(c.from, c.fromDepth);
            Session dest(make(c.to, c.toDepth), QStringLiteral("Nouveau"));
            const img::DocumentColor kept = dest.doc().color;
            const auto want = shownAt(dest.doc(), 5, 5);
            const int steps = dest.history().count();
            dest.doc().layer(0).pixels = img::Layer{}.pixels;
            QVERIFY(dest.receiveLayers(source, {}));
            QVERIFY(dest.doc().color.format == kept.format && dest.doc().color.profile == kept.profile);
            QCOMPARE(dest.history().count(), steps + 1);
            const auto got = shownAt(dest.doc(), 5, 5);
            for (size_t k = 0; k < 4; ++k) QVERIFY2(std::abs(got[k] - want[k]) < 0.012f, qPrintable(QStringLiteral("%1 → %2, %3 : %4 au lieu de %5").arg(c.from, c.to).arg(k).arg(got[k]).arg(want[k])));
        }
        // Un document sans calques n'en donne ni n'en reçoit
        img::Document indexed = make("srgb", D::U8);
        indexed.color.format.mode = img::ColorMode::Indexed;
        Session dest(make("srgb", D::U8), QStringLiteral("Nouveau"));
        QString why;
        QVERIFY(!dest.receiveLayers(indexed, {}, std::nullopt, &why));
        QVERIFY(!why.isEmpty());
        QCOMPARE(dest.doc().layerCount(), 1);
        // Un style de texte que nomme la copie vient avec elle ; celui du même nom garde sa définition
        img::Document styled = make("srgb", D::U8);
        img::TextStyle named{"Titre", {}, {}}, unused{"Autre", {}, {}};
        named.paras.add({img::ParaPatch::SpaceAfter, {.spaceAfter = 7}});
        styled.textStyles.paragraph = {named, unused};
        img::TextContent t;
        t.text = "A";
        t.size = 12;
        t.paraStyle = "Titre";
        styled.layer(0).text = std::make_shared<const img::TextContent>(t);
        QVERIFY(dest.receiveLayers(styled, {}));
        QCOMPARE(dest.doc().textStyles.paragraph, std::vector<img::TextStyle>{named});
        dest.undo();
        QVERIFY(dest.doc().textStyles.paragraph.empty());
    }

    // Texte › OpenType › Variantes contextuelles : cochée au départ, comme son bouton ; décochée, la police ne les applique plus
    // (PhotoCraft #32338)
    void contextualAlternates()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(300, 200, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "abc";
        t.m = {1, 0, 0, 1, 50, 50};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        QApplication::processEvents();
        const QFont::Tag calt("calt");
        const auto font = [&] { return textFont(*s->doc().layer(layer).text, img::TextContent::AntiAlias::Smooth, false); };
        QVERIFY(!font().isFeatureSet(calt)); // la mise en forme les applique d'elle-même
        img::CharStyle off = *s->doc().layer(layer).text;
        off.openType &= ~uint32_t(img::CharStyle::Calt);
        const QFont without = textFont(off, img::TextContent::AntiAlias::Smooth, false);
        QVERIFY(without.isFeatureSet(calt) && without.featureValue(calt) == 0);
        s->setLayerText(layer, [&] { img::TextContent n = t; n.firstStyle() = off; return n; }());
        s->commitText(QStringLiteral("Texte"));
        QVERIFY(font().isFeatureSet(calt));
    }

    // Espacements d'un paragraphe (PhotoCraft #29156) : l'idéal est une part de l'espace de la police, et le paragraphe suivant ne
    // bouge pas ; la boîte Justification les pose et refuse un ordre faux
    // PhotoCraft #31472 (hanging_punctuation_tests.rs)
    void hangingPunctuation()
    {
        using P = img::ParaStyle;
        using A = P::Align;
        using J = P::Justify;
        constexpr double side = 1000;
        const auto content = [](const QString& text, double width, const P& style, bool vertical = false) {
            img::TextContent t;
            t.text = text.toStdString();
            t.size = 40;
            t.kerning = img::CharStyle::Kerning::Zero;
            t.openType = vertical ? uint32_t{img::CharStyle::RotateRoman} : 0u;
            t.box = true;
            t.vertical = vertical;
            t.boxW = vertical ? side : width;
            t.boxH = vertical ? width : side;
            t.setParaStyles({style});
            return t;
        };
        const auto lay = [&](const QString& text, double width, const P& style, bool vertical = false) { return layoutText(content(text, width, style, vertical)); };
        const auto near = [](double a, double b) { return std::abs(a - b) < 0.3; };
        const auto rows = [](const TextLayoutInfo& info) {
            QStringList out;
            for (const auto& l : info.lines) out << info.text.mid(l.start, l.end - l.start).trimmed();
            return out;
        };
        const auto widthOf = [&](const QString& s, bool vertical = false) {
            const auto info = lay(s + u'n', side, {}, vertical);
            const auto& c = info->lines[0].carets;
            return c[c.size() - 2] - c[0];
        };
        // La part qui sort, à chaque bord, en lignes et en colonnes
        for (const bool vertical : {false, true})
            for (const auto& [marks, share] : {std::pair{QStringLiteral(".,-'\"\u2018\u2019\u201A\u201C\u201D\u201E\u00AB\u00BB"), 1.0},
                                               {QStringLiteral(":;*\u2013\u2014\u2026"), 0.5}, {QStringLiteral("!?()]/\u2039\u203A"), 0.0}})
                for (const QChar mark : marks) {
                    const double wide = widthOf(QString(mark), vertical);
                    const auto end = lay(QStringLiteral("nn") + mark, side, {.align = A::Right, .hangingPunctuation = true}, vertical);
                    const auto start = lay(mark + QStringLiteral("nn"), side, {.hangingPunctuation = true}, vertical);
                    const QString note = QStringLiteral("%1 %2 : %3 et %4, large de %5").arg(mark).arg(vertical).arg(end->lines[0].carets[2]).arg(start->lines[0].carets[0]).arg(wide);
                    QVERIFY2(std::abs(end->lines[0].carets[2] + wide * (1 - share) - side) < 1.2, qPrintable(note));
                    QVERIFY2(near(start->lines[0].carets[0], -wide * share), qPrintable(note));
                }
        QVERIFY(near(lay(QStringLiteral("nn.."), side, {.align = A::Right, .hangingPunctuation = true})->lines[0].carets[3], side)); // le dernier seul
        {
            img::TextContent point = content(QStringLiteral(".nn"), side, {.hangingPunctuation = true});
            point.box = false;
            QVERIFY(near(layoutText(point)->lines[0].carets[0], 0));
        }
        // Le signe ne prend pas de place à la coupure
        for (const bool vertical : {false, true}) {
            const double room = widthOf(QStringLiteral("nn nn"), vertical) + widthOf(QStringLiteral("."), vertical) / 2;
            using L = QStringList;
            for (const auto& [text, off, on] : {std::tuple{QStringLiteral("nn nn. nn"), L{"nn", "nn.", "nn"}, L{"nn nn.", "nn"}},
                                                {QStringLiteral(".nn nn nn"), L{".nn", "nn nn"}, L{".nn nn", "nn"}},
                                                {QStringLiteral(".nn nn. nn"), L{".nn", "nn.", "nn"}, L{".nn nn.", "nn"}},
                                                {QStringLiteral("nn nn.. nn"), L{"nn", "nn..", "nn"}, L{"nn", "nn..", "nn"}}}) {
                QCOMPARE(rows(*lay(text, room, {}, vertical)), off);
                QCOMPARE(rows(*lay(text, room, {.hangingPunctuation = true}, vertical)), on);
            }
            // Un mot plus large que le cadre garde son premier signe dedans
            const auto wide = lay(QStringLiteral(".nnnnnnnnnnnn"), room, {.hangingPunctuation = true}, vertical);
            QVERIFY(wide->lines.size() > 1);
            QVERIFY(near(wide->lines[0].carets[0], 0));
            // Justifié : les lettres vont d'un bord à l'autre, entre les signes
            const double fill = widthOf(QStringLiteral("nn nn nn"), vertical) + 20;
            for (const auto& [text, justify] : {std::pair{QStringLiteral("\u201Cnn nn nn. nnnnnnnn"), J::LastLeft}, {QStringLiteral("\u201Cnn nn nn."), J::All}, {QStringLiteral("\u201Cnnn."), J::All}}) {
                const auto info = lay(text, fill, {.justify = justify, .hangingPunctuation = true}, vertical);
                const auto& c = info->lines[0].carets;
                const auto stop = static_cast<size_t>(text.indexOf(u'.'));
                QVERIFY2(near(c[1], 0) && std::abs(c[stop] - fill) < 1.2, qPrintable(QStringLiteral("%1 %2 : %3 à %4, cadre %5").arg(text).arg(vertical).arg(c[1]).arg(c[stop]).arg(fill)));
            }
        }
        // Centré : les lettres seules ; un signe seul sort du bord où sa ligne est posée
        {
            const auto info = lay(QStringLiteral("nn."), side, {.align = A::Center, .hangingPunctuation = true});
            const auto& c = info->lines[0].carets;
            QVERIFY(std::abs((c[0] + c[2]) / 2 - side / 2) < 0.6);
            const double dot = widthOf(QStringLiteral("."));
            QVERIFY(near(lay(QStringLiteral("."), side, {.justify = J::LastRight, .hangingPunctuation = true})->lines[0].carets[0], side));
            QVERIFY(near(lay(QStringLiteral(".\u2028nn"), side, {.justify = J::LastRight, .hangingPunctuation = true})->lines[0].carets[0], -dot));
        }
        // Un retrait négatif sort aussi du cadre, points d'insertion compris
        QVERIFY(near(lay(QStringLiteral("nn"), side, {.indentLeft = -30})->lines[0].carets[0], -30));
        // Le signe sorti est dessiné, et dans les limites du texte
        {
            const auto info = lay(QStringLiteral("\u201Cnn"), side, {.hangingPunctuation = true});
            QVERIFY(info->bounds.left() < -1);
        }
        // De droite à gauche, le point final sort à gauche
        {
            const QString hebrew = QStringLiteral("\u05E9\u05DC\u05D5\u05DD.");
            const auto info = lay(hebrew, side, {.align = A::Left, .direction = P::Direction::Rtl, .hangingPunctuation = true});
            QVERIFY2(near(info->lines[0].carets[4], 0), qPrintable(QString::number(info->lines[0].carets[4])));
        }
        // Largeurs au pixel entier : la lettre reste sur le bord
        {
            img::TextContent t = content(QStringLiteral("\u201Cnn"), side, {.hangingPunctuation = true});
            t.size = 37.3f;
            t.fractionalWidths = false;
            const auto info = layoutText(t);
            QVERIFY(info->lines[0].carets[0] < -1 && std::abs(info->lines[0].carets[1]) < 0.01);
        }

        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(600, 400, true));
        Session* s = w.currentSession();
        const int layer = s->newTextLayer(content(QStringLiteral("\u201Cnn nn."), 300, {}));
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        w.command(QStringLiteral("window.panel.paragraph"))->trigger();
        const double inside = contentBounds(s->doc().layer(layer)).x;
        for (const bool on : {true, false}) {
            QMenu menu;
            w.paragraphPanel()->fillMenu(menu);
            auto* action = menu.findChild<QAction*>(QStringLiteral("paragraphHanging"));
            QVERIFY(action && action->isCheckable());
            QCOMPARE(action->isChecked(), !on);
            action->trigger();
            QCOMPARE(s->doc().layer(layer).text->hangingPunctuation, on);
            const double drawn = contentBounds(s->doc().layer(layer)).x; // le guillemet est dessiné hors du cadre
            QVERIFY(on ? drawn < inside - 5 : drawn == inside);
        }
    }

    void paragraphSpacings()
    {
        using S = img::ParaStyle::Spacing;
        const QString line = QStringLiteral("Third one.");
        constexpr int second = 6; // début de « one. »
        const auto text = [&](const S& s, int kind, img::ParaStyle::Justify justify) {
            img::TextContent t;
            t.text = (line + QLatin1Char('\n') + line).toStdString();
            t.size = 18;
            t.kerning = img::CharStyle::Kerning::Zero;
            t.openType = 0; // une ligature se défait dès que les lettres s'écartent
            t.box = kind != 0;
            t.boxW = t.boxH = 400;
            t.vertical = kind == 2;
            if (t.vertical) t.openType |= img::CharStyle::RotateRoman;
            t.setParaStyles({{.justify = justify, .spacing = s}, {.justify = justify}});
            return t;
        };
        const S plain;
        const auto with = [](float word, float letter, float glyph) { return S{{word, word, word}, {letter, letter, letter}, {glyph, glyph, glyph}}; };
        for (const auto& [kind, justify] : {std::pair{0, img::ParaStyle::Justify::None}, {1, img::ParaStyle::Justify::LastLeft}, {2, img::ParaStyle::Justify::None}}) {
            const auto base = layoutText(text(plain, kind, justify));
            const auto& from = base->lines[0].carets;
            const double space = from[second] - from[second - 1];
            QVERIFY(space > 1);
            for (const S& s : {with(2, 0, 1), with(0, 0, 1), with(1, 0.2f, 1), with(1, -0.1f, 1), with(1, 0, 1.5f)}) {
                const auto info = layoutText(text(s, kind, justify));
                const auto& at = info->lines[0].carets;
                for (int i = 0; i < line.size(); ++i) {
                    const auto n = static_cast<size_t>(i);
                    const double want = (from[n] - from[0]) * s.glyph.ideal + (i >= second ? space * (s.word.ideal - 1) : 0) + i * space * s.letter.ideal;
                    QVERIFY2(std::abs(at[n] - at[0] - want) < 0.3, qPrintable(QStringLiteral("%1, caractère %2 : %3 au lieu de %4").arg(kind).arg(i).arg(at[n] - at[0]).arg(want)));
                }
                QCOMPARE(info->lines[1].carets, base->lines[1].carets);
                QCOMPARE(info->lines[1].base, base->lines[1].base);
            }
        }
        // En disposition Bloc, l'espace élargie prend une plus grande part de la ligne
        img::TextContent block = text(plain, 1, img::ParaStyle::Justify::None);
        block.text = line.toStdString();
        block.setParaStyles({{}});
        block.dynamic = img::DynamicText{};
        const auto share = [](const img::TextContent& t) {
            const auto info = layoutText(t);
            const auto& c = info->lines[0].carets;
            return info->lines.size() == 1 ? (c[second] - c[second - 1]) / (c.back() - c.front()) : 0;
        };
        const double usual = share(block);
        block.spacing = with(3, 0, 1);
        const double wide = share(block);
        QVERIFY2(usual == 0 || wide == 0 || wide > usual * 1.5, qPrintable(QStringLiteral("%1 %2").arg(usual).arg(wide)));

        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(600, 400, true));
        Session* s = w.currentSession();
        img::TextContent t = text(plain, 0, img::ParaStyle::Justify::None);
        t.spacing.word.least = 0.123456f; // laissée telle quelle par la boîte
        t.m = {1, 0, 0, 1, 50, 50};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        w.command(QStringLiteral("window.panel.paragraph"))->trigger();
        const auto edit = [&](const std::function<void(QDialog*)>& change) {
            QMenu menu;
            w.paragraphPanel()->fillMenu(menu);
            auto* action = menu.findChild<QAction*>(QStringLiteral("paragraphJustification"));
            QVERIFY(action);
            bool seen = false;
            QTimer::singleShot(0, this, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                change(d);
                seen = true;
                d->accept();
            });
            action->trigger();
            QVERIFY(seen);
        };
        const auto field = [](QDialog* d, const char* name) { return d->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const int steps = s->history().count();
        edit([&](QDialog* d) { QCOMPARE(field(d, "wordSpacingMost")->value(), 133.); });
        QCOMPARE(s->history().count(), steps); // rien de changé
        edit([&](QDialog* d) {
            auto* ok = d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            auto* order = d->findChild<QLabel*>(QStringLiteral("spacingOrder"));
            QVERIFY(ok->isEnabled() && !order->isVisible());
            field(d, "wordSpacingIdeal")->setValue(150);
            QVERIFY(!ok->isEnabled() && order->isVisible());
            field(d, "wordSpacingMost")->setValue(200);
            QVERIFY(ok->isEnabled() && !order->isVisible());
            field(d, "letterSpacingMost")->setValue(900); // borné à 500 %
            field(d, "glyphSpacingIdeal")->setValue(100);
        });
        QCOMPARE(s->history().count(), steps + 1);
        const S want{{0.123456f, 1.5f, 2}, {0, 0, 5}, {1, 1, 1}};
        const auto shown = [&] { return s->doc().layer(layer).text->paraStyles(); };
        QVERIFY(shown()[0].spacing == want && shown()[1].spacing == want);
        QCOMPARE(shown()[0].autoLeading, 120.f);
        s->undo();
        QVERIFY(shown()[0].spacing == t.spacing && shown()[1].spacing == t.spacing);
    }

    // Boîte Justification du panneau Paragraphe : l'interlignage automatique, de 0 à 500 % du corps (PhotoCraft #29165)
    void paragraphAutoLeading()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(600, 400, true);
        QVERIFY(c);
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Un\nDeux\nTrois";
        t.size = 20;
        t.m = {1, 0, 0, 1, 50, 50};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        w.command(QStringLiteral("window.panel.paragraph"))->trigger();
        // La boîte par le menu du panneau : value y est entré ; une valeur hors des bornes n'y entre pas
        const auto choose = [&](const QString& value, bool ok, const QString& shown) {
            QMenu menu;
            w.paragraphPanel()->fillMenu(menu);
            auto* action = menu.findChild<QAction*>(QStringLiteral("paragraphJustification"));
            QVERIFY(action && action->isEnabled());
            QTimer::singleShot(0, this, [=] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                auto* field = d->findChild<QDoubleSpinBox*>(QStringLiteral("autoLeading"));
                QVERIFY(field);
                QCOMPARE(field->text().trimmed(), shown);
                if (!value.isEmpty()) {
                    auto* edit = field->findChild<QLineEdit*>();
                    edit->selectAll();
                    QTest::keyClicks(edit, value);
                    field->interpretText();
                }
                if (ok) d->accept();
            });
            action->trigger();
        };
        const auto text = [&] { return *s->doc().layer(layer).text; };
        const auto gaps = [&](const img::TextContent& of) {
            const auto info = layoutText(of);
            return std::pair(info->lines[1].base - info->lines[0].base, info->lines[2].base - info->lines[1].base);
        };
        const QString usual = QLocale().toString(120., 'f', 1) + QStringLiteral(" %");
        QCOMPARE(gaps(text()), std::pair(24., 24.));
        int steps = s->history().count();
        choose(QStringLiteral("150"), false, usual); // Annuler
        choose(QString(), true, usual);              // rien de changé
        QCOMPARE(s->history().count(), steps);
        choose(QStringLiteral("150"), true, usual);
        QCOMPARE(s->history().count(), ++steps);
        QCOMPARE(text().autoLeading, 150.f);
        QCOMPARE(gaps(text()), std::pair(30., 30.));
        s->undo();
        QCOMPARE(gaps(text()), std::pair(24., 24.));
        s->redo();
        // Hors des bornes, la plus proche, comme les autres boîtes (PhotoCraft #29152)
        choose(QStringLiteral("501"), true, QLocale().toString(150., 'f', 1) + QStringLiteral(" %"));
        QCOMPARE(text().autoLeading, 500.f);
        choose(QStringLiteral("-7"), true, QLocale().toString(500., 'f', 1) + QStringLiteral(" %"));
        QCOMPARE(text().autoLeading, 0.f);
        choose(QStringLiteral("500"), true, QLocale().toString(0., 'f', 1) + QStringLiteral(" %"));
        QCOMPARE(gaps(text()), std::pair(100., 100.));
        choose(QStringLiteral("0"), true, QLocale().toString(500., 'f', 1) + QStringLiteral(" %"));
        QCOMPARE(gaps(text()), std::pair(0., 0.));
        // Pendant la saisie : au seul paragraphe du point d'insertion ; des valeurs différentes laissent le champ vide
        QVERIFY(c->editTextLayer(layer));
        c->setTextCaret(5);
        choose(QStringLiteral("200"), true, QLocale().toString(0., 'f', 1) + QStringLiteral(" %"));
        QCOMPARE(gaps(*c->editedContent()), std::pair(40., 0.));
        c->selectAllText();
        choose(QString(), true, QString());
        QCOMPARE(gaps(*c->editedContent()), std::pair(40., 0.));
        // Alt + flèche : chaque paragraphe part de son interlignage, 120 % quand l'automatique est nul
        QTest::keyClick(c, Qt::Key_Down, Qt::AltModifier);
        QTest::keyRelease(c, Qt::Key_Alt);
        const img::TextContent& edited = *c->editedContent();
        QCOMPARE(edited.styleAt(4).leading, 42.f);
        QCOMPARE(edited.styleAt(9).leading, 26.f);
        c->commitText();
        // En colonnes aussi, sans perdre l'encre à 0 %
        img::TextContent column = t;
        column.vertical = true;
        column.autoLeading = 200;
        const auto two = layoutText(column);
        QCOMPARE(two->lines[0].base - two->lines[1].base, 40.);
        column.autoLeading = 0;
        QVERIFY(!layoutText(column)->bounds.isEmpty());
    }

    // Sens du paragraphe (panneau Paragraphe) : celui de la première lettre, ou choisi
    void paragraphDirection()
    {
        using D = img::ParaStyle::Direction;
        using A = img::ParaStyle::Align;
        img::TextContent t;
        t.size = 20;
        t.text = "abcd!";
        const auto carets = [](const img::TextContent& c) { return layoutText(c)->lines.front().carets; };
        const auto ltr = carets(t);
        t.direction = D::Rtl;
        const auto rtl = carets(t);
        QVERIFY(ltr[0] < ltr[3] && rtl[0] < rtl[1]); // les lettres latines se lisent de gauche à droite
        QVERIFY(ltr.back() > ltr[4] && rtl.back() < rtl[1]); // le point d'exclamation passe à gauche
        t.text = "\u05d0\u05d1!";
        t.direction = D::Auto;
        QVERIFY(carets(t).back() < carets(t).front());
        t.direction = D::Ltr;
        QVERIFY(carets(t).back() > carets(t)[1]);
        // Retrait de première ligne depuis le départ de la ligne (PhotoCraft #11111), en texte de point et dans un cadre
        for (const bool box : {false, true})
            for (const A align : {A::Left, A::Center, A::Right}) {
                img::TextContent p;
                p.size = 20;
                p.text = "\u05d0\u05d1 \u05d2";
                p.box = box;
                p.boxW = 200;
                p.boxH = 100;
                p.align = align;
                const double from = layoutText(p)->lines[0].origin;
                p.indentFirst = 36;
                const double by = layoutText(p)->lines[0].origin - from;
                QVERIFY2(std::abs(by - (align == A::Left ? 0 : align == A::Center ? -18 : -36)) < 0.1, qPrintable(QString::number(by)));
            }
        // Justifié : la dernière ligne, trop courte, reste à droite
        img::TextContent j;
        j.size = 20;
        j.text = "\u05d0\u05d1";
        j.box = true;
        j.boxW = 200;
        j.boxH = 100;
        j.justify = img::ParaStyle::Justify::LastLeft;
        QVERIFY(std::abs(carets(j).front() - 200) < 0.2);
        // Boutons du panneau
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = w.currentSession();
        t.text = "ab!\ncd!";
        t.direction = D::Auto;
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        w.command(QStringLiteral("window.panel.paragraph"))->trigger();
        ParagraphPanel* panel = w.paragraphPanel();
        QVERIFY(c->editTextLayer(layer));
        c->setTextCaret(5);
        QVERIFY(panel->directionButton(0)->isChecked());
        panel->directionButton(2)->click();
        QVERIFY(c->editedContent()->paraAt(0).direction == D::Auto && c->editedContent()->paraAt(1).direction == D::Rtl);
        c->selectAllText();
        QVERIFY(!panel->directionButton(0)->isChecked() && !panel->directionButton(2)->isChecked());
        c->commitText();
    }

    // Texte composé sur un tracé et dans une forme fermée
    void textOnPathLayout()
    {
        using img::Knot;
        const auto line = [](std::initializer_list<Knot> k, bool closed = false) { return img::Subpath{closed, k}; };
        img::TextContent t;
        t.text = "Imagine";
        t.size = 24;
        const QRectF flat = layoutText(t)->bounds;
        const auto widthOf = [](const TextLayoutInfo::Line& l) { return l.carets.back() - l.carets.front(); };
        const double width = widthOf(layoutText(t)->lines[0]);
        // Droit : comme à plat. Vers le bas : tourné d'un quart de tour
        img::TextContent on = t;
        QVERIFY(img::putTextOnPath(on, line({Knot::corner(20, 60), Knot::corner(320, 60)}), 0));
        auto info = layoutText(on);
        QVERIFY(info->onPath && !pathHidesText(*info));
        QVERIFY(std::abs(info->bounds.left() - flat.left()) < 0.6 && std::abs(info->bounds.width() - flat.width()) < 1.2 && std::abs(info->bounds.bottom() - flat.bottom()) < 0.6);
        QVERIFY(img::putTextOnPath(on, line({Knot::corner(60, 20), Knot::corner(60, 320)}), 0));
        info = layoutText(on);
        QVERIFY(std::abs(info->bounds.height() - flat.width()) < 1.2 && std::abs(info->bounds.width() - flat.height()) < 1.2 && info->bounds.right() > 10);
        const QLineF caret = caretLine(*info, 3);
        QVERIFY(std::abs(caret.dy()) < 0.01 && caret.length() > 10); // le curseur traverse le tracé
        for (int i = 0; i <= 7; ++i) QCOMPARE(hitText(*info, caretLine(*info, i).pointAt(0.5)), i);
        QVERIFY(textRangeShapes(*info, 1, 4).size() > 0 && textOutline(on).subpaths.size() > 0);
        // Centré et aligné à droite sur la place choisie
        QVERIFY(img::putTextOnPath(on, line({Knot::corner(0, 60), Knot::corner(400, 60)}), 0));
        on.shape->end = 400;
        on.align = img::TextContent::Align::Center;
        const QPointF middle = layoutText(on)->bounds.center();
        QVERIFY2(std::abs(middle.x() - 200) < 3, qPrintable(QString::number(middle.x())));
        on.align = img::TextContent::Align::Right;
        QVERIFY(std::abs(layoutText(on)->bounds.right() - 400) < 4);
        on.align = img::TextContent::Align::Left;
        // Trop long : les lettres au-delà de la fin ne sont pas dessinées
        on.shape->end = width / 2;
        info = layoutText(on);
        QVERIFY(pathHidesText(*info) && info->bounds.right() <= width / 2 + 2 && info->bounds.width() > 5);
        // Autour d'un cercle : les lettres restent entre le cercle et la hauteur du texte, et font le tour
        const double r = 100, k = r * 0.5522847498;
        const img::Subpath circle{true,
                                  {Knot{{200, 100}, {200 - k, 100}, {200 + k, 100}, true}, Knot{{300, 200}, {300, 200 - k}, {300, 200 + k}, true},
                                   Knot{{200, 300}, {200 + k, 300}, {200 - k, 300}, true}, Knot{{100, 200}, {100, 200 + k}, {100, 200 - k}, true}}};
        img::TextContent round = t;
        round.text = "Imagine le texte sur tout le tour du cercle fermé";
        QVERIFY(img::putTextOnPath(round, circle, 0));
        QImage image(400, 400, QImage::Format_ARGB32);
        image.fill(Qt::white);
        {
            QPainter p(&image);
            p.setRenderHint(QPainter::Antialiasing);
            p.translate(round.m[4], round.m[5]);
            paintText(p, round, *layoutText(round));
        }
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) image.save(dir + QStringLiteral("/texte-cercle.png"));
        std::array<int, 4> quarter{};
        for (int y = 0; y < 400; ++y)
            for (int x = 0; x < 400; ++x)
                if (qGray(image.pixel(x, y)) < 100) {
                    const double away = std::hypot(x + 0.5 - 200, y + 0.5 - 200);
                    QVERIFY2(away > r - 9 && away < r + 25, qPrintable(QStringLiteral("%1 %2").arg(x).arg(y)));
                    ++quarter[static_cast<size_t>((x >= 200) + 2 * (y >= 200))];
                }
        QVERIFY(quarter[0] > 20 && quarter[1] > 20 && quarter[2] > 20 && quarter[3] > 20);
        // Deux lignes sur le cercle : la seconde suit la première, ou va sur la moitié d'en face, à l'endroit (PhotoCraft #19136)
        img::TextContent seal = t;
        seal.text = "HAUT\nLE BAS\nAUTRE";
        seal.align = img::TextContent::Align::Center;
        seal.runs.push_back({8, seal.firstStyle()});
        seal.runs.back().style.styles |= img::TextContent::Underline;
        QVERIFY(img::putTextOnPath(seal, circle, 0));
        const auto centers = [&](const img::TextContent& c) {
            std::vector<QPointF> out;
            const QTransform m = QTransform(c.m[0], c.m[1], c.m[2], c.m[3], c.m[4], c.m[5]);
            for (const TextGlyph& g : textGlyphs(*layoutText(c))) out.push_back(m.map(g.path).boundingRect().center());
            return out;
        };
        const std::vector<QPointF> around = centers(seal);
        seal.shape->lowerHalf = true;
        const std::vector<QPointF> halves = centers(seal);
        QVERIFY(around.size() == halves.size() && around.size() >= 14);
        for (size_t i = 0; i < 4; ++i) QCOMPARE(halves[i], around[i]); // la première ligne ne bouge pas
        for (size_t i = 4; i < halves.size(); ++i) QVERIFY(around[i].y() < 200 && halves[i].y() > 200); // le trait souligné compris
        // « LE BAS » centré en bas ; Qt rend ses deux séries, dont celle qui est soulignée, dans un ordre quelconque
        std::array<double, 5> across{};
        for (size_t i = 0; i < 5; ++i) across[i] = halves[4 + i].x();
        std::ranges::sort(across);
        QVERIFY(std::abs((across[0] + across[4]) / 2 - 200) < 12 && across[4] - across[0] > 40);
        for (size_t i = 9; i < 14; ++i) QVERIFY(std::hypot(halves[i].x() - 200, halves[i].y() - 200) > r + 5); // la troisième au dehors
        info = layoutText(seal);
        const QTransform sealed = QTransform::fromTranslate(seal.m[4], seal.m[5]);
        for (int i = 0; i <= info->text.size(); ++i) {
            const QLineF bar = sealed.map(caretLine(*info, i));
            QVERIFY((bar.center().y() < 200) == (i <= 4) && std::abs(bar.length() - (info->lines[0].ascent + info->lines[0].descent)) < 0.5);
            QCOMPARE(hitText(*info, caretLine(*info, i).center()), i);
            if (i > 5 && i <= 11) QVERIFY(bar.center().x() > sealed.map(caretLine(*info, i - 1)).center().x()); // en bas aussi, de gauche à droite
        }
        const auto marked = textRangeShapes(*info, 0, static_cast<int>(info->text.size()));
        QVERIFY(marked.size() == 3 && sealed.map(marked[0]).boundingRect().bottom() < 200 && sealed.map(marked[1]).boundingRect().top() > 200 && sealed.map(marked[2]).boundingRect().top() > 200);
        QVERIFY(sealed.mapRect(info->bounds).bottom() > 300 && !pathHidesText(*info));
        // Sans deuxième ligne, ou en vertical : rien ne change
        for (const bool vertical : {false, true}) {
            img::TextContent one = t;
            one.vertical = vertical;
            one.text = vertical ? "AB\nCD" : "HAUT";
            QVERIFY(img::putTextOnPath(one, circle, 0));
            const auto was = centers(one);
            one.shape->lowerHalf = true;
            QVERIFY(centers(one) == was);
        }
        // Dans un triangle : chaque ligne tient dans la forme, et la première est la plus courte
        img::TextContent area = t;
        area.size = 12;
        area.text.clear();
        for (int i = 0; i < 60; ++i) area.text += "le mot ";
        img::Path triangle;
        triangle.subpaths = {line({Knot::corner(150, 0), Knot::corner(300, 300), Knot::corner(0, 300)}, true)};
        QVERIFY(img::putTextInArea(area, triangle));
        info = layoutText(area);
        QVERIFY(info->shownLines > 5);
        const auto shape = img::AreaShape::make(triangle);
        for (int i = 0; i < info->shownLines; ++i) {
            const TextLayoutInfo::Line& l = info->lines[static_cast<size_t>(i)];
            const double half = l.base / 2 + 0.6; // largeur du triangle à cette hauteur
            QVERIFY(l.carets.front() >= 150 - half && l.carets.back() <= 150 + half + 4);
        }
        QVERIFY(widthOf(info->lines[0]) < widthOf(info->lines[static_cast<size_t>(info->shownLines - 2)]));
        // Un paragraphe vide dans la forme prend sa ligne
        area.text = "un\n\ndeux";
        info = layoutText(area);
        QVERIFY(info->shownLines == 3 && info->lines[0].base < info->lines[1].base && info->lines[1].base < info->lines[2].base);
        // Un trou : deux morceaux sur la même ligne de base
        img::Path ring;
        ring.subpaths = {line({Knot::corner(0, 0), Knot::corner(300, 0), Knot::corner(300, 200), Knot::corner(0, 200)}, true),
                         line({Knot::corner(120, 0), Knot::corner(180, 0), Knot::corner(180, 200), Knot::corner(120, 200)}, true)};
        ring.subpaths[1].op = img::PathOp::Subtract;
        area.text = "le mot le mot le mot le mot le mot le mot le mot le mot le mot";
        QVERIFY(img::putTextInArea(area, ring));
        info = layoutText(area);
        QVERIFY(info->lines.size() > 1 && info->lines[0].base == info->lines[1].base && info->lines[1].carets.front() >= 180);
        QCOMPARE(hitText(*info, caretLine(*info, info->lines[1].start + 2).pointAt(0.5)), info->lines[1].start + 2);
        area.vertical = true;
        QVERIFY(layoutText(area) && !layoutText(area)->bounds.isEmpty());
    }

    // Outil Texte sur un tracé et dans une forme : clic, saisie, repères de début et de fin, libération
    void textOnPath()
    {
        using img::Knot;
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(500, 400, true);
        Session* s = w.currentSession();
        const img::Document& d = s->doc();
        const int work = s->drawingPath();
        img::Path& path = *s->pathAt(work);
        path.subpaths = {img::Subpath{false, {Knot::corner(50, 100), Knot::corner(450, 100)}},
                         img::Subpath{true, {Knot::corner(100, 180), Knot::corner(400, 180), Knot::corner(400, 380), Knot::corner(100, 380)}}};
        s->pathEdited(QStringLiteral("Tracé"));
        w.setTool(Tool::Type);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto send = [&](QEvent::Type type, QPoint p) {
            QMouseEvent e(type, QPointF(p), c->mapToGlobal(QPointF(p)), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(c, &e);
        };
        const auto drag = [&](QPoint from, QPoint to, bool release = true) {
            send(QEvent::MouseButtonPress, from);
            for (int i = 1; i <= 8; ++i) send(QEvent::MouseMove, from + (to - from) * i / 8);
            if (release) send(QEvent::MouseButtonRelease, to);
        };
        // Un clic sur le contour, à 100 px du début
        QTest::mouseClick(c, Qt::LeftButton, {}, at(150, 100));
        QVERIFY(c->isEditingText() && c->editedContent()->onPath());
        const double pixel = 1.5 / c->zoom();
        QVERIFY(std::abs(c->editedContent()->shape->start - 100) < pixel);
        QCOMPARE(c->editedContent()->shape->path.subpaths.size(), size_t(1));
        QTest::keyClicks(c, QStringLiteral("Bonjour"));
        QCOMPARE(c->editedText(), QStringLiteral("Bonjour"));
        QVERIFY(img::contentBounds(*d.activeLayer()).w > 10); // dessiné pendant la saisie
        c->commitText();
        const int layer = d.active();
        const auto text = [&]() -> const img::TextContent& { return *d.layer(layer).text; };
        QVERIFY(text().onPath() && d.paths.size() == 1 && d.paths[0].path.subpaths.size() == 2); // le tracé du document reste
        // Dans la forme fermée
        s->setActivePath(work);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(300, 300));
        QVERIFY(c->isEditingText() && c->editedContent()->inArea());
        QTest::keyClicks(c, QStringLiteral("Dans la forme"));
        c->commitText();
        const int inside = d.active();
        QVERIFY(inside != layer && d.layer(inside).text->inArea());
        QVERIFY(!w.command(QStringLiteral("type.convertToPointText"))->isEnabled() && !w.command(QStringLiteral("type.convertTextShape"))->isEnabled());
        QAction* release = w.command(QStringLiteral("type.detachFromPath"));
        QVERIFY(release && release->isEnabled());
        release->trigger();
        QVERIFY(!d.layer(inside).text->shape && d.layer(inside).text->box && w.command(QStringLiteral("type.convertToPointText"))->isEnabled() && !release->isEnabled());
        s->undo();
        QVERIFY(d.layer(inside).text->inArea());
        // Ailleurs, un texte ordinaire
        s->setActivePath(work);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(40, 300));
        QVERIFY(c->isEditingText() && !c->editedContent()->shape);
        QTest::keyClick(c, Qt::Key_Escape);
        if (c->isEditingText()) c->commitText();

        // Repères : le début
        s->setActiveLayer(layer);
        s->setActivePath(-1);
        w.setTool(Tool::PathSelection);
        int states = s->history().count();
        drag(at(150, 100), at(200, 100));
        QVERIFY2(std::abs(text().shape->start - 150) < 2 * pixel, qPrintable(QString::number(text().shape->start)));
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QVERIFY(std::abs(text().shape->start - 100) < pixel);
        s->setActiveLayer(layer); // l'historique rend aussi le calque et le tracé choisis à cet état
        s->setActivePath(-1);
        // La fin, puis de l'autre côté du tracé
        drag(at(450, 100), at(350, 100));
        QVERIFY2(text().shape->end && std::abs(*text().shape->end - 300) < 2 * pixel && !text().shape->flip,
                 qPrintable(QStringLiteral("%1 %2 %3").arg(text().shape->start).arg(text().shape->end.value_or(-1)).arg(text().shape->flip)));
        const img::TextShape before = *text().shape;
        drag(at(350, 98), at(350, 130), false); // pris au-dessus, mené au-dessous
        QVERIFY(text().shape->flip);
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(*text().shape == before);
        send(QEvent::MouseButtonRelease, at(350, 130));
        drag(at(350, 98), at(350, 130));
        QVERIFY(text().shape->flip && std::abs(text().shape->start - 100) < 2 * pixel);
        const img::Rect ink = img::contentBounds(d.layer(layer));
        QVERIFY(ink.y + ink.h / 2 > 100); // sous le tracé
        // Un simple clic ne change rien
        states = s->history().count();
        QTest::mouseClick(c, Qt::LeftButton, {}, at(350, 100));
        QCOMPARE(s->history().count(), states);
        // Fichier .imagine
        const std::vector<uint8_t> bytes = img::encodeDocument(d);
        img::Document back(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QVERIFY(*back.layer(layer).text == text() && *back.layer(inside).text == *d.layer(inside).text);
        // Flèches : le repère pris en dernier suit le tracé, une étape par touche (craft-libs path_text.rs)
        w.setTool(Tool::Hand);
        w.setTool(Tool::PathSelection); // rien n'est pris
        states = s->history().count();
        QTest::keyClick(c, Qt::Key_Right);
        QCOMPARE(s->history().count(), states);
        const auto place = [&] { return *img::textPathRange(text()); };
        img::TextPathRange was = place();
        QTest::mouseClick(c, Qt::LeftButton, {}, at(was.flip ? 50 + 400 - was.end : 50 + was.end, 100)); // la fin
        QVERIFY(was.flip && s->history().count() == states);
        QTest::keyClick(c, Qt::Key_Left); // de l'autre côté le texte va vers la gauche : la flèche avance
        QVERIFY(std::abs(place().end - was.end - 1) < 1e-6 && place().start == was.start && s->history().count() == states + 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Placer le texte sur le tracé"));
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        QVERIFY(std::abs(place().end - was.end + 9) < 1e-6 && s->history().count() == states + 2);
        QTest::keyClick(c, Qt::Key_Up); // en travers du tracé
        QTest::keyClick(c, Qt::Key_Down);
        QCOMPARE(s->history().count(), states + 2);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(450 - was.start, 100)); // le début
        was = place();
        QTest::keyClick(c, Qt::Key_Left);
        QVERIFY(std::abs(place().start - was.start - 1) < 1e-6 && place().end == was.end);
        was = place();
        const QPointF letters = QPointF(img::contentBounds(d.layer(layer)).x + img::contentBounds(d.layer(layer)).w / 2.0, 100 + 6);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(letters.x(), letters.y())); // le texte : les deux repères
        QTest::keyClick(c, Qt::Key_Right);
        QVERIFY2(std::abs(place().start - was.start + 1) < 1e-6 && std::abs(place().end - was.end + 1) < 1e-6, qPrintable(QStringLiteral("%1 %2 / %3 %4").arg(was.start).arg(was.end).arg(place().start).arg(place().end)));
        // Le texte est pris : Tab passe au début, à la fin, puis revient au texte ; Maj + Tab à l'envers. Les panneaux restent
        const auto steps = [&](double start, double end) {
            const img::TextPathRange before = place();
            QTest::keyClick(c, Qt::Key_Left);
            const img::TextPathRange after = place();
            return std::abs(after.start - before.start - start) < 1e-6 && std::abs(after.end - before.end - end) < 1e-6;
        };
        QTest::keyClick(c, Qt::Key_Tab);
        QVERIFY(steps(1, 0));
        QTest::keyClick(c, Qt::Key_Tab);
        QVERIFY(steps(0, 1));
        QTest::keyClick(c, Qt::Key_Tab);
        QVERIFY(steps(1, 1));
        QTest::keyClick(c, Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(steps(0, 1));
        QCOMPARE(w.panelsHidden(), 0);
        // Le calque change de rang : son repère reste pris
        const uint64_t uid = d.layer(layer).uid;
        s->moveLayerToFront();
        const int moved = d.active();
        QVERIFY(moved != layer && d.layer(moved).uid == uid);
        const double end = img::textPathRange(*d.layer(moved).text)->end;
        QTest::keyClick(c, Qt::Key_Left);
        QVERIFY(std::abs(img::textPathRange(*d.layer(moved).text)->end - end - 1) < 1e-6);
        s->undo();
        s->undo();
        s->setActiveLayer(layer);
        s->setActivePath(-1);
        QCOMPARE(d.layer(layer).uid, uid);
        // Échap le lâche : Tab revient aux panneaux
        QTest::keyClick(c, Qt::Key_Escape);
        states = s->history().count();
        QTest::keyClick(c, Qt::Key_Left);
        QCOMPARE(s->history().count(), states);
        QTest::keyClick(c, Qt::Key_Tab);
        QCOMPARE(w.panelsHidden(), 1);
        QTest::keyClick(c, Qt::Key_Tab);
        QCOMPARE(w.panelsHidden(), 0);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(450 - place().start, 100));
        QVERIFY(steps(1, 0));
        // Verrouillé, ou avec un autre outil, plus rien
        states = s->history().count();
        was = place();
        s->doc().layer(layer).locks |= img::LockPosition;
        QTest::keyClick(c, Qt::Key_Right);
        s->doc().layer(layer).locks &= ~img::LockPosition;
        w.setTool(Tool::Hand);
        w.setTool(Tool::PathSelection);
        QTest::keyClick(c, Qt::Key_Right);
        QVERIFY(place() == was && s->history().count() == states);
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) c->grab().save(dir + QStringLiteral("/texte-trace.png"));
        // Libéré : texte de point, au départ
        release->trigger();
        QVERIFY(!text().shape && !text().box);
    }

    // La largeur et l'inclinaison choisies avant ne suivent ni un style, ni une autre police (PhotoCraft #27104)
    void chosenFontDropsAxes()
    {
        for (const bool family : {false, true}) {
            ToolState t;
            for (const char* tag : {"wdth", "slnt"}) t.setTextAxis(tag, 80);
            t.setTextFamily(QString::fromStdString(t.text.family)); // la même : ses axes restent
            QVERIFY(t.text.axis("wdth") && t.text.axis("slnt"));
            if (family) t.setTextFamily(QStringLiteral("Autre police"));
            else t.setTextStyle(QStringLiteral("Bold"));
            QVERIFY(!t.text.axis("wdth") && !t.text.axis("slnt"));
        }
    }

    // Quand la face fixe n'a pas la graisse ou la chasse, sa voisine variable prend le relais (PhotoCraft #27104).
    void mixedFontAxes()
    {
        const QString family = QStringLiteral("Imagine Axes Test");
        const QString regular = QStringLiteral(IMAGINE_TEST_FIXTURES "/axes-regular.ttf");
        const QString variable = QStringLiteral(IMAGINE_TEST_FIXTURES "/axes-variable.ttf");
        for (const bool fixedFirst : {true, false}) {
            const int first = QFontDatabase::addApplicationFont(fixedFirst ? regular : variable);
            QVERIFY(first >= 0);
            const auto removeFirst = qScopeGuard([&] { QFontDatabase::removeApplicationFont(first); });
            ToolState tools;
            tools.setTextFamily(family);
            tools.setTextStyle(QStringLiteral("Regular"));
            const auto advance = [&] {
                QFont f = textFont(tools.text, img::TextContent::AntiAlias::Smooth, false);
                f.setPixelSize(100);
                return QFontMetricsF(f).horizontalAdvance(QStringLiteral("A"));
            };
            const auto near = [&](double wanted) { return std::abs(advance() - wanted) < 0.1; };
            if (fixedFirst) {
                tools.setTextAxis("wght", 800);
                QVERIFY(near(57)); // la seule face disponible
            }
            const int second = QFontDatabase::addApplicationFont(fixedFirst ? variable : regular);
            QVERIFY(second >= 0);
            const auto removeSecond = qScopeGuard([&] { QFontDatabase::removeApplicationFont(second); });
            tools.setTextStyle(QStringLiteral("Regular"));
            QVERIFY(near(57));
            tools.setTextAxis("wght", 400);
            QVERIFY(near(57)); // à graisse égale, la fixe l'emporte
            tools.setTextAxis("wght", 800);
            QVERIFY(near(70));
            tools.setTextAxis("wdth", 75);
            QVERIFY(near(52.5));
            tools.setTextAxis("wght", 400);
            QVERIFY(near(32.5)); // la fixe a cette graisse, mais pas cette chasse
            tools.setTextStyle(QStringLiteral("Light Condensed"));
            QVERIFY(near(27.5));
            tools.setTextAxis("wght", 800);
            QVERIFY(near(52.5)); // la chasse de l'instance nommée est restée
            tools.setTextStyle(QStringLiteral("ExtraBold"));
            QVERIFY(missingTextFont(tools.text).isEmpty());
            QVERIFY(near(70));
            tools.setTextStyle(QStringLiteral("Regular"));
            tools.setTextAxis("slnt", -10);
            QVERIFY(near(60)); // l'inclinaison seule quitte la face fixe
            tools.setTextAxis("slnt", 0);
            QVERIFY(near(57));
            tools.setTextStyle(QStringLiteral("Light Oblique"));
            tools.setTextAxis("wght", 800);
            QVERIFY(near(75)); // l'instance garde son inclinaison de −5°
            tools.setTextStyle(QStringLiteral("ExtraBold Italic"));
            QVERIFY(missingTextFont(tools.text).isEmpty());
            QVERIFY(near(75)); // la face droite sait dessiner l'italique par son axe
            tools.setTextStyle(QStringLiteral("Regular"));
            tools.setTextAxis("ital", 1);
            QVERIFY(near(55));
            tools.setTextAxis("ital", 0);
            QVERIFY(near(57));
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
            tools.setTextStyle(QStringLiteral("Regular"));
            CharacterPanel panel(&tools);
            panel.refresh();
            auto* weight = panel.findChild<QDoubleSpinBox*>(QStringLiteral("axisValue_wght"));
            auto* width = panel.findChild<QDoubleSpinBox*>(QStringLiteral("axisValue_wdth"));
            QVERIFY(weight && width);
            QCOMPARE(weight->value(), 400.0);
            QCOMPARE(width->value(), 100.0);
            width->setValue(75);
            QVERIFY(near(32.5));
            weight->setValue(800);
            QVERIFY(near(52.5));
#endif
        }
    }

    // Axes d'une police variable : curseurs du panneau Caractère, texte redessiné, style de caractère
    void variableFontAxes()
    {
#if QT_VERSION < QT_VERSION_CHECK(6, 9, 0)
        QSKIP("QFontInfo::variableAxes : Qt 6.9");
#else
        QString family;
        for (const QString& f : QFontDatabase::families()) {
            const QStringList styles = QFontDatabase::styles(f);
            if (!styles.contains(QStringLiteral("Regular")) || !styles.contains(QStringLiteral("Bold"))) continue;
            const auto axes = QFontInfo(QFontDatabase::font(f, QStringLiteral("Regular"), 12)).variableAxes();
            if (std::ranges::any_of(axes, [](const auto& a) { return a.tag().toString() == "wght" && a.minimumValue() <= 300 && a.maximumValue() >= 700; })) {
                family = f;
                break;
            }
        }
        if (family.isEmpty()) QSKIP("aucune police variable installée");
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(600, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Imagine";
        t.family = family.toStdString();
        t.style = "Regular";
        t.size = 40;
        t.m = {1, 0, 0, 1, 50, 150};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        w.command(QStringLiteral("window.panel.character"))->trigger();
        CharacterPanel* panel = w.characterPanel();
        auto* value = panel->findChild<QDoubleSpinBox*>(QStringLiteral("axisValue_wght"));
        auto* slider = panel->findChild<QSlider*>(QStringLiteral("axisSlider_wght"));
        QVERIFY(value && slider && value->isVisible());
        QCOMPARE(value->value(), 400.0); // celle du style
        const auto ink = [&] {
            const img::Layer& l = s->doc().layer(layer);
            const img::Rect r = img::contentBounds(l);
            double sum = 0;
            for (int y = r.y; y < r.y + r.h; ++y)
                for (int x = r.x; x < r.x + r.w; ++x) sum += l.pixels.pixel(x - l.x, y - l.y).a;
            return sum;
        };
        const double regular = ink();
        const int states = s->history().count();
        value->setValue(700);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(s->doc().layer(layer).text->axis("wght").value(), 700.f);
        const double heavy = ink();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            panel->grab().save(dir + QStringLiteral("/caractere-axes.png"));
            w.grab().save(dir + QStringLiteral("/proprietes-axes.png"));
        }
        QVERIFY2(heavy > regular * 1.15, qPrintable(QStringLiteral("%1 %2").arg(regular).arg(heavy)));
        // Depuis le style gras, la même graisse donne le même dessin
        img::CharStyle bold = s->doc().layer(layer).text->firstStyle();
        const QFont plain = textFont(bold, img::TextContent::AntiAlias::Smooth, false);
        bold.style = "Bold";
        QCOMPARE(textFont(bold, img::TextContent::AntiAlias::Smooth, false).weight(), plain.weight());
        // Le style de caractère garde l'axe
        QVERIFY(s->editTextStyles([&](img::Document& d) { return img::createTextStyle(d, false, "Lourd", *d.layer(layer).text); }, QStringLiteral("Style")));
        QCOMPARE(s->doc().textStyles.character.front().chars.value.axis("wght").value(), 700.f);
        slider->setValue(0);
        QCOMPARE(s->doc().layer(layer).text->axis("wght").value(), static_cast<float>(value->minimum()));
        QVERIFY(ink() < regular);
        // Un style de police choisi reprend sa graisse
        w.tools().setTextStyle(QStringLiteral("Bold"));
        emit panel->changed();
        QVERIFY(!s->doc().layer(layer).text->axis("wght"));
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->style), QStringLiteral("Bold"));
        QCOMPARE(value->value(), 700.0);
        QVERIFY(s->editTextStyles([&](img::Document& d) { return img::applyTextStyle(d, false, "Lourd", {layer}, true); }, QStringLiteral("Style")));
        QCOMPARE(s->doc().layer(layer).text->axis("wght").value(), 700.f);
#endif
    }

    void characterPanel()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(600, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Imagine";
        t.size = 40;
        t.m = {1, 0, 0, 1, 50, 150};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const img::Rect before = img::contentBounds(s->doc().layer(layer));
        QVERIFY(before.w > 50);
        // Fenêtre › Caractère ouvre le panneau ; il montre le corps du calque de texte actif
        w.command(QStringLiteral("window.panel.character"))->trigger();
        CharacterPanel* panel = w.characterPanel();
        QVERIFY(panel && panel->isVisible());
        QCOMPARE(panel->sizeBox()->currentText(), QStringLiteral("40 pt"));
        // Approche +200 : le texte s'élargit, sans outil Texte actif, en un état d'historique
        const int states = s->history().count();
        panel->trackingBox()->setEditText(QStringLiteral("200"));
        emit panel->trackingBox()->lineEdit()->editingFinished();
        QCOMPARE(s->doc().layer(layer).text->tracking, 200);
        QCOMPARE(s->history().count(), states + 1);
        const img::Rect wide = img::contentBounds(s->doc().layer(layer));
        QVERIFY(wide.w > before.w + 40); // 200 millièmes de 40 pt : 8 px de plus par caractère
        // Échelle horizontale 50 % : plus étroit qu'avant ; décalage de la ligne de base : le texte monte
        panel->trackingBox()->setEditText(QStringLiteral("0"));
        emit panel->trackingBox()->lineEdit()->editingFinished();
        panel->horizontalScale()->setValue(50);
        const img::Rect narrow = img::contentBounds(s->doc().layer(layer));
        QVERIFY(narrow.w < before.w * 0.75);
        panel->horizontalScale()->setValue(100);
        panel->baselineShift()->setValue(20);
        QVERIFY(img::contentBounds(s->doc().layer(layer)).y < before.y - 15);
        panel->baselineShift()->setValue(0);
        // Capitales puis petites capitales : l'un remplace l'autre ; exposant : plus petit et plus haut
        panel->styleButton(2)->click();
        QVERIFY(s->doc().layer(layer).text->has(img::TextContent::AllCaps));
        panel->styleButton(3)->click();
        QVERIFY(!s->doc().layer(layer).text->has(img::TextContent::AllCaps));
        QVERIFY(s->doc().layer(layer).text->has(img::TextContent::SmallCaps));
        panel->styleButton(3)->click();
        panel->styleButton(4)->click();
        const img::Rect sup = img::contentBounds(s->doc().layer(layer));
        QVERIFY(sup.h < before.h && sup.y < before.y);
        panel->styleButton(4)->click();
        // Interlignage : un nombre, ou (Auto) ; un texte non numérique revient à (Auto)
        panel->leadingBox()->setEditText(QStringLiteral("60"));
        emit panel->leadingBox()->lineEdit()->editingFinished();
        QCOMPARE(s->doc().layer(layer).text->leading, 60.f);
        panel->leadingBox()->setEditText(QStringLiteral("auto"));
        emit panel->leadingBox()->lineEdit()->editingFinished();
        QCOMPARE(s->doc().layer(layer).text->leading, 0.f);
        QCOMPARE(panel->leadingBox()->currentText(), QStringLiteral("(Auto)"));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) panel->grab().save(out + QStringLiteral("/caractere.png"));
        // Annuler rend l'approche d'avant
        s->undo();
        QCOMPARE(s->doc().layer(layer).text->leading, 60.f);
    }

    // Le titre dit ce qui est dupliqué ; un plan de travail n'est pas un simple groupe (PhotoCraft #28137)
    void duplicateDialogTitle()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(50, 50, true)->session();
        s->addLayer();
        const auto title = [&] {
            QString t;
            QTimer::singleShot(0, &w, [&t] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    t = dlg->windowTitle();
                    dlg->reject();
                }
            });
            w.command(QStringLiteral("layer.duplicate"))->trigger();
            return t;
        };
        QCOMPARE(title(), QStringLiteral("Dupliquer le calque"));
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        QCOMPARE(title(), QStringLiteral("Dupliquer le groupe"));
        s->doc().activeLayer()->artboard.emplace();
        QCOMPARE(title(), QStringLiteral("Dupliquer le plan de travail"));
    }

    // PhotoCraft #28113 : l'Arrière-plan reste celui d'un document neuf, sous son nom ; ailleurs le nom tapé revient
    void duplicateBackgroundToNew()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(40, 30, true));
        QVERIFY(w.newDocument(64, 64, true));
        Session* s = w.currentSession();
        QVERIFY(s->doc().layer(0).background);
        const std::string own = s->doc().layer(0).name;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("duplicateLayerName"));
            auto* to = dlg->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"));
            name->setText(QStringLiteral("Foo"));
            to->setCurrentIndex(to->count() - 1);
            QVERIFY(!name->isEnabled());
            QCOMPARE(name->text().toStdString(), own);
            to->setCurrentIndex(0);
            QVERIFY(name->isEnabled());
            QCOMPARE(name->text(), QStringLiteral("Foo"));
            to->setCurrentIndex(to->count() - 1);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.duplicate"))->trigger();
        Session* fresh = w.currentSession();
        QVERIFY(fresh != s);
        QCOMPARE(fresh->doc().layerCount(), 1);
        QVERIFY(fresh->doc().layer(0).background);
        QCOMPARE(fresh->doc().layer(0).name, own);
        QCOMPARE(fresh->doc().layer(0).locks, s->doc().layer(0).locks);
    }

    // L'Arrière-plan dupliqué avec un autre calque vers un document ouvert : un calque ordinaire, sans verrou, qui garde
    // son nom (PhotoCraft #32915) ; un glisser lui donne toujours un nom de calque
    void duplicateBackgroundAmongLayers()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(64, 64, false));
        Session* target = w.currentSession();
        QVERIFY(w.newDocument(64, 64, true));
        Session* s = w.currentSession();
        const std::string own = s->doc().layer(0).name;
        s->addLayer();
        s->renameLayer(1, QStringLiteral("Encre"));
        s->setLayerSelection({0, 1}, 1);
        QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
        const int count = target->doc().layerCount();
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"))->setCurrentIndex(0);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.duplicate"))->trigger();
        QCOMPARE(target->doc().layerCount(), count + 2);
        const img::Layer& copy = target->doc().layer(count);
        QCOMPARE(copy.name, own);
        QVERIFY(!copy.background);
        QCOMPARE(copy.allLocks(), 0);
        QCOMPARE(target->doc().layer(count + 1).name, std::string("Encre"));
        QVERIFY(target->receiveLayers(s->doc(), {}));
        QVERIFY(target->doc().layer(count + 2).name != own);
    }

    void duplicateLayerDialog()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(40, 30, true));
        Session* card = w.currentSession();
        QVERIFY(w.newDocument(64, 64, true));
        Session* s = w.currentSession();
        s->addLayer();
        s->renameLayer(1, QStringLiteral("Encre"));
        s->doc().layer(1).pixels.fillRect({50, 50, 10, 10}, {0, 0, 0, 255});
        const auto answer = [&](const QString& expected, std::function<void(QDialog*)> fill) {
            QTimer::singleShot(0, &w, [expected, fill] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QStringLiteral("duplicateLayerDialog"));
                QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("duplicateLayerName"))->text(), expected);
                fill(dlg);
                dlg->accept();
            });
            w.command(QStringLiteral("layer.duplicate"))->trigger();
        };
        // Dans le même document, sous le nom tapé
        const int states = s->history().count();
        answer(QStringLiteral("Encre copie"), [](QDialog* d) { d->findChild<QLineEdit*>(QStringLiteral("duplicateLayerName"))->setText(QStringLiteral("Ombre")); });
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(s->doc().layer(2).name, std::string("Ombre"));
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        s->doc().layer(1).pixels.fillRect({50, 50, 10, 10}, {0, 0, 0, 255});
        // Vers un autre document : le nom du calque, centré quand il tomberait hors du canevas
        s->setActiveLayer(1);
        const int originState = s->history().index();
        answer(QStringLiteral("Encre copie"), [](QDialog* d) {
            d->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"))->setCurrentIndex(0);
            QCOMPARE(d->findChild<QLineEdit*>(QStringLiteral("duplicateLayerName"))->text(), QStringLiteral("Encre"));
        });
        // Le document d'origine reste actif et son historique ne bouge pas ; la copie est le calque actif de l'autre (PhotoCraft #14605)
        QCOMPARE(w.currentSession(), s);
        QCOMPARE(s->history().index(), originState);
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(card->doc().active(), 1);
        QCOMPARE(card->doc().layerCount(), 2);
        QCOMPARE(card->doc().layer(1).name, std::string("Encre"));
        QCOMPARE(img::contentBounds(card->doc().layer(1)), (img::Rect{15, 10, 10, 10}));
        // Nouveau document nommé, avec la copie seule
        answer(QStringLiteral("Encre copie"), [](QDialog* d) {
            auto* to = d->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"));
            to->setCurrentIndex(to->count() - 1);
            d->findChild<QLineEdit*>(QStringLiteral("duplicateLayerDocumentName"))->setText(QStringLiteral("Carte"));
        });
        Session* fresh = w.currentSession();
        QVERIFY(fresh != card && fresh != s);
        QCOMPARE(fresh->title(), QStringLiteral("Carte"));
        QCOMPARE(fresh->doc().layerCount(), 1);
        QCOMPARE(fresh->doc().layer(0).name, std::string("Encre"));
        QVERIFY(fresh->isModified()); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #27844)
        // Un groupe suit la même règle ; un nom tapé reste, même s'il redevient la première proposition (PhotoCraft #27856)
        {
            QVERIFY(w.newDocument(64, 64, false));
            Session* g = w.currentSession();
            img::Layer in, folder;
            in.depth = 1;
            in.name = "Dedans";
            folder.group = true;
            folder.name = "Dossier";
            g->doc().restore({in, folder}, 1, {});
            g->commit(QStringLiteral("Groupe"));
            const int at = w.documentArea()->tabs()->currentIndex();
            const auto field = [](QDialog* d) { return d->findChild<QLineEdit*>(QStringLiteral("duplicateLayerName")); };
            const auto to = [](QDialog* d) { return d->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument")); };
            answer(QStringLiteral("Dossier copie"), [&](QDialog* d) {
                const int source = to(d)->currentIndex();
                to(d)->setCurrentIndex(0);
                QCOMPARE(field(d)->text(), QStringLiteral("Dossier"));
                to(d)->setCurrentIndex(source);
                QCOMPARE(field(d)->text(), QStringLiteral("Dossier copie"));
                field(d)->setText(QStringLiteral("Lot"));
                to(d)->setCurrentIndex(0);
                QCOMPARE(field(d)->text(), QStringLiteral("Lot"));
                field(d)->setText(QStringLiteral("Dossier copie"));
                to(d)->setCurrentIndex(to(d)->count() - 1);
                QCOMPARE(field(d)->text(), QStringLiteral("Dossier copie"));
                field(d)->clear();
                to(d)->setCurrentIndex(0);
                QCOMPARE(field(d)->text(), QStringLiteral("Dossier"));
                to(d)->setCurrentIndex(to(d)->count() - 1);
                field(d)->clear(); // vide : le nom du groupe
            });
            Session* made = w.currentSession();
            QVERIFY(made != g);
            QCOMPARE(made->doc().layerCount(), 2);
            QCOMPARE(made->doc().layer(1).name, std::string("Dossier"));
            QCOMPARE(made->doc().layer(0).name, std::string("Dedans"));
            // Les deux documents se ferment : la suite compte les onglets
            made->markSaved(QStringLiteral("/tmp/essai.png"));
            w.command(QStringLiteral("file.close"))->trigger();
            w.documentArea()->tabs()->setCurrentIndex(at);
            g->markSaved(QStringLiteral("/tmp/essai.png"));
            w.command(QStringLiteral("file.close"))->trigger();
        }
        // Destination › Plan de travail (PhotoCraft #14613, #27852) : Zone de travail, puis les plans du document choisi du
        // bas vers le haut, celui de son calque actif proposé ; la copie va dans le plan choisi, même quand deux plans
        // portent le même nom, et y garde sa place comptée depuis l'origine du plan
        QVERIFY(w.newDocument(300, 200, false));
        Session* boards = w.currentSession();
        {
            img::Layer inLow, low, inHigh, high;
            inLow.depth = inHigh.depth = 1;
            inLow.name = "Bas";
            inHigh.name = "Haut";
            low.group = high.group = true;
            low.name = high.name = "Plan";
            low.artboard = img::Artboard{{0, 0, 100, 80}, img::Artboard::Background::White};
            high.artboard = img::Artboard{{150, 0, 100, 80}, img::Artboard::Background::White};
            boards->doc().restore({inLow, low, inHigh, high}, 0, {});
            boards->commit(QStringLiteral("Plans"));
        }
        const uint64_t highBoard = boards->doc().layer(3).uid;
        w.documentArea()->tabs()->setCurrentIndex(1);
        QCOMPARE(w.currentSession(), s);
        s->setActiveLayer(1);
        answer(QStringLiteral("Encre copie"), [](QDialog* d) {
            auto* to = d->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"));
            auto* board = d->findChild<QComboBox*>(QStringLiteral("duplicateLayerArtboard"));
            QVERIFY(board && !board->isEnabled()); // pas de plan de travail dans le document d'origine
            QCOMPARE(board->count(), 1);
            QCOMPARE(board->itemText(0), QStringLiteral("Zone de travail"));
            to->setCurrentIndex(to->count() - 1);
            QVERIFY(!board->isEnabled()); // Nouveau non plus
            to->setCurrentIndex(0);
            QVERIFY(!board->isEnabled()); // ni un document sans plan de travail
            to->setCurrentIndex(3);
            QVERIFY(board->isEnabled());
            QCOMPARE(board->count(), 3);
            QCOMPARE(board->itemText(1), QStringLiteral("Plan"));
            QCOMPARE(board->itemText(2), QStringLiteral("Plan"));
            QCOMPARE(board->currentIndex(), 1); // le plan du calque actif de ce document
            board->setCurrentIndex(2);
        });
        QCOMPARE(w.currentSession(), s);
        {
            const img::Document& d = boards->doc();
            QCOMPARE(d.layerCount(), 5);
            QCOMPARE(d.layer(d.active()).name, std::string("Encre"));
            QCOMPARE(d.active(), 3); // en haut du contenu du plan
            QCOMPARE(d.layer(img::artboardOf(d, d.active())).uid, highBoard);
            QCOMPARE(img::contentBounds(d.layer(d.active())), (img::Rect{200, 50, 10, 10}));
        }
        // Zone de travail, le calque actif de la destination dans un plan : comme ce plan, au-dessus du calque actif
        w.documentArea()->tabs()->setCurrentIndex(1);
        answer(QStringLiteral("Encre copie"), [](QDialog* d) {
            d->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"))->setCurrentIndex(3);
            auto* board = d->findChild<QComboBox*>(QStringLiteral("duplicateLayerArtboard"));
            QCOMPARE(board->currentIndex(), 2);
            board->setCurrentIndex(0);
        });
        {
            const img::Document& d = boards->doc();
            QCOMPARE(d.layerCount(), 6);
            QCOMPARE(d.active(), 4);
            QCOMPARE(d.layer(img::artboardOf(d, d.active())).uid, highBoard);
        }
        // Un glisser de calques n'en désigne pas : les copies vont au-dessus du calque actif, sans décalage du plan
        QVERIFY(boards->receiveLayers(s->doc(), {}));
        QCOMPARE(img::contentBounds(boards->doc().layer(boards->doc().active())), (img::Rect{50, 50, 10, 10}));
        // Dupliquer un plan de travail vers un autre document (PhotoCraft #28103) : à côté de ce qui y est, la zone de
        // travail grandit, en une étape ; trop loin, la boîte le dit et rien ne change
        {
            Session source(img::Document(700, 700), QStringLiteral("Nouveau"));
            img::Layer in, plan;
            in.depth = 1;
            in.name = "Dedans";
            in.pixels.fillRect({310, 110, 30, 30}, {0, 90, 0, 255});
            in.mask.emplace(255); // non lié : il suit quand même
            in.mask->linked = false;
            in.mask->pixels.fillRect({310, 110, 5, 5}, {0, 0, 0, 255});
            plan.group = true;
            plan.name = "Venu";
            plan.artboard = img::Artboard{{300, 100, 200, 150}, img::Artboard::Background::White};
            source.doc().restore({in, plan}, 1, {});
            Session dest(img::Document(400, 300), QStringLiteral("Nouveau"));
            const int steps = dest.history().count();
            QString why;
            QVERIFY(dest.receiveLayers(source.doc(), QStringLiteral("Venu copie"), uint64_t(0), &why));
            const auto rectOf = [&] { return dest.doc().activeLayer()->artboard->rect; };
            QCOMPARE(rectOf(), (img::Rect{600, 100, 200, 150}));
            QCOMPARE(dest.docRect(), QRect(0, 0, 1200, 300));
            const int content = dest.doc().active() - 1;
            QCOMPARE(img::contentBounds(dest.doc().layer(content)), (img::Rect{610, 110, 30, 30}));
            QVERIFY(!dest.doc().layer(content).mask->linked && dest.doc().layer(content).mask->value(612, 112) == 0);
            QCOMPARE(dest.history().count(), steps + 1);
            dest.undo();
            QCOMPARE(dest.docRect(), QRect(0, 0, 400, 300));
            QCOMPARE(dest.doc().layerCount(), 0);
            // Un glisser garde sa place, la zone de travail au plus juste ; un point d'échantillonnage suit un décalage à gauche
            QVERIFY(dest.receiveLayers(source.doc(), {}));
            QCOMPARE(rectOf(), (img::Rect{300, 100, 200, 150}));
            QCOMPARE(dest.docRect(), QRect(0, 0, 500, 300));
            dest.undo();
            source.doc().layer(1).artboard->rect.x = -80;
            dest.setSamplers({QPoint(40, 50)});
            QVERIFY(dest.receiveLayers(source.doc(), {}));
            QCOMPARE(rectOf(), (img::Rect{0, 100, 200, 150}));
            QCOMPARE(dest.docRect(), QRect(0, 0, 480, 300));
            QCOMPARE(dest.samplers(), std::vector<QPoint>{QPoint(120, 50)});
            dest.undo();
            source.doc().layer(1).artboard->rect.x = 299800;
            const int kept = dest.history().index();
            QVERIFY(!dest.receiveLayers(source.doc(), {}, uint64_t(0), &why));
            QVERIFY(!why.isEmpty());
            why.clear();
            source.doc().layer(1).artboard->rect.x = 2147483400;
            QVERIFY(!dest.receiveLayers(source.doc(), {}, uint64_t(0), &why));
            QVERIFY(!why.isEmpty());
            QCOMPARE(dest.docRect(), QRect(0, 0, 400, 300));
            QCOMPARE(dest.doc().layerCount(), 0);
            QCOMPARE(dest.history().index(), kept);
        }
        // Hors du canevas, la copie est centrée avec ses masques déliés, même dans un groupe, et ils restent déliés
        // (PhotoCraft #9684, #27089, #27139)
        for (const bool grouped : {false, true}) {
            Session source(img::Document(400, 300), QStringLiteral("Nouveau"));
            source.addLayer();
            img::Layer& l = *source.doc().activeLayer();
            l.pixels.fillRect({20, 200, 40, 40}, {0, 90, 0, 255});
            l.mask.emplace(0);
            l.mask->linked = false;
            l.mask->pixels.fillRect({30, 210, 10, 10}, {255, 255, 255, 255});
            l.vmask.emplace();
            l.vmask->linked = false;
            l.vmask->path = img::rectShape(25, 205, 30, 30);
            if (grouped) source.doc().setActive(source.doc().groupLayers(0, 0, "Groupe"));
            Session dest(img::Document(200, 100), QStringLiteral("Nouveau"));
            QVERIFY(dest.receiveLayers(source.doc(), {}, uint64_t(0)));
            const img::Layer& got = dest.doc().layer(0);
            QCOMPARE(img::contentBounds(got), (img::Rect{79, 30, 40, 40}));
            QVERIFY(!got.mask->linked && !got.vmask->linked);
            QCOMPARE(img::coverageBounds(*got.mask), (img::Rect{89, 40, 10, 10}));
            QCOMPARE(got.vmask->path.controlBounds().value(), (std::array<double, 4>{84, 35, 114, 65}));
        }
        // Vers la zone de travail d'un document à plans : le calque reste où il est et va au plan qui prend plus d'un dixième de sa
        // largeur et de sa hauteur (PhotoCraft #27138) ; ni un plan masqué, ni un plan verrouillé
        {
            const auto landed = [](img::Rect at, bool hidden, bool locked) {
                Session source(img::Document(600, 400), QStringLiteral("Source"));
                source.addLayer();
                source.doc().activeLayer()->pixels.fillRect(at, {0, 90, 0, 255});
                img::Document d(300, 100);
                d.addLayer("Plan");
                d.layer(0).group = true;
                d.layer(0).artboard = img::Artboard{};
                d.layer(0).artboard->rect = {0, 0, 100, 100};
                d.layer(0).visible = !hidden;
                d.layer(0).locks = locked ? img::LockPosition : 0;
                Session dest(std::move(d), QStringLiteral("Cible"));
                if (!dest.receiveLayers(source.doc(), {}, uint64_t(0))) return std::tuple(-2, 0);
                const int k = dest.doc().active();
                return std::tuple(img::artboardOf(dest.doc(), k), img::contentBounds(dest.doc().layer(k)).x);
            };
            QCOMPARE(landed({89, 10, 100, 40}, false, false), std::tuple(1, 89));
            QCOMPARE(landed({90, 10, 100, 40}, false, false), std::tuple(-1, 90)); // un dixième juste ne suffit pas
            QCOMPARE(landed({500, 10, 40, 40}, false, false), std::tuple(-1, 500)); // hors du canevas : ni centré ni rangé
            QCOMPARE(landed({20, 10, 40, 40}, true, false), std::tuple(-1, 20));
            QCOMPARE(landed({20, 10, 40, 40}, false, true), std::tuple(-1, 20));
        }
        // Un plan qui n'est plus dans le document : refus
        QVERIFY(!boards->receiveLayers(s->doc(), {}, uint64_t(1) << 60));
        // Destinations par mode (PhotoCraft #14612) : ni Couleurs indexées, ni Bitmap, ni Multicouche, ni Bichromie ; les
        // autres documents gardent leur ordre et la copie va dans celui qui est choisi
        const QString cardTitle = card->title(), boardsTitle = boards->title(), originTitle = s->title(), freshTitle = fresh->title();
        const img::PixelFormat rgb = card->doc().color.format;
        for (const img::ColorMode mode : {img::ColorMode::Indexed, img::ColorMode::Bitmap, img::ColorMode::Multichannel, img::ColorMode::Duotone}) {
            card->doc().color.format = {mode, img::SampleType::U8};
            answer(QStringLiteral("Encre copie"), [&](QDialog* d) {
                auto* to = d->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"));
                QStringList names;
                for (int k = 0; k < to->count(); ++k) names << to->itemText(k);
                QCOMPARE(names, (QStringList{originTitle, freshTitle, boardsTitle, QStringLiteral("Nouveau")}));
                QCOMPARE(to->currentIndex(), 0); // le document d'origine
                to->setCurrentIndex(1);
            });
            QCOMPARE(w.currentSession(), s);
            QCOMPARE(card->doc().layerCount(), 2);
        }
        QCOMPARE(fresh->doc().layerCount(), 5);
        for (const img::PixelFormat format : {rgb, img::PixelFormat{img::ColorMode::Grayscale, img::SampleType::U8}, img::PixelFormat{img::ColorMode::Cmyk, img::SampleType::U8},
                                              img::PixelFormat{img::ColorMode::Lab, img::SampleType::U16}}) {
            card->doc().color.format = format;
            answer(QStringLiteral("Encre copie"), [&](QDialog* d) {
                auto* to = d->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"));
                QCOMPARE(to->count(), 5);
                QCOMPARE(to->itemText(0), cardTitle);
                to->setCurrentIndex(2);
            });
        }
        card->doc().color.format = rgb;
        QCOMPARE(fresh->doc().layerCount(), 9);
        for (Session* each : {card, s, fresh, boards}) each->setUnsaved(false);
    }

    // Dupliquer le calque vers un autre document : l'étape le retrouve par son titre, pas par son rang (PhotoCraft #32900)
    void duplicateLayerDocumentStep()
    {
        MainWindow w;
        w.show();
        const auto open = [&](const char* name, bool boards) {
            Session* s = w.newDocument(100, 80, true)->session();
            if (boards) s->makeArtboard({0, 0, 50, 40}, QStringLiteral("Plan"));
            s->setUntitledName(QString::fromLatin1(name));
            return s;
        };
        Session* target = open("Cible", true);
        open("Autre", false);
        Session* s = open("Source", false);
        s->addLayer();
        s->renameLayer(1, QStringLiteral("Encre"));
        QTabWidget* tabs = w.findChild<DocumentArea*>()->tabs();
        CanvasWidget* view = w.currentCanvas();
        auto* panel = w.findChild<ActionsPanel*>();
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
        });
        panel->askContinue = [](const QString&) { return false; };
        const auto record = [&](int document, int board, const QString& called) {
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Copie"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"))->setCurrentIndex(document);
                if (board) dlg->findChild<QComboBox*>(QStringLiteral("duplicateLayerArtboard"))->setCurrentIndex(board);
                dlg->findChild<QLineEdit*>(QStringLiteral("duplicateLayerName"))->setText(QStringLiteral("Copie"));
                dlg->findChild<QLineEdit*>(QStringLiteral("duplicateLayerDocumentName"))->setText(called);
                dlg->accept();
            });
            w.command(QStringLiteral("layer.duplicate"))->trigger();
            panel->stop();
            QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(1));
        };
        const auto copies = [](Session* in) {
            return std::ranges::count_if(in->doc().layers(), [](const img::Layer& l) { return l.name == "Copie"; });
        };
        record(0, 1, {});
        QCOMPARE(copies(target), 1);
        // Un document de plus passe devant dans la liste : la copie va toujours dans la Cible, sur son plan
        tabs->tabBar()->moveTab(0, 1);
        tabs->setCurrentWidget(view);
        s->setActiveLayer(1);
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(copies(target), 2);
        QVERIFY(img::artboardOf(target->doc(), target->doc().active()) >= 0);
        QCOMPARE(w.currentSession(), s);
        QCOMPARE(copies(s), 0);
        // La Cible n'est plus ouverte sous ce titre : la copie se fait dans le document actif, sans plan de travail
        target->setUntitledName(QStringLiteral("Partie"));
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(copies(target) == 2 && copies(s) == 1);
        s->undo();
        // Vers un document neuf : rejouée, l'étape en refait un de ce nom
        const int count = tabs->count();
        record(3, 0, QStringLiteral("Neuf"));
        tabs->setCurrentWidget(view);
        s->setActiveLayer(1);
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(tabs->count(), count + 2);
        QVERIFY(w.currentSession() != s && w.currentSession()->title().contains(QStringLiteral("Neuf")));
        QCOMPARE(copies(w.currentSession()), 1);
    }

    // Dupliquer le calque dans un autre plan de travail du même document (PhotoCraft #27140), et hors d'un plan (#28104)
    void duplicateLayerArtboards()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(600, 400, false)->session();
        const auto layer = [](const char* name, img::Rect r, int depth = 1) {
            img::Layer l;
            l.depth = depth;
            l.name = name;
            l.pixels.fillRect(r, {255, 0, 0, 255});
            return l;
        };
        const auto board = [](const char* name, img::Rect r) {
            img::Layer l;
            l.group = true;
            l.name = name;
            l.artboard = img::Artboard{r, img::Artboard::Background::White};
            return l;
        };
        img::Layer inTwo = layer("Dans deux", {310, 110, 30, 30});
        inTwo.mask.emplace(0); // non lié : il vient avec la copie et reste délié
        inTwo.mask->linked = false;
        inTwo.mask->pixels.fillRect({310, 110, 10, 30}, {255, 255, 255, 255});
        s->doc().restore({layer("Dans un", {20, 20, 30, 30}), layer("Dessus", {0, 0, 5, 5}), board("Un", {0, 0, 200, 150}), std::move(inTwo),
                          board("Deux", {300, 100, 200, 150}), layer("Libre", {50, 200, 40, 40}, 0)},
                         0, {});
        s->commit(QStringLiteral("Plans"));
        const int start = s->history().index();
        const auto find = [&](const QString& name) {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (QString::fromStdString(s->doc().layer(i).name) == name) return i;
            return -1;
        };
        const auto duplicate = [&](const QString& name, std::optional<int> pick, int proposed) {
            s->setActiveLayer(find(name));
            QTimer::singleShot(0, &w, [&, pick, proposed] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* row = dlg->findChild<QComboBox*>(QStringLiteral("duplicateLayerArtboard"));
                QCOMPARE(row->isEnabled(), proposed >= 0);
                if (proposed >= 0) QCOMPARE(row->currentIndex(), proposed);
                if (pick) row->setCurrentIndex(*pick);
                dlg->accept();
            });
            w.command(QStringLiteral("layer.duplicate"))->trigger();
            return s->doc().active();
        };
        const auto back = [&] {
            QCOMPARE(s->history().index(), start + 1); // une seule étape
            s->undo();
        };
        struct Case {
            const char* name;
            int proposed, pick;
            const char* board;
            QPoint at;
        };
        for (const Case& c : {Case{"Dans deux", 2, 1, "Un", {10, 10}}, Case{"Dans un", 1, 2, "Deux", {320, 120}}, Case{"Libre", 0, 1, "Un", {79, 55}},
                              Case{"Dans un", 1, 0, "Un", {20, 20}}, Case{"Libre", 0, 0, nullptr, {50, 200}}}) {
            const int copy = duplicate(QString::fromUtf8(c.name), c.pick, c.proposed);
            const img::Rect r = img::contentBounds(s->doc().layer(copy));
            QCOMPARE(QPoint(r.x, r.y), c.at);
            const int on = img::artboardOf(s->doc(), copy);
            QCOMPARE(on < 0 ? std::string() : s->doc().layer(on).name, std::string(c.board ? c.board : ""));
            if (c.pick && on >= 0) QCOMPARE(copy, on - 1); // en haut du plan
            if (const auto& m = s->doc().layer(copy).mask) QVERIFY(!m->linked && img::coverageBounds(*m) == (img::Rect{10, 10, 10, 30}));
            back();
        }
        // Le plan proposé laissé tel quel : une simple copie, juste au-dessus de l'original
        QCOMPARE(duplicate(QStringLiteral("Dans un"), {}, 1), 1);
        back();
        // Ni un plan de travail ni plusieurs calques ne vont dans un autre plan
        duplicate(QStringLiteral("Deux"), {}, -1);
        s->undo();
        s->setActiveLayer(0);
        s->toggleLayerSelected(1);
        QVERIFY(!s->duplicateLayer({}, s->doc().layer(4).uid));
        // Enregistré par le nom du plan et son rang : rejoué dans un document où il n'est plus, l'étape s'arrête
        auto* panel = w.findChild<ActionsPanel*>();
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
        });
        panel->askContinue = [](const QString&) { return false; };
        for (const bool plain : {false, true}) {
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Copie"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            const int made = duplicate(QStringLiteral("Dans deux"), plain ? 2 : 1, 2);
            panel->stop();
            const auto steps = panel->sets()[0].actions[0].steps;
            QCOMPARE(steps.size(), size_t(1));
            const std::string name = s->doc().layer(made).name;
            if (plain) QCOMPARE(steps[0].values, std::vector<std::string>{"l:" + name}); // l'étape de Photoshop
            else {
                const auto o = img::atn::op(steps[0].values);
                QVERIFY(o && o->kind == img::atn::Op::Kind::DuplicateLayer && o->v[0] == 1 && o->v[1] == 0);
                QCOMPARE(o->text, img::atn::joined(name, "Un"));
            }
            // Dans un .atn, une copie vers un plan est une étape propre à Imagine, signalée, jamais une simple copie
            img::atn::Report report, read;
            const auto bytes = img::atn::write(panel->sets(), report);
            QCOMPARE(report.own.size(), size_t(plain ? 0 : 1));
            const auto relu = img::atn::read(bytes, read);
            QCOMPARE(relu[0].actions[0].steps[0].values, steps[0].values);
            const QImage image = s->render();
            s->undo();
            s->setActiveLayer(find(QStringLiteral("Dans deux")));
            QVERIFY(panel->playAction(0, 0));
            QCOMPARE(s->render(), image);
            QCOMPARE(s->doc().active(), made);
            s->undo();
            if (plain) break;
            s->renameLayer(2, QStringLiteral("Autre"));
            s->setActiveLayer(3);
            const int at = s->history().index();
            QVERIFY(!panel->playAction(0, 0));
            QCOMPARE(s->history().index(), at);
            s->undo();
        }
        // Vers un autre document, depuis un plan : à sa place dans le plan ; un glisser garde celle de la zone de travail
        {
            Session dest(img::Document(400, 300), QStringLiteral("Nouveau"));
            s->setActiveLayer(find(QStringLiteral("Dans deux")));
            QVERIFY(dest.receiveLayers(s->doc(), {}, uint64_t(0)));
            QCOMPARE(img::contentBounds(dest.doc().layer(0)), (img::Rect{10, 10, 30, 30}));
            QVERIFY(!dest.doc().layer(0).mask->linked && img::coverageBounds(*dest.doc().layer(0).mask) == (img::Rect{10, 10, 10, 30}));
            QVERIFY(dest.receiveLayers(s->doc(), {}));
            QCOMPARE(img::contentBounds(dest.doc().layer(1)), (img::Rect{310, 110, 30, 30}));
        }
        s->setUnsaved(false);
    }

    // Entrée seule ouvre le sélecteur au pointeur dans les deux modes, sans toucher au document (#17545).
    void gradientPickerAtPointer()
    {
        MainWindow w;
        w.resize(1220, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        auto* options = w.findChild<OptionsBar*>();
        auto* picker = options->findChild<GradientPicker*>(QStringLiteral("gradientPicker"));
        auto* preview = options->findChild<QToolButton*>(QStringLiteral("gradientPreview"));
        QVERIFY(picker && preview && preview->menu());
        QMenu* menu = preview->menu();
        w.setTool(Tool::Gradient);
        const int steps = c->session()->history().count();
        const QPoint pos(75, 58);
        for (bool classic : {false, true}) {
            w.tools().gradient.classic = classic;
            options->refresh();
            c->setFocus();
            QTest::mouseMove(c, pos - QPoint(2, 0));
            QTest::mouseMove(c, pos);
            QTest::keyClick(c, Qt::Key_Return, Qt::ShiftModifier);
            QVERIFY(!menu->isVisible());
            const auto prior = w.tools().gradient.preset.name;
            QTest::keyClick(c, Qt::Key_Return);
            QTRY_VERIFY(picker->isVisible());
            const QPoint at = c->mapToGlobal(pos);
            QVERIFY((menu->pos() - at).manhattanLength() <= 4);
            QKeyEvent held(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, {}, true);
            QApplication::sendEvent(picker, &held);
            QVERIFY(menu->isVisible());
            QTest::keyClick(picker, Qt::Key_Return);
            QTRY_VERIFY(!menu->isVisible());
            QCOMPARE(w.tools().gradient.preset.name, prior);
            QApplication::sendEvent(c, &held);
            QVERIFY(!menu->isVisible());
            QTest::keyClick(c, Qt::Key_Enter, Qt::KeypadModifier);
            QTRY_VERIFY(picker->isVisible());
            picker->choose(0, 2);
            QTRY_VERIFY(!menu->isVisible());
            QCOMPARE(QString::fromStdString(w.tools().gradient.preset.name), QStringLiteral("Noir, Blanc"));
            QCOMPARE(c->session()->history().count(), steps);
        }
        auto* opacity = options->findChild<QSpinBox*>(QStringLiteral("gradientOpacity"));
        w.resize(1024, 800);
        QTRY_VERIFY(opacity && opacity->isVisible() && preview->isVisible());
        opacity->setFocus();
        opacity->selectAll();
        QTest::keyClicks(opacity, "50");
        QTest::keyClick(opacity, Qt::Key_Return);
        QCOMPARE(w.tools().gradient.opacity, 50);
        QVERIFY(!menu->isVisible());
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Return);
        QTRY_VERIFY(menu->isVisible());
        w.setTool(Tool::Move);
        QTRY_VERIFY(!menu->isVisible());
        w.tools().gradient.classic = false;
        w.setTool(Tool::Gradient);
        const QPoint from = c->fromDoc({60, 120}).toPoint(), to = c->fromDoc({340, 120}).toPoint();
        QTest::mousePress(c, Qt::LeftButton, {}, from);
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!menu->isVisible());
        QTest::mouseMove(c, to);
        QTest::mouseRelease(c, Qt::LeftButton, {}, to);
        QVERIFY(c->liveGradientForced());
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!menu->isVisible());
        QCOMPARE(c->session()->history().count(), steps + 1);
    }

    // #18676 : changer le petit rayon conserve le grand rayon, le centre et les deux rangées d’arrêts.
    void gradientRatioHandle()
    {
        MainWindow w;
        w.resize(1540, 960);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(800, 600, true);
        auto* s = c->session();
        w.setTool(Tool::Gradient);
        const auto drag = [c](QPoint from, QPoint to) {
            QTest::mousePress(c, Qt::LeftButton, {}, from);
            QTest::mouseMove(c, (from + to) / 2);
            QTest::mouseMove(c, to);
            QTest::mouseRelease(c, Qt::LeftButton, {}, to);
        };
        const auto at = [c](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto label = [s] { return QString::fromStdString(s->history().label(s->history().index())); };
        for (auto style : {img::GradientType::Radial, img::GradientType::Diamond}) {
            img::FillContent f;
            img::setFillGradient(f, w.tools().gradient.preset, {0, 0, 0}, {1, 1, 1});
            f.style = style;
            f.opacity = {{0, 1}, {1, 0.5f}};
            img::placeGradient(f, s->doc().bounds(), img::GradientPoint{400, 300}, img::GradientPoint{600, 300});
            const int layer = s->newFillLayer(f, QStringLiteral("Dégradé"), QStringLiteral("Dégradé"));
            const auto fill = [s, layer] { return s->doc().layer(layer).fill; };
            const auto handle = [c] { return c->liveGradientPoint(4).toPoint(); };
            const auto start = c->liveGradientPoint(0), end = c->liveGradientPoint(1);
            QVERIFY(QLineF(handle(), at(400, 100)).length() <= 1);
            QTest::mouseClick(c, Qt::LeftButton, {}, end.toPoint());
            QCOMPARE(c->liveGradientSelection().index, 1);
            const int before = s->history().count();
            drag(handle(), at(400, 149));
            QVERIFY(std::abs(fill()->aspectRatio - 200.f / 151.f) < 0.006f);
            QVERIFY(QLineF(handle(), at(400, 149)).length() <= 1);
            QCOMPARE(label(), QStringLiteral("Modifier le rapport elliptique"));
            QCOMPARE(c->liveGradientSelection().index, -1);
            QCOMPARE(s->history().count(), before + 1);
            QCOMPARE(c->liveGradientPoint(0), start);
            QCOMPARE(c->liveGradientPoint(1), end);
            QCOMPARE(fill()->stops, f.stops);
            QCOMPARE(fill()->opacity, f.opacity);
            s->undo();
            QCOMPARE(fill()->aspectRatio, 1.f);
            s->redo();
            drag(handle(), at(400, 295));
            QCOMPARE(fill()->aspectRatio, 20.f);
            QVERIFY(QLineF(handle(), at(400, 290)).length() <= 1);
            drag(handle(), at(480, 200)); // seul l’écart à l’axe compte
            QVERIFY(std::abs(fill()->aspectRatio - 2) < 0.015f);
            QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
            QVERIFY(std::abs(fill()->aspectRatio - 3) < 0.015f);
            QCOMPARE(c->liveGradientPoint(1), end);
            drag(handle(), at(400, 40));
            QCOMPARE(fill()->aspectRatio, 1.f);
            const int count = s->history().count();
            drag(handle(), at(400, 40));
            QCOMPARE(fill()->aspectRatio, 1.f);
            QCOMPARE(s->history().count(), count + 1);
            QTest::mousePress(c, Qt::LeftButton, {}, handle());
            QTest::mouseMove(c, at(400, 200));
            QVERIFY(fill()->aspectRatio > 1.99f);
            QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(400, 200));
            QCOMPARE(fill()->aspectRatio, 1.f);
            QCOMPARE(s->history().count(), count + 1);
            drag(handle(), at(400, 200));
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                c->grab().save(dir + QStringLiteral("/degrade-ellipse-%1.png").arg(int(style)));
            for (auto other : {img::GradientType::Linear, img::GradientType::Angle, img::GradientType::Reflected}) {
                auto copy = *fill();
                copy.style = other;
                s->setLayerFill(layer, copy);
                QVERIFY(c->liveGradientPoint(4).isNull());
                copy.style = style;
                s->setLayerFill(layer, copy);
                QVERIFY(QLineF(handle(), at(400, 200)).length() <= 1);
            }
        }
    }

    void gradientAngleDial()
    {
        MainWindow w;
        w.resize(1360, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 240, true);
        Session* s = c->session();
        img::FillContent f;
        img::setFillGradient(f, w.tools().gradient.preset, {0, 0, 0}, {1, 1, 1});
        f.angle = -20.5f;
        const int i = s->newFillLayer(f, QStringLiteral("Dégradé 1"), QStringLiteral("Dégradé"));
        w.setTool(Tool::Gradient);
        auto* props = w.findChild<PropertiesPanel*>();
        auto dial = [props] { return props->findChild<QWidget*>(QStringLiteral("propertiesGradientDial")); };
        auto angle = [props] { return props->findChild<QDoubleSpinBox*>(QStringLiteral("propertiesGradientAngle")); };
        const auto value = [s, i] { return s->doc().layer(i).fill->angle; };
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(true);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("gradient"));
        w.taskBar()->findChild<QToolButton*>(QStringLiteral("gradientTaskProperties"))->click();
        QTRY_VERIFY(dial() && angle() && dial()->isVisible() && dial()->size() == QSize(30, 30));
        const int before = s->history().count();
        const QPoint right(27, 15), top(15, 3), diagonal(25, 8);
        QTest::mousePress(dial(), Qt::LeftButton, {}, right);
        QTest::mouseMove(dial(), top);
        QCOMPARE(value(), 90.f);
        QCOMPARE(angle()->value(), 90.);
        QCOMPARE(s->history().count(), before);
        QTest::keyClick(dial(), Qt::Key_Escape);
        QTest::mouseRelease(dial(), Qt::LeftButton, {}, top);
        QCOMPARE(value(), -20.5f);
        QCOMPARE(angle()->value(), -20.5);
        QCOMPARE(s->history().count(), before);
        QTest::mousePress(dial(), Qt::LeftButton, {}, right);
        QTest::mouseMove(dial(), top);
        QTest::mouseRelease(dial(), Qt::LeftButton, Qt::ShiftModifier, diagonal);
        QCOMPARE(value(), 45.f);
        QCOMPARE(s->history().count(), before + 1);
        QTRY_VERIFY(dial() && angle() && angle()->value() == 45.);
        QTest::keyClick(dial(), Qt::Key_PageUp);
        QCOMPARE(value(), 90.f);
        QTRY_VERIFY(dial() && angle() && angle()->value() == 90.);
        QTest::keyClick(dial(), Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(value(), 90.1f);
        QTRY_VERIFY(dial() && angle() && angle()->value() == 90.1);
        angle()->setValue(179.);
        QTRY_VERIFY(dial() && angle() && angle()->value() == 179.);
        QTest::keyClick(dial(), Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(value(), -171.f);
        s->undo();
        QCOMPARE(value(), 179.f);
        s->undo();
        QCOMPARE(value(), 90.1f);
    }

    // Barre Dégradé (#19546) : les poignées, le panneau Propriétés et la barre partagent le même arrêt.
    void gradientTaskBar()
    {
        MainWindow w;
        w.resize(1350, 890);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        s->addLayer();
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(true);
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        w.tools().gradient.classic = false;
        w.setTool(Tool::Gradient);
        const auto at = [c](double x) { return c->fromDoc({x, 150}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, {}, at(50));
        QTest::mouseMove(c, at(350));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(350));
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("gradient"));
        QTRY_VERIFY(w.taskBar()->isVisible());
        const auto fill = [s] { return s->doc().layer(1).fill; };
        const auto button = [&](const char* name) { return w.taskBar()->findChild<QToolButton*>(QLatin1String(name)); };
        const auto line = [c] { return QLineF(c->liveGradientPoint(0), c->liveGradientPoint(1)); };
        const auto colors = fill()->stops;
        QVERIFY(w.taskBar()->geometry().top() > line().p1().y());
        auto* props = w.findChild<PropertiesPanel*>();
        auto panel = [props] { return props->findChild<GradientBar*>(QStringLiteral("propertiesGradientBar")); };
        button("gradientTaskProperties")->click();
        QTRY_VERIFY(panel() && panel()->isVisible());
        const int before = s->history().count();
        QTest::mouseClick(c, Qt::LeftButton, {}, line().p2().toPoint());
        QCOMPARE(panel()->selection().index, 1);
        QCOMPARE(panel()->selection().row, GradientBar::Row::Color);
        QVERIFY(button("gradientTaskStop")->isVisible());
        panel()->select({GradientBar::Row::Color, 0, false});
        QCOMPARE(c->liveGradientSelection().index, 0);
        button("gradientTaskOpacity")->click();
        QVERIFY(c->gradientOpacityStops());
        QCOMPARE(c->liveGradientSelection(), (CanvasWidget::LiveGradientStop{false, 0, true}));
        QCOMPARE(panel()->selection().row, GradientBar::Row::Opacity);
        QCOMPARE(s->history().count(), before);
        // Suppr sur un bout d'opacité n'enlève jamais le calque.
        QTest::mouseClick(c, Qt::LeftButton, {}, line().p1().toPoint());
        QTest::keyClick(c, Qt::Key_Delete);
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().count(), before);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(150) - QPoint(0, 15));
        QCOMPARE(fill()->opacity.size(), size_t{3});
        QCOMPARE(fill()->stops, colors);
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(c->liveGradientSelection(), (CanvasWidget::LiveGradientStop{false, 1, true}));
        QTRY_VERIFY(panel() && panel()->gradient().opacity.size() == 3 && panel()->selection().index == 1);
        QVERIFY(button("gradientTaskStop")->isVisible());
        button("gradientTaskStop")->click();
        auto* slider = w.taskBar()->findChild<QSlider*>(QStringLiteral("gradientTaskOpacitySlider"));
        auto* popup = w.taskBar()->findChild<QMenu*>(QStringLiteral("gradientTaskOpacityPopup"));
        QTRY_VERIFY(slider && slider->isVisible());
        QCOMPARE(slider->value(), 255);
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) c->grab().save(dir + QStringLiteral("/degrade-opacite.png"));
        const QPoint center = slider->rect().center();
        QTest::mousePress(slider, Qt::LeftButton, {}, QPoint(center.x(), 2));
        QTest::mouseMove(slider, center);
        QVERIFY(fill()->opacity[1].second > 0.45f && fill()->opacity[1].second < 0.55f);
        QCOMPARE(s->history().count(), before + 1);
        QTest::mouseRelease(slider, Qt::LeftButton, {}, QPoint(center.x(), slider->height() - 2));
        popup->close();
        QCOMPARE(fill()->opacity[1].second, 0.f);
        QCOMPARE(fill()->stops, colors);
        QCOMPARE(s->history().count(), before + 2);
        s->undo();
        QCOMPARE(fill()->opacity[1].second, 1.f);
        s->redo();
        QCOMPARE(fill()->opacity[1].second, 0.f);
        QTRY_VERIFY(panel() && panel()->gradient().opacity[1].second == 0.f);
        button("gradientTaskOpacity")->click();
        QCOMPARE(c->liveGradientSelection().index, -1); // pas d'arrêt en face
        QVERIFY(button("gradientTaskStop")->isHidden());
        panel()->select({GradientBar::Row::Opacity, 1, false});
        QCOMPARE(c->liveGradientSelection().index, -1);
        button("gradientTaskOpacity")->click();
        QCOMPARE(c->liveGradientSelection().index, 1);
        const QPoint handle = c->liveGradientPoint(2, 1).toPoint();
        QTest::mousePress(c, Qt::LeftButton, {}, handle);
        QTest::mouseMove(c, at(250));
        QVERIFY(!w.taskBar()->isVisible());
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(250));
        QVERIFY(w.taskBar()->isVisible());
        QVERIFY(std::abs(fill()->opacity[1].first - 2.f / 3) < 0.01f);
        QTest::keyClick(c, Qt::Key_Delete);
        QCOMPARE(fill()->opacity.size(), size_t{2});
        QCOMPARE(fill()->stops, colors);
        QTRY_VERIFY(panel() && panel()->gradient().opacity.size() == 2);
        const int beforePanel = s->history().count();
        QTest::mouseClick(panel(), Qt::LeftButton, {}, QPoint(panel()->width() / 2, 4));
        QCOMPARE(s->history().count(), beforePanel + 1);
        QTRY_VERIFY(fill()->opacity.size() == 3 && c->liveGradientSelection().index == 1);
        QVERIFY(c->liveGradientSelection().opacity);
        const auto start = line();
        auto* style = w.taskBar()->findChild<QComboBox*>(QStringLiteral("gradientTaskStyle"));
        QVERIFY(style && style->count() == 5);
        emit style->activated(1);
        QCOMPARE(fill()->style, img::GradientType::Radial);
        QVERIFY(QLineF(start.p1(), line().p1()).length() < 1 && QLineF(start.p2(), line().p2()).length() < 1);
        button("gradientTaskReverse")->click();
        QVERIFY(fill()->reverse);
        auto* picker = w.taskBar()->findChild<GradientPicker*>(QStringLiteral("gradientTaskPicker"));
        QVERIFY(picker);
        const auto oldCount = s->history().count();
        auto& store = GradientStore::instance();
        const auto library = store.groups();
        auto* menu = button("gradientTaskPreset")->menu();
        menu->popup(w.mapToGlobal(QPoint(50, 50)));
        QTRY_VERIFY(picker->isVisible());
        // Le nom est demandé d'abord : Annuler n'ajoute rien, un nom vide ne se valide pas (PhotoCraft #23451)
        const auto name = [&](const QString& text, bool ok) {
            QTimer::singleShot(0, &w, [text, ok] {
                auto* dlg = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QStringLiteral("gradientNameDialog"));
                QVERIFY(!dlg->textValue().isEmpty());
                auto* accept = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
                dlg->setTextValue(QStringLiteral("  "));
                QVERIFY(!accept->isEnabled());
                dlg->setTextValue(text);
                QVERIFY(accept->isEnabled());
                if (ok) dlg->accept();
                else dlg->reject();
            });
            button("gradientTaskNew")->click();
        };
        name(QStringLiteral("Essai"), false);
        QCOMPARE(store.groups().front().items.size(), library.front().items.size());
        name(QStringLiteral("Essai"), true);
        QCOMPARE(store.groups().front().items.size(), library.front().items.size() + 1);
        QCOMPARE(store.groups().front().items.back().name, std::string("Essai"));
        QVERIFY(picker->selectedPreset() && picker->selectedPreset()->first.name == "Essai");
        if (!menu->isVisible()) menu->popup(w.mapToGlobal(QPoint(50, 50)));
        QCOMPARE(store.groups().front().items.back().opacity, fill()->opacity);
        QCOMPARE(s->history().count(), oldCount);
        picker->choose(0, 1);
        QVERIFY(menu->isVisible());
        menu->close();
        store.setGroups(library);
        QCOMPARE(s->history().count(), oldCount + 1);
        QVERIFY(fill()->reverse && fill()->style == img::GradientType::Radial);
        QCOMPARE(s->gradientSelection().index, -1);
        button("gradientTaskOpacity")->click();
        QTest::mouseClick(c, Qt::LeftButton, {}, line().p1().toPoint());
        QVERIFY(button("gradientTaskStop")->isVisible());
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget())) {
                dlg->setColor(Qt::magenta);
                dlg->accept();
            }
        });
        button("gradientTaskStop")->click();
        QCOMPARE(s->history().count(), oldCount + 2);
        QCOMPARE(fill()->stops.back().second, (std::array<float, 3>{1.f, 0.f, 1.f})); // dégradé inversé
        button("gradientTaskOpacity")->click();
        QTest::mousePress(c, Qt::LeftButton, {}, line().p2().toPoint());
        QTest::mouseMove(c, at(275));
        QTest::keyClick(c, Qt::Key_Escape);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(275));
        QVERIFY(w.taskBar()->isVisible());
        QCOMPARE(s->history().count(), oldCount + 2);
        w.setTool(Tool::Move);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("gradient"));
        s->setEditingMask(true);
        QTRY_VERIFY(w.taskBarKind() != QStringLiteral("gradient"));
        s->setEditingMask(false);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("gradient"));
        QVERIFY(button("gradientTaskOpacity")->isChecked());
        s->setActiveLayer(0);
        QTRY_VERIFY(w.taskBarKind() != QStringLiteral("gradient"));
        s->setActiveLayer(1);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("gradient"));
        QVERIFY(button("gradientTaskOpacity")->isChecked());
    }

    // Dégradé dynamique (mode Dégradé par défaut, PhotoCraft #12015) : un tracé pose un calque Dégradé (le calque vide actif
    // le devient), un tracé ailleurs le redessine, sa ligne se retouche sur l'image ; un état d'historique par geste
    void liveGradientCreatesAndRedraws()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 100);
        s->addLayer(); // « Calque 1 », vide
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        w.tools().gradient.classic = false;
        w.setTool(Tool::Gradient);
        auto* bar = w.findChild<OptionsBar*>();
        auto* kind = bar->findChild<QComboBox*>(QStringLiteral("gradientKind"));
        QVERIFY(kind && kind->isVisible() && kind->isEnabled());
        QCOMPARE(kind->currentText(), QStringLiteral("Dégradé"));
        QVERIFY(bar->findChild<QCheckBox*>(QStringLiteral("gradientTransparency"))->isHidden()); // Dégradé classique seulement

        // Sur le calque vide : il devient le calque Dégradé, à sa place et sous son nom, un seul état
        const int steps = s->history().count();
        drag(at(100, 150), at(300, 150));
        QCOMPARE(s->doc().layerCount(), 2);
        const img::Layer& made = s->doc().layer(1);
        QVERIFY(made.fill && made.fill->kind == img::FillContent::Kind::Gradient && !made.fill->align && made.mask);
        QCOMPARE(made.name, std::string("Calque 1"));
        QCOMPARE(s->history().count(), steps + 1);
        QCOMPARE(label(), QStringLiteral("Nouveau calque Dégradé"));
        // Le dernier arrêt de couleur est choisi (PhotoCraft #27169)
        QCOMPARE(canvas->liveGradientSelection(), (CanvasWidget::LiveGradientStop{false, static_cast<int>(s->doc().activeLayer()->fill->stops.size()) - 1, false}));
        QCOMPARE(s->render().pixelColor(50, 100), QColor(Qt::black));
        QCOMPARE(s->render().pixelColor(350, 100), QColor(Qt::white));
        // La case Mode est grisée et dit Dégradé, même avec Dégradé classique choisi (#12008)
        QTRY_VERIFY(!kind->isEnabled());
        w.tools().gradient.classic = true;
        bar->refresh();
        QCOMPARE(kind->currentText(), QStringLiteral("Dégradé"));
        QVERIFY(canvas->liveGradientMode());
        w.tools().gradient.classic = false;
        bar->refresh();

        // Un tracé hors de la ligne redessine le calque choisi
        drag(at(200, 20), at(200, 280));
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(label(), QStringLiteral("Redessiner le dégradé"));
        QVERIFY(std::abs(s->doc().layer(1).fill->angle + 90) < 0.01f);
        QCOMPARE(s->render().pixelColor(200, 10), QColor(Qt::black));
        QCOMPARE(s->render().pixelColor(200, 290), QColor(Qt::white));
        s->undo();
        QVERIFY(std::abs(s->doc().layer(1).fill->angle) < 0.01f);

        // La fin tirée : « Déplacer l'extrémité » ; la ligne tirée : « Déplacer le dégradé »
        const QPoint end = canvas->liveGradientPoint(1).toPoint();
        QVERIFY(QLineF(end, at(300, 150)).length() < 1.5);
        drag(end, end + QPoint(0, 40));
        QCOMPARE(label(), QStringLiteral("Déplacer l'extrémité"));
        QVERIFY(QLineF(canvas->liveGradientPoint(0), QPointF(at(100, 150))).length() < 1.5);
        drag(at(150, 150) + QPoint(0, 5), at(150, 150) + QPoint(0, 45));
        QCOMPARE(label(), QStringLiteral("Déplacer le dégradé"));
        QVERIFY(QLineF(canvas->liveGradientPoint(0), QPointF(at(100, 150) + QPoint(0, 40))).length() < 1.5);
        s->undo();
        s->undo();

        // Un clic à 15 points au-dessus de la ligne : un arrêt en couleur de premier plan, choisi (#17497)
        w.tools().foreground = QColor(255, 0, 0);
        const QPoint quarter = canvas->fromDoc({150, 150}).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, quarter - QPoint(0, 15));
        QCOMPARE(label(), QStringLiteral("Nouvel arrêt de couleur"));
        QCOMPARE(s->doc().layer(1).fill->stops.size(), size_t{3});
        QVERIFY(std::abs(s->doc().layer(1).fill->stops[1].first - 0.25f) < 0.02f);
        QCOMPARE(canvas->liveGradientSelection(), (CanvasWidget::LiveGradientStop{false, 1}));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) canvas->grab().save(dir + QStringLiteral("/degrade-dynamique.png"));
        // Tiré le long de la ligne : « Déplacer l'arrêt de couleur »
        const QPoint stop = canvas->liveGradientPoint(2, 1).toPoint();
        drag(stop, stop + QPoint(canvas->fromDoc({50, 0}).x() - canvas->fromDoc({0, 0}).x(), 0));
        QCOMPARE(label(), QStringLiteral("Déplacer l'arrêt de couleur"));
        QVERIFY(std::abs(s->doc().layer(1).fill->stops[1].first - 0.5f) < 0.02f);
        // Le milieu de son segment, tiré : « Modifier la répartition des couleurs du dégradé »
        const QPoint mid = canvas->liveGradientPoint(3, 0).toPoint();
        QVERIFY(mid.y() < at(0, 150).y()); // au-dessus de la ligne
        drag(mid, mid - QPoint(20, 0));
        QCOMPARE(label(), QStringLiteral("Modifier la répartition des couleurs du dégradé"));
        QCOMPARE(s->doc().layer(1).fill->midpoints.size(), size_t{2});
        QVERIFY(s->doc().layer(1).fill->midpoints[0] < 0.45f);
        // Arraché à plus de 100 points de la ligne : retiré (#17498)
        const QPoint red = canvas->liveGradientPoint(2, 1).toPoint();
        drag(red, red + QPoint(0, 130));
        QCOMPARE(s->doc().layer(1).fill->stops.size(), size_t{2});
        QCOMPARE(label(), QStringLiteral("Déplacer l'arrêt de couleur"));
        s->undo();
        // Choisi puis Suppr : « Supprimer l'arrêt de couleur »
        canvas->setFocus();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->liveGradientPoint(2, 1).toPoint());
        QCOMPARE(canvas->liveGradientSelection(), (CanvasWidget::LiveGradientStop{false, 1}));
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(label(), QStringLiteral("Supprimer l'arrêt de couleur"));
        QCOMPARE(s->doc().layer(1).fill->stops.size(), size_t{2});

        // → tourne la ligne autour de son début, d'un degré dans le sens des aiguilles d'une montre (#18678)
        const float angle = s->doc().layer(1).fill->angle;
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(label(), QStringLiteral("Modifier l'angle du dégradé"));
        QVERIFY(std::abs(s->doc().layer(1).fill->angle - (angle - 1)) < 0.01f);
        QVERIFY(QLineF(canvas->liveGradientPoint(0), QPointF(at(100, 150))).length() < 1.5);
        QTest::keyClick(canvas, Qt::Key_Left, Qt::ShiftModifier);
        QVERIFY(std::abs(s->doc().layer(1).fill->angle - (angle + 14)) < 0.01f);
        s->undo();
        s->undo();

        // Barre d'options : Inverser, Simuler et le style règlent le prochain dégradé, le calque choisi ne change pas (PhotoCraft
        // #32948) ; ses réglages sont dans Propriétés
        {
            const img::FillContent was = *s->doc().layer(1).fill;
            const int steps = s->history().index();
            for (const char* box : {"gradientReverse", "gradientDither"}) bar->findChild<QCheckBox*>(QLatin1String(box))->click();
            bar->findChild<QToolButton*>(QStringLiteral("gradientStyle1"))->click();
            QVERIFY(w.tools().gradient.reverse && w.tools().gradient.type == img::GradientType::Radial);
            QCOMPARE(s->history().index(), steps);
            const img::FillContent& now = *s->doc().layer(1).fill;
            QVERIFY(now.style == was.style && now.reverse == was.reverse && now.dither == was.dither);
            for (const char* box : {"gradientReverse", "gradientDither"}) bar->findChild<QCheckBox*>(QLatin1String(box))->click();
            bar->findChild<QToolButton*>(QStringLiteral("gradientStyle0"))->click();
        }
        const auto styleOf = [&](int style) {
            const QString name = QStringLiteral("propertiesGradientStyle%1").arg(style);
            if (!QTest::qWaitFor([&] { return w.findChild<PropertiesPanel*>()->findChild<QToolButton*>(name) != nullptr; })) return false;
            w.findChild<PropertiesPanel*>()->findChild<QToolButton*>(name)->click();
            return true;
        };
        QVERIFY(styleOf(1));
        QCOMPARE(label(), QStringLiteral("Modifier le style de dégradé"));
        QCOMPARE(s->doc().layer(1).fill->style, img::GradientType::Radial);
        QVERIFY(QLineF(canvas->liveGradientPoint(1), QPointF(at(300, 150))).length() < 1.5); // les points restent
        // Radial : le centre tiré déplace tout le dégradé (#17502)
        drag(at(100, 150), at(100, 150) + QPoint(0, 30));
        QCOMPARE(label(), QStringLiteral("Déplacer le dégradé"));
        for (int k = 0; k < 2; ++k) s->undo();
        QCOMPARE(s->doc().layer(1).fill->style, img::GradientType::Linear);

        // Maj + glisser depuis la ligne : un nouveau calque Dégradé (#17500)
        drag(at(200, 150), at(200, 250), Qt::ShiftModifier);
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(QString::fromStdString(s->doc().layer(2).name), QStringLiteral("Dégradé 1"));
        QCOMPARE(label(), QStringLiteral("Nouveau calque Dégradé"));
        s->undo();

        // La fin choisie, puis Suppr : le calque est supprimé (#17499)
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->liveGradientPoint(1).toPoint());
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(s->doc().layerCount(), 1);
        QCOMPARE(label(), QStringLiteral("Supprimer le calque"));

        // Sur l'arrière-plan : un nouveau calque au-dessus. Échap après le début du tracé garde la première ligne (#17522)
        const QPoint from = at(50, 50);
        QTest::mousePress(canvas, Qt::LeftButton, {}, from);
        QTest::mouseMove(canvas, at(100, 50));
        QTest::mouseMove(canvas, at(200, 50));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(200, 50));
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(label(), QStringLiteral("Nouveau calque Dégradé"));
        QVERIFY(QLineF(canvas->liveGradientPoint(1), QPointF(at(100, 50))).length() < 1.5);
        // La barre d'espace pendant le tracé déplace la ligne entière
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 200));
        QTest::mouseMove(canvas, at(100, 200));
        QTest::mouseMove(canvas, at(150, 200));
        QTest::keyPress(canvas, Qt::Key_Space);
        QTest::mouseMove(canvas, at(150, 250));
        QTest::keyRelease(canvas, Qt::Key_Space);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(150, 250));
        QCOMPARE(label(), QStringLiteral("Redessiner le dégradé"));
        QVERIFY(QLineF(canvas->liveGradientPoint(0), QPointF(at(50, 250))).length() < 1.5);
        QVERIFY(QLineF(canvas->liveGradientPoint(1), QPointF(at(150, 250))).length() < 1.5);

        // Propriétés : la section Dégradé du calque choisi ; chaque réglage est un état
        {
            auto* props = w.findChild<PropertiesPanel*>();
            QVERIFY(props);
            QTRY_VERIFY(props->findChild<QDoubleSpinBox*>(QStringLiteral("propertiesGradientScale")));
            auto* scale = props->findChild<QDoubleSpinBox*>(QStringLiteral("propertiesGradientScale"));
            QCOMPARE(scale->minimum(), 10.0);
            QCOMPARE(scale->maximum(), 150.0);
            scale->setValue(60); // le tracé en fait déjà 50
            QCOMPARE(label(), QStringLiteral("Modifier le remplissage en dégradé"));
            QVERIFY(std::abs(s->doc().layer(1).fill->scale - 0.6f) < 1e-4f);
            QTRY_VERIFY(props->findChild<QDoubleSpinBox*>(QStringLiteral("propertiesGradientAngle")));
            props->findChild<QDoubleSpinBox*>(QStringLiteral("propertiesGradientAngle"))->setValue(45);
            QCOMPARE(label(), QStringLiteral("Modifier l'angle du dégradé"));
            QVERIFY(std::abs(s->doc().layer(1).fill->angle - 45) < 1e-4f);
            QTRY_VERIFY(props->findChild<QToolButton*>(QStringLiteral("propertiesGradientStyle4")));
            props->findChild<QToolButton*>(QStringLiteral("propertiesGradientStyle4"))->click();
            QCOMPARE(label(), QStringLiteral("Modifier le style de dégradé"));
            QCOMPARE(s->doc().layer(1).fill->style, img::GradientType::Diamond);
            QTRY_VERIFY(props->findChild<QCheckBox*>(QStringLiteral("propertiesGradientReverse")));
            props->findChild<QCheckBox*>(QStringLiteral("propertiesGradientReverse"))->click();
            QCOMPARE(label(), QStringLiteral("Inversion du dégradé activée"));
            // La barre des arrêts : l'arrêt de fin déplacé (hors d'un glisser), un seul état
            QTRY_VERIFY(props->findChild<GradientBar*>(QStringLiteral("propertiesGradientBar")));
            auto* gbar = props->findChild<GradientBar*>(QStringLiteral("propertiesGradientBar"));
            const int before = s->history().count();
            gbar->select({GradientBar::Row::Color, 1, false});
            gbar->setLocation(0.8f);
            QCOMPARE(s->history().count(), before + 1);
            QCOMPARE(label(), QStringLiteral("Modifier le remplissage en dégradé"));
            QVERIFY(std::abs(s->doc().layer(1).fill->stops[1].first - 0.8f) < 1e-4f);
            for (int k = 0; k < 5; ++k) s->undo();
            QCOMPARE(s->doc().layer(1).fill->stops[1].first, 1.0f);
        }

        // Dégradé classique : sur un calque de pixels, les pixels sont peints, un état « Dessiner un dégradé classique »
        w.tools().gradient.classic = true;
        s->setActiveLayer(0);
        bar->refresh();
        QVERIFY(!canvas->liveGradientMode());
        drag(at(0, 150), at(400, 150));
        QCOMPARE(label(), QStringLiteral("Dessiner un dégradé classique"));
        QCOMPARE(s->doc().layerCount(), 2);
        QVERIFY(!bar->findChild<QCheckBox*>(QStringLiteral("gradientTransparency"))->isHidden()); // (la barre peut la reporter dans son menu de débordement)
        w.tools().gradient.classic = false;

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void gradientsPanelActsOnTheLayer()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(40, 30, true));
        Session* s = w.currentSession();
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel);
        // Arrière-plan : seul l'outil change
        const int states = s->history().count();
        panel->choose(0, 0);
        QCOMPARE(s->history().count(), states);
        // Calque de pixels : un calque Dégradé écrêté au-dessus ; puis son dégradé est remplacé
        s->addLayer();
        panel->choose(0, 0);
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(s->history().count(), states + 2);
        const img::Layer& l = s->doc().layer(2);
        QVERIFY(l.fill && l.clipped && l.fill->dither && !l.fill->align);
        QVERIFY(s->doc().active() == 2);
        panel->choose(0, 1);
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(s->doc().layer(2).fill->opacity, (std::vector<std::pair<float, float>>{{0.f, 1.f}, {1.f, 0.f}}));
        // Groupe ouvert : au-dessus de lui
        s->setActiveLayer(1);
        s->groupSelected(QStringLiteral("G"));
        const int g = s->doc().active();
        panel->choose(0, 0);
        QCOMPARE(s->doc().active(), g + 1);
        QVERIFY(s->doc().layer(g + 1).depth == 0 && s->doc().layer(g).expanded);
        // Calque › Nouveau calque de remplissage › Dégradé : du premier plan à la transparence
        s->setActiveLayer(0);
        QTimer::singleShot(0, [] {
            qobject_cast<QDialog*>(QApplication::activeModalWidget())->accept(); // Nouveau calque
            QTimer::singleShot(0, [] { qobject_cast<QDialog*>(QApplication::activeModalWidget())->accept(); });
        });
        w.command(QStringLiteral("layer.newFillLayer.gradient"))->trigger();
        const img::Layer& fresh = s->doc().layer(1);
        QVERIFY(fresh.fill && fresh.fill->opacity.size() == 2 && fresh.fill->opacity.back().second == 0);
        QCOMPARE(fresh.fill->method, img::GradientMethod::Smooth); // PhotoCraft #27124
    }

    void backgroundTakesItsIdBack()
    {
        img::Document d(20, 20);
        d.addLayer("Arrière-plan");
        d.layer(0).background = true;
        Session s(std::move(d), QStringLiteral("Nouveau"));
        const uint64_t id = s.doc().layer(0).uid;
        s.layerFromBackground(QStringLiteral("Calque 0"), img::BlendMode::Normal, 100);
        const uint64_t layer = s.doc().layer(0).uid;
        QVERIFY(layer != id);
        QVERIFY(s.backgroundFromLayer({255, 255, 255, 255}));
        QCOMPARE(s.doc().layer(0).uid, id);
        s.undo();
        QCOMPARE(s.doc().layer(0).uid, layer);
        QVERIFY(s.backgroundFromLayer({255, 255, 255, 255}));
        QCOMPARE(s.doc().layer(0).uid, id);
    }

    void groupLocksReachTheirContent()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(40, 30, true));
        Session* s = w.currentSession();
        s->addLayer();
        s->groupSelected(QStringLiteral("G"));
        s->setLayerLocks(2, img::LockAll);
        s->setActiveLayer(1);
        QVERIFY(s->targetLocked() && s->doc().layer(1).locks == 0);
        s->undo();
        s->setActiveLayer(1);
        QVERIFY(!s->targetLocked());
        // Dépôts sur les boutons du bas du panneau : dupliquer, grouper
        auto* panel = w.findChild<LayersPanel*>();
        const int n = s->doc().layerCount();
        panel->droppedOnButton(1, QStringLiteral("newLayerButton"), false);
        QCOMPARE(s->doc().layerCount(), n + 1);
        s->undo();
        QSignalSpy spy(panel, &LayersPanel::duplicateDialogRequested);
        QTimer::singleShot(0, [] { qobject_cast<QDialog*>(QApplication::activeModalWidget())->reject(); });
        panel->droppedOnButton(1, QStringLiteral("newLayerButton"), true);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(s->doc().layerCount(), n);
    }

    void toolLetters()
    {
        MainWindow w;
        w.show();
        const auto previewKey = QStringLiteral("shortcuts/tools.togglePreviewMode");
        const auto preview = QSettings().value(previewKey);
        const auto restore = qScopeGuard([&] {
            // Les deux lassos reprennent temporairement la touche N de l'aperçu.
            if (preview.isValid()) QSettings().setValue(previewKey, preview);
            else QSettings().remove(previewKey);
            std::map<Tool, char> keys;
            for (const auto& g : toolGroups())
                for (Tool t : g) keys[t] = toolInfo(t).key;
            setToolKeys(keys);
            QSettings().remove(QStringLiteral("toolbar"));
        });
        const auto press = [&](const char* key) {
            // Un QShortcut de la fenêtre, sans dépendre du focus hors écran
            for (QShortcut* sc : w.findChildren<QShortcut*>())
                if (sc->key() == QKeySequence(QLatin1String(key))) return emit sc->activated(), true;
            return false;
        };
        // La lettre reprend le dernier outil du groupe, Maj + lettre passe au suivant
        w.setTool(Tool::Brush);
        QVERIFY(press("B"));
        QCOMPARE(w.tools().tool, Tool::Brush);
        QVERIFY(press("Shift+B"));
        QCOMPARE(w.tools().tool, Tool::Pencil);
        // Sans l'obligation de Maj, la lettre seule passe aussi au suivant
        w.toolBox()->shiftKeyForSwitch = false;
        QVERIFY(press("B"));
        QCOMPARE(w.tools().tool, Tool::ColorReplacement);
        w.toolBox()->shiftKeyForSwitch = true;
        // Raccourcis clavier, Outils : N à deux lassos, qui la partagent ; D est refusée ; B au Flou, que les pinceaux
        // gardent aussi (PhotoCraft #21295)
        QTimer::singleShot(0, [] {
            auto* dlg = QApplication::activeModalWidget();
            auto* kind = dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"));
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
            kind->setCurrentIndex(2);
            const auto row = [&](Tool t) {
                for (int i = 0; i < tree->topLevelItemCount(); ++i)
                    if (tree->topLevelItem(i)->text(0) == toolName(t)) return tree->topLevelItem(i);
                return static_cast<QTreeWidgetItem*>(nullptr);
            };
            QVERIFY(row(Tool::Lasso) && !row(Tool::Lasso)->isHidden());
            row(Tool::Lasso)->setText(1, QStringLiteral("N"));
            row(Tool::PolygonLasso)->setText(1, QStringLiteral("N"));
            QCOMPARE(row(Tool::Lasso)->text(1), QStringLiteral("N"));
            row(Tool::Lasso)->setText(1, QStringLiteral("D"));
            QCOMPARE(row(Tool::Lasso)->text(1), QStringLiteral("N"));
            row(Tool::Lasso)->setText(1, QStringLiteral("Ctrl+N"));
            QCOMPARE(row(Tool::Lasso)->text(1), QStringLiteral("N"));
            row(Tool::Blur)->setText(1, QStringLiteral("B"));
            for (Tool t : {Tool::Brush, Tool::Pencil, Tool::MixerBrush, Tool::Blur}) QCOMPARE(row(t)->text(1), QStringLiteral("B"));
            qobject_cast<QDialog*>(dlg)->accept();
        });
        w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        QCOMPARE(toolKey(Tool::Lasso), 'N');
        QCOMPARE(toolKey(Tool::Brush), 'B');
        QVERIFY(press("N"));
        QCOMPARE(w.tools().tool, Tool::Lasso);
        QVERIFY(press("Shift+N"));
        QCOMPARE(w.tools().tool, Tool::PolygonLasso);
        // B reprend le dernier de ses outils ; Maj + B les parcourt tous dans l'ordre de la barre, le Flou à la fin
        QVERIFY(press("B"));
        QCOMPARE(w.tools().tool, Tool::ColorReplacement);
        w.setTool(Tool::Brush);
        for (Tool t : {Tool::Pencil, Tool::ColorReplacement, Tool::MixerBrush, Tool::Blur, Tool::Brush, Tool::Pencil}) {
            QVERIFY(press("Shift+B"));
            QCOMPARE(w.tools().tool, t);
        }
        w.setTool(Tool::Blur);
        w.setTool(Tool::Move);
        QVERIFY(press("B"));
        QCOMPARE(w.tools().tool, Tool::Blur);
        // Barre d'outils : fichier .tbr, puis une lettre tenue par une commande et un caractère qui n'est pas une lettre
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("a.tbr"));
        ToolbarLayout l = ToolbarLayout::defaults();
        std::erase(l.groups.back(), Tool::Zoom);
        std::erase_if(l.groups, [](const auto& g) { return g.empty(); });
        l.extras = {Tool::Zoom};
        {
            ToolbarDialog dlg(l, nullptr);
            dlg.taken.insert('Q', QStringLiteral("Mode Masque"));
            QVERIFY(!dlg.setLetter(Tool::Move, QStringLiteral("Q")).isEmpty());
            QVERIFY(!dlg.setLetter(Tool::Move, QStringLiteral("5")).isEmpty());
            QVERIFY(dlg.setLetter(Tool::Move, QStringLiteral("g")).isEmpty());
            QCOMPARE(dlg.letters().at(Tool::Move), 'G');
            QVERIFY(dlg.setLetter(Tool::Brush, {}).isEmpty());
            QVERIFY(dlg.savePreset(file));
        }
        ToolbarDialog dlg(ToolbarLayout::defaults(), nullptr);
        QVERIFY(dlg.loadPreset(file));
        QCOMPARE(dlg.toolbarLayout(), l);
        QCOMPARE(dlg.letters().at(Tool::Move), 'G');
        QCOMPARE(dlg.letters().at(Tool::PolygonLasso), 'N');
        QCOMPARE(dlg.letters().at(Tool::Brush), '\0');
        QVERIFY(!dlg.loadPreset(dir.filePath(QStringLiteral("absent.tbr"))));
    }

    void characterDigits()
    {
        // Les chiffres dessinés (cas de PhotoCraft crates/text/src/digits_tests.rs)
        using D = img::CharStyle::Digits;
        const auto drawn = [](const char* text, D d) {
            img::TextContent t;
            t.text = text;
            t.digits = d;
            return layoutText(t)->text;
        };
        const auto u = [](const char* s) { return QString::fromUtf8(s); };
        QCOMPARE(drawn("ક 12, A 3", D::Contextual), u("ક ૧૨, A 3"));
        QCOMPARE(drawn("क ૩", D::Contextual), u("क ३"));
        QCOMPARE(drawn("३ and ૪", D::Western), u("3 and 4"));
        QCOMPARE(drawn("क 12", D::AsTyped), u("क 12"));
        QCOMPARE(drawn("\uA8FE12", D::Contextual), u("\uA8FE१२"));
        QCOMPARE(drawn("Room 4209", D::ArabicIndic), u("Room ٤٢٠٩"));
        QCOMPARE(drawn("Room 4209", D::Persian), u("Room ۴۲۰۹"));
        QCOMPARE(drawn("۳ ३ ٣", D::ArabicIndic), u("٣ ٣ ٣"));
        QCOMPARE(drawn("٣ ३ 3", D::Persian), u("۳ ۳ ۳"));
        QCOMPARE(drawn("٤٢ ۴۲", D::Western), u("42 42"));
        QCOMPARE(drawn("٤٢ ۴۲", D::Devanagari), u("४२ ४२"));
        QCOMPARE(drawn("غرفة ٤٢ و ۴۲ و 42", D::Contextual), u("غرفة ٤٢ و ۴۲ و 42"));
        QCOMPARE(drawn("क ٤٢", D::Contextual), u("क ४२"));
        QCOMPARE(drawn("क 1\n2", D::Contextual), u("क १\n2")); // le contexte ne passe pas au paragraphe suivant
        QVERIFY(startsRightToLeft(u("12 שלום")) && !startsRightToLeft(u("12 abc")));
        {
            // Des chiffres dévanagari (de gauche à droite pour Qt) en tête d'un paragraphe hébreu : il reste de droite à gauche
            img::TextContent hebrew;
            hebrew.text = "12 שלום";
            const auto rtl = [](const TextLayoutInfo& info) { return info.lines[0].carets.front() > info.lines[0].carets.back(); };
            QVERIFY(rtl(*layoutText(hebrew)));
            hebrew.digits = D::Devanagari;
            const auto info = layoutText(hebrew);
            QCOMPARE(info->text, u("१२ שלום"));
            QVERIFY(rtl(*info));
        }
        {
            // Le texte garde les chiffres tapés : un cadre converti en texte de point aussi
            img::TextContent box;
            box.text = "Room 42";
            box.digits = D::Devanagari;
            box.box = true;
            box.boxW = 1000;
            box.boxH = 200;
            QCOMPARE(QString::fromStdString(toPointText(box).text), QStringLiteral("Room 42"));
        }

        // Le panneau Caractère : la liste Chiffres montre le style du calque, un choix le change en un état d'historique
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        Session* s = canvas->session();
        img::TextContent t;
        t.text = "Room 42";
        t.size = 48;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        w.setTool(Tool::Type);
        CharacterPanel* panel = w.characterPanel();
        QVERIFY(panel && panel->digitsBox());
        QApplication::processEvents();
        QCOMPARE(panel->digitsBox()->currentIndex(), 0);
        QCOMPARE(panel->digitsBox()->count(), 14);
        const QImage before = s->render();
        const int states = s->history().count();
        panel->digitsBox()->setCurrentIndex(int(D::Devanagari));
        emit panel->digitsBox()->activated(int(D::Devanagari));
        QApplication::processEvents();
        QCOMPARE(s->doc().layer(layer).text->digits, D::Devanagari);
        QCOMPARE(s->doc().layer(layer).text->text, std::string("Room 42"));
        QCOMPARE(s->history().count(), states + 1);
        QVERIFY(s->render() != before);
        QCOMPARE(panel->digitsBox()->currentIndex(), int(D::Devanagari));
    }

    void languageOptions()
    {
        // Texte › Options de langue : un choix parmi trois, retenu d'une fenêtre à l'autre
        QSettings().remove(QStringLiteral("type/languageFeatures"));
        const auto cmd = [](MainWindow& w, const char* k) { return w.command(QLatin1String("type.languageOptions.") + QLatin1String(k)); };
        {
            MainWindow w;
            QVERIFY(cmd(w, "defaultFeatures")->isEnabled() && cmd(w, "defaultFeatures")->isChecked());
            QVERIFY(!cmd(w, "eastAsianFeatures")->isChecked());
            cmd(w, "eastAsianFeatures")->trigger();
            QVERIFY(cmd(w, "eastAsianFeatures")->isChecked() && !cmd(w, "defaultFeatures")->isChecked());
        }
        {
            MainWindow w;
            QVERIFY(cmd(w, "eastAsianFeatures")->isChecked());
            cmd(w, "defaultFeatures")->trigger();
        }
        MainWindow w;
        QVERIFY(cmd(w, "defaultFeatures")->isChecked());
    }

    void fontPreviewSize()
    {
        QSettings().remove(QStringLiteral("type/fontPreview"));
        MainWindow w;
        w.show();
        // Grande par défaut (PhotoCraft #32327) ; Enorme agrandit les lignes de la liste des polices, et reste choisie à la prochaine fenêtre
        QVERIFY(w.command(QStringLiteral("type.fontPreviewSize.large"))->isChecked());
        w.setTool(Tool::Type);
        auto* family = w.findChild<QFontComboBox*>(QStringLiteral("textFamily"));
        QVERIFY(family && family->count() > 0);
        QAbstractItemView* view = family->view();
        const int large = view->itemDelegate()->sizeHint(QStyleOptionViewItem(), family->model()->index(0, 0)).height();
        w.command(QStringLiteral("type.fontPreviewSize.huge"))->trigger();
        QVERIFY(w.command(QStringLiteral("type.fontPreviewSize.huge"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("type.fontPreviewSize.large"))->isChecked());
        const int huge = view->itemDelegate()->sizeHint(QStyleOptionViewItem(), family->model()->index(0, 0)).height();
        QVERIFY(huge > large);
        QVERIFY(std::abs(huge - large * 49 / 25) <= 2); // à peine plus que l’exemple (PhotoCraft #32325)
        {
            MainWindow other;
            QVERIFY(other.command(QStringLiteral("type.fontPreviewSize.huge"))->isChecked());
        }
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            w.command(QStringLiteral("type.fontPreviewSize.large"))->trigger();
            family->showPopup();
            QApplication::processEvents();
            view->window()->grab().save(out + QStringLiteral("/apercu-polices.png"));
            family->hidePopup();
        }
        w.command(QStringLiteral("type.fontPreviewSize.large"))->trigger();
        QVERIFY(!QSettings().contains(QStringLiteral("type/fontPreview")));
    }

    void layerNavigation()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* above = w.command(QStringLiteral("layer.selectAbove"));
        QVERIFY(above && !above->isEnabled());
        auto* c = w.newDocument(16, 16, true);
        auto* s = c->session();
        auto& d = s->doc();
        s->addLayer();
        s->addLayer();
        s->addLayer();
        s->setLayerSelection({2, 3}, 3);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        s->addLayer();
        s->setGroupExpanded(4, true);
        s->setUnsaved(false);
        const int steps = s->history().count();
        // De haut en bas : 5, groupe 4, enfants 3 et 2, 1, arrière-plan 0.
        QCOMPARE(d.activeOrNone(), 5);
        QCOMPARE(above->shortcut(), QKeySequence(QStringLiteral("Alt+]")));
        QTest::keyClick(c, Qt::Key_BracketRight, Qt::AltModifier);
        QCOMPARE(d.activeOrNone(), 0);
        for (int i : {5, 4, 3, 2, 1, 0}) {
            w.command(QStringLiteral("layer.selectBelow"))->trigger();
            QCOMPARE(d.activeOrNone(), i);
        }
        s->setActiveLayer(2);
        s->setGroupExpanded(4, false);
        w.command(QStringLiteral("layer.selectBelow"))->trigger();
        QCOMPARE(d.activeOrNone(), 1);
        s->deselectLayers();
        above->trigger();
        QCOMPARE(d.activeOrNone(), 5);
        auto* addAbove = w.command(QStringLiteral("layer.addAboveToSelection"));
        auto* addBelow = w.command(QStringLiteral("layer.addBelowToSelection"));
        addAbove->trigger();
        QCOMPARE(d.selectedLayers(), (std::vector<int>{0, 5}));
        addBelow->trigger(); // déjà sélectionné, redevient actif
        QCOMPARE(d.activeOrNone(), 5);
        addBelow->trigger();
        addBelow->trigger();
        QCOMPARE(d.selectedLayers(), (std::vector<int>{0, 1, 4, 5}));
        addAbove->trigger(); // toutes les lignes sont sélectionnées, le calque actif reste
        QCOMPARE(d.activeOrNone(), 1);
        QTest::keyClick(c, Qt::Key_Period, Qt::AltModifier);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{5}));
        // Relâcher Alt avant la virgule : le dernier événement de keyClick avec Alt garde ce
        // modificateur dans QApplication et le clic de l'essai suivant devient un Alt + clic.
        QTest::keyPress(c, Qt::Key_Comma, Qt::AltModifier);
        QTest::keyRelease(c, Qt::Key_Alt);
        QTest::keyRelease(c, Qt::Key_Comma);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{0}));
        QVERIFY(!s->isModified());
        QCOMPARE(s->history().count(), steps);
    }

    // Le premier appui sur une ligne inactive doit pouvoir démarrer le glisser, même si les signaux
    // de sélection sont traités avant le premier mouvement. Le dépôt seul ne vérifie pas cette séquence.
    void maskTrashTarget()
    {
        for (const bool group : {false, true}) {
            img::Document doc(16, 16);
            doc.addLayer("Fond");
            if (group) doc.addGroup("Dossier");
            doc.addLayer("Rouge");
            doc.layer(1).pixels.fillRect(doc.bounds(), {255, 0, 0, 255});
            const int owner = group ? 2 : 1;
            doc.setActive(owner);
            const auto uid = doc.layer(owner).uid, child = doc.layer(1).uid;
            Session session(std::move(doc), QStringLiteral("Nouveau"));
            LayersPanel panel;
            panel.setSession(&session);
            panel.resize(420, 480);
            panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&panel));
            const auto& d = session.doc();
            auto* list = panel.findChild<QListWidget*>();
            auto* trash = panel.findChild<QToolButton*>(QStringLiteral("deleteLayerButton"));
            QVERIFY(trash);
            QVERIFY(session.addMask(Session::MaskKind::HideAll));
            if (group) session.setMaskLinked(false);
            QApplication::processEvents();
            const auto row = list->visualItemRect(list->item(0));
            const auto selectMask = [&] {
                QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(58, row.center().y()));
                QTRY_VERIFY(!session.editingMask());
                QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(108, row.center().y()));
                QTRY_VERIFY(session.editingMask());
            };
            selectMask();
            const auto verify = [&] {
                QCOMPARE(d.layerCount(), owner + 1);
                QCOMPARE(d.activeOrNone(), owner);
                QCOMPARE(d.layer(owner).uid, uid);
                QCOMPARE(d.layer(1).uid, child);
                QCOMPARE(d.parentOf(1), group ? 2 : -1);
                QCOMPARE(d.layer(1).pixelAt(0, 0).r, uint8_t(255));
                QVERIFY(!session.hasMask() && !session.editingMask());
                QCOMPARE(d.maskView, 0);
            };
            session.setMaskView(1);
            QApplication::processEvents();
            const int steps = session.history().index();
            trash->click();
            verify();
            QCOMPARE(session.history().index(), steps + 1);
            session.undo();
            QVERIFY(session.hasMask());
            QCOMPARE(d.activeLayer()->mask->linked, !group);
            QApplication::processEvents();
            selectMask();
            QTRY_COMPARE(trash->toolTip(), QStringLiteral("Supprimer le masque de fusion"));
            QTest::keyClick(list, Qt::Key_Delete);
            verify();
            session.undo();
            QVERIFY(session.hasMask());
            session.redo();
            verify();
            if (!group) {
                // Une fois le masque retiré, un autre clic ne doit pas effacer le calque par surprise.
                bool asked = false;
                QTimer::singleShot(0, &panel, [&] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                        asked = box->objectName() == QStringLiteral("layerTrashPrompt");
                        box->reject();
                    }
                });
                trash->click();
                QVERIFY(asked);
                verify();
            }
        }
    }

    void maskTrashDrop()
    {
        for (const bool group : {false, true}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* s = w.newDocument(16, 16, true)->session();
            auto* panel = w.findChild<LayersPanel*>();
            if (group) s->newGroup(QStringLiteral("Dossier"));
            s->addLayer();
            QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Rouge")));
            const int owner = group ? 2 : 1;
            s->setActiveLayer(owner);
            QVERIFY(s->addMask(Session::MaskKind::HideAll));
            const auto& d = s->doc();
            const auto uid = d.layer(owner).uid, child = d.layer(1).uid;
            const int steps = s->history().index();
            QTRY_COMPARE(w.command(QStringLiteral("layer.layerMask.apply"))->isEnabled(), !group);
            const auto drop = [&](const QString& choice) {
                bool asked = false, applyEnabled = false;
                QTimer::singleShot(0, panel, [&] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    if (!box) return;
                    asked = box->objectName() == QStringLiteral("maskTrashPrompt");
                    QAbstractButton* chosen = nullptr;
                    for (auto* b : box->buttons()) {
                        if (b->text() == QStringLiteral("Appliquer")) applyEnabled = b->isEnabled();
                        if (b->text() == choice) chosen = b;
                    }
                    if (chosen && chosen->isEnabled()) chosen->click();
                    else box->reject();
                });
                panel->droppedMaskOnTrash(false);
                QVERIFY(asked);
                QCOMPARE(applyEnabled, !group);
            };
            drop({}); // Annuler ne modifie ni le masque ni l’historique.
            QVERIFY(s->hasMask());
            QCOMPARE(s->history().index(), steps);
            drop(QStringLiteral("Supprimer"));
            QVERIFY(!s->hasMask());
            QCOMPARE(d.layer(1).pixelAt(0, 0).a, uint8_t(255));
            QCOMPARE(s->history().index(), steps + 1);
            s->undo();
            QVERIFY(s->hasMask());
            if (!group) {
                drop(QStringLiteral("Appliquer"));
                QVERIFY(!s->hasMask());
                QCOMPARE(d.layer(1).pixelAt(0, 0).a, uint8_t(0));
                s->undo();
            }
            panel->droppedMaskOnTrash(true); // Alt : supprimer directement, sans appliquer
            QVERIFY(!s->hasMask());
            QCOMPARE(d.layerCount(), owner + 1);
            QCOMPARE(d.layer(owner).uid, uid);
            QCOMPARE(d.layer(1).uid, child);
            QCOMPARE(d.layer(1).pixelAt(0, 0).a, uint8_t(255));
            QCOMPARE(d.parentOf(1), group ? 2 : -1);
        }
    }

    // Un masque glissé sur un autre calque y passe, ou s'y copie avec Alt (PhotoCraft #10485, #16787, #27085)
    void maskDropOnLayer()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QSettings().remove(QStringLiteral("dialogs/replaceLayerMaskSkip"));
        auto* s = w.newDocument(16, 16, true)->session();
        auto* panel = w.findChild<LayersPanel*>();
        const auto& d = s->doc();
        s->addLayer();
        s->addLayer();
        s->setActiveLayer(1);
        QVERIFY(s->addMask(Session::MaskKind::HideAll));
        const uint64_t id = d.layer(1).mask->id;
        const int steps = s->history().index();
        QVERIFY(!panel->dropMask(1, 1, false, false)); // sur lui-même, sur le Fond
        QVERIFY(!panel->dropMask(1, 0, false, false));
        QVERIFY(panel->dropMask(1, 2, false, true));
        QVERIFY(d.layer(1).mask && d.layer(2).mask && d.layer(2).mask->id != id);
        QCOMPARE(d.activeOrNone(), 1);
        QCOMPARE(s->history().index(), steps + 1);

        // Déjà un masque : la question ; « Ne plus afficher » ne compte qu'avec Oui
        const auto answer = [&](bool yes, bool skip) {
            bool asked = false;
            QTimer::singleShot(0, panel, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                asked = box->objectName() == QStringLiteral("replaceMaskPrompt");
                if (skip && box->checkBox()) box->checkBox()->setChecked(true);
                box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
            });
            const bool done = panel->dropMask(1, 2, false, false);
            QCoreApplication::processEvents();
            return std::pair(asked, done);
        };
        QCOMPARE(answer(false, true), std::pair(true, false));
        QCOMPARE(s->history().index(), steps + 1);
        QCOMPARE(answer(true, true), std::pair(true, true));
        QVERIFY(!d.layer(1).mask);
        QCOMPARE(d.layer(2).mask->id, id);
        s->undo();
        QVERIFY(d.layer(1).mask && d.layer(2).mask->id != id);
        QCOMPARE(answer(true, false), std::pair(false, true));
        QSettings().remove(QStringLiteral("dialogs/replaceLayerMaskSkip"));

        // Tout verrouillé : ni cible, ni source d'un déplacement ; la copie en part
        s->setLayerLocks(2, img::LockAll);
        QVERIFY(!panel->dropMask(2, 1, false, false));
        QVERIFY(panel->dropMask(2, 1, false, true));
        QVERIFY(!panel->dropMask(1, 2, false, true));
        s->setLayerLocks(2, 0);

        // Masque vectoriel
        s->setActiveLayer(1);
        QVERIFY(s->addVectorMask(0));
        QVERIFY(panel->dropMask(1, 2, true, false));
        QVERIFY(!d.layer(1).vmask && d.layer(2).vmask);
        QVERIFY(!panel->dropMask(2, 0, true, true));
        s->setUnsaved(false);
    }

    void layerDropPreview()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 80, true);
        auto* s = canvas->session();
        auto& d = s->doc();
        const int blue = d.addLayer("Bleu");
        d.layer(blue).pixels.fillRect({0, 0, 120, 80}, {0, 0, 255, 255});
        const int red = d.addLayer("Rouge");
        d.layer(red).pixels.fillRect({0, 0, 120, 80}, {255, 0, 0, 255});
        const auto uid = d.layer(red).uid;
        const int group = d.addGroup("Masqué");
        d.layer(group).mask = img::LayerMask(0);
        d.layer(group).expanded = false;
        s->commit(QStringLiteral("Peinture"));
        emit s->layersChanged();
        emit s->pixelsChanged(s->docRect());
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 4);
        const auto pixel = [&] { return canvasView(canvas).pixelColor(canvas->fromDoc({50, 40}).toPoint() * canvas->devicePixelRatioF()); };
        QCOMPARE(pixel(), QColor(Qt::red));
        const auto rect = [&](int row) { return list->visualItemRect(list->item(row)); };
        const auto inside = rect(0).center();
        const auto under = rect(2).bottomLeft() + QPoint(100, -3);
        const int steps = s->history().index();
        QSignalSpy changes(s, &Session::layerDropChanged);
        QVERIFY(!panel->previewDrop(1, inside, false).isEmpty());
        QVERIFY(s->layerDropPreview());
        QCOMPARE(s->layerDropPreview()->parentOf(red), group);
        QCOMPARE(pixel(), QColor(Qt::blue));
        panel->previewDrop(1, inside + QPoint(4, 0), false);
        QCOMPARE(changes.count(), 1);
        QCOMPARE(d.parentOf(red), -1);
        QCOMPARE(d.activeOrNone(), group);
        QCOMPARE(s->history().index(), steps);
        panel->previewDrop(1, inside, true);
        QVERIFY(s->layerDropPreview());
        QCOMPARE(s->layerDropPreview()->layerCount(), 5);
        QCOMPARE(d.layerCount(), 4);
        QCOMPARE(pixel(), QColor(Qt::red)); // l’original reste hors du masque du groupe
        panel->previewDrop(1, under, false);
        QCOMPARE(pixel(), QColor(Qt::blue));
        QVERIFY(panel->previewDrop(1, {-4, -4}, false).isEmpty());
        QVERIFY(!s->layerDropPreview());
        QCOMPARE(pixel(), QColor(Qt::red));
        panel->previewDrop(1, inside, false);
        panel->setSession(nullptr);
        QVERIFY(!s->layerDropPreview());
        QCOMPARE(pixel(), QColor(Qt::red));
        panel->setSession(s);
        panel->previewDrop(1, inside, false);
        QVERIFY(panel->dropLayers(1, inside, false));
        QVERIFY(!s->layerDropPreview());
        QCOMPARE(pixel(), QColor(Qt::blue));
        QCOMPARE(d.parentOf(red), group);
        QCOMPARE(s->history().index(), steps + 1);
        s->undo();
        QCOMPARE(pixel(), QColor(Qt::red));
        QCOMPARE(d.layer(red).uid, uid);
        QCOMPARE(d.parentOf(red), -1);
        QTRY_COMPARE(list->count(), 4);
        // Alt sur le bord supérieur de la ligne d’origine duplique sur place.
        const auto above = rect(1).topLeft() + QPoint(100, 2);
        panel->previewDrop(1, above, true);
        QVERIFY(s->layerDropPreview());
        QCOMPARE(s->layerDropPreview()->layerCount(), 5);
        QVERIFY(panel->dropLayers(1, above, true));
        QCOMPARE(d.layerCount(), 5);
        QCOMPARE(d.layer(red).uid, uid);
        QVERIFY(d.layer(red + 1).uid != uid);
        QCOMPARE(d.parentOf(red + 1), -1);
    }

    void dragInactiveLayerIntoGroup()
    {
        img::Document doc(120, 80);
        doc.addLayer("Fond");
        Session session(std::move(doc), QStringLiteral("Nouveau"));
        LayersPanel panel;
        panel.setSession(&session);
        panel.resize(420, 480);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        session.addLayer();
        panel.findChild<QToolButton*>(QStringLiteral("newGroupButton"))->click();
        QTRY_COMPARE(list->count(), 3);
        QTRY_COMPARE(list->currentRow(), 0);
        const int steps = session.history().count();
        QWidget* viewport = list->viewport();
        const auto drag = [&](int row, int target, bool thumb) {
            QApplication::processEvents();
            QPoint from = list->visualItemRect(list->item(row)).center();
            if (thumb) from.setX(55);
            const QPoint to = list->visualItemRect(list->item(target)).center();
            const QPersistentModelIndex pressed(list->indexAt(from));
            QVERIFY(pressed.isValid() && list->currentRow() != row);
            QTest::mousePress(viewport, Qt::LeftButton, {}, from);
            QApplication::processEvents(); // changement du calque actif
            QTest::mouseMove(viewport, from + QPoint(0, -2)); // geste encore sous le seuil du glisser
            QApplication::processEvents(); // éventuelle action de la vignette
            const bool valid = pressed.isValid() && pressed == list->indexAt(from);
            QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
            QVERIFY(valid);
            QCOMPARE(list->currentRow(), row);
            // Hors écran, Qt ne livre pas le dépôt natif. Prendre la ligne réellement sélectionnée par l’appui.
            QVERIFY(panel.dropLayers(list->currentRow(), to, false));
            QApplication::processEvents();
        };
        drag(1, 0, false);
        QCOMPARE(session.doc().parentOf(1), 2);
        QCOMPARE(session.doc().activeOrNone(), 1);
        QCOMPARE(session.history().count(), steps + 1);
        session.undo();
        session.setActiveLayer(2);
        session.setGroupExpanded(2, false);
        QTRY_COMPARE(list->currentRow(), 0);
        drag(1, 0, true);
        QCOMPARE(session.doc().parentOf(1), 2);
        QTRY_COMPARE(list->count(), 2);
        session.setGroupExpanded(2, true);
        QTRY_COMPARE(list->count(), 3);
        QCOMPARE(list->currentRow(), 1);
    }

    void dragLayerSelectionIntoGroup()
    {
        for (const bool filled : {false, true}) {
            img::Document doc(120, 80);
            doc.addLayer("Fond");
            doc.addLayer("A");
            doc.addLayer("B");
            if (filled) doc.addLayer("C");
            Session session(std::move(doc), QStringLiteral("Nouveau"));
            LayersPanel panel;
            panel.setSession(&session);
            panel.resize(420, 480);
            panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&panel));
            auto* list = panel.findChild<QListWidget*>();
            auto* viewport = list->viewport();
            const auto& d = session.doc();
            panel.findChild<QToolButton*>(QStringLiteral("newGroupButton"))->click();
            const int group = d.active();
            if (filled) {
                session.setActiveLayer(3);
                QVERIFY(session.moveSelectedBlocks(group, true, 1, false));
            }
            session.setActiveLayer(1);
            QTRY_COMPARE(list->currentRow(), group - 1);
            const auto center = [&](int row) { return list->visualItemRect(list->item(row)).center(); };
            const auto selectB = [&] {
                QTest::mouseClick(viewport, Qt::LeftButton, Qt::ControlModifier, center(group - 2));
                QTRY_COMPARE(list->currentRow(), group - 2);
                QCOMPARE(d.selectedLayers(), (std::vector<int>{1, 2}));
            };
            selectB();
            QPoint from = center(group - 1);
            if (filled) from.setX(55); // vignette de A
            QTest::mouseClick(viewport, Qt::LeftButton, {}, from);
            QTRY_COMPARE(d.selectedLayers(), std::vector<int>{1}); // clic sans glisser
            selectB();
            const int steps = session.history().count();
            const QPoint to = center(0);
            QTest::mousePress(viewport, Qt::LeftButton, {}, from);
            QApplication::processEvents();
            QCOMPARE(d.selectedLayers(), (std::vector<int>{1, 2}));
            QVERIFY(panel.dropLayers(list->currentRow(), to, false));
            QTest::mouseRelease(viewport, Qt::LeftButton, {}, to);
            QApplication::processEvents();
            QCOMPARE(session.history().count(), steps + 1);
            QCOMPARE(d.parentOf(group - 2), group);
            QCOMPARE(d.parentOf(group - 1), group);
            QCOMPARE(d.layer(group - 2).name, std::string("A"));
            QCOMPARE(d.layer(group - 1).name, std::string("B"));
            QCOMPARE(d.selectedLayers(), (std::vector<int>{group - 2, group - 1}));
            if (filled) QCOMPARE(d.layer(1).name, std::string("C"));
            session.undo();
            QCOMPARE(d.parentOf(1), -1);
            QCOMPARE(d.parentOf(2), -1);
            if (filled) QCOMPARE(d.parentOf(3), group);
        }
    }

    void dragOutOfGroup()
    {
        img::Document doc(120, 80);
        doc.addLayer("Fond");
        doc.layer(0).background = true;
        doc.addGroup("Groupe");
        doc.addLayer("A");
        Session session(std::move(doc), QStringLiteral("Nouveau"));
        LayersPanel panel;
        panel.setSession(&session);
        panel.resize(420, 480);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        const auto& d = session.doc();
        const auto rect = [&](int row) { return list->visualItemRect(list->item(row)); };
        const QRect group = rect(0), child = rect(1), bg = rect(2);
        const int steps = session.history().index();
        const auto uid = d.layer(1).uid;
        QCOMPARE(d.parentOf(1), 2);
        // Le même ordre visible, mais sans retrait. Le fond verrouillé reste à sa place.
        for (const QPoint pos : {bg.center() - QPoint(0, 10), child.bottomLeft() + QPoint(8, -4), bg.bottomLeft() + QPoint(80, 14)}) {
            QVERIFY(panel.dropLayers(1, pos, false));
            QCOMPARE(d.parentOf(1), -1);
            QCOMPARE(d.layer(1).uid, uid);
            QVERIFY(d.layer(0).background);
            QCOMPARE(d.activeOrNone(), 1);
            QCOMPARE(session.history().index(), steps + 1);
            session.undo();
            QApplication::processEvents();
            QCOMPARE(d.parentOf(1), 2);
        }
        // Le haut de la ligne du dossier place le calque au-dessus, à la racine.
        QVERIFY(panel.dropLayers(1, group.topLeft() + QPoint(80, 3), false));
        QCOMPARE(d.layer(2).uid, uid);
        QCOMPARE(d.parentOf(2), -1);
        session.undo();
        QApplication::processEvents();
        // Alt laisse l’original à l’intérieur et place sa copie entre le dossier et le fond.
        QVERIFY(panel.dropLayers(1, bg.topLeft() + QPoint(80, 4), true));
        QCOMPARE(d.layerCount(), 4);
        QCOMPARE(d.parentOf(1), -1);
        QCOMPARE(d.parentOf(2), 3);
        QCOMPARE(d.layer(2).uid, uid);
        QVERIFY(d.layer(1).uid != uid);
    }

    void dragOutOfNestedGroup()
    {
        img::Document doc(120, 80);
        doc.addGroup("Extérieur");
        doc.addLayer("A");
        QVERIFY(doc.groupSelected("Intérieur") >= 0);
        doc.addLayer("B");
        Session session(std::move(doc), QStringLiteral("Nouveau"));
        LayersPanel panel;
        panel.setSession(&session);
        panel.resize(420, 480);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        const auto& d = session.doc();
        const auto rect = [&](int row) { return list->visualItemRect(list->item(row)); };
        const auto pos = rect(3).bottomLeft() + QPoint(56, -4); // retrait d’un niveau
        QCOMPARE(d.parentOf(0), 2);
        // Le groupe ne peut pas être rangé parmi ses propres enfants.
        QVERIFY(!panel.dropLayers(1, rect(2).topLeft() + QPoint(100, 4), false));
        QCOMPARE(d.parentOf(2), 3);
        QVERIFY(panel.dropLayers(3, pos, false));
        QCOMPARE(d.parentOf(0), 3);
        QCOMPARE(d.parentOf(1), 2);
        session.undo();
        session.setLayerSelection({0, 1}, 1);
        QApplication::processEvents();
        const int steps = session.history().index();
        QVERIFY(panel.dropLayers(3, rect(3).bottomLeft() + QPoint(100, 12), false));
        QCOMPARE(d.parentOf(0), -1);
        QCOMPARE(d.parentOf(1), -1);
        QCOMPARE(d.parentOf(2), 3);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{0, 1}));
        QCOMPARE(session.history().index(), steps + 1);
        session.undo();
        QCOMPARE(d.parentOf(0), 2);
        QCOMPARE(d.parentOf(1), 2);
    }

    void dropIntoEmptyGroup()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(12, 12, true)->session();
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        s->addLayer();
        panel->findChild<QToolButton*>(QStringLiteral("newGroupButton"))->click();
        QTRY_COMPARE(list->count(), 3);
        const int steps = s->history().count();
        const QRect group = list->visualItemRect(list->item(0));
        QVERIFY(panel->dropLayers(1, group.center(), false));
        QCOMPARE(s->doc().parentOf(1), 2);
        QCOMPARE(s->doc().activeOrNone(), 1);
        QCOMPARE(s->history().count(), steps + 1);
        s->undo();
        QCOMPARE(s->doc().parentOf(1), -1);
        s->setGroupExpanded(2, false);
        QApplication::processEvents();
        QVERIFY(panel->dropLayers(1, group.center(), true));
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(s->doc().parentOf(1), -1);
        QCOMPARE(s->doc().parentOf(2), 3);
        QCOMPARE(s->doc().activeOrNone(), 2);
    }

    void layerFilterFolders()
    {
        using Filter = LayersPanel::Filter;
        img::Document doc(200, 80);
        img::Layer loose, plain, red, nested, a, blue, b, green, group;
        loose.name = "Libre";
        plain.name = "Image";
        red.name = "Rouge";
        nested.name = "Dossier A";
        a.name = "Plan A";
        blue.name = "Bleu";
        b.name = "Plan B";
        green.name = "Vert";
        group.name = "Dossier";
        a.group = b.group = nested.group = group.group = true;
        a.artboard = img::Artboard{{0, 0, 80, 80}};
        b.artboard = img::Artboard{{100, 0, 80, 80}};
        plain.depth = nested.depth = blue.depth = green.depth = 1;
        red.depth = 2;
        doc.restore({loose, plain, red, nested, a, blue, b, green, group}, 2, {});
        Session session(std::move(doc), QStringLiteral("Plans"));
        LayersPanel panel;
        panel.setSession(&session);
        panel.resize(420, 620);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        auto* by = panel.findChild<QComboBox*>(QStringLiteral("layerFilterKind"));
        const auto names = [&] {
            QStringList result;
            for (int i = 0; i < list->count(); ++i) result << list->item(i)->text();
            return result.join(QLatin1Char(','));
        };
        QVERIFY(by->model()->index(int(Filter::Artboard), 0).flags().testFlag(Qt::ItemIsEnabled));
        panel.setFilter(Filter::Artboard);
        QVERIFY(panel.filtering());
        QCOMPARE(names(), QStringLiteral("Plan A,Dossier A,Rouge,Image"));
        // Un dépôt peut changer la profondeur sans changer l'ordre des lignes.
        const QRect child = list->visualItemRect(list->item(2));
        QVERIFY(panel.dropLayers(2, child.bottomLeft() + QPoint(8, -4), false));
        QCOMPARE(session.doc().parentOf(2), 4);
        session.undo();
        QTRY_COMPARE(session.doc().parentOf(2), 3);
        session.setLayerSelection({2, 5}, 5);
        QTRY_COMPARE(names(), QStringLiteral("Plan B,Bleu,Plan A,Dossier A,Rouge,Image"));
        session.setGroupExpanded(3, false);
        QTRY_COMPARE(names(), QStringLiteral("Plan B,Bleu,Plan A,Dossier A,Image"));
        session.setActiveLayer(6);
        QTRY_COMPARE(names(), QStringLiteral("Plan B,Bleu"));
        session.setLayerSelection({0, 6}, 6);
        QTRY_COMPARE(panel.rowCount(), 8);
        session.setActiveLayer(3);
        QTRY_COMPARE(panel.rowCount(), 3);
        session.deselectLayers();
        QTRY_COMPARE(panel.rowCount(), 8);
        panel.setFilter(Filter::Group);
        QCOMPARE(names(), QStringLiteral("Dossier,Vert,Dossier A"));
        session.setGroupExpanded(3, true);
        QTRY_COMPARE(names(), QStringLiteral("Dossier,Vert,Dossier A,Rouge"));
        session.setLayerSelection({2, 5}, 5);
        panel.deselectHidden();
        QCOMPARE(session.doc().selectedLayers(), std::vector<int>{2});
        session.setGroupExpanded(3, false);
        QTRY_COMPARE(panel.rowCount(), 3);
        // Une recherche traverse les dossiers fermés, avec le retrait du calque dans le document.
        panel.setFilter(Filter::Name);
        panel.nameFilter()->setText(QStringLiteral("rOuGe "));
        QCOMPARE(names(), QString()); // une espace tapée compte (PhotoCraft #27829)
        panel.nameFilter()->setText(QStringLiteral("rOuGe"));
        QCOMPARE(names(), QStringLiteral("Rouge"));
        QCOMPARE(list->item(0)->data(Qt::UserRole + 5).toInt(), 2);
        panel.setFilterOn(false);
        QCOMPARE(panel.rowCount(), 8);
        QVERIFY(!session.doc().layer(3).expanded);
    }

    // La case du filtre et le menu des types ne bougent pas d'un type à l'autre (PhotoCraft #28120)
    void layerFilterSwitchPlace()
    {
        Session session(img::Document(20, 20), QStringLiteral("Filtre"));
        LayersPanel panel;
        panel.setSession(&session);
        panel.resize(300, 500);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* kinds = panel.findChild<QComboBox*>(QStringLiteral("layerFilterKind"));
        auto* on = panel.findChild<QWidget*>(QStringLiteral("layerFilterSwitch"));
        QVERIFY(kinds && on && kinds->count() == 10);
        const QRect menu = kinds->geometry(), place = on->geometry();
        for (int i = 0; i < kinds->count(); ++i) {
            panel.setFilter(static_cast<LayersPanel::Filter>(i));
            QApplication::processEvents();
            QCOMPARE(kinds->geometry(), menu);
            QCOMPARE(on->geometry(), place);
        }
    }

    void layerFilterLibrary()
    {
        QFile f(QStringLiteral(IMAGINE_TEST_FIXTURES "/psd/objet_bibliotheque.psd"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto bytes = f.readAll();
        std::string error;
        img::Document doc(1, 1);
        QVERIFY(img::readPsd({reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())}, doc, error));
        QVERIFY(doc.layerCount() >= 2);
        Session session(std::move(doc), QStringLiteral("Bibliothèque"));
        LayersPanel panel;
        panel.setSession(&session);
        panel.collapseEffects(session.doc());
        panel.setFilter(LayersPanel::Filter::SmartObject);
        QVERIFY(panel.smartButton(4)->isEnabled());
        for (int k = 0; k < 4; ++k) panel.smartButton(k)->setChecked(true);
        QCOMPARE(panel.rowCount(), 0); // ni fichier local manquant ou modifié, ni contenu incorporé
        panel.smartButton(4)->setChecked(true);
        QCOMPARE(panel.rowCount(), 1);
        auto* list = panel.findChild<QListWidget*>();
        QCOMPARE(list->item(0)->text(), QString::fromStdString(session.doc().layer(1).name));
        for (int k = 0; k < 4; ++k) panel.smartButton(k)->setChecked(false);
        QCOMPARE(panel.rowCount(), 1);
        panel.setFilter(LayersPanel::Filter::Kind);
        panel.kindButton(4)->setChecked(true);
        QCOMPARE(panel.rowCount(), 1);
        panel.kindButton(0)->setChecked(true);
        panel.kindButton(4)->setChecked(false);
        QCOMPARE(panel.rowCount(), session.doc().layerCount() - 1);
        // Une retouche des pixels de remplacement retire aussi le lien à la réécriture du PSD.
        session.doc().layer(1).pixels.fillRect({1, 1, 2, 2}, {18, 19, 20, 255});
        session.commit(QStringLiteral("Pinceau"));
        QApplication::processEvents();
        QCOMPARE(panel.rowCount(), session.doc().layerCount());
        panel.setFilter(LayersPanel::Filter::SmartObject);
        QCOMPARE(panel.rowCount(), 0);
        session.undo();
        QTRY_COMPARE(panel.rowCount(), 1);
        session.redo();
        QTRY_COMPARE(panel.rowCount(), 0);
    }

    void relinkSmartPreview()
    {
        QFile fixture(QStringLiteral(IMAGINE_TEST_FIXTURES "/psd/objet_bibliotheque.psd"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        auto bytes = fixture.readAll();
        // Sans référence de bibliothèque, ce fichier contient un lien externe sans copie.
        QVERIFY(bytes.contains("elementReference"));
        bytes.replace("elementReference", "ignoredReference");
        img::Document doc(1, 1);
        std::string error;
        QVERIFY(img::readPsd({reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size())}, doc, error));
        doc.setActive(1);
        QCOMPARE(img::psd::cachedSmartSource(doc.layer(1)), img::psd::SmartSource::Linked);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("Été.png"));
        QImage replacement(25, 16, QImage::Format_RGB32);
        replacement.fill(Qt::cyan);
        QVERIFY(replacement.save(path));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(doc.width(), doc.height(), false)->session();
        QVERIFY(s->editLayers([&](img::Document& d) { d = std::move(doc); return true; }, QStringLiteral("PSD")));
        const auto before = s->render();
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        panel->collapseEffects(s->doc());
        panel->setFilter(LayersPanel::Filter::SmartObject);
        panel->smartButton(2)->setChecked(true);
        QTRY_COMPARE(panel->rowCount(), 1);
        auto* relink = w.command(QStringLiteral("layer.smartObjects.relinkToFile"));
        auto* edit = w.command(QStringLiteral("layer.smartObjects.editContents"));
        QVERIFY(relink->isEnabled() && !edit->isEnabled());
        panel->setFilter(LayersPanel::Filter::Kind);
        const int index = s->history().index();
        w.relinkSmartObject(path);
        QCOMPARE(s->history().index(), index + 1);
        auto linked = [&]() { return s->doc().layer(1).smart; };
        QVERIFY(linked() && linked()->linkedPath == path.toStdString() && !linked()->pendingLink);
        QCOMPARE(linkState(*linked()), LinkState::UpToDate);
        QVERIFY(relink->isEnabled() && edit->isEnabled());
        const auto after = s->render();
        QVERIFY(after != before);
        s->undo();
        QVERIFY(!linked() && !edit->isEnabled() && relink->isEnabled());
        QCOMPARE(s->render(), before);
        s->redo();
        QVERIFY(linked() && linked()->linkedPath == path.toStdString());
        QCOMPARE(s->render(), after);
        // Plusieurs calques choisis : aucun n'est celui à rattacher (PhotoCraft #31763)
        s->setLayerSelection({0, 1}, 1);
        QVERIFY(!relink->isEnabled());
        s->setLayerSelection({1}, 1);
        QVERIFY(relink->isEnabled());
    }

    void layerFilterAttributes()
    {
        using Filter = LayersPanel::Filter;
        img::Document doc(200, 80);
        for (const char* name : {"Sans pixels", "Peint", "Masque", "Fusion", "Canal", "Condition"}) doc.addLayer(name);
        doc.layer(0).visible = false;
        doc.layer(1).locks = img::LockPosition;
        doc.layer(1).pixels.fillRect({-10, 4, 1, 1}, {255, 0, 0, 255}); // hors du canevas
        doc.layer(2).mask.emplace();
        doc.layer(2).vmask.emplace();
        doc.layer(3).advanced.maskHidesEffects = true;
        doc.layer(4).advanced.excluded = 2;
        doc.layer(5).advanced.blendIf[1][0] = {{13, 30}, {180, 200}};
        Session session(std::move(doc), QStringLiteral("Masques"));
        session.newShapeLayer(img::rectShape(20, 20, 50, 40), {255, 0, 0, 255}, QStringLiteral("Forme"));
        LayersPanel panel;
        panel.setSession(&session);
        panel.setFilter(Filter::Attribute);
        auto* attr = panel.filterValue(Filter::Attribute);
        auto* list = panel.findChild<QListWidget*>();
        QCOMPARE(attr->count(), 18);
        const auto names = [&](int choice) {
            attr->setCurrentIndex(choice);
            QStringList result;
            for (int i = 0; i < list->count(); ++i) result << list->item(i)->text();
            return result;
        };
        QCOMPARE(names(1), QStringList{QStringLiteral("Peint")});
        {
            // Un calque compte comme son groupe, à toute profondeur : masqué ou verrouillé avec lui (PhotoCraft #27784, #27807)
            img::Document deep(20, 20);
            for (const char* name : {"Dehors", "Fond", "Dedans", "Dossier"}) deep.addLayer(name);
            deep.layer(1).depth = 2, deep.layer(2).depth = 1;
            deep.layer(2).group = deep.layer(3).group = true;
            std::vector<img::Layer> pile = deep.layers();
            deep.restore(std::move(pile), 0, {});
            Session inside(std::move(deep), QStringLiteral("Groupes"));
            panel.setSession(&inside);
            panel.setFilter(Filter::Attribute);
            const auto group = QStringLiteral("Dossier,Dedans,Fond");
            QCOMPARE(names(9), QStringList());
            inside.setLayerVisible(3, false);
            QTRY_COMPARE(names(9).join(QLatin1Char(',')), group);
            QCOMPARE(names(0), QStringList{QStringLiteral("Dehors")});
            inside.setLayerVisible(3, true);
            QCOMPARE(names(1), QStringList());
            inside.setLayerLocks(3, img::LockPosition);
            QTRY_COMPARE(names(1).join(QLatin1Char(',')), group);
            QCOMPARE(names(10), QStringList{QStringLiteral("Dehors")});
            panel.setSession(&session);
            panel.setFilter(Filter::Attribute);
        }
        QCOMPARE(names(2).size(), 5);
        session.doc().layer(0).pixels.fillRect({2, 3, 10, 4}, {255, 0, 0, 255});
        session.commit(QStringLiteral("Pinceau"));
        QApplication::processEvents();
        QCOMPARE(panel.rowCount(), 4);
        session.undo();
        QTRY_COMPARE(panel.rowCount(), 5);
        QCOMPARE(names(5), QStringList{QStringLiteral("Masque")});
        QCOMPARE(names(6).join(QLatin1Char(',')), QStringLiteral("Forme 1,Masque"));
        QCOMPARE(names(8).join(QLatin1Char(',')), QStringLiteral("Condition,Canal,Fusion"));
        for (int k = 0; k < 9; ++k) {
            const QStringList with = names(k), without = names(k + 9);
            QCOMPARE(with.size() + without.size(), 7);
            for (const QString& name : with) QVERIFY(!without.contains(name));
        }
        // « Vide » liste les textes sans texte, blancs et retours compris ; un texte hors du canevas ne l'est pas (PhotoCraft
        // #27847)
        const auto text = [&](const char* content, const QString& name, double x) {
            img::TextContent t;
            t.text = content;
            t.size = 12;
            t.m = {1, 0, 0, 1, x, 40};
            session.renameLayer(session.newTextLayer(t), name);
        };
        text("", QStringLiteral("Texte vide"), 20);
        text(" \n\t", QStringLiteral("Texte blanc"), 20);
        text("abc", QStringLiteral("Texte loin"), -900);
        QApplication::processEvents();
        QVERIFY(names(2).contains(QStringLiteral("Texte vide")) && names(2).contains(QStringLiteral("Texte blanc")) && !names(2).contains(QStringLiteral("Texte loin")));
        QVERIFY(!names(11).contains(QStringLiteral("Texte vide")) && !names(11).contains(QStringLiteral("Texte blanc")) && names(11).contains(QStringLiteral("Texte loin")));
        for (int k = 0; k < 3; ++k) session.undo();
        QApplication::processEvents();
        panel.setFilter(Filter::Kind);
        panel.kindButton(1)->setChecked(true);
        QCOMPARE(panel.rowCount(), 0);
        panel.kindButton(3)->setChecked(true);
        QCOMPARE(panel.rowCount(), 1);
    }

    void layerFilter()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(100, 100, false));
        Session* s = w.currentSession();
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("Ciel bleu"));
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("Mer"));
        s->setLayerBlend(s->doc().active(), img::BlendMode::Multiply);
        s->setLayerColor(2); // orange
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("ciel gris"));
        auto* panel = w.findChild<LayersPanel*>();
        QTRY_COMPARE(panel->rowCount(), 4);
        const int all = 4;
        // Sélection › Rechercher les calques : filtre Nom, sans tenir compte de la casse
        w.command(QStringLiteral("select.findLayers"))->trigger();
        QCOMPARE(panel->filter(), LayersPanel::Filter::Name);
        panel->nameFilter()->setText(QStringLiteral("CIEL"));
        QCOMPARE(panel->rowCount(), 2);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) panel->grab().save(out + QStringLiteral("/filtre-calques.png"));
        // Sélection › Tous les calques ne prend que les calques que le panneau liste (PhotoCraft #27747)
        w.command(QStringLiteral("select.allLayers"))->trigger();
        QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{1, 3}));
        // L'interrupteur coupe le filtrage
        panel->findChild<QToolButton*>(QStringLiteral("layerFilterSwitch"))->click();
        QCOMPARE(panel->rowCount(), all);
        w.command(QStringLiteral("select.allLayers"))->trigger();
        QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{0, 1, 2, 3}));
        panel->setFilterOn(true);
        QCOMPARE(panel->rowCount(), 2);
        // Mode : Produit
        panel->setFilter(LayersPanel::Filter::Mode);
        QComboBox* mode = panel->filterValue(LayersPanel::Filter::Mode);
        mode->setCurrentIndex(mode->findData(int(img::BlendMode::Multiply)));
        QCOMPARE(panel->rowCount(), 1);
        // Couleur : orange
        panel->setFilter(LayersPanel::Filter::Color);
        panel->filterValue(LayersPanel::Filter::Color)->setCurrentIndex(2);
        QCOMPARE(panel->rowCount(), 1);
        // Attribut : verrouillé (aucun, le document est transparent), vide (tous)
        panel->setFilter(LayersPanel::Filter::Attribute);
        panel->filterValue(LayersPanel::Filter::Attribute)->setCurrentIndex(1);
        QCOMPARE(panel->rowCount(), 0);
        panel->filterValue(LayersPanel::Filter::Attribute)->setCurrentIndex(2);
        QCOMPARE(panel->rowCount(), all);
        // Type : calques de pixels (tous ici) ; texte : aucun ; sans bouton coché, pas de filtrage
        panel->setFilter(LayersPanel::Filter::Kind);
        QCOMPARE(panel->rowCount(), all);
        panel->kindButton(2)->setChecked(true);
        QCOMPARE(panel->rowCount(), 0);
        panel->kindButton(0)->setChecked(true);
        QCOMPARE(panel->rowCount(), all);
        panel->kindButton(0)->setChecked(false);
        panel->kindButton(2)->setChecked(false);
        // Le filtre montre les calques choisis à l'activation, même si la sélection change ensuite.
        s->setLayerSelection({1, 2}, 1);
        QApplication::processEvents();
        w.command(QStringLiteral("select.isolateLayers"))->trigger();
        QVERIFY(panel->isolating());
        QVERIFY(w.command(QStringLiteral("select.isolateLayers"))->isChecked());
        QCOMPARE(panel->rowCount(), 2);
        s->setActiveLayer(3);
        QApplication::processEvents();
        QCOMPARE(panel->rowCount(), 2);
        w.newDocument(10, 10, true);
        QVERIFY(!panel->isolating());
        w.documentArea()->tabs()->setCurrentIndex(0);
        QCOMPARE(panel->rowCount(), 2);
        QVERIFY(panel->isolating());
        w.command(QStringLiteral("select.isolateLayers"))->trigger();
        QVERIFY(!panel->isolating());
        QCOMPARE(panel->filter(), LayersPanel::Filter::Selected);
        QCOMPARE(panel->rowCount(), all);
        auto* toggle = panel->findChild<QToolButton*>(QStringLiteral("layerFilterSwitch"));
        QVERIFY(!toggle->isChecked());
        toggle->click();
        QVERIFY(w.command(QStringLiteral("select.isolateLayers"))->isChecked());
        QCOMPARE(panel->rowCount(), 1);
        QCOMPARE(panel->findChild<QListWidget*>()->item(0)->text(), QStringLiteral("ciel gris"));
        s->deselectLayers();
        toggle->click();
        toggle->click();
        QCOMPARE(panel->rowCount(), 0);
        QVERIFY(panel->isolating());
        toggle->click();
        QVERIFY(!w.command(QStringLiteral("select.isolateLayers"))->isChecked());
        // Douze pastilles rondes, les mêmes couleurs dans le menu et le filtre.
        QMenu colors;
        panel->addColorItems(&colors);
        QCOMPARE(colors.actions().size(), 12);
        for (auto* a : colors.actions()) {
            const QImage swatch = a->icon().pixmap(12, 12).toImage();
            QVERIFY(!swatch.isNull());
            QCOMPARE(swatch.pixelColor(0, 0).alpha(), 0);
            QVERIFY(swatch.pixelColor(swatch.width() / 2, swatch.height() / 2).alpha() > 0);
        }
        s->setActiveLayer(3);
        colors.actions()[10]->trigger();
        panel->setFilter(LayersPanel::Filter::Color);
        panel->filterValue(LayersPanel::Filter::Color)->setCurrentIndex(10);
        panel->setFilterOn(true);
        QCOMPARE(panel->rowCount(), 1);
        QCOMPARE(panel->findChild<QListWidget*>()->item(0)->text(), QStringLiteral("ciel gris"));
    }

    // Filtre Sélectionné : un groupe choisi est listé avec tout son contenu, même fermé ; un calque choisi dans un groupe,
    // sans lui (PhotoCraft #27796)
    void layerFilterSelectedGroup()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(32, 32, false));
        Session* s = w.currentSession();
        const auto add = [&](const char* name) {
            s->addLayer();
            s->renameLayer(s->doc().active(), QString::fromUtf8(name));
        };
        const auto at = [&](const char* name) {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).name == name) return i;
            return -1;
        };
        add("Profond");
        s->groupSelected(QStringLiteral("Interne"), img::BlendMode::PassThrough, 100);
        s->setLayerSelection({at("Interne")}, at("Interne"));
        s->groupSelected(QStringLiteral("Externe"), img::BlendMode::PassThrough, 100);
        s->setGroupExpanded(at("Interne"), false); // fermé, le nouveau calque va au-dessus de lui
        s->setActiveLayer(at("Interne"));
        add("Dedans");
        s->setActiveLayer(at("Externe"));
        s->setGroupExpanded(at("Externe"), false);
        add("Libre");
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        const auto rows = [&] {
            QApplication::processEvents();
            QStringList names;
            for (int i = 0; i < list->count(); ++i) names << list->item(i)->text();
            return names.join(QLatin1Char(','));
        };
        const QString fond = QString::fromStdString(s->doc().layer(0).name);
        QTRY_COMPARE(rows(), QStringLiteral("Libre,Externe,") + fond);
        const auto isolate = [&](const char* name) {
            panel->setFilterOn(false);
            s->setActiveLayer(at(name));
            QApplication::processEvents();
            w.command(QStringLiteral("select.isolateLayers"))->trigger();
            return rows();
        };
        const QString inside = isolate("Externe");
        QStringList sorted = inside.split(QLatin1Char(','));
        QCOMPARE(sorted.first(), QStringLiteral("Externe"));
        sorted.sort();
        QCOMPARE(sorted.join(QLatin1Char(',')), QStringLiteral("Dedans,Externe,Interne,Profond"));
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{at("Externe")}); // le contenu listé n'est pas sélectionné
        s->setActiveLayer(at("Profond"));
        QCOMPARE(rows(), inside);
        QCOMPARE(isolate("Interne"), QStringLiteral("Interne,Profond"));
        QCOMPARE(isolate("Dedans"), QStringLiteral("Dedans"));
    }

    // Filtre Sélectionné : un calque créé pendant qu'il agit est listé et l'annulation retire sa ligne (PhotoCraft
    // #27799) ; annuler la suppression d'un calque listé ramène sa ligne, la rétablir la retire (#27800)
    void layerFilterSelectedFollows()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(100, 100, false));
        Session* s = w.currentSession();
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("Autre"));
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("Premier"));
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QTRY_COMPARE(panel->rowCount(), 3);
        const auto rows = [&] {
            QApplication::processEvents();
            QStringList names;
            for (int i = 0; i < list->count(); ++i) names << list->item(i)->text();
            return names.join(QLatin1Char(','));
        };
        const auto activeName = [&] { return QString::fromStdString(s->doc().layer(s->doc().active()).name); };
        s->setActiveLayer(2);
        QApplication::processEvents();
        w.command(QStringLiteral("select.isolateLayers"))->trigger();
        QVERIFY(panel->isolating());
        QCOMPARE(rows(), QStringLiteral("Premier"));
        // Un nouveau calque et une copie : listés au-dessus du calque d'origine et sélectionnés ; l'annulation retire la
        // ligne, le rétablissement la ramène
        s->addLayer();
        const QString made = activeName();
        QVERIFY(made != QStringLiteral("Premier"));
        QCOMPARE(rows(), made + QStringLiteral(",Premier"));
        s->undo();
        QCOMPARE(rows(), QStringLiteral("Premier"));
        s->redo();
        QCOMPARE(rows(), made + QStringLiteral(",Premier"));
        s->undo();
        QCOMPARE(rows(), QStringLiteral("Premier"));
        s->setActiveLayer(2);
        QVERIFY(s->duplicateLayer());
        QCOMPARE(activeName(), QStringLiteral("Premier copie"));
        QCOMPARE(rows(), QStringLiteral("Premier copie,Premier"));
        s->undo();
        QCOMPARE(rows(), QStringLiteral("Premier"));
        // Annuler la suppression d'un calque qui n'était pas listé ne l'ajoute pas
        s->setActiveLayer(1);
        s->removeLayer();
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(rows(), QStringLiteral("Premier"));
        s->undo();
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(rows(), QStringLiteral("Premier"));
        // Le calque listé supprimé quitte la liste ; annuler le liste et le sélectionne de nouveau, rétablir le retire,
        // même avec une autre étape entre-temps
        s->setActiveLayer(2);
        s->removeLayer();
        QCOMPARE(rows(), QString());
        QVERIFY(panel->isolating());
        s->undo();
        QCOMPARE(rows(), QStringLiteral("Premier"));
        QCOMPARE(activeName(), QStringLiteral("Premier"));
        s->redo();
        QCOMPARE(rows(), QString());
        s->addLayer(); // sans calque listé, un nouveau calque ne s'ajoute pas
        QCOMPARE(rows(), QString());
        s->undo();
        QCOMPARE(rows(), QString());
        s->undo();
        QCOMPARE(rows(), QStringLiteral("Premier"));
        // Couper le filtre oublie les calques partis
        s->removeLayer();
        QCOMPARE(rows(), QString());
        s->deselectLayers();
        panel->setFilterOn(false);
        panel->setFilterOn(true);
        s->undo();
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(rows(), QString());
        s->setUnsaved(false);
    }

    // Fenêtre › Disposition : 2, 3, 4 et 6 vues placent six documents comme PhotoCraft les a mesurés (#16884)
    void arrangeMeasured()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* area = w.findChild<DocumentArea*>();
        QTabWidget* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        std::vector<QWidget*> docs;
        for (int i = 0; i < 6; ++i) docs.push_back(w.newDocument(60, 40, true));
        const auto panes = [&] {
            // Les cadres dans l'ordre de lecture : de haut en bas, puis de gauche à droite
            QList<QTabWidget*> frames = w.findChildren<QTabWidget*>(QStringLiteral("documentFrame"));
            std::sort(frames.begin(), frames.end(), [&](QTabWidget* a, QTabWidget* b) {
                const QPoint pa = a->mapTo(&w, QPoint()), pb = b->mapTo(&w, QPoint());
                return std::pair(pa.y(), pa.x()) < std::pair(pb.y(), pb.x());
            });
            QList<QList<int>> out;
            for (QTabWidget* f : frames) {
                out << QList<int>();
                for (int t = 0; t < f->count(); ++t) out.last() << int(std::find(docs.begin(), docs.end(), f->widget(t)) - docs.begin()) + 1;
            }
            return out;
        };
        const auto strip = [&] { // ordre de la barre d'onglets
            QList<int> out;
            for (int i = 0; i < tabs->count(); ++i) out << int(std::find(docs.begin(), docs.end(), w.canvasAt(i)) - docs.begin()) + 1;
            return out;
        };
        const auto consolidate = [&] { // Tout regrouper dans des onglets, puis la barre remise dans l'ordre 1 à 6
            w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
            for (int i = 0; i < 6; ++i) tabs->tabBar()->moveTab(area->indexOf(docs[static_cast<size_t>(i)]), i);
            QCOMPARE(strip(), (QList<int>{1, 2, 3, 4, 5, 6}));
        };
        const std::pair<const char*, QList<QList<int>>> rows[] = {
            {"threeUpVertical", {{1, 2, 3, 4}, {6}, {5}}},
            {"threeUpStacked", {{1, 2, 3, 4}, {6}, {5}}},
            {"fourUp", {{1, 2, 3}, {5}, {6}, {4}}},
            {"sixUp", {{1}, {5}, {3}, {6}, {4}, {2}}},
            {"twoUpHorizontal", {{1, 2, 3, 4, 5}, {6}}},
            {"twoUpVertical", {{1, 2, 3, 4, 5}, {6}}},
        };
        for (const auto& [layout, expected] : rows) {
            consolidate();
            tabs->setCurrentIndex(0);
            QApplication::processEvents();
            w.command(QStringLiteral("window.arrange.") + QLatin1String(layout))->trigger();
            QApplication::processEvents();
            QCOMPARE(panes(), expected);
            QCOMPARE(w.currentCanvas(), docs[0]);
            QVERIFY(docs[0]->isVisible());
        }
        // Le document actif ailleurs dans la barre : il est sauté, son cadre garde l'ordre des onglets
        consolidate();
        tabs->setCurrentIndex(5);
        QApplication::processEvents();
        w.command(QStringLiteral("window.arrange.threeUpVertical"))->trigger();
        QApplication::processEvents();
        QCOMPARE(panes(), (QList<QList<int>>{{1, 2, 3, 6}, {5}, {4}}));
        QCOMPARE(w.currentCanvas(), docs[5]);
        // Mosaïque : la grille de 3 × 2 se remplit colonne par colonne, dans l'ordre des onglets (#16887)
        consolidate();
        tabs->setCurrentIndex(0);
        QApplication::processEvents();
        w.command(QStringLiteral("window.arrange.tile"))->trigger();
        QApplication::processEvents();
        QCOMPARE(panes(), (QList<QList<int>>{{1}, {3}, {5}, {2}, {4}, {6}}));

        // Depuis des documents déjà répartis (PhotoCraft #19780, cas mesurés)
        const auto act = [&](int n) {
            tabs->setCurrentIndex(n - 1);
            QApplication::processEvents();
        };
        const auto run = [&](const char* layout) {
            w.command(QStringLiteral("window.arrange.") + QLatin1String(layout))->trigger();
            QApplication::processEvents();
        };
        const auto shown = [&](int n) { // document affiché par le cadre n (ordre de lecture)
            QList<QTabWidget*> frames = w.findChildren<QTabWidget*>(QStringLiteral("documentFrame"));
            std::sort(frames.begin(), frames.end(), [&](QTabWidget* a, QTabWidget* b) {
                const QPoint pa = a->mapTo(&w, QPoint()), pb = b->mapTo(&w, QPoint());
                return std::pair(pa.y(), pa.x()) < std::pair(pb.y(), pb.x());
            });
            return int(std::find(docs.begin(), docs.end(), frames[n - 1]->currentWidget()) - docs.begin()) + 1;
        };
        const auto tiled = [&](int built, int then) {
            consolidate();
            act(built);
            run("tileAllVertically");
            QCOMPARE(panes(), (QList<QList<int>>{{1}, {2}, {3}, {4}, {5}, {6}}));
            act(then);
        };
        // Plus de cadres que la disposition n'en demande : le cadre actif en tête, le reste le rejoint
        const std::tuple<int, int, const char*, QList<QList<int>>> more[] = {
            {1, 1, "twoUpHorizontal", {{1, 3, 4, 5, 6}, {2}}},
            {1, 1, "fourUp", {{1, 5, 6}, {3}, {2}, {4}}},
            {4, 4, "twoUpHorizontal", {{4, 2, 3, 5, 6}, {1}}},
            {1, 4, "threeUpVertical", {{4, 3, 5, 6}, {1}, {2}}},
            {1, 4, "threeUpHorizontal", {{4, 3, 5, 6}, {1}, {2}}}, // PhotoCraft #28394
            {1, 4, "threeUpStacked", {{4, 3, 5, 6}, {1}, {2}}},
        };
        for (const auto& [built, then, layout, expected] : more) {
            tiled(built, then);
            run(layout);
            QCOMPARE(panes(), expected);
            QCOMPARE(w.currentCanvas(), docs[static_cast<size_t>(then - 1)]);
            QVERIFY(docs[static_cast<size_t>(then - 1)]->isVisible());
        }
        // Cas 5 et 6 : la grille de 4 vues se lit colonne par colonne
        tiled(1, 1);
        run("fourUp");
        run("threeUpVertical");
        QCOMPARE(panes(), (QList<QList<int>>{{1, 5, 6, 4}, {2}, {3}}));
        tiled(1, 1);
        run("fourUp");
        act(4);
        run("twoUpVertical");
        QCOMPARE(panes(), (QList<QList<int>>{{4, 2, 3}, {1, 5, 6}}));
        QCOMPARE(shown(1), 4);
        QCOMPARE(shown(2), 1);
        // Cas 8 : autant de cadres que la disposition en demande, rien ne bouge
        run("twoUpHorizontal");
        QCOMPARE(panes(), (QList<QList<int>>{{4, 2, 3}, {1, 5, 6}}));
        // Tout regrouper dans des onglets : le cadre du document actif d'abord, puis les autres ; la barre prend cet ordre
        act(1);
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        QCOMPARE(strip(), (QList<int>{1, 5, 6, 4, 2, 3}));
        QCOMPARE(w.currentCanvas(), docs[0]);
        // Cas 7, 9 et 12 : moins de cadres, chacun garde sa place
        consolidate();
        act(1);
        run("twoUpVertical");
        act(6);
        run("threeUpVertical");
        QCOMPARE(panes(), (QList<QList<int>>{{1, 2, 3, 4}, {6}, {5}}));
        act(5);
        run("twoUpVertical");
        QCOMPARE(panes(), (QList<QList<int>>{{5, 6}, {1, 2, 3, 4}}));
        QCOMPARE(shown(2), 1);
        run("sixUp");
        QCOMPARE(panes(), (QList<QList<int>>{{5}, {4}, {2}, {1}, {3}, {6}}));
        // Cas 13, 14 et 16 : l'onglet vient du dernier cadre qui en a plus d'un, le document actif sauté
        tiled(1, 1);
        run("fourUp");
        act(2);
        run("threeUpVertical");
        QCOMPARE(panes(), (QList<QList<int>>{{2, 4}, {1, 5, 6}, {3}}));
        act(3);
        run("twoUpVertical");
        QCOMPARE(panes(), (QList<QList<int>>{{3, 1, 5, 6}, {2, 4}}));
        act(4);
        run("threeUpVertical");
        QCOMPARE(panes(), (QList<QList<int>>{{3, 1, 5, 6}, {4}, {2}}));
        // 3 vues horizontales garde les cadres comme 3 vues verticales (PhotoCraft #28394)
        tiled(1, 1);
        run("twoUpHorizontal");
        run("threeUpHorizontal");
        QCOMPARE(panes(), (QList<QList<int>>{{1, 3, 4, 5}, {2}, {6}}));
        consolidate();
        act(1);
        run("twoUpVertical");
        run("threeUpHorizontal");
        QCOMPARE(panes(), (QList<QList<int>>{{1, 2, 3, 4}, {6}, {5}}));
        // Tout regrouper du menu d'un onglet : l'onglet de devant le reste, les fenêtres flottantes se rangent à la suite, de
        // l'arrière vers l'avant (PhotoCraft #27781)
        const auto gather = [&] {
            const auto items = w.tabContextItems();
            const auto it = std::ranges::find(items, QStringLiteral("window.arrange.consolidateAllToTabs"), &MainWindow::ContextItem::id);
            QVERIFY(it != items.end() && it->enabled && it->run);
            it->run();
            QApplication::processEvents();
        };
        for (const auto& [last, expected] : {std::pair{3, QList<int>{1, 2, 5, 6, 4, 3}}, {4, QList<int>{1, 2, 5, 6, 3, 4}}}) {
            consolidate();
            for (const int n : {3, 4}) {
                act(n);
                run("floatInWindow");
            }
            act(2);
            act(last); // le document actif est dans la fenêtre de devant
            QCOMPARE(area->frontTab(), docs[1]);
            gather();
            QCOMPARE(strip(), expected);
            QCOMPARE(w.currentCanvas(), docs[1]);
        }
        // Une fenêtre flottante est un cadre d'un onglet, après les cadres de la barre
        consolidate();
        act(1);
        run("floatInWindow");
        run("threeUpVertical");
        QCOMPARE(panes(), (QList<QList<int>>{{2, 3, 4, 5}, {1}, {6}}));
        QVERIFY(!area->isFloating(docs[0]));
        QCOMPARE(w.currentCanvas(), docs[0]);
    }

    // Onglets de document glissés à la souris, et fenêtre flottante ancrée par sa barre de titre (PhotoCraft #16415)
    void dragDocumentTabs()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        DocumentArea* area = w.documentArea();
        auto* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        for (int i = 0; i < 3; ++i) QVERIFY(w.newDocument(100 + 10 * i, 80, true));
        CanvasWidget *a = w.canvasAt(0), *b = w.canvasAt(1), *c = w.canvasAt(2);
        const auto send = [](QWidget* to, QEvent::Type type, QPoint global) {
            QMouseEvent e(type, to->mapFromGlobal(global), global, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(to, &e);
        };
        const auto hold = [&](QWidget* on, QPoint from, QPoint to) {
            send(on, QEvent::MouseButtonPress, from);
            for (int i = 1; i <= 10; ++i) send(on, QEvent::MouseMove, from + (to - from) * i / 10);
        };
        const auto drag = [&](QWidget* on, QPoint from, QPoint to) {
            hold(on, from, to);
            send(on, QEvent::MouseButtonRelease, to);
            QCoreApplication::processEvents();
        };
        const auto tabCenter = [](QTabWidget* t, QWidget* view) { return t->tabBar()->mapToGlobal(t->tabBar()->tabRect(t->indexOf(view)).center()); };
        const auto paneOf = [&](QWidget* view) -> QTabWidget* {
            for (QTabWidget* f : area->findChildren<QTabWidget*>(QStringLiteral("documentFrame")))
                if (f->indexOf(view) >= 0) return f;
            return nullptr;
        };
        const auto inMain = [&](int i) { return tabs->tabBar()->mapToGlobal(tabs->tabBar()->tabRect(i).center()); };
        const QPoint middle = area->mapToGlobal(QPoint(400, 300));

        // Échap : l'onglet reste où il était
        hold(tabs->tabBar(), inMain(1), middle);
        auto* ghost = w.findChild<QLabel*>(QStringLiteral("documentTabGhost"));
        QVERIFY(ghost && ghost->isVisible());
        QTest::keyClick(tabs->tabBar(), Qt::Key_Escape);
        QVERIFY(!ghost->isVisible());
        send(tabs->tabBar(), QEvent::MouseButtonRelease, middle);
        QVERIFY(!area->isFloating(b));

        // Lâché hors des barres : une fenêtre flottante sous le pointeur, active
        drag(tabs->tabBar(), inMain(1), middle);
        QVERIFY(area->isFloating(b));
        QVERIFY(!ghost->isVisible());
        QCOMPARE(w.currentCanvas(), b);
        // Dessous, les onglets montrent un document ancré ; un clic dedans le rend actif, un clic dans la fenêtre l'y laisse
        QVERIFY(a->isVisible() != c->isVisible());
        CanvasWidget* under = a->isVisible() ? a : c;
        QTest::mouseClick(under, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QCOMPARE(w.currentCanvas(), under);
        QTest::mouseClick(b, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QCOMPARE(w.currentCanvas(), b);
        QVERIFY(under->isVisible() && b->isVisible());
        QWidget* frame = area->floatingFrame(b);
        QVERIFY(frame && area->placeOf(frame).contains(area->mapFromGlobal(middle)));
        QVERIFY(w.command(QStringLiteral("window.arrange.floatInWindow"))->isEnabled()); // d'autres documents sont ancrés

        // Un clic sur la barre de titre n'ancre rien, même posée sur la barre d'onglets
        const QPoint grip(30, 8);
        const auto title = [&](QWidget* view) { return area->floatingFrame(view)->childAt(grip); };
        const auto gripAt = [&](QWidget* view) { return area->floatingFrame(view)->mapToGlobal(grip); };
        QVERIFY(title(b));
        frame->move(area->mapToGlobal(QPoint(300, 0)));
        drag(title(b), gripAt(b), gripAt(b));
        QVERIFY(area->isFloating(b));
        // Déplacée ailleurs, elle flotte toujours ; lâchée sur la barre d'onglets, elle s'y ancre à la fin (PhotoCraft #26018)
        drag(title(b), gripAt(b), area->mapToGlobal(QPoint(300, 300)));
        QVERIFY(area->isFloating(b));
        drag(title(b), gripAt(b), tabs->tabBar()->mapToGlobal(QPoint(3, 10)));
        QVERIFY(!area->isFloating(b));
        QCOMPARE(w.canvasAt(2), b);
        QCOMPARE(w.currentCanvas(), b);
        QVERIFY(b->isVisible());
        QVERIFY(w.command(QStringLiteral("window.arrange.floatInWindow"))->isEnabled());

        // Tous flottants, la barre d'onglets est vide : le haut de la zone la remplace
        w.command(QStringLiteral("window.arrange.floatAllInWindows"))->trigger();
        QVERIFY(area->isFloating(a) && area->isFloating(b) && area->isFloating(c));
        drag(title(c), gripAt(c), area->mapToGlobal(QPoint(500, 200)));
        QVERIFY(area->isFloating(c));
        drag(title(c), gripAt(c), area->mapToGlobal(QPoint(500, 8)));
        QVERIFY(!area->isFloating(c));
        QVERIFY(area->isFloating(a) && area->isFloating(b));

        // D'un cadre de la mosaïque à l'autre : le cadre vidé disparaît, les autres ne bougent pas
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        w.command(QStringLiteral("window.arrange.threeUpVertical"))->trigger();
        QCOMPARE(area->frameCount(), 3);
        QTabWidget *pa = paneOf(a), *pb = paneOf(b);
        QVERIFY(pa && pb && pa != pb);
        drag(pa->tabBar(), tabCenter(pa, a), tabCenter(pb, b));
        QCOMPARE(area->frameCount(), 2);
        QCOMPARE(paneOf(a), pb);
        QCOMPARE(pb->count(), 2);
        QCOMPARE(w.currentCanvas(), a);
        QVERIFY(a->isVisible() && c->isVisible() && !b->isVisible());
        QVERIFY(!w.command(QStringLiteral("window.arrange.threeUpVertical"))->isChecked());
        // Rendu flottant, puis ancré dans l'autre cadre
        drag(pb->tabBar(), tabCenter(pb, a), middle);
        QVERIFY(area->isFloating(a));
        QCOMPARE(area->frameCount(), 2);
        QTabWidget* pc = paneOf(c);
        drag(title(a), gripAt(a), tabCenter(pc, c));
        QVERIFY(!area->isFloating(a));
        QCOMPARE(paneOf(a), pc);
        // Le dernier document d'un cadre le quitte : il ne reste que des onglets
        drag(pb->tabBar(), tabCenter(pb, b), tabCenter(pc, c));
        QCOMPARE(area->frameCount(), 0);
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(w.currentCanvas(), b);
        QVERIFY(b->isVisible());
        QVERIFY(w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->isEnabled());
    }

    // Un cadre vidé laisse sa place aux autres, qui gardent leurs documents ; un onglet remontré revient dans les limites du
    // défilement ; Zoom toutes fenêtres ne change la taille d'aucune fenêtre (PhotoCraft #28409, #28418, #28289, #27192)
    void arrangedPanesStay()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        DocumentArea* area = w.documentArea();
        QList<CanvasWidget*> v;
        for (int i = 0; i < 6; ++i) v << w.newDocument(300, 200, true);
        const auto paneOf = [&](QWidget* c) -> QTabWidget* {
            for (QTabWidget* f : area->findChildren<QTabWidget*>(QStringLiteral("documentFrame")))
                if (f->indexOf(c) >= 0) return f;
            return nullptr;
        };
        const auto run = [&](const char* id) { w.command(QStringLiteral("window.arrange.") + QLatin1String(id))->trigger(); };
        run("fourUp"); // le cadre du document actif a les documents en trop
        QCOMPARE(area->frameCount(), 4);
        CanvasWidget* active = w.currentCanvas();
        QHash<QWidget*, QTabWidget*> before;
        for (CanvasWidget* c : v) before[c] = paneOf(c);
        QVERIFY(before[active]->count() == 3);
        run("floatInWindow");
        QVERIFY(area->isFloating(active) && w.currentCanvas() == active);
        QCOMPARE(area->frameCount(), 4);
        for (CanvasWidget* c : v)
            if (c != active) QCOMPARE(paneOf(c), before[c]);
        // Le seul document d'un cadre se ferme : les trois autres cadres restent
        CanvasWidget* lone = nullptr;
        for (CanvasWidget* c : v)
            if (c != active && before[c]->count() == 1) lone = c;
        QVERIFY(lone);
        const int height = before[active]->height();
        area->removeDocument(area->indexOf(lone));
        v.removeOne(lone);
        QCOMPARE(area->frameCount(), 3);
        for (CanvasWidget* c : v)
            if (c != active) QCOMPARE(paneOf(c), before[c]);
        QVERIFY(before[active]->height() >= height);
        run("consolidateAllToTabs");
        QTabWidget* tabs = area->tabs();
        CanvasWidget *a = w.canvasAt(0), *b = w.canvasAt(1);
        tabs->setCurrentIndex(0);
        a->zoomTo(1, QPointF(a->rect().center()));
        a->panBy({5000, 5000});
        const double angle = a->viewAngle();
        tabs->setCurrentIndex(1);
        tabs->setCurrentIndex(0);
        QVERIFY(QRectF(a->rect()).adjusted(-1, -1, 1, 1).contains(QRectF(a->fromDoc({0, 0}), a->fromDoc({300, 200}))));
        QVERIFY(a->zoom() == 1 && a->viewAngle() == angle);
        // Outil Zoom, Zoom toutes fenêtres et Redimensionner les fenêtres
        tabs->setCurrentIndex(1);
        run("floatInWindow");
        const QSize size = area->floatingFrame(b)->size();
        w.tools().zoomResizeWindows = true;
        w.tools().zoomAllWindows = true;
        b->zoomTo(0.5, QPointF(b->rect().center()));
        const double was = a->zoom();
        emit b->zoomScaled(0.5);
        QCOMPARE(area->floatingFrame(b)->size(), size);
        QCOMPARE(a->zoom(), was / 2);
        w.tools().zoomAllWindows = false;
        emit b->zoomToolUsed();
        QVERIFY(area->floatingFrame(b)->size() != size);
        w.tools().zoomResizeWindows = false;
    }

    // Fermer un onglet modifié qui n'est pas l'actif : il se montre avant la question, sauf si le document actif a une
    // modification inachevée (PhotoCraft #27772) ; l'infobulle d'un onglet est son titre entier (#27795) ; « Tout regrouper
    // dans des onglets » n'a rien à faire dans une seule barre (#27789)
    void closeInactiveTab()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        CanvasWidget *a = w.newDocument(100, 80, true), *b = w.newDocument(120, 80, true), *c = w.newDocument(140, 80, true);
        for (CanvasWidget* v : {a, b, c}) {
            v->session()->addLayer();
            QVERIFY(v->session()->isModified());
        }
        CanvasWidget* asked = nullptr;
        const auto close = [&](CanvasWidget* view) {
            asked = nullptr;
            QTimer::singleShot(0, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                asked = w.currentCanvas();
                box->button(QMessageBox::Cancel)->click();
            });
            emit w.documentArea()->closeRequested(w.documentArea()->indexOf(view));
        };
        close(a);
        QCOMPARE(asked, a);
        QCOMPARE(w.currentCanvas(), a);
        a->session()->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir"));
        QVERIFY(a->beginTransform());
        close(b);
        QCOMPARE(asked, a);
        QVERIFY(a->isTransforming() && w.currentCanvas() == a);
        a->cancelTransform();
        QTabWidget* tabs = w.documentArea()->tabs();
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(tabs->tabToolTip(i), tabs->tabText(i));
            QVERIFY(tabs->tabText(i).contains(w.canvasAt(i)->session()->title()));
        }
        const auto gather = [&] {
            for (const auto& item : w.tabContextItems())
                if (item.id == QLatin1String("window.arrange.consolidateAllToTabs")) return item.enabled;
            return false;
        };
        QVERIFY(!gather());
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        QVERIFY(gather());
        // Un document flottant ou d'une mosaïque se voit déjà : la question ne change pas le document actif
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        w.command(QStringLiteral("window.arrange.threeUpVertical"))->trigger();
        QVERIFY(gather());
        CanvasWidget* active = w.currentCanvas();
        close(active == b ? c : b);
        QCOMPARE(asked, active);
    }

    // « Activer l'ancrage des fenêtres de document flottantes », et Ctrl pendant le glisser, qui l'inverse (PhotoCraft #26018)
    void dockFloatingPreference()
    {
        Preferences().save();
        const auto clean = qScopeGuard([] { Preferences().save(); });
        for (const bool docks : {true, false}) {
            Preferences p;
            p.dockFloatingWindows = docks;
            p.save();
            MainWindow w;
            w.resize(1400, 900);
            w.show();
            DocumentArea* area = w.documentArea();
            CanvasWidget *a = w.newDocument(100, 80, true), *b = w.newDocument(120, 80, true);
            w.newDocument(140, 80, true);
            for (const Qt::KeyboardModifiers mods : {Qt::KeyboardModifiers(Qt::NoModifier), Qt::KeyboardModifiers(Qt::ControlModifier)}) {
                area->tabs()->setCurrentIndex(area->indexOf(a));
                w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
                QVERIFY(area->isFloating(a));
                area->floatingFrame(a)->move(area->mapToGlobal(QPoint(300, 200)));
                const QPoint grip(30, 8), from = area->floatingFrame(a)->mapToGlobal(grip), to = area->tabs()->tabBar()->mapToGlobal(QPoint(3, 10));
                QWidget* title = area->floatingFrame(a)->childAt(grip);
                const auto send = [&](QEvent::Type type, QPoint at) {
                    QMouseEvent e(type, title->mapFromGlobal(at), at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                                  type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
                    QCoreApplication::sendEvent(title, &e);
                };
                send(QEvent::MouseButtonPress, from);
                send(QEvent::MouseMove, (from + to) / 2);
                send(QEvent::MouseMove, to);
                send(QEvent::MouseButtonRelease, to);
                QCoreApplication::processEvents();
                const bool docked = docks != bool(mods);
                QCOMPARE(!area->isFloating(a), docked);
                if (docked) QCOMPARE(area->indexOf(a), 2); // à la fin, même lâchée au début
                w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
                area->tabs()->tabBar()->moveTab(area->indexOf(a), 0);
                QCOMPARE(area->indexOf(b), 1);
            }
        }
    }

    // Chaque cadre d'une mosaïque a sa barre d'état, et la fenêtre n'en a plus dessous ; celle du document actif porte les
    // messages (PhotoCraft #28304)
    void statusBarPerPane()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        DocumentArea* area = w.documentArea();
        CanvasWidget *a = w.newDocument(300, 200, true), *b = w.newDocument(400, 200, true);
        QWidget* single = w.statusBar()->parentWidget();
        w.command(QStringLiteral("window.arrange.twoUpVertical"))->trigger();
        const auto cellOf = [&](QWidget* view) -> QWidget* {
            for (QTabWidget* f : area->findChildren<QTabWidget*>(QStringLiteral("documentFrame")))
                if (f->indexOf(view) >= 0) return f->parentWidget();
            return nullptr;
        };
        for (CanvasWidget* active : {a, b}) {
            area->tabs()->setCurrentIndex(area->indexOf(active));
            CanvasWidget* other = active == a ? b : a;
            QVERIFY(cellOf(active)->isAncestorOf(w.statusBar()) && w.statusBar()->isVisible());
            auto* bar = cellOf(other)->findChild<QStatusBar*>(QStringLiteral("paneStatus"));
            QVERIFY(bar && bar->isVisible());
            other->zoomTo(0.5, QPointF(other->rect().center()));
            active->zoomTo(0.25, QPointF(active->rect().center()));
            auto* zoom = bar->findChild<QLineEdit*>(QStringLiteral("paneZoom"));
            QVERIFY(zoom->text().startsWith(QStringLiteral("50")));
            zoom->setText(QStringLiteral("200"));
            emit zoom->editingFinished();
            QCOMPARE(other->zoom(), 2.0);
            QCOMPARE(active->zoom(), 0.25);
            QVERIFY(bar->findChild<QLabel*>(QStringLiteral("paneInfo"))->text().startsWith(QStringLiteral("Doc : ")));
        }
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.grab().save(out + QStringLiteral("/barres-etat.png"));
        // Le document actif flotte : la barre du premier cadre. Un cadre disparaît : une seule barre, sous la fenêtre
        w.newDocument(100, 100, true);
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        QCOMPARE(area->frameCount(), 2);
        QVERIFY(area->isAncestorOf(w.statusBar()) && w.statusBar()->isVisible());
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(w.statusBar()->parentWidget(), single);
        QVERIFY(w.statusBar()->isVisible());
        w.command(QStringLiteral("window.arrange.twoUpVertical"))->trigger();
        while (area->count() > 1) area->removeDocument(0);
        QCOMPARE(area->frameCount(), 0);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(w.statusBar()->parentWidget(), single);
    }

    // Zoom toutes fenêtres (PhotoCraft #27191, #28537, #28538) : le même facteur, la même part ; la Main avec Ctrl ou Alt
    // (#28536) ; le clic qui active une fenêtre flottante ne la zoome pas (#27193)
    void zoomAllWindows()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget *hidden = w.newDocument(600, 400, true), *other = w.newDocument(300, 200, true), *canvas = w.newDocument(600, 300, true);
        DocumentArea* area = w.documentArea();
        for (CanvasWidget* v : {hidden, other, canvas}) {
            area->tabs()->setCurrentIndex(area->indexOf(v));
            QTRY_VERIFY(!v->awaitsFit());
        }
        w.setTool(Tool::Zoom);
        const auto set = [&](double z, double o) {
            canvas->zoomTo(z, QPointF(canvas->rect().center()));
            other->zoomTo(o, QPointF(other->rect().center()));
            hidden->zoomTo(1, QPointF(hidden->rect().center()));
        };
        const auto drag = [&](Qt::KeyboardModifiers mods, QPoint by) {
            const QPoint from = canvas->rect().center();
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            for (int i = 1; i <= 4 && !by.isNull(); ++i) {
                const QPoint at = from + by * i / 4;
                QMouseEvent e(QEvent::MouseMove, QPointF(at), QPointF(canvas->mapToGlobal(at)), Qt::NoButton, Qt::LeftButton, mods);
                QCoreApplication::sendEvent(canvas, &e);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, from + by);
        };
        const auto near = [](double x, double y) { return std::abs(x / y - 1) < 1e-3; };
        w.tools().zoomAllWindows = true;
        set(1, 0.3);
        drag({}, {});
        QCOMPARE(canvas->zoom(), 2.0);
        QVERIFY(near(other->zoom(), 0.6) && near(hidden->zoom(), 2));
        // Zoom dynamique : en direct, depuis les zooms d'avant ; une vue bornée revient à sa place
        set(1, 0.3);
        drag({}, {150, 0});
        QVERIFY(canvas->zoom() > 1.5 && near(other->zoom(), 0.3 * canvas->zoom()));
        // Le rectangle remplit chaque vue de la même part de son document
        w.tools().zoomScrubby = false;
        set(1, 1);
        drag({}, {120, 60});
        QVERIFY(near(canvas->zoom(), std::max(canvas->width() / 120.0, canvas->height() / 60.0)));
        QVERIFY(near(other->zoom(), std::max(other->width() / 60.0, other->height() / 40.0)));
        const QPointF seen = canvas->toDoc(QRectF(canvas->rect()).center()), there = other->toDoc(QRectF(other->rect()).center());
        QVERIFY(std::abs(seen.x() / 600 - there.x() / 300) < 0.01 && std::abs(seen.y() / 300 - there.y() / 200) < 0.01);
        // Sans l'option : l'outil Zoom avec Maj ne zoome que sa vue
        w.tools().zoomAllWindows = false;
        set(1, 1);
        drag(Qt::ShiftModifier, {});
        QVERIFY(canvas->zoom() > 1 && other->zoom() == 1);
        // La Main : Ctrl trace le rectangle, Alt dézoome d'un palier au relâchement ; Maj entraîne les autres vues
        w.setTool(Tool::Hand);
        set(1, 1);
        drag(Qt::ControlModifier, {120, 60});
        QVERIFY(near(canvas->zoom(), std::min(canvas->width() / 120.0, canvas->height() / 60.0)) && other->zoom() == 1);
        set(1, 1);
        drag(Qt::AltModifier, {120, 60});
        QCOMPARE(canvas->zoom(), 2.0 / 3);
        QCOMPARE(other->zoom(), 1.0);
        set(1, 0.9);
        drag(Qt::AltModifier | Qt::ShiftModifier, {});
        QVERIFY(near(canvas->zoom(), 2.0 / 3) && near(other->zoom(), 0.6));
        w.tools().zoomScrubby = true;
        set(1, 0.3);
        drag(Qt::ControlModifier | Qt::ShiftModifier, {150, 0});
        QVERIFY(canvas->zoom() > 1.5 && near(other->zoom(), 0.3 * canvas->zoom()));
        // Fenêtre flottante : le premier clic l'active, le second la zoome
        w.setTool(Tool::Zoom);
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        area->tabs()->setCurrentIndex(area->indexOf(other));
        canvas->zoomTo(1, QPointF(canvas->rect().center()));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QCOMPARE(w.currentCanvas(), canvas);
        QCOMPARE(canvas->zoom(), 1.0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QCOMPARE(canvas->zoom(), 2.0);
        w.tools() = ToolState();
    }

    void arrangeDocuments()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        DocumentArea* area = w.documentArea();
        QTabWidget* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        // Fermer un document modifié : « Ne pas enregistrer »
        QTimer discard;
        QObject::connect(&discard, &QTimer::timeout, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->button(QMessageBox::Discard)->click();
        });
        discard.start(20);
        QVERIFY(w.newDocument(200, 100, true));
        // Un seul document : 2 vignettes demandent deux documents
        QVERIFY(!w.command(QStringLiteral("window.arrange.twoUpVertical"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("window.arrange.tile"))->isEnabled());
        QVERIFY(w.newDocument(120, 80, true));
        QVERIFY(w.newDocument(80, 60, true));
        CanvasWidget* third = w.currentCanvas();
        QVERIFY(w.command(QStringLiteral("window.arrange.threeUpStacked"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("window.arrange.fourUp"))->isEnabled());

        // 3 vignettes empilées : trois cadres, le document actif dans le premier, la commande cochée
        w.command(QStringLiteral("window.arrange.threeUpStacked"))->trigger();
        QCOMPARE(area->frameCount(), 3);
        QVERIFY(w.command(QStringLiteral("window.arrange.threeUpStacked"))->isChecked());
        QCOMPARE(w.currentCanvas(), third);
        QVERIFY(third->isVisible());
        QList<QTabWidget*> frames = area->findChildren<QTabWidget*>(QStringLiteral("documentFrame"));
        QCOMPARE(frames.size(), 3);
        for (QTabWidget* f : frames) QCOMPARE(f->count(), 1);
        for (int i = 0; i < 3; ++i) QVERIFY(w.canvasAt(i)->isVisible()); // les trois documents se voient en même temps
        // Le grand cadre à gauche : le document actif est plus haut que les deux autres
        QVERIFY(third->height() > w.canvasAt(0)->height() + 100);
        // Un clic dans une autre vue la rend active
        CanvasWidget* first = w.canvasAt(0);
        QTest::mouseClick(first, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QCOMPARE(w.currentCanvas(), first);
        // Un titre suit le document dans son cadre
        QTabWidget* frameOfFirst = nullptr;
        for (QTabWidget* f : frames)
            if (f->indexOf(first) >= 0) frameOfFirst = f;
        QVERIFY(frameOfFirst && frameOfFirst->tabText(0).startsWith(first->session()->title()));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.grab().save(out + QStringLiteral("/disposition-3.png"));

        // Un nouveau document rejoint le cadre du document actif ; Tout en mosaïque verticale : un cadre par document
        QVERIFY(w.newDocument(50, 50, true));
        QCOMPARE(frameOfFirst->count(), 2);
        w.command(QStringLiteral("window.arrange.tileAllVertically"))->trigger();
        QCOMPARE(area->frameCount(), 4);
        // Fermer un document : la mosaïque se refait sans cadre vide
        w.command(QStringLiteral("file.close"))->trigger();
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(area->frameCount(), 3);
        for (QTabWidget* f : area->findChildren<QTabWidget*>(QStringLiteral("documentFrame"))) QVERIFY(f->count() > 0);

        // Fenêtre flottante : le document quitte la mosaïque, reste actif, et son onglet disparaît
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        CanvasWidget* floating = w.currentCanvas();
        QVERIFY(area->isFloating(floating));
        QVERIFY(floating->isVisible());
        QCOMPARE(area->frameCount(), 2);
        // Il est seul dans sa fenêtre : la commande, encore active pour les documents ancrés, la laisse où elle est
        QVERIFY(w.command(QStringLiteral("window.arrange.floatInWindow"))->isEnabled());
        const QRect kept = area->floatingFrame(floating)->geometry();
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        QCOMPARE(area->floatingFrame(floating)->geometry(), kept);
        // Ctrl+Alt avec les touches du zoom : « Le zoom redimensionne les fenêtres » inversé pour ce zoom (PhotoCraft #18196)
        {
            auto* zin = w.findChild<QAction*>(QStringLiteral("zoomInInverted"));
            auto* zout = w.findChild<QAction*>(QStringLiteral("zoomOutInverted"));
            QVERIFY(zin && zout);
            QVERIFY(zin->shortcuts().contains(QKeySequence(QStringLiteral("Ctrl+Alt+="))) && zin->shortcuts().contains(QKeySequence(QStringLiteral("Ctrl+Alt++"))));
            QCOMPARE(zout->shortcuts(), QList<QKeySequence>{QKeySequence(QStringLiteral("Ctrl+Alt+-"))});
            QWidget* top = area->floatingFrame(floating);
            QVERIFY(top);
            const QSize before = top->size();
            const double zoom = floating->zoom();
            w.command(QStringLiteral("view.zoomOut"))->trigger(); // préférence désactivée : la fenêtre garde sa taille
            QVERIFY(floating->zoom() < zoom);
            QCOMPARE(top->size(), before);
            zout->trigger();
            QVERIFY(top->size() != before);
        }
        // Calques glissés depuis le panneau Calques sur la vue d'un autre document : ils y sont copiés
        {
            CanvasWidget* other = nullptr;
            for (CanvasWidget* c : w.findChildren<CanvasWidget*>())
                if (c->session() != floating->session()) other = c;
            QVERIFY(other);
            tabs->setCurrentIndex(area->indexOf(other));
            QCOMPARE(w.currentCanvas(), other);
            const int before = floating->session()->doc().layerCount();
            QMimeData data;
            data.setData(QLatin1String(LayersPanel::kLayersMime), {});
            const QPoint at = w.mapFromGlobal(floating->mapToGlobal(floating->rect().center()));
            QDragEnterEvent enter(at, Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &enter);
            QDragMoveEvent move(at, Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &move);
            QVERIFY(move.isAccepted() && move.dropAction() == Qt::CopyAction);
            QDropEvent drop(QPointF(at), Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &drop);
            QTRY_COMPARE(floating->session()->doc().layerCount(), before + 1);
            QCOMPARE(w.currentCanvas()->session(), floating->session());
        }
        // Ajuster et Remplir l'écran d'une fenêtre flottante : toute la zone des documents (PhotoCraft #21055)
        {
            QWidget* top = area->floatingFrame(floating);
            const img::Document& doc = floating->session()->doc();
            w.command(QStringLiteral("view.fitOnScreen"))->trigger();
            QVERIFY(QRect(QPoint(0, 0), area->size()).contains(area->placeOf(top)));
            const double fit = std::min((area->width() - 24.0) / doc.width(), (area->height() - 24.0) / doc.height());
            QVERIFY(std::abs(floating->zoom() / fit - 1) < 0.2);
            // La fenêtre enroule l'image au zoom trouvé, sans descendre sous sa taille minimale
            const double shown = doc.width() * floating->zoom();
            QVERIFY(floating->width() >= shown - 2);
            QVERIFY(floating->width() <= shown + 2 || top->width() <= std::max(200, top->minimumSizeHint().width()));
            emit w.findChild<OptionsBar*>()->fillScreenRequested();
            QCOMPARE(top->size(), area->size());
            QVERIFY(doc.width() * floating->zoom() >= floating->openArea().width() - 1 && doc.height() * floating->zoom() >= floating->openArea().height() - 1);
        }
        // Cascade ne touche que les fenêtres déjà flottantes ; toutes flottantes, elles sont en escalier
        w.command(QStringLiteral("window.arrange.cascade"))->trigger();
        QCOMPARE(area->frameCount(), 2);
        w.command(QStringLiteral("window.arrange.floatAllInWindows"))->trigger();
        QCOMPARE(area->frameCount(), 0);
        QList<QPoint> corners;
        for (int i = 0; i < tabs->count(); ++i) {
            QVERIFY(area->isFloating(w.canvasAt(i)));
            QVERIFY(!tabs->isTabVisible(i));
            corners << area->floatingFrame(w.canvasAt(i))->pos();
        }
        std::ranges::sort(corners, {}, &QPoint::y); // le document actif est le dernier
        QVERIFY(corners[0] != corners[1] && corners[1] != corners[2]);
        QVERIFY(corners[1].x() > corners[0].x() && corners[1].y() > corners[0].y());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.grab().save(out + QStringLiteral("/disposition-cascade.png"));
        // Le bouton de fermeture d'une fenêtre flottante ferme le document
        auto* close = area->floatingFrame(w.canvasAt(0))->findChild<QToolButton*>(QStringLiteral("floatingClose"));
        close->click();
        QCOMPARE(tabs->count(), 2);

        QVERIFY(w.currentSession()); // un document reste actif
        // Tout regrouper dans des onglets : tout revient en onglets visibles
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        for (int i = 0; i < tabs->count(); ++i) {
            QVERIFY(!area->isFloating(w.canvasAt(i)));
            QVERIFY(tabs->isTabVisible(i));
        }
        QCOMPARE(area->frameCount(), 0);
        QVERIFY(w.currentCanvas()->isVisible());
        // Mosaïque : une grille ; Toutes les fenêtres flottantes
        QVERIFY(w.newDocument(40, 40, true));
        QVERIFY(w.newDocument(40, 40, true));
        w.command(QStringLiteral("window.arrange.tile"))->trigger();
        QCOMPARE(area->frameCount(), 4);
        w.command(QStringLiteral("window.arrange.floatAllInWindows"))->trigger();
        for (int i = 0; i < tabs->count(); ++i) QVERIFY(area->isFloating(w.canvasAt(i)));
        // Fermer tous les documents : l'accueil revient
        while (tabs->count() > 0) w.command(QStringLiteral("file.close"))->trigger();
        QApplication::processEvents();
        QVERIFY(area->findChildren<QWidget*>(QStringLiteral("floatingDocument")).isEmpty() ||
                std::ranges::none_of(area->findChildren<QWidget*>(QStringLiteral("floatingDocument")), [](QWidget* f) { return f->isVisible(); }));
    }

    void wholeMenuOnce()
    {
        const QString key = QStringLiteral("menus/hidden");
        const auto old = QSettings().value(key);
        const auto restore = qScopeGuard([&] { if (old.isValid()) QSettings().setValue(key, old); else QSettings().remove(key); });
        const QStringList hidden{QStringLiteral("edit.fade"), QStringLiteral("edit.transform.skew"), QStringLiteral("file.new")};
        QSettings().setValue(key, hidden);
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.newDocument(120, 80, true));
        auto* bar = w.menuBar();
        const auto owner = [](QAction* a) -> ColorMenu* {
            for (auto* object : a->associatedObjects())
                if (auto* menu = qobject_cast<ColorMenu*>(object)) return menu;
            return nullptr;
        };
        auto* fade = w.command(hidden[0]);
        auto* skew = w.command(hidden[1]);
        auto* fileNew = w.command(hidden[2]);
        auto* edit = owner(fade);
        auto* transform = owner(skew);
        auto* file = owner(fileNew);
        QVERIFY(edit && transform && file);
        const auto title = bar->actionGeometry(edit->menuAction()).center();
        QVERIFY(fade->property(ColorMenu::kHidden).toBool() && skew->property(ColorMenu::kHidden).toBool() && fileNew->property(ColorMenu::kHidden).toBool());
        QVERIFY(fileNew->isEnabled()); // une commande masquée garde son raccourci
        QTest::mouseClick(bar, Qt::LeftButton, Qt::ControlModifier, title);
        QTRY_VERIFY(edit->isVisible());
        QVERIFY(fade->isVisible());
        emit file->aboutToShow();
        QVERIFY(!fileNew->isVisible());
        emit file->aboutToHide();
        QVERIFY(!edit->showAllAction() || !edit->showAllAction()->isVisible());
        emit transform->aboutToShow();
        QVERIFY(skew->isVisible());
        emit transform->aboutToHide();
        QTest::keyClick(edit, Qt::Key_Escape);
        QTRY_VERIFY(!edit->isVisible());
        emit transform->aboutToShow();
        QVERIFY(!skew->isVisible());
        emit transform->aboutToHide();
        QTest::mouseClick(bar, Qt::LeftButton, {}, title);
        QTRY_VERIFY(edit->isVisible());
        QVERIFY(!fade->isVisible());
        QVERIFY(edit->showAllAction() && edit->showAllAction()->isVisible());
        QCOMPARE(edit->actions().back(), edit->showAllAction());
        QVERIFY(edit->actions().at(edit->actions().size() - 2)->isSeparator());
        // Dans le menu défilant, descendre jusqu'à la dernière ligne pour pouvoir cliquer dessus.
        for (int i = 0; i < edit->actions().size() && edit->activeAction() != edit->showAllAction(); ++i)
            QTest::keyClick(edit, Qt::Key_Down);
        QCOMPARE(edit->activeAction(), edit->showAllAction());
        const QRect row = edit->actionGeometry(edit->showAllAction()).intersected(edit->rect());
        QVERIFY(!row.isEmpty());
        QTest::mouseClick(edit, Qt::LeftButton, {}, row.center());
        QTRY_VERIFY(edit->isVisible() && fade->isVisible());
        QVERIFY(!edit->showAllAction()->isVisible());
        edit->close();
        emit edit->aboutToShow();
        QVERIFY(!fade->isVisible());
        emit edit->aboutToHide();
        QCOMPARE(QSettings().value(key).toStringList(), hidden);
    }

    void shortcutMatches()
    {
        const auto set = kys::read(R"(<photoshop-keyboard-shortcuts filename="Retouche">
            <command name="Gausian Blur"><shortcut>Ctrl+F16</shortcut></command>
            <command name="Export"><shortcut>Ctrl+F19</shortcut></command>
            <command name="Courbes"><shortcut>Ctrl+F20</shortcut></command>
            <tool name="Laso Tool">L</tool></photoshop-keyboard-shortcuts>)");
        std::vector<ShortcutEntry> entries{
            {"filter.blur.gaussianBlur", "Filtre/Flou", "Flou gaussien…", "", ""},
            {"a", "Fichier", "Export", "", ""},
            {"b", "Calque", "Export", "", ""},
            {"image.curves", "Image", "Courbes", "Ctrl+M", "Ctrl+M"},
            {"tools.select.lasso", "Outils", "Lasso", "L", "L"}};
        entries.front().importNames << "Gaussian Blur…";
        entries.back().tool = int(Tool::Lasso);
        const auto initial = kys::plan(set, entries);
        QCOMPARE(initial.matched.size(), 1);
        QCOMPARE(initial.changes.size(), 1);
        const auto picks = kys::suggestions(set, entries, initial);
        QCOMPARE(picks.value(0), QStringList{"filter.blur.gaussianBlur"});
        QCOMPARE(picks.value(1), (QStringList{"a", "b"}));
        QVERIFY(!picks.contains(2));
        QCOMPARE(picks.value(3), QStringList{"tools.select.lasso"});
        // Même une correspondance unique attend un choix. Aucune touche d'outil sur une commande.
        const auto mapped = kys::plan(set, entries, {{0, entries.front().id}, {1, "b"}, {2, {}}, {3, "a"}});
        QCOMPARE(mapped.changes.size(), 2);
        QCOMPARE(mapped.changes.value("b"), QStringList{"Ctrl+F19"});
        QCOMPARE(mapped.changes.value(entries.front().id), QStringList{"Ctrl+F16"});
        QVERIFY(!mapped.matched.contains(3));
        auto many = set;
        many.rows.assign(201, set.rows.front());
        const auto limited = kys::suggestions(many, entries, kys::plan(many, entries));
        QCOMPARE(limited.size(), 200);
        QVERIFY(!limited.contains(200));
        // L'identifiant seul peut suffire à suggérer une correspondance.
        many.rows.resize(1);
        many.rows[0].name = "imagecurves";
        QCOMPARE(kys::suggestions(many, entries, {}).value(0), QStringList{"image.curves"});

        // La touche principale en fin de ligne évince F19 de la deuxième commande.
        // La première en hérite donc et la commande qui la possédait auparavant la libère.
        QByteArray crowded = "<photoshop-keyboard-shortcuts><command name='First'><shortcut>F19</shortcut></command><command name='Next'>";
        for (int i = 11; i <= 19; ++i) crowded += "<shortcut>F" + QByteArray::number(i) + "</shortcut>";
        crowded += "<shortcut>Ctrl+G</shortcut></command></photoshop-keyboard-shortcuts>";
        const auto effective = kys::plan(kys::read(crowded), {{"a", "A", "First", "", ""}, {"b", "B", "Next", "Ctrl+G", "Ctrl+G"}, {"c", "C", "Old", "F19", "F19"}});
        QCOMPARE(effective.changes.value("a"), QStringList{"F19"});
        QCOMPARE(effective.changes.value("b").size(), 9);
        QVERIFY(effective.changes.contains("c") && effective.changes.value("c").isEmpty());
        QCOMPARE(effective.notices.size(), size_t(1));

        const auto run = [&](bool apply) {
            QTimer::singleShot(0, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { apply ? dlg->accept() : dlg->reject(); });
                auto* tabs = dlg->findChild<QTabWidget*>();
                auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutImportRows"));
                auto* changes = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutImportChanges"));
                auto* selector = dlg->findChild<QComboBox*>(QStringLiteral("shortcutMatchTarget"));
                auto* filter = dlg->findChild<QLineEdit*>(QStringLiteral("shortcutMatchSearch"));
                auto* import = dlg->findChild<QPushButton*>(QStringLiteral("shortcutImportApply"));
                QVERIFY(tabs && tree && changes && selector && filter && import);
                tabs->setCurrentIndex(1);
                QCOMPARE(tree->topLevelItemCount(), 4);
                QCOMPARE(changes->topLevelItemCount(), 1);
                QCOMPARE(tree->currentItem(), tree->topLevelItem(0));
                QVERIFY(selector->isEditable());
                QCOMPARE(selector->itemData(1).toString(), entries.front().id);
                QVERIFY(selector->itemText(1).contains("Suggestion"));
                QCOMPARE(selector->findData(entries.back().id), -1);
                tree->topLevelItem(2)->setCheckState(0, Qt::Unchecked);
                QVERIFY(!import->isEnabled());
                const auto pick = [&](int index) {
                    selector->setCurrentIndex(index);
                    emit selector->activated(index);
                };
                pick(1);
                QVERIFY(import->isEnabled());
                QCOMPARE(changes->topLevelItemCount(), 1);
                QVERIFY(tree->topLevelItem(0)->text(2).contains(QStringLiteral("Flou gaussien")));
                filter->setText("f19");
                QCOMPARE(tree->currentItem(), tree->topLevelItem(1));
                QCOMPARE(selector->itemData(2).toString(), QStringLiteral("b"));
                pick(2);
                filter->clear();
                QCOMPARE(changes->topLevelItemCount(), 2);
                tree->topLevelItem(1)->setCheckState(0, Qt::Unchecked);
                QVERIFY(!selector->isEnabled());
                QCOMPARE(changes->topLevelItemCount(), 1);
                tree->topLevelItem(1)->setCheckState(0, Qt::Checked);
                QCOMPARE(selector->currentData().toString(), QStringLiteral("b"));
                QCOMPARE(changes->topLevelItemCount(), 2);
                if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty() && apply)
                    dlg->grab().save(shots + QStringLiteral("/correspondances-raccourcis.png"));
                tree->setCurrentItem(tree->topLevelItem(3));
                QCOMPARE(selector->findData("a"), -1);
                QCOMPARE(selector->itemData(1).toString(), entries.back().id);
            });
            QCOMPARE(kys::reviewShortcuts(nullptr, set, entries), apply);
        };
        run(false);
        QVERIFY(entries.front().keys.isEmpty() && entries[2].keys.isEmpty());
        run(true);
        QCOMPARE(entries.front().keys, QStringLiteral("Ctrl+F16"));
        QCOMPARE(entries[2].keys, QStringLiteral("Ctrl+F19"));
        QCOMPARE(entries[3].keys, QStringLiteral("Ctrl+M"));
    }

    void photoshopShortcutOffer()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto install = [&](const QString& subdir, const QByteArray& data, qint64 time) -> QString {
            const QString dir = root.filePath(subdir);
            if (!QDir().mkpath(dir)) return {};
            QFile file(QDir(dir).filePath(QStringLiteral("Keyboard Shortcuts.psp")));
            if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.flush()) return {};
            if (!file.setFileTime(QDateTime::fromSecsSinceEpoch(time), QFileDevice::FileModificationTime)) return {};
            return file.fileName();
        };
        const QByteArray data = R"(<photoshop-keyboard-shortcuts filename="Graphisme">
            <command name="Open..." craft-id="file.open"><shortcut>Cmd+F21</shortcut><shortcut>Cmd+O</shortcut></command>
            <command name="Duplicate..." craft-id="image.duplicate"><shortcut>Cmd+F22</shortcut></command>
        </photoshop-keyboard-shortcuts>)";
        const auto mac = kys::Layout::Mac;
        const auto windows = kys::Layout::Windows;
        QVERIFY(kys::liveSetIn(mac, {}).path.isEmpty());
        QVERIFY(kys::liveSetIn(windows, root.path()).path.isEmpty());
        const auto prefs = QStringLiteral("Library/Preferences/Adobe Photoshop ");
        QVERIFY(!install(prefs + "CC 2019 Settings", data, 1700000300).isEmpty());
        QVERIFY(!install(prefs + "2026 Beta Settings", data, 1700000100).isEmpty());
        const auto latest = install(prefs + "2026 Settings", data, 1700000200);
        QVERIFY(!latest.isEmpty());
        QVERIFY(!install(prefs + "2027 Settings", QByteArray::fromHex("fffe0062"), 1700000400).isEmpty());
        QVERIFY(!install(prefs + "2028 Settings", data + QByteArray(kys::maxBytes, ' '), 1700000400).isEmpty());
        const auto win = install("Adobe/Adobe Photoshop CS6/Adobe Photoshop CS6 Settings", data, 1700000100);
        QVERIFY(!win.isEmpty());
        QCOMPARE(kys::liveSetIn(windows, root.path()).path, win);
        const auto found = kys::liveSetIn(mac, root.path());
        QCOMPARE(found.path, latest);
        QCOMPARE(found.set.name, QStringLiteral("Graphisme"));

        const auto record = QStringLiteral("dialogs/photoshopShortcuts");
        const auto key = QStringLiteral("shortcuts/image.duplicate");
        const auto other = QStringLiteral("alternateShortcuts/file.open");
        QSettings settings;
        const auto reset = [&] {
            for (const auto& k : {record, key, other}) settings.remove(k);
        };
        const auto clean = qScopeGuard(reset);
        reset();
        int reads = 0;
        const auto find = [&] { ++reads; return found; };
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* open = w.command(QStringLiteral("file.open"));
        auto* duplicate = w.command(QStringLiteral("image.duplicate"));
        const auto before = open->shortcuts();
        const auto initial = duplicate->shortcuts();
        QTimer guard;
        guard.setInterval(10000);
        connect(&guard, &QTimer::timeout, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                dlg->reject();
                QFAIL("Unexpected keyboard shortcut prompt");
            }
        });
        guard.start();
        w.offerPhotoshopShortcuts([] { return kys::LiveSet{}; });
        QVERIFY(!settings.contains(record));
        w.offerPhotoshopShortcuts([&] { return kys::LiveSet{latest, kys::read("<photoshop-keyboard-shortcuts/>")}; });
        QVERIFY(settings.contains(record));
        QVERIFY(!settings.value(record).toMap().value("imported").toBool());
        reset();
        settings.setValue(other, QStringList{"F20"});
        {
            MainWindow customized;
            customized.offerPhotoshopShortcuts(find);
            QVERIFY(settings.contains(record));
            QVERIFY(!settings.value(record).toMap().value("imported").toBool());
            QVERIFY(customized.command("file.open")->shortcuts().contains(QKeySequence("F20")));
        }
        reset();
        enum Answer { Close, Escape, Decline, Import };
        const auto offer = [&](Answer answer) {
            bool shown = false;
            QTimer respond;
            respond.setSingleShot(true);
            connect(&respond, &QTimer::timeout, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                // Échap n'atteint son raccourci que dans une fenêtre active
                if (!dlg || !dlg->isActiveWindow()) {
                    respond.start(20);
                    return;
                }
                QVERIFY(dlg->objectName() == "shortcutOffer");
                if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty() && answer == Import)
                    dlg->grab().save(shots + QStringLiteral("/proposition-raccourcis.png"));
                shown = true;
                if (answer == Close) dlg->close();
                else if (answer == Escape) QTest::keyClick(dlg, Qt::Key_Escape);
                else {
                    auto* button = dlg->findChild<QPushButton*>(answer == Import ? "shortcutOfferImport" : "shortcutOfferSkip");
                    QVERIFY(button);
                    button->click();
                }
            });
            guard.start();
            respond.start(30);
            w.offerPhotoshopShortcuts(find);
            QVERIFY(shown);
        };
        offer(Close);
        QVERIFY(!settings.contains(record));
        offer(Escape);
        QVERIFY(settings.contains(record));
        QCOMPARE(open->shortcuts(), before);
        reset();
        offer(Decline);
        const auto declined = settings.value(record).toMap();
        QCOMPARE(declined.value("source").toString(), latest);
        QVERIFY(!declined.value("imported").toBool());
        QCOMPARE(duplicate->shortcuts(), initial);
        const int checked = reads;
        w.offerPhotoshopShortcuts(find);
        QCOMPARE(reads, checked);
        reset();
        offer(Import);
        QVERIFY(settings.value(record).toMap().value("imported").toBool());
        QCOMPARE(open->shortcuts(), (QList<QKeySequence>{QKeySequence("Ctrl+O"), QKeySequence("Ctrl+F21")}));
        QCOMPARE(duplicate->shortcut(), QKeySequence("Ctrl+F22"));
        MainWindow restarted;
        QCOMPARE(restarted.command("file.open")->shortcuts(), open->shortcuts());
        QCOMPARE(restarted.command("image.duplicate")->shortcuts(), duplicate->shortcuts());
        restarted.offerPhotoshopShortcuts(find);
        QCOMPARE(reads, checked + 1);
    }

    void shortcutEditHistory()
    {
        const auto incoming = kys::read(R"(<photoshop-keyboard-shortcuts>
            <command name="Destination"><shortcut>F3</shortcut></command>
            <command name="Autre"><shortcut>Ctrl+F10</shortcut></command>
        </photoshop-keyboard-shortcuts>)");
        std::vector<ShortcutEntry> entries{
            {"edit.copy", "Edition", "Source", "Ctrl+C", "Ctrl+C"},
            {"take", "Edition", "Destination", "F6", "F6"},
            {"other", "Edition", "Autre", "F7", "F7"}};
        entries.front().alternates = {"F3"};
        entries.front().color = 4;
        entries.back().hidden = true;
        int category = 0;
        bool checked = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QTimer::singleShot(5000, dlg, &QDialog::reject);
            QTimer::singleShot(0, dlg, [&, dlg] {
                auto* review = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(review && review != dlg);
                review->accept();
                QTimer::singleShot(0, dlg, [&, dlg] {
                    const auto close = qScopeGuard([dlg] { dlg->accept(); });
                    auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
                    auto* undo = dlg->findChild<QPushButton*>(QStringLiteral("shortcutUndo"));
                    auto* redo = dlg->findChild<QPushButton*>(QStringLiteral("shortcutRedo"));
                    auto* reset = dlg->findChild<QPushButton*>(QStringLiteral("shortcutResetAll"));
                    QVERIFY(tree && undo && redo && reset);
                    const auto row = [&](const char* name) {
                        return tree->findItems(QString::fromLatin1(name), Qt::MatchExactly | Qt::MatchRecursive).value(0);
                    };
                    auto* src = row("Source");
                    auto* dst = row("Destination");
                    auto* other = row("Autre");
                    QVERIFY(src && dst && other);
                    const auto native = [](const char* key) { return QKeySequence(QString::fromLatin1(key)).toString(QKeySequence::NativeText); };
                    QVERIFY(undo->isEnabled() && !redo->isEnabled());
                    QCOMPARE(src->toolTip(1), native("Ctrl+C"));
                    QCOMPARE(dst->text(1), native("F3"));
                    QCOMPARE(other->text(1), native("Ctrl+F10"));
                    undo->click();
                    QVERIFY(!undo->isEnabled() && redo->isEnabled());
                    QVERIFY(src->toolTip(1).contains(native("F3")));
                    QCOMPARE(dst->text(1), native("F6"));
                    QCOMPARE(other->text(1), native("F7"));
                    redo->click();
                    QCOMPARE(dst->text(1), native("F3"));
                    const auto resetAll = [&](QMessageBox::StandardButton answer) {
                        QTimer::singleShot(0, dlg, [answer] {
                            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                            QVERIFY(box);
                            box->button(answer)->click();
                        });
                        reset->click();
                    };
                    resetAll(QMessageBox::Cancel);
                    QCOMPARE(other->text(1), native("Ctrl+F10"));
                    resetAll(QMessageBox::Ok);
                    QCOMPARE(other->text(1), native("F7"));
                    QVERIFY(src->toolTip(1).contains(native("F3")));
                    undo->click();
                    QCOMPARE(dst->text(1), native("F3"));
                    QVERIFY(redo->isEnabled());
                    other->setText(1, native("F3"));
                    QVERIFY(redo->isEnabled()); // elle attend d'être acceptée (PhotoCraft #14310)
                    dlg->findChild<QPushButton*>(QStringLiteral("shortcutAccept"))->click();
                    QVERIFY(!redo->isEnabled());
                    QVERIFY(dst->text(1).isEmpty());
                    undo->click();
                    QCOMPARE(dst->text(1), native("F3"));
                    QCOMPARE(other->text(1), native("Ctrl+F10"));
                    undo->click();
                    QVERIFY(!undo->isEnabled());
                    checked = true;
                });
            });
        });
        const auto result = askShortcuts(nullptr, entries, 0, category, &incoming);
        QVERIFY(checked && result);
        for (size_t i = 0; i < entries.size(); ++i) QCOMPARE(result->at(i).bindings(), entries[i].bindings());
        QCOMPARE(result->front().color, 4);
        QVERIFY(result->back().hidden);
    }

    void alternateToolKeys()
    {
        std::map<Tool, QStringList> original;
        for (const auto& group : toolGroups())
            for (Tool t : group) original[t] = toolBindings(t);
        const auto preview = QStringLiteral("alternateShortcuts/tools.togglePreviewMode");
        QSettings settings;
        const auto saved = settings.value(preview);
        const auto restore = qScopeGuard([&] {
            setToolBindings(original);
            if (saved.isValid()) settings.setValue(preview, saved);
            else settings.remove(preview);
        });
        settings.remove(preview);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 80, true);
        const auto add = [&](const QString& name, Qt::Key key, Qt::KeyboardModifiers mods, const QString& expected) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
                auto* button = dlg->findChild<QPushButton*>(QStringLiteral("shortcutAdd"));
                auto* kind = dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"));
                QVERIFY(tree && button && kind);
                kind->setCurrentIndex(2);
                const auto rows = tree->findItems(name, Qt::MatchExactly);
                QCOMPARE(rows.size(), 1);
                auto* item = rows.front();
                tree->setCurrentItem(item, 1);
                tree->scrollToItem(item);
                QVERIFY(button->isEnabled());
                button->click();
                auto* editor = tree->findChild<QKeySequenceEdit*>(QStringLiteral("shortcutEditor"));
                QVERIFY(editor);
                editor->setFocus();
                QTRY_VERIFY_WITH_TIMEOUT(editor->hasFocus(), 800);
                QTest::keyClick(editor, key, mods);
                tree->setFocus();
                QTRY_COMPARE_WITH_TIMEOUT(item->toolTip(1), expected, 800);
                if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty() && name == toolName(Tool::PolygonLasso))
                    dlg->grab().save(shots + QStringLiteral("/raccourcis-outils.png"));
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        };
        add(toolName(Tool::Lasso), Qt::Key_B, Qt::ShiftModifier, QStringLiteral("L · B"));
        add(toolName(Tool::PolygonLasso), Qt::Key_B, {}, QStringLiteral("L · B"));
        add(QStringLiteral("Basculer le mode d'aperçu"), Qt::Key_F23, {}, QStringLiteral("N · F23"));
        QCOMPARE(toolBindings(Tool::Lasso), (QStringList{"L", "B"}));
        QCOMPARE(toolKey(Tool::PolygonLasso), 'L');
        QCOMPARE(toolKey(Tool::Brush), 'B'); // les pinceaux gardent leur lettre (PhotoCraft #21295)
        const auto stored = settings.value(QStringLiteral("toolbar/letters")).toMap();
        QCOMPARE(stored.value(QString::number(int(Tool::Lasso))).toStringList(), (QStringList{"L", "B"}));
        QCOMPARE(settings.value(preview).toStringList(), QStringList{"F23"});
        w.activateWindow();
        canvas->setFocus();
        QTRY_VERIFY(w.isActiveWindow());
        w.setTool(Tool::Lasso);
        w.setTool(Tool::Move);
        QTest::keyClick(canvas, Qt::Key_B); // le dernier de ses outils
        QCOMPARE(w.tools().tool, Tool::Lasso);
        QTest::keyClick(canvas, Qt::Key_B, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::PolygonLasso);
        QTest::keyClick(canvas, Qt::Key_L, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::MagneticLasso);

        MainWindow restored;
        restored.show();
        QVERIFY(QTest::qWaitForWindowExposed(&restored));
        canvas = restored.newDocument(120, 80, true);
        restored.setTool(Tool::ObjectSelection);
        auto* show = restored.findChild<QToolButton*>(QStringLiteral("objectShowAll"));
        QVERIFY(show && show->toolTip().contains(QStringLiteral("N · F23")));
        QTest::keyPress(canvas, Qt::Key_F23);
        QVERIFY(restored.tools().object.showAll);
        QTest::keyPress(canvas, Qt::Key_N);
        QTest::keyRelease(canvas, Qt::Key_F23);
        QVERIFY(restored.tools().object.showAll);
        QTest::keyRelease(canvas, Qt::Key_N);
        QVERIFY(!restored.tools().object.showAll);

        ShortcutEntry lasso{"tools.select.lasso", "Tools", "Lasso Tool", "L", "L"};
        lasso.tool = int(Tool::Lasso);
        const auto set = kys::read(R"(<photoshop-keyboard-shortcuts>
            <tool name="Lasso Tool">Shift+B</tool><tool name="Lasso Tool">L</tool>
            <tool name="Lasso Tool">Ctrl+F</tool></photoshop-keyboard-shortcuts>)");
        const auto plan = kys::plan(set, {lasso});
        QCOMPARE(plan.changes.value(lasso.id), (QStringList{"L", "B"}));
        QCOMPARE(plan.notices.size(), size_t(1));
        lasso.setBindings(plan.changes.value(lasso.id));
        const auto out = kys::write("Mes outils", {lasso});
        QCOMPARE(out.skipped, QStringList{"Lasso Tool (B)"});
        QCOMPARE(kys::read(out.data).rows.at(0).shortcuts.at(0).keys, QStringLiteral("L"));
        // Un changement de la lettre de la barre d'outils ne remplace pas les touches supplémentaires.
        setToolKeys({{Tool::Lasso, 'P'}});
        QCOMPARE(toolBindings(Tool::Lasso), (QStringList{"P", "B"}));
        setToolKeys({{Tool::Lasso, 'B'}});
        QCOMPARE(toolBindings(Tool::Lasso), QStringList{"B"});
    }

    void alternateShortcuts()
    {
        const auto id = QStringLiteral("view.rulers");
        QSettings settings;
        const auto reset = [&] {
            for (const auto& command : {id, QStringLiteral("edit.copy")}) {
                settings.remove(QStringLiteral("shortcuts/") + command);
                settings.remove(QStringLiteral("alternateShortcuts/") + command);
            }
            settings.remove(QStringLiteral("keyboard/set"));
            QFile::remove(QDir(shortcutSetsFolder()).filePath(QStringLiteral("Secondaires.kys")));
            askSetFile = nullptr;
        };
        reset();
        const auto restore = qScopeGuard(reset);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 180, false);
        auto* rulers = w.command(id);
        const auto extra = QKeySequence(QStringLiteral("Ctrl+F10"));
        const auto primary = QKeySequence(QStringLiteral("Ctrl+R"));
        const auto f3 = QKeySequence(QStringLiteral("F3"));
        QVERIFY(w.command(QStringLiteral("edit.copy"))->shortcuts().contains(f3));
        QVERIFY(w.command(QStringLiteral("edit.cut"))->shortcuts().contains(QKeySequence("F2")));
        QVERIFY(w.command(QStringLiteral("edit.paste"))->shortcuts().contains(QKeySequence("F4")));
        QVERIFY(w.command(QStringLiteral("edit.fill"))->shortcuts().contains(QKeySequence("Shift+Backspace")));
        QVERIFY(w.command(QStringLiteral("view.zoomIn"))->shortcuts().contains(QKeySequence("Ctrl++")));
        QCOMPARE(rulers->shortcuts(), QList<QKeySequence>{primary});
        askSetFile = [](QWidget*, const QString&) { return QDir(shortcutSetsFolder()).filePath(QStringLiteral("Secondaires.kys")); };
        const auto edit = [&](int step, bool commit = true) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { commit ? dlg->accept() : dlg->reject(); });
                auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
                auto* add = dlg->findChild<QPushButton*>(QStringLiteral("shortcutAdd"));
                auto* remove = dlg->findChild<QPushButton*>(QStringLiteral("shortcutRemove"));
                auto* useDefault = dlg->findChild<QPushButton*>(QStringLiteral("shortcutDefault"));
                auto* kind = dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"));
                QVERIFY(tree && add && remove && useDefault && kind);
                kind->setCurrentIndex(0);
                const auto items = tree->findItems(QStringLiteral("Règles"), Qt::MatchExactly | Qt::MatchRecursive);
                QVERIFY(!items.isEmpty());
                auto* item = items.first();
                tree->expandItem(item->parent());
                tree->setCurrentItem(item, 1);
                tree->scrollToItem(item);
                QVERIFY(add->isEnabled() && remove->isEnabled());
                if (step <= 1) {
                    add->click();
                    auto* editor = tree->findChild<QKeySequenceEdit*>(QStringLiteral("shortcutEditor"));
                    QVERIFY(editor && editor->keySequence().isEmpty());
                    editor->setFocus();
                    QTRY_VERIFY_WITH_TIMEOUT(editor->hasFocus(), 800);
                    if (step == 0) QTest::keyClick(editor, Qt::Key_F10, Qt::ControlModifier);
                    else QTest::keyClick(editor, Qt::Key_F3);
                    QCOMPARE(editor->keySequence(), step == 0 ? extra : f3);
                    QCOMPARE(editor->property("binding").toInt(), step + 1);
                    tree->setFocus();
                    QTRY_VERIFY_WITH_TIMEOUT(item->toolTip(1).contains((step == 0 ? extra : f3).toString(QKeySequence::NativeText)), 800);
                    if (step == 0 && commit) dlg->findChild<QToolButton*>(QStringLiteral("shortcutSetNew"))->click();
                    if (step == 1) {
                        if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                            dlg->grab().save(shots + QStringLiteral("/raccourcis-multiples.png"));
                    }
                } else if (step == 2) {
                    // Cliquer sur la deuxième touche, puis la retirer sans toucher à la première ni à la troisième.
                    const int x = tree->columnViewportPosition(1) + tree->fontMetrics().horizontalAdvance(item->text(1)) + 30;
                    QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, {x, tree->visualItemRect(item).center().y()});
                    remove->click();
                } else if (step == 3) {
                    remove->click();
                } else if (step == 4) {
                    QVERIFY(useDefault->isEnabled());
                    useDefault->click();
                    const auto copyItems = tree->findItems(QStringLiteral("Copier"), Qt::MatchExactly | Qt::MatchRecursive);
                    QVERIFY(!copyItems.isEmpty());
                    tree->setCurrentItem(copyItems.first());
                    useDefault->click();
                } else {
                    auto* sets = dlg->findChild<QComboBox*>(QStringLiteral("shortcutSet"));
                    const int index = sets->findData(QStringLiteral("Secondaires"));
                    QVERIFY(index > 0);
                    // Une préférence résiduelle peut déclencher une demande d'enregistrement.
                    QTimer::singleShot(0, dlg, [] {
                        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                        if (box && box->objectName() == QStringLiteral("setSwitchBox")) box->button(QMessageBox::No)->click();
                    });
                    emit sets->activated(index);
                }
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        };
        edit(0, false);
        QCOMPARE(rulers->shortcuts(), QList<QKeySequence>{primary});
        edit(0);
        QCOMPARE(rulers->shortcuts(), (QList<QKeySequence>{primary, extra}));
        const auto path = QDir(shortcutSetsFolder()).filePath(QStringLiteral("Secondaires.kys"));
        const auto rows = readSetFile(path, QStringLiteral("imagine-keyboard-shortcuts"));
        QVERIFY(rows && rows->at(id).at(QStringLiteral("alt1")) == QStringLiteral("Ctrl+F10"));
        QSignalSpy triggered(rulers, &QAction::triggered);
        w.activateWindow();
        canvas->setFocus();
        QTRY_VERIFY(w.isActiveWindow());
        QTest::keyClick(canvas, Qt::Key_F10, Qt::ControlModifier);
        QTRY_COMPARE(triggered.count(), 1);
        edit(1);
        QCOMPARE(rulers->shortcuts(), (QList<QKeySequence>{primary, extra, f3}));
        QCOMPARE(w.command(QStringLiteral("edit.copy"))->shortcuts(), (QList<QKeySequence>{QKeySequence("Ctrl+C"), QKeySequence("Ctrl+Ins")}));
        {
            MainWindow restored;
            QCOMPARE(restored.command(id)->shortcuts(), rulers->shortcuts());
            QCOMPARE(restored.command(QStringLiteral("edit.copy"))->shortcuts(), (QList<QKeySequence>{QKeySequence("Ctrl+C"), QKeySequence("Ctrl+Ins")}));
        }
        edit(2);
        QCOMPARE(rulers->shortcuts(), (QList<QKeySequence>{primary, f3}));
        edit(3);
        QCOMPARE(rulers->shortcuts(), QList<QKeySequence>{f3});
        edit(4);
        QCOMPARE(rulers->shortcuts(), QList<QKeySequence>{primary});
        QVERIFY(w.command(QStringLiteral("edit.copy"))->shortcuts().contains(f3));
        settings.remove(QStringLiteral("keyboard/set"));
        edit(5);
        QCOMPARE(rulers->shortcuts(), (QList<QKeySequence>{primary, extra}));
        ShortcutEntry entry{id, "View", "Rulers", "Ctrl+R", "Ctrl+R"};
        entry.alternates = {"Ctrl+F10", "F3"};
        const auto set = kys::read(kys::write("Test", {entry}).data);
        QCOMPARE(set.rows.at(0).shortcuts.size(), size_t(3));
        QVERIFY(kys::plan(set, {entry}).changes.isEmpty());
        QVERIFY(shortcutsSummary({entry}).contains(QStringLiteral("F3")));
    }

    void photoshopShortcutExport()
    {
        std::vector<ShortcutEntry> entries{
            {"a", "Filter", "Flou gaussien…", "", "Meta+Ctrl+Alt+G"},
            {"b", "File", "A & B…", "", "Ctrl++"},
            {"a", "Filter", "Alias", "", "F2"},
            {"c", "File", "None", "", ""},
            {"d", "File", "Unsupported", "", "Ctrl+F1, Ctrl+G"},
            {"tools.select.0", "Outils", "Outil Déplacement", "V", "V"}};
        entries.front().importNames << QStringLiteral("Gaussian Blur…");
        entries.back().tool = int(Tool::Move);
        const auto output = kys::write(QStringLiteral("L’été & moi"), entries);
        QVERIFY(output.data.startsWith(QByteArray::fromHex("efbbbf") + "<?xml"));
        QVERIFY(output.data.contains("version=\"4\"") && output.data.contains("Gaussian Blur...") && output.data.contains("A &amp; B..."));
        QVERIFY(output.data.contains("Control+Opt+Cmd+G") && output.data.contains("Cmd++"));
        QCOMPARE(output.skipped, QStringList{QStringLiteral("Unsupported (Ctrl+F1, Ctrl+G)")});
        const auto back = kys::read(output.data);
        QVERIFY2(back.error.isEmpty(), qPrintable(back.error));
        QCOMPARE(back.name, QStringLiteral("L’été & moi"));
        QCOMPARE(back.rows.size(), size_t(3));
        QCOMPARE(back.rows[0].shortcuts.at(0).keys, entries.front().keys);
        QVERIFY(back.rows[2].tool && back.rows[2].name == QStringLiteral("Move Tool"));
        QCOMPARE(back.rows[2].id, QStringLiteral("tools.select.move"));
        QCOMPARE(back.rows[2].shortcuts.at(0).keys, QStringLiteral("V"));

        // Exporter le brouillon de la boîte ne modifie pas les touches de la fenêtre.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("Clavier"));
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto duplicate = w.command(QStringLiteral("image.duplicate"));
        const auto initial = duplicate->shortcut();
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
            auto* button = dlg->findChild<QPushButton*>(QStringLiteral("shortcutExport"));
            auto* category = dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"));
            QVERIFY(tree && button && category);
            category->setCurrentIndex(0);
            const auto items = tree->findItems(QStringLiteral("Dupliquer…"), Qt::MatchExactly | Qt::MatchRecursive);
            QVERIFY(!items.isEmpty());
#ifdef Q_OS_MACOS
            const auto reserved = QStringLiteral("Ctrl+Alt+Esc");
#else
            const auto reserved = QStringLiteral("Alt+F4");
#endif
            const auto previous = items.first()->text(1);
            items.first()->setText(1, QKeySequence(reserved).toString(QKeySequence::NativeText));
            QCOMPARE(items.first()->text(1), previous);
            auto* warning = dlg->findChild<QLabel*>(QStringLiteral("shortcutWarning"));
            QVERIFY(warning);
            QCOMPARE(warning->text(), reservedShortcutWarning(reserved));
            items.first()->setText(1, QKeySequence(QStringLiteral("Ctrl+Shift+F10")).toString(QKeySequence::NativeText));
            if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                dlg->grab().save(shots + QStringLiteral("/export-raccourcis.png"));
            QTimer::singleShot(0, dlg, [&] {
                auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(picker);
                QTimer::singleShot(3000, picker, &QDialog::reject);
                auto* edit = picker->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
                QVERIFY(edit);
                edit->setText(path);
                QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
            });
            button->click();
        });
        w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        QCOMPARE(duplicate->shortcut(), initial);
        const auto set = kys::readFile(path + QStringLiteral(".kys"));
        QVERIFY2(set.error.isEmpty(), qPrintable(set.error));
        QCOMPARE(set.name, QStringLiteral("Clavier"));
        QVERIFY(set.rows.size() > 90);
        const auto exported = [&](const QString& id) {
            for (const auto& row : set.rows)
                if (row.id == id && !row.shortcuts.empty()) return row.shortcuts.front().keys;
            return QString();
        };
        QCOMPARE(exported(QStringLiteral("image.duplicate")), QStringLiteral("Ctrl+Shift+F10"));
        QCOMPARE(exported(QStringLiteral("file.open")), w.command(QStringLiteral("file.open"))->shortcut().toString(QKeySequence::PortableText));
        QCOMPARE(exported(QStringLiteral("tools.select.move")), QString(QLatin1Char(toolKey(Tool::Move))));
    }

    void photoshopShortcutReader()
    {
        const auto read = [](const QByteArray& rows) {
            return kys::read("<photoshop-keyboard-shortcuts>" + rows + "</photoshop-keyboard-shortcuts>");
        };
        QVERIFY(!kys::read("<wrong/>").error.isEmpty());
        QVERIFY(!kys::read("<photoshop-keyboard-shortcuts>").error.isEmpty());
        QVERIFY(!kys::read("<!DOCTYPE foo><photoshop-keyboard-shortcuts/>").error.isEmpty());
        QVERIFY(!kys::read(QByteArray::fromHex("fffe")).error.isEmpty());
        QVERIFY(!kys::read(QByteArray(kys::maxBytes + 1, ' ')).error.isEmpty());
        QVERIFY(!read(QByteArray("<a>").repeated(512) + QByteArray("</a>").repeated(512)).error.isEmpty());
        const auto set = read(R"(<tool name="Move Tool"> V </tool>
<command name="Copy"><shortcut>Ctrl+C</shortcut><shortcut>F3</shortcut></command>
<command name="Été &amp; neige" pc-id="image.test"><shortcut><![CDATA[Ctrl+é]]></shortcut><shortcut>Ctrl++</shortcut></command>
<command name="Test"><shortcut>Control + Shift + Numpad 6</shortcut><shortcut>Ctrl+Left Arrow</shortcut><shortcut>Win+X</shortcut></command>
<command name="Without keys"/><tool name="Brush Tool">Alt+B</tool>
<unknown><command name="ignored"/></unknown><command id="123"/>)");
        QVERIFY2(set.error.isEmpty(), qPrintable(set.error));
        QCOMPARE(set.rows.size(), size_t(6));
        QCOMPARE(set.rows[0].shortcuts.size(), size_t(2));
        QCOMPARE(set.rows[0].shortcuts[0].keys, QStringLiteral("Ctrl+C"));
        QCOMPARE(set.rows[1].name, QStringLiteral("Été & neige"));
        QCOMPARE(set.rows[1].id, QStringLiteral("image.test"));
        QCOMPARE(set.rows[1].line, 3);
        QCOMPARE(set.rows[1].shortcuts.at(0).keys, QStringLiteral("Ctrl+2"));
        QCOMPARE(set.rows[1].shortcuts.at(1).keys, QStringLiteral("Ctrl++"));
        QCOMPARE(set.rows[2].shortcuts.at(0).keys, QStringLiteral("Ctrl+Shift+6"));
        QCOMPARE(set.rows[2].shortcuts.at(1).keys, QStringLiteral("Ctrl+Left"));
        QVERIFY(set.rows[2].shortcuts.at(2).keys.isEmpty());
        QVERIFY(set.rows[3].shortcuts.empty());
        QVERIFY(set.rows[4].tool && set.rows[4].shortcuts.at(0).keys == QStringLiteral("V"));
        QVERIFY(set.rows[5].shortcuts.at(0).keys.isEmpty());
        const auto mac = read(R"(<command name="Filter"><shortcut>Control+Opt+Cmd+G</shortcut><shortcut>⌥⇧⌘L</shortcut></command>)");
        QCOMPARE(mac.rows.at(0).shortcuts.at(0).keys, QStringLiteral("Meta+Ctrl+Alt+G"));
        QCOMPARE(mac.rows.at(0).shortcuts.at(1).keys, QStringLiteral("Ctrl+Alt+Shift+L"));
        // Un homonyme est départagé par son raccourci d'origine. Une touche retirée à une
        // commande et attribuée à une autre apparaît des deux côtés dans l'aperçu.
        std::vector<ShortcutEntry> entries{
            {"a", "A", "Levels…", "Ctrl+L", "F2"}, {"b", "B", "Levels", "", "F4"},
            {"c", "C", "Gamma", "Ctrl+G", "Ctrl+L"}, {"d", "D", "Copy", "Ctrl+C", "Ctrl+C"}};
        const auto plan = kys::plan(read(R"(<command name="Levels..."><shortcut>F3</shortcut><shortcut>Ctrl+L</shortcut></command>
<command name="Gamma"/><command name="X" craft-id="b"><shortcut>Ctrl+C</shortcut></command>)"), entries);
        QCOMPARE(plan.changes.size(), 4);
        QCOMPARE(plan.changes.value("a"), (QStringList{"Ctrl+L", "F3"}));
        QCOMPARE(plan.changes.value("b"), QStringList{"Ctrl+C"});
        QVERIFY(plan.changes.value("c").isEmpty() && plan.changes.value("d").isEmpty());
        QVERIFY(plan.notices.empty());
        const auto overlap = kys::plan(read(R"(<command name="Copy"><shortcut>F7</shortcut></command>
<command name="Gamma"><shortcut>F7</shortcut></command>)"), entries);
        QCOMPARE(overlap.changes.size(), 1);
        QCOMPARE(overlap.changes.value("c"), QStringList{"F7"});
        QCOMPARE(overlap.notices.size(), size_t(1));
#ifdef Q_OS_MACOS
        const auto refused = read("<command name='Copy'><shortcut>Cmd+Alt+Esc</shortcut></command>");
#else
        const auto refused = read("<command name='Copy'><shortcut>Alt+F4</shortcut></command>");
#endif
        const auto blocked = kys::plan(refused, entries);
        QVERIFY(blocked.changes.isEmpty());
        QCOMPARE(blocked.notices.size(), size_t(1));
        QVERIFY(blocked.notices.front().message.contains(QStringLiteral("réserve")));
        const auto many = read("<command name='Copy'>" + QByteArray("<shortcut>F3</shortcut>").repeated(65) + "</command>");
        const auto capped = kys::plan(many, entries);
        QCOMPARE(capped.changes.value("d"), QStringList{"F3"});
        QVERIFY(capped.notices.size() == 1 && capped.notices.front().line == 0);
    }

    void photoshopShortcuts()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QSettings settings;
        std::map<Tool, char> original;
        for (const auto& group : toolGroups())
            for (Tool t : group) original[t] = toolKey(t);
        const auto saved = settings.allKeys();
        QVariantMap before;
        for (const auto& k : saved)
            if (k.startsWith(QStringLiteral("shortcuts/"))) before[k] = settings.value(k);
        const auto restore = qScopeGuard([&] {
            setToolKeys(original);
            settings.remove(QStringLiteral("shortcuts"));
            for (auto it = before.cbegin(); it != before.cend(); ++it) settings.setValue(it.key(), it.value());
        });
        const auto path = dir.filePath(QStringLiteral("Studio.KYS"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray::fromHex("efbbbf"));
        file.write(R"(<?xml version="1.0" encoding="UTF-8"?>
<photoshop-keyboard-shortcuts version="4" filename="$$$/FileName/Presets/KeyboardCustomization/Mon=jeu=Mon=jeu">
  <command kind="static" name="Open..." id="183"><shortcut>Cmd+F8</shortcut></command>
  <command kind="static" name="Dupliquer…"><shortcut>Cmd+Shift+F8</shortcut></command>
  <command name="Missing command"><shortcut>Cmd+F3</shortcut></command>
  <tool name="Move Tool">V</tool><tool name="Pencil Tool">N</tool>
  <tool name="Tool with invalid keys" craft-id="tools.select.brush">Cmd+K</tool>
</photoshop-keyboard-shortcuts>)");
        file.close();
        const auto psp = dir.filePath(QStringLiteral("Keyboard Shortcuts.psp"));
        QVERIFY(QFile::copy(path, psp));
        const auto set = kys::readFile(path);
        QVERIFY2(set.error.isEmpty(), qPrintable(set.error));
        QCOMPARE(set.name, QStringLiteral("Mon=jeu"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* view = w.newDocument(240, 180, false);
        const auto open = w.command(QStringLiteral("file.open"));
        const auto duplicate = w.command(QStringLiteral("image.duplicate"));
        const auto initial = open->shortcut();
        const auto pencil = toolKey(Tool::Pencil);
        int reviews = 0;
        const auto run = [&](bool apply, bool confirm, bool drop) {
            QTimer::singleShot(0, &w, [&, apply, confirm] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(5000, dlg, &QDialog::reject);
                QTimer::singleShot(0, dlg, [&, dlg, apply, confirm] {
                    auto* preview = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(preview && preview != dlg);
                    const auto close = qScopeGuard([&] {
                        if (apply) preview->accept();
                        else preview->reject();
                        QTimer::singleShot(0, dlg, [dlg, confirm] {
                            if (confirm) dlg->accept();
                            else dlg->reject();
                        });
                    });
                    ++reviews;
                    const auto changes = preview->findChild<QTreeWidget*>(QStringLiteral("shortcutImportChanges"));
                    const auto notes = preview->findChild<QTreeWidget*>(QStringLiteral("shortcutImportNotes"));
                    QVERIFY(changes && notes);
                    QCOMPARE(notes->topLevelItemCount(), 2);
                    QSet<QString> ids;
                    for (int i = 0; i < changes->topLevelItemCount(); ++i)
                        ids.insert(changes->topLevelItem(i)->data(0, Qt::UserRole).toString());
                    QVERIFY(ids.contains("file.open") && ids.contains("image.duplicate") && ids.contains("tools.togglePreviewMode"));
                    QVERIFY(ids.contains(QStringLiteral("tools.select.%1").arg(int(Tool::Pencil))));
                    QCOMPARE(open->shortcut(), initial);
                    QCOMPARE(toolKey(Tool::Pencil), pencil);
                    if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty() && reviews == 1)
                        preview->grab().save(shots + QStringLiteral("/import-raccourcis.png"));
                });
            });
            if (drop) dropFiles(w, view->mapTo(&w, view->rect().center()), {psp});
            else QVERIFY(w.openFile(path));
        };
        run(false, true, false);
        QCOMPARE(open->shortcut(), initial);
        run(true, false, true);
        QCOMPARE(open->shortcut(), initial);
        QCOMPARE(toolKey(Tool::Pencil), pencil);
        run(true, true, false);
        QCOMPARE(reviews, 3);
        QCOMPARE(open->shortcut(), QKeySequence(QStringLiteral("Ctrl+F8")));
        QCOMPARE(duplicate->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+F8")));
        QCOMPARE(toolKey(Tool::Pencil), 'N');
        QCOMPARE(toolKey(Tool::Move), 'V');
        QCOMPARE(toolKey(Tool::Artboard), 'V');
        QCOMPARE(w.documentArea()->count(), 1);
        QVERIFY(!view->isTransforming());
        MainWindow reopened;
        QCOMPARE(reopened.command(QStringLiteral("file.open"))->shortcut(), open->shortcut());
        QVERIFY(settings.contains(QStringLiteral("shortcuts/tools.togglePreviewMode")));
        QVERIFY(settings.value(QStringLiteral("shortcuts/tools.togglePreviewMode")).toString().isEmpty());
        // Le bouton Importer reprend les modifications en cours. Un second import identique
        // ne propose plus aucun changement.
        const bool native = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
        bool reviewed = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto* load = dialog->findChild<QPushButton*>(QStringLiteral("shortcutImport"));
            QVERIFY(load);
            QTimer::singleShot(0, dialog, [&, dialog] {
                auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(picker);
                QTimer::singleShot(3000, picker, &QDialog::reject);
                picker->selectFile(path);
                picker->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(path); // selectFile garde le nom proposé si le champ a le focus
                QTimer::singleShot(0, dialog, [&] {
                    auto* preview = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(preview);
                    const auto done = qScopeGuard([&] { preview->reject(); });
                    auto* changes = preview->findChild<QTreeWidget*>(QStringLiteral("shortcutImportChanges"));
                    QVERIFY(changes && changes->topLevelItemCount() == 0);
                    reviewed = true;
                });
                QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
            });
            load->click();
        });
        w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        QVERIFY(reviewed);
    }

    void togglePreviewShortcut()
    {
        const QString settingsKey = QStringLiteral("shortcuts/tools.togglePreviewMode");
        QSettings settings;
        settings.remove(settingsKey);
        const auto restore = qScopeGuard([&] { settings.remove(settingsKey); });
        const auto assign = [](MainWindow& w, const QString& oldKey, const QString& newKey) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->accept(); });
                auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
                auto* kind = dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"));
                QVERIFY(tree && kind);
                kind->setCurrentIndex(2);
                const auto items = tree->findItems(QStringLiteral("Basculer le mode d'aperçu"), Qt::MatchExactly);
                QCOMPARE(items.size(), 1);
                auto* row = items.first();
                QVERIFY(!row->isHidden());
                QCOMPARE(row->text(1), oldKey);
                row->setText(1, newKey);
                QCOMPARE(row->text(1), newKey);
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        };
        {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.setTool(Tool::ObjectSelection);
            QTest::keyPress(&w, Qt::Key_N);
            QVERIFY(!w.tools().object.showAll);
            QTest::keyRelease(&w, Qt::Key_N);
            auto* canvas = w.newDocument(60, 60, true);
            auto* field = w.findChild<QLineEdit*>(QStringLiteral("statusZoom"));
            QVERIFY(field);
            field->selectAll();
            QTest::keyPress(field, Qt::Key_N);
            QVERIFY(!w.tools().object.showAll);
            QTest::keyRelease(field, Qt::Key_N);
            assign(w, QStringLiteral("N"), QStringLiteral("F24"));
            QCOMPARE(settings.value(settingsKey).toString(), QStringLiteral("F24"));
            QTest::keyPress(canvas, Qt::Key_N);
            QVERIFY(!w.tools().object.showAll);
            QTest::keyRelease(canvas, Qt::Key_N);
            QTest::keyPress(canvas, Qt::Key_F24);
            QVERIFY(w.tools().object.showAll);
            QTest::keyRelease(canvas, Qt::Key_F24);
            QVERIFY(!w.tools().object.showAll);
        }
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(60, 60, true);
        auto* show = w.findChild<QToolButton*>(QStringLiteral("objectShowAll"));
        QVERIFY(show && show->toolTip().contains(QStringLiteral("F24")));
        QTest::keyPress(canvas, Qt::Key_F24);
        QVERIFY(!show->isChecked());
        QTest::keyRelease(canvas, Qt::Key_F24);
        w.setTool(Tool::ObjectSelection);
        QTest::keyPress(canvas, Qt::Key_F24);
        QVERIFY(show->isChecked());
        QTest::keyRelease(canvas, Qt::Key_F24);
        assign(w, QStringLiteral("F24"), {});
        QVERIFY(settings.contains(settingsKey) && settings.value(settingsKey).toString().isEmpty());
        QVERIFY(!show->toolTip().contains(QStringLiteral("F24")));
        QTest::keyPress(canvas, Qt::Key_F24);
        QVERIFY(!show->isChecked());
        QTest::keyRelease(canvas, Qt::Key_F24);
        assign(w, {}, QStringLiteral("N"));
        QVERIFY(!settings.contains(settingsKey));
        QTest::keyPress(canvas, Qt::Key_N);
        QVERIFY(show->isChecked());
        QTest::keyRelease(canvas, Qt::Key_N);
    }

    void shortcutCategories()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* action = w.command(QStringLiteral("edit.keyboardShortcuts"));
        const auto check = [&](bool reopened) {
            QTimer::singleShot(0, &w, [reopened] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
                auto* kind = dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"));
                auto* search = dlg->findChild<QLineEdit*>(QStringLiteral("shortcutsSearch"));
                auto* matchCase = dlg->findChild<QCheckBox*>(QStringLiteral("shortcutsMatchCase"));
                auto* empty = dlg->findChild<QLabel*>(QStringLiteral("shortcutsEmpty"));
                QVERIFY(tree && kind && search && matchCase && empty);
                QCOMPARE(kind->currentIndex(), reopened ? 2 : 0);
                if (reopened) {
                    QVERIFY(search->text().isEmpty());
                    QVERIFY(!empty->isVisible());
                    return;
                }
                QSet<QString> headings, hints;
                for (int i : {0, 1, 3, 2}) {
                    kind->setCurrentIndex(i);
                    headings.insert(tree->headerItem()->text(0));
                    hints.insert(search->placeholderText());
                    QVERIFY(!empty->isVisible()); // Espaces de travail compris (PhotoCraft #25170)
                    if (i != 1) continue;
                    // Les menus des panneaux, dans l'ordre alphabétique (PhotoCraft)
                    QStringList panels;
                    for (int k = 0; k < tree->topLevelItemCount(); ++k)
                        if (!tree->topLevelItem(k)->isHidden()) panels << tree->topLevelItem(k)->text(0);
                    QStringList sorted = panels;
                    std::ranges::sort(sorted, [](const QString& a, const QString& b) { return QString::localeAwareCompare(a, b) < 0; });
                    QCOMPARE(panels, sorted);
                    QCOMPARE(panels.size(), 20);
                    for (const char* title : {"Calques", "Caractère", "Couches", "Historique", "Histogramme", "Propriétés"})
                        QVERIFY2(panels.contains(QString::fromUtf8(title)), title);
                }
                QCOMPARE(headings.size(), 4);
                QCOMPARE(hints.size(), 4);
                QCOMPARE(search->placeholderText(), QStringLiteral("Rechercher dans les outils"));
                QCOMPARE(tree->headerItem()->text(0), QStringLiteral("Commande du panneau Outils"));
                search->setText(QStringLiteral("lasso"));
                int count = 0;
                for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                    auto* row = tree->topLevelItem(i);
                    if (row->isHidden()) continue;
                    QVERIFY(row->text(0).contains(QStringLiteral("Lasso")));
                    ++count;
                }
                QVERIFY(count >= 3);
                matchCase->click();
                QVERIFY(empty->isVisible());
                search->setText(QStringLiteral("Lasso"));
                QVERIFY(!empty->isVisible());
                kind->setCurrentIndex(0);
                search->setText(QStringLiteral("Edition Atténuer"));
                QVERIFY(!empty->isVisible());
                kind->setCurrentIndex(2);
                QVERIFY(empty->isVisible());
            });
            action->trigger();
        };
        check(false);
        check(true); // Annuler conserve la catégorie, pas le filtre
    }

    // Chaque ligne active d'un menu de panneau a une action partagée, et chaque action retrouve sa ligne
    void panelCommandRows()
    {
        MainWindow w;
        w.show();
        QSet<QString> found, panels;
        const auto visit = [&] {
            for (const PanelCommand& c : panelCommands()) {
                const QString id = QLatin1String(c.id);
                QVERIFY2(w.command(id), c.id);
                panels.insert(QLatin1String(c.panel));
                QMenu menu;
                w.panelMenuRows(QLatin1String(c.panel), menu);
                if (panelRow(menu, c, w.command(id)->text())) found.insert(id);
            }
            for (const QString& panel : std::as_const(panels)) {
                if (panel == QLatin1String("layers")) continue; // commandes du menu Calque
                QMenu menu;
                w.panelMenuRows(panel, menu);
                QSet<const QAction*> known;
                for (const PanelCommand& c : panelCommands())
                    if (panel == QLatin1String(c.panel)) known.insert(panelRow(menu, c, w.command(QLatin1String(c.id))->text()));
                for (const QAction* a : menu.findChildren<QAction*>())
                    QVERIFY2(a->isSeparator() || a->menu() || !a->isEnabled() || known.contains(a), qPrintable(panel + QLatin1String(" : ") + a->text()));
            }
        };
        visit();
        Session* s = w.newDocument(60, 60, true)->session();
        visit();
        // Masque de fusion pour cible : les lignes du panneau Propriétés
        const int layer = s->doc().addLayer("Masque");
        s->doc().layer(layer).mask.emplace(255);
        s->commit(QStringLiteral("Masque"));
        s->setEditingMask(true);
        visit();
        // Filtre photo, Isohélie, Vibrance et Niveaux ont chacun leur ligne de réinitialisation.
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::PhotoFilter}, QStringLiteral("Filtre"), QStringLiteral("Filtre photo"));
        visit();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Posterize}, QStringLiteral("Isohélie"), QStringLiteral("Isohélie"));
        visit();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Vibrance, .vibrance = 10}, QStringLiteral("Vibrance"), QStringLiteral("Vibrance"));
        visit();
        img::Adjustment levels{.kind = img::Adjustment::Kind::Levels};
        levels.levelsMaster.gamma = 1.5f;
        s->newAdjustmentLayer(levels, QStringLiteral("Niveaux"), QStringLiteral("Niveaux"));
        visit();
        QStringList missing;
        for (const PanelCommand& c : panelCommands())
            if (!found.contains(QLatin1String(c.id))) missing << QLatin1String(c.id);
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(", "))));
    }

    void panelCommandKeys()
    {
        QSettings settings;
        const QStringList keys{QStringLiteral("shortcuts/panel.layers.showFilters"), QStringLiteral("shortcuts/panel.color.lab")};
        const auto clean = qScopeGuard([&] { for (const QString& k : keys) QSettings().remove(k); });
        settings.setValue(keys[0], QStringLiteral("Ctrl+Shift+F9"));
        MainWindow w;
        w.show();
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.newDocument(60, 60, true);
        // Touche enregistrée : elle agit, et le menu du panneau la montre
        auto* filters = w.findChild<QWidget*>(QStringLiteral("layerFilterRow"));
        QVERIFY(filters);
        const bool shown = !filters->isHidden();
        const auto press = [&w] { QTest::keyClick(&w, Qt::Key_F9, Qt::ControlModifier | Qt::ShiftModifier); };
        press();
        QCOMPARE(!filters->isHidden(), !shown);
        auto* dock = w.findChild<ads::CDockWidget*>(QStringLiteral("layers"));
        dock->setAsCurrentTab();
        QMenu* menu = dock->dockAreaWidget()->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"))->menu();
        menu->popup({0, 0});
        QStringList withKeys;
        for (const QAction* a : menu->findChildren<QAction*>())
            if (!a->shortcut().isEmpty()) withKeys << a->text();
        QVERIFY(withKeys.contains(QStringLiteral("Afficher les filtres")));
        QVERIFY(withKeys.contains(QStringLiteral("Dupliquer le calque…")) == !w.command(QStringLiteral("layer.duplicate"))->shortcut().isEmpty());
        menu->close();
        press(); // fermé, le menu ne dispute pas la touche
        QCOMPARE(!filters->isHidden(), shown);
        // Par la boîte Raccourcis clavier : la touche va à la ligne du panneau Couleur et s'enregistre
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"))->setCurrentIndex(1);
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
            const auto rows = tree->findItems(QStringLiteral("Curseurs Lab"), Qt::MatchExactly | Qt::MatchRecursive);
            QCOMPARE(rows.size(), 1);
            QCOMPARE(rows.first()->parent()->text(0), QStringLiteral("Couleur"));
            rows.first()->setText(1, QStringLiteral("Ctrl+Shift+F8"));
            // L'onglet Menus ne range que les menus de l'application
            QVERIFY(dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree"))->findItems(QStringLiteral("Curseurs Lab"), Qt::MatchExactly | Qt::MatchRecursive).isEmpty());
            dlg->accept();
        });
        w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        auto* color = w.findChild<ColorPanel*>();
        QVERIFY(color);
        w.activateWindow(); // la boîte fermée, l'affichage hors écran ne rend pas la fenêtre active
        QVERIFY(QTest::qWaitForWindowActive(&w));
        color->setMode(ColorPanel::RgbSliders);
        QTest::keyClick(&w, Qt::Key_F8, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(color->mode(), int(ColorPanel::LabSliders));
        QCOMPARE(QSettings().value(keys[1]).toString(), QStringLiteral("Ctrl+Shift+F8"));
    }

    // Édition › Menus › Menus des panneaux (PhotoCraft #14447) : lignes masquées et colorées dans le menu de leur panneau
    void customizePanelMenus()
    {
        QSettings().remove(QStringLiteral("menus"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("menus")); });
        MainWindow w;
        w.show();
        const auto dialog = [&w](const std::function<void(QComboBox*, QTreeWidget*)>& fn, bool ok) {
            QTimer::singleShot(0, [&fn, ok] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                fn(dlg->findChild<QComboBox*>(QStringLiteral("menusKind")), dlg->findChild<QTreeWidget*>(QStringLiteral("panelMenusTree")));
                ok ? dlg->accept() : dlg->reject();
            });
            w.command(QStringLiteral("edit.menus"))->trigger();
        };
        const auto row = [](QTreeWidget* tree, const QString& panel, const QString& label) -> QTreeWidgetItem* {
            for (QTreeWidgetItem* item : tree->findItems(label, Qt::MatchExactly | Qt::MatchRecursive)) {
                QTreeWidgetItem* top = item;
                while (top->parent()) top = top->parent();
                if (top->text(0) == panel) return item;
            }
            return nullptr;
        };
        dialog([&](QComboBox* kind, QTreeWidget* tree) {
            QCOMPARE(kind->currentIndex(), 0);
            kind->setCurrentIndex(1);
            QVERIFY(tree->isVisible());
            QStringList panels;
            for (int k = 0; k < tree->topLevelItemCount(); ++k) panels << tree->topLevelItem(k)->text(0);
            QStringList sorted = panels;
            std::ranges::sort(sorted, [](const QString& a, const QString& b) { return QString::localeAwareCompare(a, b) < 0; });
            QCOMPARE(panels, sorted);
            QVERIFY(panels.contains(QStringLiteral("Calques")) && panels.contains(QStringLiteral("Couleur")));
            QTreeWidgetItem* lab = row(tree, QStringLiteral("Couleur"), QStringLiteral("Curseurs Lab"));
            QTreeWidgetItem* cmyk = row(tree, QStringLiteral("Couleur"), QStringLiteral("Curseurs CMJN"));
            QTreeWidgetItem* layers = row(tree, QStringLiteral("Calques"), QStringLiteral("Aplatir l'image"));
            QTreeWidgetItem* ordinals = row(tree, QStringLiteral("Caractère"), QStringLiteral("Ordinaux"));
            QVERIFY(lab && cmyk && layers && ordinals);
            lab->setCheckState(1, Qt::Unchecked);
            cmyk->setText(2, QStringLiteral("Rouge"));
            layers->setCheckState(1, Qt::Unchecked);
            ordinals->setCheckState(1, Qt::Unchecked);
        }, true);
        const QStringList hidden = QSettings().value(QStringLiteral("menus/hidden")).toStringList();
        QVERIFY2(hidden.contains(QStringLiteral("panel:color/panel.color.lab")) && hidden.contains(QStringLiteral("panel:layers/layer.flattenImage")), qPrintable(hidden.join(u' ')));
        QVERIFY(w.command(QStringLiteral("layer.flattenImage"))->isVisible()); // le menu Calque garde la sienne
        const auto menuOf = [&w](const char* id) {
            auto* dock = w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id));
            if (dock->isClosed()) dock->toggleView(true);
            dock->setAsCurrentTab();
            return qobject_cast<ColorMenu*>(dock->dockAreaWidget()->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"))->menu());
        };
        const auto line = [](const QMenu* menu, const QString& text) -> QAction* {
            for (QAction* a : menu->actions())
                if (a->text() == text) return a;
            return nullptr;
        };
        ColorMenu* color = menuOf("color");
        QVERIFY(color);
        color->popup({0, 0});
        QAction *lab = line(color, QStringLiteral("Curseurs Lab")), *cmyk = line(color, QStringLiteral("Curseurs CMJN"));
        QVERIFY(lab && !lab->isVisible() && cmyk && cmyk->isVisible());
        QCOMPARE(cmyk->property(ColorMenu::kColor).toInt(), 1);
        QVERIFY(color->showAllAction() && color->showAllAction()->isVisible());
        QCOMPARE(color->actions().last(), color->showAllAction());
        const QColor tinted = color->grab().toImage().pixelColor(color->actionGeometry(cmyk).center() * color->devicePixelRatio());
        QVERIFY2(tinted.red() > tinted.green() + 30, qPrintable(tinted.name()));
        // « Afficher tous les éléments de menu » rouvre le menu entier, une fois
        color->showAllAction()->trigger();
        color->close();
        color->revealAll();
        QTRY_VERIFY(color->isVisible());
        QVERIFY(line(color, QStringLiteral("Curseurs Lab"))->isVisible());
        QVERIFY(!color->showAllAction() || !color->showAllAction()->isVisible());
        color->close();
        color->popup({0, 0});
        QVERIFY(!line(color, QStringLiteral("Curseurs Lab"))->isVisible());
        color->close();
        // Le menu du panneau Calques ignore ces réglages, qui restent enregistrés
        w.newDocument(20, 20, true);
        ColorMenu* layers = menuOf("layers");
        layers->popup({0, 0});
        QVERIFY(line(layers, QStringLiteral("Aplatir l'image")) && line(layers, QStringLiteral("Aplatir l'image"))->isVisible());
        layers->close();
        // Un sous-menu : ses lignes aussi
        ColorMenu* character = menuOf("character");
        character->popup({0, 0});
        QAction* features = line(character, QStringLiteral("OpenType"));
        QVERIFY(features && features->menu());
        emit features->menu()->aboutToShow();
        QVERIFY(line(features->menu(), QStringLiteral("Ordinaux")) && !line(features->menu(), QStringLiteral("Ordinaux"))->isVisible());
        character->close();
        // Le choix de « Menu pour » reste, même après Annuler ; décocher rend la ligne
        dialog([&](QComboBox* kind, QTreeWidget* tree) {
            QCOMPARE(kind->currentIndex(), 1);
            QCOMPARE(row(tree, QStringLiteral("Couleur"), QStringLiteral("Curseurs Lab"))->checkState(1), Qt::Unchecked);
            row(tree, QStringLiteral("Couleur"), QStringLiteral("Curseurs Lab"))->setCheckState(1, Qt::Checked);
        }, false);
        QVERIFY(QSettings().value(QStringLiteral("menus/hidden")).toStringList().contains(QStringLiteral("panel:color/panel.color.lab")));
        dialog([&](QComboBox* kind, QTreeWidget* tree) {
            QCOMPARE(kind->currentIndex(), 1);
            row(tree, QStringLiteral("Couleur"), QStringLiteral("Curseurs Lab"))->setCheckState(1, Qt::Checked);
        }, true);
        color = menuOf("color");
        color->popup({0, 0});
        QVERIFY(line(color, QStringLiteral("Curseurs Lab"))->isVisible() && !color->showAllAction());
        color->close();
    }

    void customizeMenus()
    {
        QSettings().remove(QStringLiteral("menus"));
        MainWindow w;
        w.show();
        // Edition › Menus… : la boîte sur l'onglet Menus ; Image › Duplication masquée, Fichier › Ouvrir… en rouge
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* tabs = dlg->findChild<QTabWidget*>();
            QCOMPARE(tabs->currentIndex(), 1);
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree"));
            QVERIFY(tree);
            const auto find = [&](const QString& menu, const QString& label) -> QTreeWidgetItem* {
                for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                    QTreeWidgetItem* m = tree->topLevelItem(i);
                    if (m->text(0) != menu) continue;
                    for (int k = 0; k < m->childCount(); ++k)
                        if (m->child(k)->text(0) == label) return m->child(k);
                }
                return nullptr;
            };
            QTreeWidgetItem* duplicate = find(QStringLiteral("Image"), QStringLiteral("Dupliquer…"));
            QVERIFY(duplicate);
            QCOMPARE(duplicate->checkState(1), Qt::Checked);
            duplicate->setCheckState(1, Qt::Unchecked);
            QTreeWidgetItem* open = find(QStringLiteral("Fichier"), QStringLiteral("Ouvrir…"));
            QVERIFY(open);
            open->setText(2, QStringLiteral("Rouge"));
            dlg->accept();
        });
        w.command(QStringLiteral("edit.menus"))->trigger();
        QAction* duplicate = w.command(QStringLiteral("image.duplicate"));
        QVERIFY(duplicate->property(ColorMenu::kHidden).toBool());
        QCOMPARE(w.command(QStringLiteral("file.open"))->property(ColorMenu::kColor).toInt(), 1);
        // « Afficher tous les éléments de menu » au bas du menu Image, qui fait revenir la commande
        ColorMenu* image = nullptr;
        for (QObject* o : duplicate->associatedObjects())
            if (auto* m = qobject_cast<ColorMenu*>(o)) image = m;
        QVERIFY(image);
        emit image->aboutToShow();
        QVERIFY(image->showAllAction() && image->showAllAction()->isVisible());
        image->revealAll();
        QVERIFY(duplicate->isVisible());
        emit image->aboutToHide();
        emit image->aboutToShow();
        QVERIFY(!duplicate->isVisible());
        emit image->aboutToHide();
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QMenu* file = nullptr;
            for (QObject* o : w.command(QStringLiteral("file.open"))->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(o)) file = m;
            file->popup(QPoint(0, 0));
            QApplication::processEvents();
            file->grab().save(out + QStringLiteral("/menu-couleur.png"));
            file->hide();
            image->popup(QPoint(0, 0));
            QApplication::processEvents();
            image->grab().save(out + QStringLiteral("/menu-masque.png"));
            image->hide();
        }
        // Enregistré : une nouvelle fenêtre le reprend
        {
            MainWindow other;
            QVERIFY(other.command(QStringLiteral("image.duplicate"))->property(ColorMenu::kHidden).toBool());
            QCOMPARE(other.command(QStringLiteral("file.open"))->property(ColorMenu::kColor).toInt(), 1);
        }
        QSettings().remove(QStringLiteral("menus"));
        w.applyMenuCustomization();
        QVERIFY(!duplicate->property(ColorMenu::kHidden).toBool());

        // Ensembles de menus (PhotoCraft #14450) : Nouveau enregistre les menus sous un nom (fichier .mnu à l'OK)
        QDir(menuSetsFolder()).removeRecursively();
        askSetFile = [](QWidget*, const QString& suggested) {
            [&] { QVERIFY(suggested.endsWith(QStringLiteral("Imagine par défaut copie.mnu"))); }();
            return QDir(menuSetsFolder()).filePath(QStringLiteral("Masqué.mnu"));
        };
        const auto itemOf = [](QTreeWidget* tree, const QString& label) -> QTreeWidgetItem* {
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
                if ((*it)->text(0) == label && (*it)->parent() && (*it)->parent()->text(0) == QStringLiteral("Image")) return *it;
            return nullptr;
        };
        const auto dialog = [&](const std::function<void(QDialog*, QTreeWidget*, QComboBox*)>& fn) {
            QTimer::singleShot(0, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                fn(dlg, dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree")), dlg->findChild<QComboBox*>(QStringLiteral("menuSet")));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.menus"))->trigger();
        };
        dialog([&](QDialog* dlg, QTreeWidget* tree, QComboBox* set) {
            QCOMPARE(set->currentText(), QStringLiteral("Imagine par défaut"));
            QVERIFY(!dlg->findChild<QToolButton*>(QStringLiteral("menuSetSave"))->isEnabled());
            QVERIFY(!dlg->findChild<QToolButton*>(QStringLiteral("menuSetDelete"))->isEnabled());
            itemOf(tree, QStringLiteral("Dupliquer…"))->setCheckState(1, Qt::Unchecked);
            QCOMPARE(set->currentText(), QStringLiteral("Imagine par défaut (modifié)"));
            QVERIFY(dlg->findChild<QToolButton*>(QStringLiteral("menuSetSave"))->isEnabled());
            dlg->findChild<QToolButton*>(QStringLiteral("menuSetNew"))->click();
            QCOMPARE(set->currentText(), QStringLiteral("Masqué"));
            QVERIFY(!QFile::exists(QDir(menuSetsFolder()).filePath(QStringLiteral("Masqué.mnu")))); // écrit à l'OK
        });
        QVERIFY(QFile::exists(QDir(menuSetsFolder()).filePath(QStringLiteral("Masqué.mnu"))));
        QCOMPARE(QSettings().value(QStringLiteral("menus/set")).toString(), QStringLiteral("Masqué"));
        const auto rows = readSetFile(QDir(menuSetsFolder()).filePath(QStringLiteral("Masqué.mnu")), QStringLiteral("imagine-menu-settings"));
        QVERIFY(rows && rows->size() == 1 && rows->at(QStringLiteral("image.duplicate")).at(QStringLiteral("visible")) == QStringLiteral("false"));
        QVERIFY(duplicate->property(ColorMenu::kHidden).toBool());
        // Passer à l'ensemble par défaut avec des changements : la question ; Non perd les changements
        dialog([&](QDialog*, QTreeWidget* tree, QComboBox* set) {
            QCOMPARE(set->currentText(), QStringLiteral("Masqué"));
            itemOf(tree, QStringLiteral("Taille de l'image…"))->setCheckState(1, Qt::Unchecked);
            QCOMPARE(set->currentText(), QStringLiteral("Masqué (modifié)"));
            QTimer::singleShot(0, [] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("setSwitchBox"));
                box->button(QMessageBox::No)->click();
            });
            emit set->activated(0);
            QCOMPARE(set->currentIndex(), 0);
            QCOMPARE(itemOf(tree, QStringLiteral("Dupliquer…"))->checkState(1), Qt::Checked);
        });
        QVERIFY(!duplicate->property(ColorMenu::kHidden).toBool());
        QVERIFY(!QSettings().contains(QStringLiteral("menus/set")));
        // Reprendre l'ensemble (sans changement : sans question), puis le supprimer : il part à l'OK
        dialog([&](QDialog* dlg, QTreeWidget* tree, QComboBox* set) {
            emit set->activated(1);
            QCOMPARE(set->currentText(), QStringLiteral("Masqué"));
            QCOMPARE(itemOf(tree, QStringLiteral("Dupliquer…"))->checkState(1), Qt::Unchecked);
            QTimer::singleShot(0, [] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("setDeleteBox"));
                box->button(QMessageBox::Yes)->click();
            });
            dlg->findChild<QToolButton*>(QStringLiteral("menuSetDelete"))->click();
            QCOMPARE(set->count(), 1);
            QCOMPARE(set->currentText(), QStringLiteral("Imagine par défaut (modifié)"));
        });
        QVERIFY(!QFile::exists(QDir(menuSetsFolder()).filePath(QStringLiteral("Masqué.mnu"))));
        askSetFile = nullptr;
        QSettings().remove(QStringLiteral("menus"));
        w.applyMenuCustomization();
    }

    // Ensembles de raccourcis clavier (PhotoCraft #14326) : Nouveau, fichier .kys à l'OK, retour à l'ensemble par défaut
    void shortcutSets()
    {
        QDir(shortcutSetsFolder()).removeRecursively();
        QSettings().remove(QStringLiteral("keyboard"));
        MainWindow w;
        w.show();
        QAction* duplicate = w.command(QStringLiteral("image.duplicate"));
        const QString before = duplicate->shortcut().toString();
        askSetFile = [](QWidget*, const QString& suggested) {
            [&] { QVERIFY(suggested.endsWith(QStringLiteral("Imagine par défaut copie.kys"))); }();
            return QDir(shortcutSetsFolder()).filePath(QStringLiteral("Mes touches.kys"));
        };
        const auto item = [](QTreeWidget* tree, const QString& label) -> QTreeWidgetItem* {
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
                if ((*it)->text(0) == label && (*it)->parent() && (*it)->parent()->text(0) == QStringLiteral("Image")) return *it;
            return nullptr;
        };
        const auto dialog = [&](const std::function<void(QDialog*, QTreeWidget*, QComboBox*)>& fn) {
            QTimer::singleShot(0, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                fn(dlg, dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree")), dlg->findChild<QComboBox*>(QStringLiteral("shortcutSet")));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        };
        dialog([&](QDialog* dlg, QTreeWidget* tree, QComboBox* set) {
            QCOMPARE(set->currentText(), QStringLiteral("Imagine par défaut"));
            item(tree, QStringLiteral("Dupliquer…"))->setText(1, QKeySequence(QStringLiteral("Ctrl+F7")).toString(QKeySequence::NativeText));
            QCOMPARE(set->currentText(), QStringLiteral("Imagine par défaut (modifié)"));
            dlg->findChild<QToolButton*>(QStringLiteral("shortcutSetNew"))->click();
            QCOMPARE(set->currentText(), QStringLiteral("Mes touches"));
        });
        QCOMPARE(duplicate->shortcut(), QKeySequence(QStringLiteral("Ctrl+F7")));
        const auto rows = readSetFile(QDir(shortcutSetsFolder()).filePath(QStringLiteral("Mes touches.kys")), QStringLiteral("imagine-keyboard-shortcuts"));
        QVERIFY(rows && rows->at(QStringLiteral("image.duplicate")).at(QStringLiteral("keys")) == QStringLiteral("Ctrl+F7"));
        QCOMPARE(QSettings().value(QStringLiteral("keyboard/set")).toString(), QStringLiteral("Mes touches"));
        // L'ensemble par défaut, sans modification : sans question, les raccourcis d'origine reviennent
        dialog([&](QDialog*, QTreeWidget* tree, QComboBox* set) {
            QCOMPARE(set->currentText(), QStringLiteral("Mes touches"));
            emit set->activated(0);
            QCOMPARE(item(tree, QStringLiteral("Dupliquer…"))->text(1), QKeySequence(before).toString(QKeySequence::NativeText));
        });
        QCOMPARE(duplicate->shortcut().toString(), before);
        QVERIFY(!QSettings().contains(QStringLiteral("keyboard/set")));
        askSetFile = nullptr;
        QDir(shortcutSetsFolder()).removeRecursively();
    }

    // Menu d'une sélection : Transformation manuelle grisée sur une forme visible et sans verrou, en RVB 8 bits (PhotoCraft #27744)
    void selectionMenuOnShape()
    {
        MainWindow w;
        w.resize(1100, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 150, true);
        Session* s = canvas->session();
        w.tools().shape.fill = Qt::red;
        w.setTool(Tool::Rectangle);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 20));
        QTest::mouseMove(canvas, at(90, 80));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(90, 80));
        QVERIFY(s->doc().activeLayer() && s->doc().activeLayer()->shape);
        s->doc().setSelection(img::Mask::rect(200, 150, {30, 30, 40, 40}));
        w.setTool(Tool::RectMarquee);
        const auto offered = [&] {
            for (const auto& it : w.canvasContextItems({50, 50})) {
                if (it.id == QLatin1String("edit.freeTransform")) return true;
                if (it.label == QStringLiteral("Transformation manuelle")) return it.enabled;
            }
            return false;
        };
        QVERIFY(!offered());
        const int k = s->doc().active();
        s->doc().layer(k).locks = img::LockTransparency;
        QVERIFY(offered());
        s->doc().layer(k).locks = 0;
        QVERIFY(!offered());
        s->doc().layer(k).visible = false;
        QVERIFY(offered());
    }

    // Le groupe d'outils s'ouvre sous le pointeur, sans prendre le clavier ; la préférence le coupe (PhotoCraft #28430)
    // Un clic droit choisit l'outil de la case et ouvre sa liste (PhotoCraft #28433)
    void rightClickPicksTheTool()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ToolBox* bar = w.toolBox();
        w.setTool(Tool::Hand);
        QToolButton* slot = nullptr;
        for (auto* b : bar->extrasButton()->parentWidget()->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly))
            if (!slot && b->isCheckable() && b != bar->quickMaskButton() && b->isEnabled() && !b->isChecked() && b->menu()) slot = b;
        QVERIFY(slot);
        QSignalSpy picked(bar, &ToolBox::toolClicked);
        bool listed = false;
        QTimer::singleShot(0, bar, [&] {
            QWidget* list = QApplication::activePopupWidget();
            listed = list == slot->menu();
            if (list) list->close();
        });
        emit slot->customContextMenuRequested({});
        QVERIFY(listed);
        QCOMPARE(picked.count(), 1);
        QVERIFY(slot->isChecked() && w.tools().tool != Tool::Hand);
    }

    void toolGroupsOnHover()
    {
        ToolState tools;
        QMainWindow w;
        auto* bar = new ToolBox(&tools);
        w.addToolBar(Qt::LeftToolBarArea, bar);
        w.resize(400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        std::vector<QToolButton*> groups;
        for (auto* b : bar->extrasButton()->parentWidget()->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly))
            if (b->isCheckable() && b != bar->quickMaskButton() && b->isEnabled() && b->menu()) groups.push_back(b);
        QVERIFY(groups.size() > 2);
        ToolFlyout* flyout = bar->flyout();
        const auto enter = [](QWidget* to) {
            const QPointF at(5, 5);
            QEnterEvent e(at, at, to->mapToGlobal(at));
            QCoreApplication::sendEvent(to, &e);
        };
        const auto leave = [](QWidget* from) {
            QEvent e(QEvent::Leave);
            QCoreApplication::sendEvent(from, &e);
        };
        const auto rows = [&] { return flyout->findChildren<QToolButton*>(); };
        QSignalSpy picked(bar, &ToolBox::toolClicked);
        enter(groups[0]);
        QCOMPARE(flyout->openedBy(), groups[0]);
        QCOMPARE(rows().size(), groups[0]->menu()->actions().size());
        QVERIFY(!bar->findChild<QTimer*>(QStringLiteral("toolCardTimer"))->isActive()); // pas de carte par-dessus
        QVERIFY(w.isActiveWindow());
        // Un autre bouton : son volet remplace le premier ; « … » a le sien
        leave(groups[0]);
        enter(groups[1]);
        QCOMPARE(flyout->openedBy(), groups[1]);
        leave(groups[1]);
        enter(bar->extrasButton());
        QCOMPARE(flyout->openedBy(), bar->extrasButton());
        leave(bar->extrasButton());
        enter(groups[1]);
        // Le pointeur sur le volet le garde ; dehors, il se ferme
        leave(groups[1]);
        enter(flyout);
        QTest::qWait(ToolFlyout::kLeaveDelay + 150);
        QVERIFY(flyout->isVisible());
        leave(flyout);
        QTRY_VERIFY(!flyout->isVisible());
        QCOMPARE(picked.count(), 0); // survoler ne prend aucun outil
        // Échap le ferme jusqu'à ce que le pointeur ait quitté le bouton
        enter(groups[1]);
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!flyout->isVisible());
        enter(groups[1]);
        QVERIFY(!flyout->isVisible());
        leave(groups[1]);
        enter(groups[1]);
        QVERIFY(flyout->isVisible());
        // Un clic sur le bouton prend son outil et ferme le volet ; un clic sur une entrée prend la sienne
        QTest::mouseClick(groups[1], Qt::LeftButton);
        QVERIFY(!flyout->isVisible());
        QCOMPARE(picked.count(), 1);
        leave(groups[1]);
        enter(groups[1]);
        QToolButton* second = nullptr;
        for (QToolButton* b : rows())
            if (b->isEnabled()) second = b;
        QVERIFY(second);
        const QString name = second->text();
        QTest::mouseClick(second, Qt::LeftButton);
        QVERIFY(!flyout->isVisible());
        QCOMPARE(picked.count(), 2);
        QCOMPARE(toolName(picked.last().first().value<Tool>()), name);
        // La flèche Bas entre dans les entrées, qu'Entrée prend ; ouvrir le volet laisse le clavier où il est
        leave(groups[1]);
        enter(groups[1]);
        const auto held = [&] {
            for (int i = 0; i < rows().size(); ++i)
                if (rows()[i]->isDown()) return i;
            return -1;
        };
        QCOMPARE(held(), -1);
        QTest::keyClick(&w, Qt::Key_Down);
        const int top = held();
        QVERIFY(top >= 0 && w.isActiveWindow());
        // Elle se voit : un autre fond que les entrées voisines
        const auto ground = [&](int i) { return rows()[i]->grab().toImage().pixelColor(rows()[i]->width() / 2, 3); };
        QVERIFY(ground(top) != ground(top + 1));
        QTest::keyClick(&w, Qt::Key_Down);
        QVERIFY(held() >= 0 && held() != top);
        QTest::keyClick(&w, Qt::Key_Up);
        QCOMPARE(held(), top);
        const QString row = rows()[top]->text();
        QTest::keyClick(&w, Qt::Key_Return);
        QVERIFY(!flyout->isVisible());
        QCOMPARE(picked.count(), 3);
        QCOMPARE(toolName(picked.last().first().value<Tool>()), row);
        // Sans la préférence, rien ne s'ouvre
        leave(groups[1]);
        bar->setGroupsOnHover(false);
        enter(groups[1]);
        QVERIFY(!flyout->isVisible());
    }

    // Un appui tenu sur un titre de la barre de menus, glissé jusque dans un sous-menu puis relâché, lance l'entrée (PhotoCraft #27029)
    void heldPressOpensSubmenu()
    {
        MainWindow w;
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.newDocument(40, 30, true);
        QAction* target = w.command(QStringLiteral("view.show.layerEdges"));
        QVERIFY(target && target->isCheckable() && target->isEnabled());
        const bool before = target->isChecked();
        const auto move = [](QWidget* to, QPoint at) {
            QMouseEvent e(QEvent::MouseMove, QPointF(at), to->mapToGlobal(QPointF(at)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(to, &e);
        };
        auto* sub = qobject_cast<QMenu*>(target->associatedObjects().value(0));
        for (QObject* o : target->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) sub = m;
        QVERIFY(sub);
        QMenu* top = nullptr;
        for (QAction* title : w.menuBar()->actions())
            if (title->menu() && title->menu()->actions().contains(sub->menuAction())) {
                top = title->menu();
                QTest::mousePress(w.menuBar(), Qt::LeftButton, {}, w.menuBar()->actionGeometry(title).center());
            }
        QVERIFY(top);
        QTRY_VERIFY(top->isVisible());
        QTest::qWait(50);
        const QPoint row = top->actionGeometry(sub->menuAction()).center();
        move(top, row - QPoint(3, 0));
        move(top, row);
        QTRY_VERIFY(sub->isVisible());
        const QPoint item = sub->actionGeometry(target).center();
        move(sub, item - QPoint(3, 0));
        move(sub, item);
        QTest::mouseRelease(sub, Qt::LeftButton, {}, item);
        QTRY_VERIFY(target->isChecked() != before);
        QVERIFY(!top->isVisible());
        target->trigger();
    }

    // Le volet du bouton Mode d'affichage : les trois modes, chacun avec son icône et la touche F, l'actuel marqué
    // (PhotoCraft #32154) ; en choisir un l'applique
    void screenModeFlyout()
    {
        const QString skip = QStringLiteral("dialogs/fullScreenSkip");
        QSettings().setValue(skip, true);
        const auto restore = qScopeGuard([&] { QSettings().remove(skip); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.newDocument(40, 30, true);
        ToolBox* bar = w.toolBox();
        auto* button = bar->findChild<QToolButton*>(QStringLiteral("screenMode"));
        QVERIFY(button && button->menu());
        ToolFlyout* flyout = bar->flyout();
        const auto open = [&] {
            QEvent out(QEvent::Leave);
            QCoreApplication::sendEvent(button, &out);
            const QPointF at(5, 5);
            QEnterEvent in(at, at, button->mapToGlobal(at));
            QCoreApplication::sendEvent(button, &in);
            return flyout->openedBy() == button;
        };
        const auto rows = [&] { return flyout->findChildren<QToolButton*>(); };
        bar->setGroupsOnHover(true);
        QVERIFY(open());
        QCOMPARE(rows().size(), 3);
        QCOMPARE(rows()[0]->text(), QStringLiteral("Mode d'affichage standard"));
        QCOMPARE(rows()[1]->text(), QStringLiteral("Mode plein écran avec barre de menus"));
        QCOMPARE(rows()[2]->text(), QStringLiteral("Mode plein écran"));
        std::set<QString> faces;
        for (QToolButton* b : rows()) {
            QVERIFY(!b->icon().isNull());
            QByteArray png;
            QBuffer to(&png);
            to.open(QIODevice::WriteOnly);
            QVERIFY(b->icon().pixmap(20, 20).toImage().save(&to, "PNG"));
            faces.insert(QString::fromLatin1(png.toBase64()));
        }
        QCOMPARE(faces.size(), size_t(3)); // une icône pour chacun
        const auto labels = flyout->findChildren<QLabel*>();
        QCOMPARE(labels.size(), 3);
        for (const QLabel* l : labels) QCOMPARE(l->text(), QStringLiteral("F"));
        for (int i = 0; i < 3; ++i) QCOMPARE(rows()[i]->isChecked(), i == 0);
        for (const int mode : {1, 2, 0}) {
            QVERIFY(open());
            QTest::mouseClick(rows()[mode], Qt::LeftButton);
            QCOMPARE(w.screenMode(), mode);
            for (int i = 0; i < 3; ++i) QCOMPARE(button->menu()->actions()[i]->isChecked(), i == mode);
            QCOMPARE(button->icon().pixmap(20, 20).toImage(), button->menu()->actions()[mode]->icon().pixmap(20, 20).toImage()); // le mode en cours (PhotoCraft #32060)
            QTest::qWait(30);
        }
        w.command(QStringLiteral("view.screenMode.fullScreenWithMenuBar"))->trigger();
        QVERIFY(button->menu()->actions()[1]->isChecked());
        w.setScreenMode(0);
    }

    // Préférences › Outils : la case des groupes au survol, cochée au départ, gardée et appliquée
    void toolGroupsOnHoverPreference()
    {
        // Sans l'ouverture au survol, chaque case, « … » et Mode d'affichage portent un triangle (PhotoCraft #28431)
        {
            ToolState tools;
            QMainWindow w;
            auto* bar = new ToolBox(&tools);
            w.addToolBar(Qt::LeftToolBarArea, bar);
            w.resize(400, 900);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            const auto marked = [&] {
                int n = 0;
                for (auto* mark : bar->findChildren<QWidget*>(QStringLiteral("cornerMark"))) n += mark->isVisibleTo(mark->parentWidget());
                return n;
            };
            const int all = int(bar->findChildren<QWidget*>(QStringLiteral("cornerMark")).size());
            QVERIFY(all > 10);
            QCOMPARE(marked(), 0);
            bar->setGroupsOnHover(false);
            QCOMPARE(marked(), all);
            QVERIFY(!bar->quickMaskButton()->findChild<QWidget*>(QStringLiteral("cornerMark")));
            if (const QString to = qEnvironmentVariable("IMAGINE_GRAB"); !to.isEmpty()) bar->grab().save(to);
            bar->setToolbarLayout(ToolbarLayout::defaults()); // les cases refaites gardent l'état
            QCOMPARE(marked(), all);
            bar->setGroupsOnHover(true);
            QCOMPARE(marked(), 0);
        }
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        Preferences prefs;
        QVERIFY(prefs.toolGroupsOnHover);
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* check = dlg->findChild<QCheckBox*>(QStringLiteral("toolGroupsOnHover"));
            QVERIFY(check && check->isChecked());
            check->click();
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, prefs, int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.tools")))));
        prefs.save();
        QVERIFY(!prefs.toolGroupsOnHover && !Preferences::load().toolGroupsOnHover);
    }

    // Préférences › Performances : la carte trouvée, ou le dessin par le processeur (PhotoCraft #25956)
    void detectedGraphicsProcessor()
    {
        Preferences prefs;
        QString shown;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            if (auto* label = dlg->findChild<QLabel*>(QStringLiteral("detectedGpu"))) shown = label->text();
            dlg->reject();
        });
        askPreferences(nullptr, prefs, int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.performance"))));
        const QString card = GlView::description();
        QVERIFY(shown.contains(card.isEmpty() ? QCoreApplication::translate("Preferences", "aucun, l’image est dessinée par le processeur") : card));
    }

    // Chaque bouton du panneau Réglages est grisé avec sa raison, sans document comme dans un mode qui refuse (PhotoCraft #27419)
    void adjustmentButtonsReason()
    {
        MainWindow w;
        const auto button = [&](img::Adjustment::Kind kind) {
            return w.panel(QStringLiteral("adjustments"))->findChild<QToolButton*>(QStringLiteral("adjust-%1").arg(static_cast<int>(kind)));
        };
        QToolButton* balance = button(img::Adjustment::Kind::ColorBalance);
        QToolButton* levels = button(img::Adjustment::Kind::Levels);
        QVERIFY(balance && levels);
        QTRY_VERIFY(!balance->isEnabled() && !levels->isEnabled());
        QVERIFY(levels->toolTip().contains(MainWindow::tr("Aucun document n’est ouvert.")));
        Session* s = w.newDocument(20, 20, true)->session();
        QTRY_VERIFY(balance->isEnabled() && levels->isEnabled());
        const QString plain = levels->toolTip();
        QVERIFY(!plain.contains(QLatin1Char('\n')));
        // Une transformation ou un recadrage en attente les grise tous, jusqu'à la fin (PhotoCraft #26481)
        CanvasWidget* c = w.currentCanvas();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        if (!c->isTransforming()) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({2, 2, 10, 10}, {255, 0, 0, 255});
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
        }
        QVERIFY(c->isTransforming());
        QTRY_VERIFY(!balance->isEnabled() && !levels->isEnabled());
        QVERIFY(levels->toolTip().contains(MainWindow::tr("Validez ou annulez d'abord la transformation en cours.")));
        c->cancelTransform();
        QTRY_VERIFY(balance->isEnabled() && levels->isEnabled());
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.setTool(Tool::Crop);
        QVERIFY(levels->isEnabled()); // le cadre de départ n'attend rien
        const QPoint from = c->fromDoc({5, 5}).toPoint(), to = c->fromDoc({15, 15}).toPoint();
        QTest::mousePress(c, Qt::LeftButton, {}, from);
        QTest::mouseMove(c, (from + to) / 2);
        QTest::mouseMove(c, to);
        QTest::mouseRelease(c, Qt::LeftButton, {}, to);
        QVERIFY(c->cropPending());
        QTRY_VERIFY(!balance->isEnabled() && !levels->isEnabled());
        QVERIFY(levels->toolTip().contains(MainWindow::tr("Validez ou annulez d'abord le recadrage en cours.")));
        QTest::keyClick(c, Qt::Key_Escape);
        QTRY_VERIFY(levels->isEnabled());
        QCOMPARE(levels->toolTip(), plain);
        w.setTool(Tool::Move);
        QSettings().setValue(QStringLiteral("color/skipDiscard"), true);
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        QSettings().remove(QStringLiteral("color/skipDiscard"));
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Grayscale);
        QTRY_VERIFY(!balance->isEnabled());
        QVERIFY(balance->toolTip().contains(MainWindow::tr("Ce réglage n’est pas disponible dans ce mode colorimétrique.")));
        QVERIFY(levels->isEnabled());
        QCOMPARE(levels->toolTip(), plain);
    }

    // Ce qu'un mode refuse est grisé : calques Courbe de transfert de dégradé et Correspondance de couleurs, Contours plus
    // nets, calque vidéo vide (PhotoCraft #25658, #25615, #30251, #30672)
    void commandsRefusedByTheMode()
    {
        using M = img::ColorMode;
        using D = img::SampleType;
        QTemporaryDir dir;
        MainWindow w;
        for (const auto& [mode, depth, map, lookup, edges, video] :
             {std::tuple{M::Rgb, D::U8, true, true, true, true}, {M::Rgb, D::F32, false, true, false, true}, {M::Grayscale, D::U8, true, false, true, true},
              {M::Cmyk, D::U8, true, true, true, true}, {M::Lab, D::U8, true, true, true, true}, {M::Indexed, D::U8, false, false, false, false},
              {M::Bitmap, D::U8, false, false, false, false}}) {
            img::Document d(16, 16);
            d.color.format = {mode, depth};
            d.addLayer("Calque");
            d.layer(0).pixels.fillRect({0, 0, 16, 16}, {90, 120, 200, 255}); // un calque vide refuse Solarisation, avec un message
            const QString path = dir.filePath(QStringLiteral("mode-%1-%2.imagine").arg(int(mode)).arg(int(depth)));
            QString error;
            QVERIFY(Session(std::move(d), QStringLiteral("mode")).writeNative(path, error) && w.openFile(path));
            const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
            const QByteArray at = QByteArray::number(int(mode)) + '/' + QByteArray::number(int(depth));
            QTRY_VERIFY2(on("layer.newAdjustmentLayer.gradientMap") == map, at);
            QVERIFY2(on("layer.newAdjustmentLayer.colorLookup") == lookup, at);
            if (mode == M::Rgb)
                for (const char* id : {"filter.sharpen.sharpenEdges", "filter.noise.despeckle", "filter.noise.reduceNoise"}) QVERIFY2(on(id) == edges, at); // #30251, #30194, #31762
            QVERIFY2(on("layer.videoLayers.newBlankVideoLayer") == video, at);
            for (const char* id : {"file.placeEmbedded", "file.placeLinked"}) QVERIFY2(on(id) == video, at); // sans calque où importer (#30968)
            // Sujet, Ciel, Étendre et Généraliser (#31849)
            w.command(QStringLiteral("select.all"))->trigger();
            QTRY_VERIFY2(on("select.modify.border"), at);
            for (const char* id : {"select.subject", "select.sky"}) QVERIFY2(on(id) == (mode != M::Indexed && mode != M::Bitmap), at);
            for (const char* id : {"select.grow", "select.similar"}) QVERIFY2(on(id) == (mode != M::Bitmap), at);
            // Point de fuite (PhotoCraft #32371) ; Solarisation et Nuages par différence en Lab, sauf sur un masque (#30264, #30233)
            if (mode != M::Grayscale && mode != M::Bitmap) QVERIFY2(on("filter.vanishingPoint") == (mode == M::Rgb && depth == D::U8), at);
            // Correction de l'objectif (PhotoCraft #30206) ; 32 bits en gris et Bichromie non mesurés
            if (mode != M::Bitmap && mode != M::Indexed)
                QVERIFY2(on("filter.lensCorrection") == ((mode == M::Rgb && depth != D::F32) || mode == M::Grayscale || mode == M::Duotone), at);
            if (mode == M::Rgb && depth == D::U8) {
                w.command(QStringLiteral("filter.stylize.solarize"))->trigger();
                QTRY_VERIFY(on("filter.lastFilter"));
            }
            if (mode == M::Lab) {
                QVERIFY(!on("filter.stylize.solarize") && !on("filter.lastFilter") && !on("filter.render.differenceClouds") && on("filter.render.clouds"));
                w.command(QStringLiteral("select.deselect"))->trigger();
                w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
                QTRY_VERIFY(on("filter.stylize.solarize") && on("filter.lastFilter") && on("filter.render.differenceClouds"));
            }
        }
    }

    // Définir une sélection d'un tracé (PhotoCraft #29296) : sans sélection, chaque opération sélectionne le tracé ; le contour
    // progressif reste entre 0 et 250
    void selectionFromPathAlone()
    {
        img::Document d(120, 80);
        d.addLayer("Calque");
        img::NamedPath path;
        path.path.subpaths.resize(1);
        for (const auto& [x, y] : {std::pair{30.0, 20.0}, {90.0, 20.0}, {90.0, 60.0}, {30.0, 60.0}}) path.path.subpaths[0].knots.push_back(img::Knot::corner(x, y));
        path.path.subpaths[0].closed = true;
        d.paths.push_back(path);
        const auto made = [&](double feather, img::Mask::Op op) {
            Session s(d, QStringLiteral("tracé"));
            return s.selectionFromPath(0, feather, true, op) ? s.doc().selection() : img::Mask();
        };
        using Op = img::Mask::Op;
        const img::Mask whole = made(0, Op::Replace);
        QVERIFY(whole.at(60, 40) == 255 && whole.at(10, 10) == 0);
        for (const Op op : {Op::Add, Op::Subtract, Op::Intersect}) QVERIFY(made(0, op) == whole);
        QVERIFY(made(-3, Op::Replace) == whole);
        QVERIFY(made(1000, Op::Replace) == made(250, Op::Replace));
    }

    // Le nom de l'état : « Modification de la sélection » pour les quatre opérations de la boîte (PhotoCraft #29288)
    void makeSelectionHistoryName()
    {
        MainWindow w;
        Session* s = w.newDocument(120, 80, false)->session();
        img::NamedPath path;
        path.path.subpaths.resize(1);
        for (const auto& [x, y] : {std::pair{30.0, 20.0}, {90.0, 20.0}, {90.0, 60.0}, {30.0, 60.0}}) path.path.subpaths[0].knots.push_back(img::Knot::corner(x, y));
        path.path.subpaths[0].closed = true;
        s->doc().paths.push_back(path);
        s->setActivePath(0);
        const auto label = [&] { return s->history().label(s->history().index()); };
        using Op = img::Mask::Op;
        for (const Op op : {Op::Replace, Op::Add, Op::Subtract, Op::Intersect}) {
            s->setActivePath(0);
            s->selectMask(img::Mask::rect(120, 80, {10, 10, 50, 30}), QStringLiteral("Sélection"));
            QTimer::singleShot(0, qApp, [op] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                dlg->findChild<QButtonGroup*>()->button(int(op))->setChecked(true);
                dlg->accept();
            });
            w.findChild<QPushButton*>(QStringLiteral("pathMakeSelection"))->click();
            QCOMPARE(label(), QStringLiteral("Modification de la sélection"));
        }
        QVERIFY(s->selectionFromPath(0, 0, true, Op::Add)); // sans la boîte
        QCOMPARE(label(), QStringLiteral("Définir une sélection"));
    }

    // Ajout de bruit monochromatique en Lab : seule la clarté change ; a ciblée seule le reçoit (PhotoCraft #27284)
    void monochromaticNoiseInLab()
    {
        MainWindow w;
        Session* s = w.newDocument(16, 16, false)->session();
        w.command(QStringLiteral("image.mode.lab"))->trigger();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Lab);
        s->fill(img::Rgba8{120, 90, 60, 255}, {}, QStringLiteral("Remplir"));
        const auto read = [&] {
            std::vector<float> v(16 * 16 * 4);
            img::readNative(s->doc().layer(0).pixels, s->doc().color, s->doc().bounds(), v.data());
            return v;
        };
        const auto changed = [&](const std::vector<float>& was) {
            const std::vector<float> now = read();
            std::array<int, 3> n{};
            for (size_t i = 0; i < now.size(); ++i)
                if (i % 4 < 3) n[i % 4] += now[i] != was[i];
            return n;
        };
        const auto noise = [&] {
            QTimer::singleShot(0, &w, [] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                for (auto* box : dlg->findChildren<QCheckBox*>())
                    if (box->text() == QStringLiteral("Monochromatique")) box->setChecked(true);
                dlg->accept();
            });
            w.command(QStringLiteral("filter.noise.addNoise"))->trigger();
        };
        const std::vector<float> start = read();
        noise();
        std::array<int, 3> n = changed(start);
        QVERIFY(n[0] > 100 && n[1] == 0 && n[2] == 0);
        s->undo();
        s->selectChannel(1, false);
        noise();
        n = changed(start);
        QVERIFY(n[0] == 0 && n[1] > 100 && n[2] == 0);
        s->setUnsaved(false);
    }

    // La carte d'un outil attend 1,2 s que le pointeur s'arrête ; un appui l'annule (PhotoCraft #28434)
    void toolCardDelay()
    {
        ToolState tools;
        QMainWindow w;
        auto* bar = new ToolBox(&tools);
        w.addToolBar(Qt::LeftToolBarArea, bar);
        w.resize(400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QToolTip::hideText();
        QTRY_VERIFY(!QToolTip::isVisible());
        auto* timer = bar->findChild<QTimer*>(QStringLiteral("toolCardTimer"));
        QVERIFY(timer);
        QToolButton* tool = nullptr;
        for (auto* b : bar->extrasButton()->parentWidget()->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly))
            if (b->isCheckable() && b != bar->quickMaskButton()) tool = b;
        QVERIFY(tool);
        bar->setGroupsOnHover(false); // un volet ouvert sous le pointeur tient lieu de carte
        const QPointF at(5, 5);
        QEnterEvent in(at, at, tool->mapToGlobal(at));
        QCoreApplication::sendEvent(tool, &in);
        QVERIFY(timer->isActive());
        QCOMPARE(timer->interval(), 1200);
        QHelpEvent help(QEvent::ToolTip, at.toPoint(), tool->mapToGlobal(at.toPoint())); // celle de Qt, plus tôt, ne montre rien
        QCoreApplication::sendEvent(tool, &help);
        QVERIFY(!QToolTip::isVisible());
        timer->start(0);
        QTRY_VERIFY(QToolTip::isVisible());
        QCOMPARE(QToolTip::text(), tool->toolTip());
        QToolTip::hideText();
        QTRY_VERIFY(!QToolTip::isVisible());
        QCoreApplication::sendEvent(tool, &in);
        QVERIFY(timer->isActive());
        QTest::mousePress(tool, Qt::LeftButton);
        QVERIFY(!timer->isActive());
        QTest::mouseRelease(tool, Qt::LeftButton);
    }

    // Un rayon tapé au centième s'arrondit au dixième (PhotoCraft #30276, #32361) ; l'angle d'un flou directionnel se replie entre
    // −90° et 90° (#31150)
    void typedFilterFields()
    {
        const QStringList keys{QStringLiteral("filter/gaussianRadius"), QStringLiteral("filter/unsharpRadius"), QStringLiteral("filter/motionAngle")};
        const auto forget = [&] { for (const QString& key : keys) QSettings().remove(key); };
        forget();
        const auto clean = qScopeGuard(forget);
        MainWindow w;
        Session* s = w.newDocument(40, 30, true)->session();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 8, 8}, {200, 30, 30, 255});
        // Le champ de rang index reçoit text, touche par touche ; OK le retient sous key
        const auto typed = [&](const char* command, int index, const QString& text, const QString& key) {
            QTimer::singleShot(0, [&, index, text] {
                auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* field = dlg->findChildren<QDoubleSpinBox*>().at(index);
                auto* edit = field->findChild<QLineEdit*>();
                edit->selectAll();
                QTest::keyClicks(edit, text);
                field->interpretText();
                dlg->accept();
            });
            w.command(QLatin1String(command))->trigger();
            return QSettings().value(key).toDouble();
        };
        const QString point(QLocale().decimalPoint());
        for (const auto& [text, want] : {std::pair{"2.55", 2.6}, {"3.15", 3.2}, {"4.05", 4.1}, {"2.54", 2.5}, {"3.67", 3.7}, {"5.2", 5.2}, {"7", 7.}}) {
            const QString t = QString::fromLatin1(text).replace(QLatin1Char('.'), point);
            QCOMPARE(typed("filter.blur.gaussianBlur", 0, t, keys[0]), want);
            QCOMPARE(typed("filter.sharpen.unsharpMask", 1, t, keys[1]), want);
        }
        for (const auto& [angle, want] : {std::pair{91, -89}, {135, -45}, {180, 0}, {200, 20}, {270, 90}, {360, 0}, {-91, 89}, {-270, -90}, {90, 90}, {-90, -90}, {30, 30}})
            QCOMPARE(typed("filter.blur.motionBlur", 0, QString::number(angle), keys[2]), double(want));
    }

    // Edition › Remplir et ses touches écrivent la couleur telle que choisie en Lab ou en CMJN (PhotoCraft #25356, #4196) : elle
    // suit l'échange des deux couleurs et revient après une visite au masque ; une autre couleur l'oublie
    void fillWritesThePickedValues()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        ToolState& t = w.tools();
        ColorWell* well = nullptr;
        for (ColorWell* c : w.findChildren<ColorWell*>())
            if (c->isVisible() && !qobject_cast<ColorPanel*>(c->parentWidget())) well = c;
        QVERIFY(well);
        // Une boîte fermée, les touches doivent revenir à la fenêtre
        const auto keysBack = [&] {
            w.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&w));
        };
        // Le sélecteur du carré de premier plan : ces champs, puis OK ; rend ce qu'ils montraient à l'ouverture
        const auto pick = [&](std::initializer_list<std::pair<const char*, int>> fields) {
            QList<int> before;
            QTimer::singleShot(0, [&] {
                auto* d = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                for (const auto& [name, value] : fields) {
                    auto* spin = d->findChild<QSpinBox*>(QLatin1String(name));
                    before << spin->value();
                    spin->setValue(value);
                }
                d->accept();
            });
            QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(8, 8));
            keysBack();
            return before;
        };
        const auto at = [&] {
            const img::Layer& l = *s->doc().activeLayer();
            std::array<float, 5> px{};
            img::readNative(l.pixels, s->doc().color, {10 - l.x, 10 - l.y, 1, 1}, px.data());
            return px;
        };
        const auto shows = [&](std::array<float, 4> want, size_t n) {
            const auto px = at();
            for (size_t i = 0; i < n; ++i)
                if (std::abs(px[i] - want[i]) > 0.004f) return false;
            return true;
        };
        const std::array<float, 4> violet{0.5f, 228 / 255.f, 28 / 255.f, 0};
        const auto convert = [&](img::ColorMode mode) {
            QVERIFY(img::convertMode(s->doc(), mode, true, "Fond"));
            s->addLayer();
            emit s->layersChanged();
            QApplication::processEvents();
        };
        convert(img::ColorMode::Lab);
        pick({{"pickerLabL", 50}, {"pickerLabA", 100}, {"pickerLabB", -100}});
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        QVERIFY(shows(violet, 3));
        QCOMPARE(pick({{"pickerLabL", 50}}), QList<int>{50}); // rouverte, la boîte montre les valeurs choisies
        QTest::keyClick(&w, Qt::Key_X);
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        QVERIFY(!shows(violet, 3));
        QVERIFY(t.showColorPair(ToolState::ColorPair::Mask) && !t.pickedValues(true, img::ColorMode::Lab));
        QVERIFY(t.showColorPair(ToolState::ColorPair::Pixels));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::ControlModifier);
        QVERIFY(shows(violet, 3));
        // Edition › Remplir, « Couleur… » : la boîte garde aussi les valeurs choisies, et les montre à la fois suivante
        for (const bool again : {false, true}) {
            s->undo();
            QVERIFY(!shows(violet, 3));
            QTimer::singleShot(0, [again] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                auto* contents = d->findChild<QComboBox*>();
                const int row = contents->findText(QStringLiteral("Couleur…"));
                contents->setCurrentIndex(row);
                QTimer::singleShot(0, [again] {
                    auto* p = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                    QVERIFY(p);
                    for (const auto& [name, value] : {std::pair{"pickerLabL", 50}, {"pickerLabA", 100}, {"pickerLabB", -100}}) {
                        auto* spin = p->findChild<QSpinBox*>(QLatin1String(name));
                        if (again) QCOMPARE(spin->value(), value);
                        else spin->setValue(value);
                    }
                    p->accept();
                });
                emit contents->activated(row);
                d->accept();
            });
            w.command(QStringLiteral("edit.fill"))->trigger();
            keysBack();
            QVERIFY(shows(violet, 3));
        }
        // Edition › Remplir, avec l'arrière-plan
        s->undo();
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            auto* contents = d->findChild<QComboBox*>();
            contents->setCurrentIndex(contents->findText(QStringLiteral("Couleur d'arrière-plan")));
            d->accept();
        });
        w.command(QStringLiteral("edit.fill"))->trigger();
        keysBack();
        QVERIFY(shows(violet, 3));
        QTest::keyClick(&w, Qt::Key_D);
        QVERIFY(!t.pickedValues(false, img::ColorMode::Lab) && !t.pickedValues(true, img::ColorMode::Lab));
        // Les curseurs CMJN du panneau Couleur
        convert(img::ColorMode::Cmyk);
        auto* panel = w.findChild<ColorPanel*>();
        QVERIFY(panel);
        const auto mode = panel->mode();
        panel->setMode(ColorPanel::CmykSliders);
        const auto back = qScopeGuard([&] { panel->setMode(mode); });
        const auto inks = panel->findChildren<QSpinBox*>();
        QCOMPARE(inks.size(), 4);
        for (int i = 0; i < 4; ++i) inks[i]->setValue(i == 0 ? 100 : 0);
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        QVERIFY(shows({1, 0, 0, 0}, 4));
        t.foreground = Qt::red; // une autre couleur
        QVERIFY(!t.pickedValues(false, img::ColorMode::Cmyk));
        t.resetColors();
    }

    // Baguette sur un calque Lab ou CMJN 8 bits : la Tolérance se mesure sur les couches du document, strictement (PhotoCraft
    // #11785). Dix gris de 40 px à partir de x = 100 (100, 105, … 145), ou les encres mesurées sur Photoshop.
    void wandMeasuresDocumentChannels()
    {
        const std::array<std::array<int, 4>, 10> inks{{{111, 138, 139, 169}, {114, 141, 143, 176}, {117, 144, 145, 182}, {121, 148, 149, 188}, {124, 150, 152, 194},
                                                       {127, 154, 155, 200}, {131, 158, 158, 206}, {135, 161, 161, 210}, {139, 164, 164, 215}, {143, 167, 167, 220}}};
        const auto ramp = [&](img::ColorMode mode, img::SampleType sample, bool exactInks = false) {
            img::Document d(500, 8);
            d.addLayer("Fond");
            for (int k = 0; k < 10; ++k) {
                const auto v = static_cast<uint8_t>(100 + 5 * k);
                d.layer(0).pixels.fillRect({100 + 40 * k, 0, 40, 8}, {v, v, v, 255});
            }
            if (sample != img::SampleType::U8) img::convertDepth(d, sample, false, "Fond", "Fusion");
            if (mode != img::ColorMode::Rgb) img::convertMode(d, mode, false, "Fond");
            for (int k = 0; exactInks && k < 10; ++k) {
                std::vector<float> px;
                for (int i = 0; i < 40 * 8; ++i) {
                    for (const int v : inks[static_cast<size_t>(k)]) px.push_back(static_cast<float>(v) / 255);
                    px.push_back(1);
                }
                img::writeNative(d.layer(0).pixels, *d.layer(0).pixels.color(), {100 + 40 * k, 0, 40, 8}, px.data());
            }
            return std::make_unique<Session>(std::move(d), QStringLiteral("Baguette"));
        };
        // Colonne qui suit la dernière prise, la première étant toujours x = 100
        const auto reach = [](Session& s, int tolerance, int x = 105, int size = 1, bool contiguous = true, bool all = false) {
            s.magicWand({x, 1}, size, tolerance, contiguous, false, all, img::Mask::Op::Replace);
            const img::Rect r = s.doc().selection().bounds();
            return r.empty() || r.x != 100 ? -1 : r.right();
        };
        using M = img::ColorMode;
        using T = img::SampleType;
        const auto lab = ramp(M::Lab, T::U8);
        QCOMPARE(reach(*lab, 5), 140);
        QCOMPARE(reach(*lab, 32), 380);
        QCOMPARE(reach(*lab, 16), 220); // un pas de 16 niveaux de clarté : pas pris
        QCOMPARE(reach(*lab, 0), 140);
        QCOMPARE(reach(*lab, 1), 140);
        QCOMPARE(reach(*lab, 32, 105, 1, false), 380);
        QCOMPARE(reach(*lab, 5, 105, 1, true, true), 180); // tous les calques : l'image en RVB, comme avant
        // Taille d'échantillonnage : la moyenne se fait dans ces mêmes couches
        QCOMPARE(reach(*lab, 4, 139), 140);
        QVERIFY(reach(*lab, 4, 139, 3) > 140);
        // Seule la couche a visée : tous les gris s'y valent
        lab->selectChannel(1, false);
        QVERIFY(lab->magicWand({105, 1}, 1, 0, true, false, false, img::Mask::Op::Replace));
        QCOMPARE(lab->doc().selection().bounds().right(), 500);

        const auto cmyk = ramp(M::Cmyk, T::U8, true);
        QCOMPARE(reach(*cmyk, 0), 140);
        QCOMPARE(reach(*cmyk, 5), 140);
        QCOMPARE(reach(*cmyk, 32), 340);
        QCOMPARE(reach(*cmyk, 32, 105, 1, false), 340);

        // RVB et gris à toute profondeur, Lab 16 bits : comme avant
        for (const auto& [mode, sample] : {std::pair{M::Rgb, T::U8}, std::pair{M::Rgb, T::U16}, std::pair{M::Grayscale, T::U8}, std::pair{M::Lab, T::U16}}) {
            const auto other = ramp(mode, sample);
            QCOMPARE(reach(*other, 5), 180);
            QCOMPARE(reach(*other, 32), 380);
        }
    }

    // Diffusion s'ouvre avec la case Aperçu du dernier OK ; Annuler ne la retient pas (PhotoCraft #29475)
    void diffusePreview()
    {
        const auto forget = [] { QSettings().remove(QStringLiteral("filter/diffusePreview")); };
        forget();
        const auto clean = qScopeGuard(forget);
        MainWindow w;
        w.newDocument(40, 30, true);
        const auto open = [&](bool set, bool accept) {
            bool was = false;
            QTimer::singleShot(0, [&, set, accept] {
                auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                was = dlg->previewBox()->isChecked();
                dlg->previewBox()->setChecked(set);
                if (accept) dlg->accept();
                else dlg->reject();
            });
            w.command(QStringLiteral("filter.stylize.diffuse"))->trigger();
            return was;
        };
        QVERIFY(open(false, false));
        QVERIFY(open(false, true));
        QVERIFY(!open(true, false));
        QVERIFY(!open(true, true));
        QVERIFY(open(true, false));
        // Tel que les versions précédentes l'ont écrit, une fois relu du disque
        QSettings().setValue(QStringLiteral("filter/diffusePreview"), QStringLiteral("true"));
        QVERIFY(open(true, false));
        QSettings().setValue(QStringLiteral("filter/diffusePreview"), QStringLiteral("false"));
        QVERIFY(!open(true, false));
    }

    void toolbarColumns()
    {
        const QString key = QStringLiteral("toolbar/columns");
        const QVariant before = QSettings().value(key);
        const auto restore = qScopeGuard([&] { if (before.isValid()) QSettings().setValue(key, before); else QSettings().remove(key); });
        QSettings().remove(key);
        ToolState tools;
        QMainWindow w;
        auto* bar = new ToolBox(&tools);
        w.addToolBar(Qt::LeftToolBarArea, bar);
        w.setCentralWidget(new QWidget);
        w.resize(1000, 1150);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* arrow = bar->findChild<QToolButton*>(QStringLiteral("toolbarColumns"));
        QVERIFY(arrow);
        auto* rail = bar->extrasButton()->parentWidget();
        const auto columns = [&] {
            QSet<int> x;
            for (auto* b : rail->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly))
                if (b->isCheckable() && b != bar->quickMaskButton()) x.insert(b->x());
            return x.size();
        };
        const auto fits = [&] {
            if (!rail->isVisible() || !bar->rect().contains(rail->geometry())) return false;
            QRegion occupied;
            int groups = 0;
            for (auto* b : rail->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!b->isVisible() || !rail->rect().contains(b->geometry()) || occupied.intersects(b->geometry())) return false;
                occupied += b->geometry();
                if (b->isCheckable() && b != bar->quickMaskButton()) ++groups;
            }
            return groups == bar->groupCount();
        };
        const auto capture = [&](const QString& name) {
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) bar->grab().save(dir + name);
        };
        QTRY_COMPARE(columns(), 1);
        QTRY_VERIFY(fits());
        capture(QStringLiteral("/outils-haut.png"));
        const int narrow = bar->width();
        // Les carrés de couleur grandissent d'environ une fois et demie à deux colonnes, centrés (PhotoCraft #27035)
        auto* well = rail->findChild<ColorWell*>();
        QVERIFY(well && !well->large());
        const QSize small = well->size();
        w.resize(1000, 520);
        QTRY_VERIFY(columns() >= 2 && bar->width() > narrow);
        QTRY_VERIFY(fits());
        capture(QStringLiteral("/outils-bas.png"));
        QVERIFY(!QSettings().contains(key));
        w.resize(1000, 320);
        QTRY_VERIFY(columns() > 2);
        QTRY_VERIFY(fits());
        capture(QStringLiteral("/outils-tres-bas.png"));
        const QString tip = arrow->toolTip();
        QTest::mouseClick(arrow, Qt::LeftButton);
        QVERIFY(arrow->toolTip() != tip);
        QCOMPARE(QSettings().value(key).toInt(), 2);
        QVERIFY(columns() > 2);
        w.resize(1000, 1150);
        QTRY_COMPARE(columns(), 2);
        QTRY_VERIFY(fits());
        capture(QStringLiteral("/outils-deux-colonnes.png"));
        {
            // Le mode Masque a sa rangée, au début ; le mode d'affichage la suivante, dans l'axe de la même colonne (#32153)
            auto* screen = rail->findChild<QToolButton*>(QStringLiteral("screenMode"));
            const QToolButton* first = nullptr;
            for (auto* b : rail->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly))
                if (b->isCheckable() && b != bar->quickMaskButton() && (!first || b->x() < first->x())) first = b;
            QVERIFY(screen && first);
            QCOMPARE(bar->quickMaskButton()->x(), first->x());
            QCOMPARE(screen->x(), first->x());
            QVERIFY(screen->y() > bar->quickMaskButton()->geometry().bottom());
        }
        QVERIFY(well->large() && well->width() > small.width() * 1.3 && well->width() < small.width() * 1.7);
        QVERIFY(rail->rect().contains(well->geometry()) && std::abs(well->geometry().center().x() - rail->rect().center().x()) <= 1);
        QVERIFY(well->geometry().bottom() < bar->quickMaskButton()->y());
        // La Pipette prélève sous le clic : le coin de l'arrière-plan agrandi répond, puis la flèche et les couleurs par défaut
        tools.tool = Tool::Eyedropper;
        tools.foreground = Qt::red;
        tools.background = Qt::blue;
        QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(well->width() - 7, well->height() - 7));
        QCOMPARE(tools.foreground, QColor(Qt::blue));
        QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(well->width() - 9, 7));
        QCOMPARE(tools.foreground, QColor(Qt::red));
        QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(7, well->height() - 9));
        QCOMPARE(tools.foreground, QColor(Qt::black));
        QTest::mouseClick(arrow, Qt::LeftButton);
        QTRY_COMPARE(columns(), 1);
        QCOMPARE(well->size(), small);
        QTRY_COMPARE(bar->width(), narrow);
        QCOMPARE(arrow->toolTip(), tip);
        // Une barre personnalisée peut avoir une case par outil. Le repli ne touche ni les groupes ni l'outil actif.
        ToolbarLayout split;
        for (const auto& group : toolGroups())
            for (const auto tool : group) split.groups.push_back({tool});
        w.resize(1000, 480);
        bar->setToolbarLayout(split);
        QTRY_VERIFY(columns() > 2 && fits());
        QVERIFY(bar->toolbarLayout() == split);
        bar->setCurrent(Tool::Zoom);
        const auto selected = [&]() -> QToolButton* {
            for (auto* b : rail->findChildren<QToolButton*>())
                if (b->isChecked() && b != bar->quickMaskButton()) return b;
            return nullptr;
        };
        auto* zoom = selected();
        QVERIFY(zoom);
        w.resize(1000, 980);
        QTRY_VERIFY(fits());
        QCOMPARE(selected(), zoom);
    }

    void customizeToolbar()
    {
        QSettings().remove(QStringLiteral("toolbar"));
        MainWindow w;
        w.show();
        QCOMPARE(w.toolBox()->groupCount(), int(toolGroups().size()));
        // Cadre mis de côté, Main rangée dans le groupe du Zoom
        ToolbarLayout l = ToolbarLayout::defaults();
        l.groups.erase(std::find(l.groups.begin(), l.groups.end(), std::vector<Tool>{Tool::Frame}));
        l.extras.push_back(Tool::Frame);
        auto hand = std::find_if(l.groups.begin(), l.groups.end(), [](const auto& g) { return g.front() == Tool::Hand; });
        hand->erase(hand->begin());
        std::find(l.groups.begin(), l.groups.end(), std::vector<Tool>{Tool::Zoom})->push_back(Tool::Hand);
        w.setToolbarLayout(l);
        QCOMPARE(w.toolBox()->groupCount(), int(toolGroups().size()) - 1);
        // Le bouton « … » : Modifier la barre d'outils…, puis les outils supplémentaires
        QStringList entries;
        for (QAction* a : w.toolBox()->extrasButton()->menu()->actions())
            if (!a->isSeparator()) entries << a->text().section(QLatin1Char('\t'), 0, 0); // la lettre suit le nom
        QCOMPARE(entries, (QStringList{QStringLiteral("Modifier la barre d'outils…"), toolName(Tool::Frame)}));
        // Enregistrée : une nouvelle fenêtre la reprend
        {
            MainWindow other;
            QCOMPARE(other.toolBox()->toolbarLayout(), l);
        }
        // La boîte : Effacer les outils, Restaurer les valeurs par défaut, et la remise en forme après un dépôt
        ToolbarDialog dlg(l, nullptr);
        {
            QStringList rows;
            for (QTreeWidget* list : dlg.findChildren<QTreeWidget*>())
                for (QTreeWidgetItemIterator it(list); *it; ++it) rows << (*it)->text(0) + QLatin1Char(' ') + (*it)->text(1);
            QVERIFY(rows.contains(toolName(Tool::SingleRowMarquee) + QStringLiteral(" -"))); // sans lettre : « - »
        }
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            dlg.show();
            dlg.grab().save(out + QStringLiteral("/barre-outils.png"));
            w.resize(900, 900);
            QApplication::processEvents();
            w.toolBox()->grab().save(out + QStringLiteral("/barre-outils-fenetre.png"));
        }
        QCOMPARE(dlg.toolbarLayout(), l);
        QCOMPARE(dlg.extrasList()->topLevelItemCount(), 1);
        dlg.findChild<QPushButton*>(QStringLiteral("toolbarClear"))->click();
        QVERIFY(dlg.toolbarLayout().groups.empty());
        QCOMPARE(dlg.extrasList()->topLevelItemCount(), 72); // tous les outils
        dlg.findChild<QPushButton*>(QStringLiteral("toolbarRestore"))->click();
        QCOMPARE(dlg.toolbarLayout(), ToolbarLayout::defaults());
        // Un outil déposé sur un autre dans les outils supplémentaires : la liste reste plate
        QTreeWidgetItem* move = dlg.toolsList()->takeTopLevelItem(0); // Déplacement et Plan de travail
        dlg.extrasList()->addTopLevelItem(move);
        QVERIFY(QMetaObject::invokeMethod(&dlg, [&] { dlg.setToolbarLayout(dlg.toolbarLayout()); }));
        QCOMPARE(dlg.toolbarLayout().extras, (std::vector<Tool>{Tool::Move, Tool::Artboard}));
        QCOMPARE(dlg.extrasList()->topLevelItemCount(), 2);
        // La commande ouvre la boîte ; Annuler ne change rien
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<ToolbarDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            d->reject();
        });
        w.command(QStringLiteral("edit.toolbar"))->trigger();
        QCOMPARE(w.toolBox()->toolbarLayout(), l);
        w.setToolbarLayout(ToolbarLayout::defaults());
        QVERIFY(!QSettings().contains(QStringLiteral("toolbar/groups"))); // par défaut : rien d'enregistré
    }

    // Lettre d'un outil masqué dans la barre d'outils (PhotoCraft #12594)
    void hiddenToolLetters()
    {
        MainWindow w;
        w.show();
        const auto restore = qScopeGuard([&] { w.setToolbarLayout(ToolbarLayout::defaults()); });
        const auto hide = [&](std::vector<Tool> tools, bool off) {
            ToolbarLayout l = ToolbarLayout::defaults();
            for (auto& g : l.groups) std::erase_if(g, [&](Tool t) { return std::find(tools.begin(), tools.end(), t) != tools.end(); });
            std::erase_if(l.groups, [](const auto& g) { return g.empty(); });
            l.extras = std::move(tools);
            l.extrasKeysOff = off;
            w.setToolbarLayout(l);
        };
        const auto key = [&](char k, bool shift = false) {
            w.toolBox()->selectByKey(k, shift);
            return w.tools().tool;
        };
        for (const bool shiftSwitch : {true, false}) {
            w.toolBox()->shiftKeyForSwitch = shiftSwitch;
            w.setTool(Tool::Lasso);
            w.setTool(Tool::MagneticLasso);
            hide({Tool::MagneticLasso}, true);
            w.setTool(Tool::Move);
            QCOMPARE(key('L'), Tool::Move); // le dernier lasso employé est masqué : rien
            hide({Tool::MagneticLasso}, false);
            QCOMPARE(key('L'), Tool::MagneticLasso); // sans la case, il garde sa lettre
        }
        w.toolBox()->shiftKeyForSwitch = true;
        // Maj + lettre ne passe que par les outils montrés ; d'un outil masqué, au premier
        hide({Tool::PolygonLasso}, true);
        w.setTool(Tool::PolygonLasso);
        std::vector<Tool> shown;
        for (const auto& g : w.toolBox()->toolbarLayout().groups)
            for (Tool t : g)
                if (toolInfo(t).done && toolBindings(t).contains(QStringLiteral("L"))) shown.push_back(t);
        QVERIFY(shown.size() >= 2 && std::find(shown.begin(), shown.end(), Tool::PolygonLasso) == shown.end());
        for (Tool t : shown) QCOMPARE(key('L', true), t);
        QCOMPARE(key('L', true), shown.front());
        // La lettre seule, d'un outil masqué : le dernier outil montré
        w.setTool(Tool::MagneticLasso);
        w.setTool(Tool::PolygonLasso);
        QCOMPARE(key('L'), Tool::MagneticLasso);
        // Tous masqués : ni la lettre ni Maj + lettre
        hide({Tool::Frame}, true);
        w.setTool(Tool::Move);
        QCOMPARE(key('K'), Tool::Move);
        QCOMPARE(key('K', true), Tool::Move);
        hide({Tool::Frame}, false);
        QCOMPARE(key('K'), Tool::Frame);
        // La case de la boîte : prise par Terminé et par le fichier .tbr, éteinte par Restaurer
        hide({Tool::Frame}, true);
        QCOMPARE(ToolbarLayout::load(), w.toolBox()->toolbarLayout());
        ToolbarDialog dlg(w.toolBox()->toolbarLayout(), nullptr);
        auto* box = dlg.findChild<QCheckBox*>(QStringLiteral("toolbarExtrasKeysOff"));
        QVERIFY(box && box->isChecked());
        QTemporaryDir dir;
        const QString preset = dir.filePath(QStringLiteral("barre.tbr"));
        QVERIFY(dlg.savePreset(preset));
        dlg.findChild<QPushButton*>(QStringLiteral("toolbarRestore"))->click();
        QVERIFY(!box->isChecked() && !dlg.toolbarLayout().extrasKeysOff);
        QVERIFY(dlg.loadPreset(preset));
        QVERIFY(box->isChecked());
    }

    // « Afficher : » dans Personnaliser la barre d'outils : la barre suit tout de suite, Annuler la rend, Terminé enregistre ; un
    // préréglage chargé attend Terminé (PhotoCraft #28257)
    void toolbarShowRow()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto restore = qScopeGuard([&] { w.setToolbarLayout(ToolbarLayout::defaults()); });
        ToolBox* bar = w.toolBox();
        const std::vector<QWidget*> items{bar->extrasButton(), bar->colorWell(), bar->quickMaskButton(), bar->findChild<QToolButton*>(QStringLiteral("screenMode"))};
        const auto drawn = [&] {
            QString s;
            for (const QWidget* i : items) s += QLatin1Char(i->isHidden() ? '0' : '1');
            return s;
        };
        QCOMPARE(drawn(), QStringLiteral("1111"));
        QTemporaryDir dir;
        const QString preset = dir.filePath(QStringLiteral("barre.tbr"));
        const auto open = [&](const std::function<void(ToolbarDialog&)>& run) {
            bool done = false;
            QTimer::singleShot(0, &w, [&] {
                auto* d = qobject_cast<ToolbarDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                run(*d);
                done = true;
            });
            w.command(QStringLiteral("edit.toolbar"))->trigger();
            return done;
        };
        const auto toggle = [](ToolbarDialog& d, int k) { d.findChild<QToolButton*>(QStringLiteral("toolbarShow%1").arg(k))->click(); };
        QVERIFY(open([&](ToolbarDialog& d) {
            auto* keys = d.findChild<QCheckBox*>(QStringLiteral("toolbarExtrasKeysOff"));
            toggle(d, 2);
            QCOMPARE(drawn(), QStringLiteral("1101"));
            toggle(d, 0);
            QCOMPARE(drawn(), QStringLiteral("0101"));
            QVERIFY(keys->isChecked() && !keys->isEnabled()); // sans « … », les outils supplémentaires n'ont plus de touche
            QVERIFY(d.savePreset(preset));
            toggle(d, 0);
            QVERIFY(!keys->isChecked() && keys->isEnabled());
            d.findChild<QPushButton*>(QStringLiteral("toolbarRestore"))->click();
            QCOMPARE(drawn(), QStringLiteral("1111"));
            toggle(d, 1);
            QCOMPARE(drawn(), QStringLiteral("1011"));
            QVERIFY(!QSettings().contains(QStringLiteral("toolbar/hidden")));
            d.reject();
        }));
        QCOMPARE(drawn(), QStringLiteral("1111"));
        QCOMPARE(bar->toolbarLayout(), ToolbarLayout::defaults());
        QVERIFY(open([&](ToolbarDialog& d) {
            QVERIFY(d.loadPreset(preset));
            QCOMPARE(drawn(), QStringLiteral("1111"));
            d.accept();
        }));
        QCOMPARE(drawn(), QStringLiteral("0101"));
        QCOMPARE(ToolbarLayout::load(), bar->toolbarLayout());
    }

    // Pastilles de la barre d'outils en gris (PhotoCraft #18311, #17567, #17490)
    void grayToolSwatches()
    {
        MainWindow w;
        w.show();
        const img::ColorSettings kept = img::colorSettings();
        const auto restore = qScopeGuard([&] { img::colorSettings() = kept; });
        img::colorSettings() = {};
        Session* s = w.newDocument(8, 8, true)->session();
        const auto shows = [&](QColor fg, QColor bg, int a, int b) {
            w.tools().foreground = fg;
            w.tools().background = bg;
            auto* well = w.toolBox()->colorWell();
            const QImage shot = well->grab().toImage();
            const double k = shot.devicePixelRatio();
            const QColor f = shot.pixelColor((QPointF(8, 8) * k).toPoint()), g = shot.pixelColor((QPointF(36, 36) * k).toPoint());
            if (f == QColor(a, a, a) && g == QColor(b, b, b)) return true;
            qWarning() << fg << bg << "->" << f << g << "attendu" << a << b;
            return false;
        };
        const auto plain = [&] {
            w.tools().foreground = Qt::blue;
            const QImage shot = w.toolBox()->colorWell()->grab().toImage();
            return shot.pixelColor((QPointF(8, 8) * shot.devicePixelRatio()).toPoint()) == QColor(Qt::blue);
        };
        QVERIFY(plain());
        // Une seule couche de couleur : le niveau que la couleur y écrit
        for (int c = 0; c < 3; ++c) {
            s->selectChannel(c, false);
            QVERIFY(shows(QColor(0, 0, 255), QColor(255, 255, 0), 40, 233));
        }
        QVERIFY(shows(QColor(220, 30, 30), QColor(255, 255, 0), 110, 233));
        s->selectChannel(0, false);
        s->selectChannel(1, true);
        QVERIFY(plain());
        s->selectChannel(-1, false);
        QVERIFY(plain());
        // Mode Masque et masque de fusion : le même niveau (PhotoCraft #27758) ; en 16 bits, la luminance
        s->toggleQuickMask();
        QVERIFY(shows(Qt::white, Qt::black, 255, 0));
        QVERIFY(shows(QColor(0, 0, 255), QColor(255, 255, 0), 40, 233));
        s->doc().color.format.sample = img::SampleType::U16;
        QVERIFY(!plain() && !shows(QColor(0, 0, 255), QColor(255, 255, 0), 40, 233));
        s->doc().color.format.sample = img::SampleType::U8;
        s->toggleQuickMask();
        QVERIFY(plain());
        // Bitmap : les gris relevés par PhotoCraft
        s->doc().color.format.mode = img::ColorMode::Bitmap;
        QVERIFY(shows(QColor(255, 0, 0), QColor(0, 0, 255), 129, 70));
        QVERIFY(shows(QColor(0, 255, 0), QColor(255, 255, 0), 221, 248));
        QVERIFY(shows(QColor(128, 128, 128), QColor(64, 64, 64), 128, 64));
        QVERIFY(shows(QColor(220, 30, 30), QColor(200, 200, 200), 115, 200));
        QVERIFY(shows(QColor(0, 255, 255), QColor(255, 0, 255), 229, 145));
        QVERIFY(shows(QColor(160, 40, 90), QColor(30, 90, 60), 89, 79));
        QCOMPARE(w.tools().foreground, QColor(160, 40, 90)); // la couleur ne change pas
        img::colorSettings().gray = "gray-gamma-2.2";
        QVERIFY(shows(QColor(255, 0, 0), QColor(0, 0, 255), 130, 69));
        // Niveaux de gris : ceux du Bitmap en 8 bits (PhotoCraft #27767), les couleurs telles quelles au-delà
        s->doc().color.format.mode = img::ColorMode::Grayscale;
        QVERIFY(shows(QColor(255, 0, 0), QColor(0, 0, 255), 130, 69));
        s->doc().color.format.sample = img::SampleType::U16;
        QVERIFY(plain());
        s->doc().color.format.sample = img::SampleType::U8;
        // Lab 8 bits : une couche porte le gris du Bitmap, comme un masque de fusion. Le mode Masque garde son niveau (#28562).
        s->doc().color.format.mode = img::ColorMode::Lab;
        QVERIFY(plain());
        s->selectChannel(0, false);
        QVERIFY(shows(Qt::red, Qt::blue, 130, 69));
        QCOMPARE(w.tools().foreground, QColor(Qt::red));
        s->doc().color.format.sample = img::SampleType::U16;
        QVERIFY(plain());
        s->doc().color.format.sample = img::SampleType::U8;
        s->selectChannel(1, true);
        QVERIFY(plain());
        s->selectChannel(-1, false);
        s->toggleQuickMask();
        QVERIFY(shows(QColor(220, 30, 30), Qt::black, 87, 0));
        s->toggleQuickMask();
        s->addLayer();
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QVERIFY(s->editingMask() && shows(Qt::red, Qt::blue, 130, 69));
        s->setActiveLayer(0);
        // Bichromie : la couleur que les encres impriment pour son niveau (PhotoCraft #28507 : le vert y est à 171)
        s->doc().color.format.mode = img::ColorMode::Duotone;
        img::DuotoneInk ink{.name = "Orange"};
        ink.color = {0.9f, 0.5f, 0.1f};
        s->doc().color.duotone = std::make_shared<const img::Duotone>(img::Duotone{{ink}, {}});
        s->doc().color.profile = img::IccProfile::builtin("gray-gamma-2.2");
        w.tools().foreground = QColor(0, 200, 0);
        const auto printed = s->doc().color.duotone->render(171 / 255.f);
        const QImage shot = w.toolBox()->colorWell()->grab().toImage();
        const QColor seen = shot.pixelColor((QPointF(8, 8) * shot.devicePixelRatio()).toPoint());
        QVERIFY2(std::abs(seen.redF() - printed[0]) < 2.6 / 255 && std::abs(seen.greenF() - printed[1]) < 2.6 / 255 && std::abs(seen.blueF() - printed[2]) < 2.6 / 255,
                 qPrintable(seen.name()));
        QVERIFY(seen.red() > seen.green() && seen.green() > seen.blue()); // plus le vert
        QCOMPARE(w.tools().foreground, QColor(0, 200, 0));
        s->doc().color.duotone.reset();
        s->doc().color.profile.reset();
        s->doc().color.format.mode = img::ColorMode::Rgb;
    }

    // Propriétés › Transformation pendant une transformation ouverte (PhotoCraft #18645) : un clic dans ses champs garde
    // Entrée, Échap annule toujours
    void propertiesHoldEnter()
    {
        MainWindow w;
        w.resize(1500, 950);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 200);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({50, 50, 100, 80}, {255, 0, 0, 255});
        s->commitText(QStringLiteral("Rouge"));
        w.setTool(Tool::Move);
        auto* props = w.propertiesPanel();
        w.command(QStringLiteral("window.panel.properties"))->setChecked(true);
        QTRY_VERIFY(props->field(QStringLiteral("width")) && props->field(QStringLiteral("width"))->isVisible());
        auto* free = w.command(QStringLiteral("edit.freeTransform"));
        const auto field = [&](Qt::MouseButton button = Qt::LeftButton) {
            auto* f = props->field(QStringLiteral("height"));
            QVERIFY(f && f->isVisible());
            QTest::mouseClick(f, button);
            QApplication::processEvents();
        };
        const auto enter = [&] { QTest::keyClick(canvas, Qt::Key_Return); };
        free->trigger();
        QVERIFY(canvas->isTransforming());
        field();
        QVERIFY(canvas->holdEnter && !props->field(QStringLiteral("height"))->hasFocus());
        enter();
        QVERIFY(canvas->isTransforming());
        // Ctrl + A, un chiffre et Tab aussi : ni sélection, ni opacité, ni panneaux masqués (PhotoCraft #25387)
        const int opacity = s->doc().activeLayer()->opacity;
        QTest::keyClick(canvas, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(canvas, Qt::Key_5);
        QTest::keyClick(canvas, Qt::Key_Tab);
        QTest::qWait(700); // le chiffre attend un éventuel second chiffre
        QVERIFY(canvas->isTransforming() && canvas->holdEnter);
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(int(s->doc().activeLayer()->opacity), opacity);
        QVERIFY(props->isVisible());
        // Un clic d'un autre bouton hors des champs rend Entrée à la boîte
        QTest::mousePress(w.statusBar(), Qt::RightButton);
        QTest::mouseRelease(w.statusBar(), Qt::RightButton);
        QVERIFY(!canvas->holdEnter);
        enter();
        QVERIFY(!canvas->isTransforming());
        // Échap annule ; la boîte suivante repart sans rien retenir
        free->trigger();
        field();
        QVERIFY(canvas->holdEnter);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming() && !canvas->holdEnter);
        free->trigger();
        enter();
        QVERIFY(!canvas->isTransforming());
        // Le clavier passe à un autre champ, ou le panneau se masque : Entrée revient à la boîte
        free->trigger();
        field();
        QFocusEvent in(QEvent::FocusIn, Qt::TabFocusReason);
        QApplication::sendEvent(w.toolBox(), &in);
        QVERIFY(!canvas->holdEnter);
        field();
        QVERIFY(canvas->holdEnter);
        props->hide();
        QVERIFY(!canvas->holdEnter);
        props->show();
        canvas->cancelTransform();
        // Sans transformation, un clic dans un champ y met le curseur comme avant
        QTest::mouseClick(props->field(QStringLiteral("height")), Qt::LeftButton);
        QVERIFY(!canvas->holdEnter);
    }

    void colorLookupExport()
    {
        MainWindow w;
        w.show();
        auto* action = w.command(QStringLiteral("file.export.colorLookupTables"));
        QVERIFY(!action->isEnabled());
        const auto refuse = [&](const QString& why) {
            QVERIFY(action->isEnabled());
            QString message;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (auto* box = qobject_cast<QMessageBox*>(dlg)) message = box->text();
                if (dlg) dlg->reject();
            });
            action->trigger();
            QVERIFY2(message.contains(why), qPrintable(message));
        };
        w.newDocument(20, 20, false);
        refuse(QStringLiteral("arrière-plan"));
        CanvasWidget* c = w.newDocument(20, 20, true);
        refuse(QStringLiteral("calque de réglage"));
        c->session()->newAdjustmentLayer(img::Adjustment{}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        QVERIFY(w.command(QStringLiteral("file.export.colorLookupTables"))->isEnabled());
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("negatif.CUBE"));
        QVERIFY(w.exportColorLookup({file}, 2, QStringLiteral("Négatif"), QString()));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        QVERIFY(text.startsWith(QStringLiteral("TITLE \"Négatif\"\n")));
        QVERIFY(text.contains(QStringLiteral("LUT_3D_SIZE 2\n")));
        QVERIFY(text.contains(QStringLiteral("DOMAIN_MAX 1.0 1.0 1.0\n1.000000 1.000000 1.000000\n0.000000 1.000000 1.000000\n")));
        QVERIFY(text.endsWith(QStringLiteral("0.000000 0.000000 0.000000\n")));
    }

    void colorLookupExportFormats()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto lastDir = QSettings().value(QStringLiteral("files/lastDir"));
        const auto restore = qScopeGuard([&] {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
            QSettings().remove(QStringLiteral("lut"));
            QSettings().setValue(QStringLiteral("files/lastDir"), lastDir);
        });
        QSettings().setValue(QStringLiteral("files/lastDir"), dir.path());
        MainWindow w;
        w.show();
        auto* session = w.newDocument(20, 20, true)->session();
        session->newAdjustmentLayer(img::Adjustment{}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        const int history = session->history().index();
        const auto base = dir.filePath(QStringLiteral("Été.v2"));
        const auto cube = base + QStringLiteral(".cube"), csp = base + QStringLiteral(".CSP");
        const auto threeDl = base + QStringLiteral(".3DL"), icc = base + QStringLiteral(".ICC");
        const auto read = [](const QString& name) {
            QFile f(name);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        for (const auto& file : {cube, icc}) {
            QFile f(file);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write("avant"), 5);
        }
        // Un échec sur une autre sortie ne tronque pas le fichier existant.
        QString failed;
        QVERIFY(!w.exportColorLookup({cube, csp, dir.filePath("absent/test.icc")}, 7, {}, {}, &failed));
        QCOMPARE(failed, dir.filePath("absent/test.icc"));
        QVERIFY(!w.exportColorLookup({cube, cube}, 7, {}, {}));
        QVERIFY(!w.exportColorLookup({cube, base + ".png"}, 7, {}, {}));
        QCOMPARE(read(cube), QByteArray("avant"));
        QVERIFY(!QFileInfo::exists(csp));

        const auto action = w.command(QStringLiteral("file.export.colorLookupTables"));
        const auto save = [&](QMessageBox::StandardButton answer) {
            bool configured = false, picked = false;
            QStringList prompts;
            QTimer timer;
            connect(&timer, &QTimer::timeout, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (auto* box = qobject_cast<QMessageBox*>(dlg)) {
                    prompts << box->text();
                    if (auto* button = box->button(answer)) button->click();
                    else box->reject();
                } else if (auto* picker = qobject_cast<QFileDialog*>(dlg)) {
                    if (picked) return;
                    picked = true;
                    QTimer::singleShot(3000, picker, &QDialog::reject);
                    QVERIFY(picker->testOption(QFileDialog::DontConfirmOverwrite));
                    auto* name = picker->findChild<QLineEdit*>("fileNameEdit");
                    QVERIFY(name);
                    name->setText(cube);
                    QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
                } else if (!configured) {
                    configured = true;
                    const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                    auto* scope = dlg->findChild<QComboBox*>("lutScope");
                    QVERIFY(scope && scope->count() == 2);
                    QCOMPARE(scope->currentIndex(), 1);
                    auto* grid = dlg->findChild<QDoubleSpinBox*>("lutGrid");
                    auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
                    auto* hint = dlg->findChild<QLabel*>("lutHint");
                    auto* def = dlg->findChild<QCheckBox*>("lutFormatCUBE");
                    QVERIFY(grid && ok && hint && def && def->isChecked());
                    QCOMPARE(grid->minimum(), 7.);
                    QCOMPARE(grid->maximum(), 256.);
                    QCOMPARE(grid->value(), 32.);
                    QCOMPARE(grid->text(), QStringLiteral("32"));
                    def->setChecked(false);
                    QVERIFY(!ok->isEnabled());
                    const auto choices = dlg->findChildren<QCheckBox*>();
                    QCOMPARE(choices.size(), 4);
                    for (auto* box : choices) {
                        QVERIFY(box->isEnabled());
                        box->setChecked(true);
                    }
                    grid->setValue(256);
                    scope->setCurrentIndex(0);
                    QVERIFY(!ok->isEnabled() && hint->text().contains("trop petite"));
                    scope->setCurrentIndex(1);
                    QVERIFY(ok->isEnabled() && hint->isVisible() && hint->text().contains("255") && hint->text().contains("3DL"));
                    if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                        dlg->grab().save(shots + QStringLiteral("/export-tables.png"));
                    grid->setValue(7.6); // gardé tel quel, et 7 points dans la table (PhotoCraft #13749)
                    QCOMPARE(grid->value(), 7.6);
                    QVERIFY(!hint->text().contains("255"));
                    dlg->findChild<QLineEdit*>("lutDescription")->setText(QStringLiteral("Crépuscule"));
                    dlg->findChild<QLineEdit*>("lutCopyright")->setText(QStringLiteral("© Chloé"));
                    ok->click();
                }
            });
            timer.start(10);
            action->trigger();
            QVERIFY(configured && picked);
            QCOMPARE(prompts.size(), 1);
            QVERIFY(prompts.first().contains("Été.v2.cube") && prompts.first().contains("Été.v2.ICC"));
            QVERIFY(!prompts.first().contains(".CSP") && !prompts.first().contains(".3DL"));
        };
        save(QMessageBox::No);
        QCOMPARE(read(cube), QByteArray("avant"));
        QCOMPARE(read(icc), QByteArray("avant"));
        QVERIFY(!QFileInfo::exists(csp) && !QFileInfo::exists(threeDl));
        QVERIFY(!QSettings().contains("lut/formats"));
        save(QMessageBox::Yes);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 4);
        QVERIFY(read(cube).startsWith("TITLE \"Crépuscule\"\n") && read(cube).contains("LUT_3D_SIZE 7\n"));
        QVERIFY(read(csp).startsWith("CSPLUTV100\n3D\n") && read(csp).contains("Copyright © Chloé\n"));
        QVERIFY(read(threeDl).contains("# Crépuscule\n") && read(threeDl).endsWith("0 0 0\n"));
        QCOMPARE(read(icc).mid(12, 12), QByteArray("linkRGB RGB "));
        QCOMPARE(QSettings().value("lut/grid").toDouble(), 7.6);
        QCOMPARE(QSettings().value("lut/copyright").toString(), QStringLiteral("© Chloé"));
        QCOMPARE(QSettings().value("lut/formats").toStringList(), (QStringList{"3DL", "CUBE", "CSP", "ICC"}));
        QCOMPARE(session->history().index(), history);
        // Une sélection mixte ne permet que la pile complète, les réglages de la boîte sont mémorisés.
        session->doc().setLayerSelected(0, true);
        bool shown = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* scope = dlg->findChild<QComboBox*>("lutScope");
            QVERIFY(scope && scope->currentIndex() == 0);
            QVERIFY(!(scope->model()->flags(scope->model()->index(1, 0)) & Qt::ItemIsEnabled));
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>("lutGrid")->value(), 7.6);
            for (auto* choice : dlg->findChildren<QCheckBox*>()) QVERIFY(choice->isChecked());
            shown = true;
        });
        action->trigger();
        QVERIFY(shown);
    }

    void pathsToIllustrator()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 50, true);
        Session* s = c->session();
        QCOMPARE(w.illustratorPathChoices(), QStringList{QStringLiteral("Limites du document")});
        QVERIFY(w.command(QStringLiteral("file.export.pathsToIllustrator"))->isEnabled()); // sans tracé : les limites du document
        img::Path rect;
        img::Subpath sp;
        sp.closed = true;
        sp.knots = {img::Knot::corner(10, 10), img::Knot::corner(20, 10), img::Knot::corner(20, 20)};
        rect.subpaths.push_back(sp);
        QVERIFY(s->workPathFromPath(rect, QStringLiteral("Plume")));
        QCOMPARE(w.illustratorPathChoices().value(2), QStringLiteral("Tracé de travail"));
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("t.ai"));
        QVERIFY(w.exportPathsToIllustrator(1, file));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray text = f.readAll();
        QVERIFY(text.startsWith("%!PS-Adobe-2.0\r%%Creator: Imagine\r%%Title: (t.ai)\r"));
        QVERIFY(text.contains("%%BoundingBox: 0 0 100 50")); // 72 ppp : un pixel, un point
        QVERIFY(text.contains("10.0000 40.0000 m"));
        QVERIFY(w.exportPathsToIllustrator(0, file)); // Limites du document : sans tracé
        f.seek(0);
        f.close();
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(!f.readAll().contains("Path_Begin"));
    }

    void imageStatistics()
    {
        QTemporaryDir dir;
        QStringList paths;
        // Trois images : la médiane retire l'intrus (un pixel rouge sur une seule d'entre elles)
        for (int k = 0; k < 3; ++k) {
            QImage im(k == 2 ? 6 : 4, 4, QImage::Format_RGB32);
            im.fill(QColor(100 + 10 * k, 100, 100));
            if (k == 1) im.setPixel(0, 0, qRgb(255, 0, 0));
            paths << dir.filePath(QStringLiteral("%1.png").arg(k));
            QVERIFY(im.save(paths.last()));
        }
        MainWindow w;
        w.show();
        CanvasWidget* c = w.imageStatistics(paths, MainWindow::stackModeNames().indexOf(QStringLiteral("Médiane")));
        QVERIFY(c);
        const img::Document& d = c->session()->doc();
        QCOMPARE(d.width(), 6); // la plus grande image
        QCOMPARE(d.layerCount(), 1);
        // Un objet dynamique (nommé d'après le calque du haut, le premier fichier) en mode d'empilement Médiane
        QCOMPARE(QString::fromStdString(d.layer(0).name), QStringLiteral("0.png"));
        QVERIFY(d.layer(0).smart && d.layer(0).smart->stackMode == img::StackStat::Median && d.layer(0).smart->contents->layerCount() == 3);
        QCOMPARE(d.layer(0).pixelAt(0, 0), (img::Rgba8{120, 100, 100, 255})); // par couche : rouge 100, 255, 120 → 120 ; vert 100, 0, 100 → 100
        QCOMPARE(d.layer(0).pixelAt(1, 1), (img::Rgba8{110, 100, 100, 255}));
        QCOMPARE(d.layer(0).pixelAt(5, 0), (img::Rgba8{120, 100, 100, 255})); // seule la plus grande image couvre ce pixel
        c = w.imageStatistics(paths, MainWindow::stackModeNames().indexOf(QStringLiteral("Maximum")));
        QCOMPARE(c->session()->doc().layer(0).pixelAt(0, 0), (img::Rgba8{255, 100, 100, 255}));
        c = w.imageStatistics(paths, MainWindow::stackModeNames().indexOf(QStringLiteral("Moyenne")));
        QCOMPARE(c->session()->doc().layer(0).pixelAt(1, 1), (img::Rgba8{110, 100, 100, 255}));
        QVERIFY(w.command(QStringLiteral("file.scripts.statistics"))->isEnabled());
        // La boîte : le mode d'empilement en tête, Moyenne par défaut (PhotoCraft)
        QSettings().remove(QStringLiteral("statistics"));
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Statistiques de l'image"));
            auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("stackMode"));
            QCOMPARE(mode->currentText(), QStringLiteral("Moyenne"));
            QCOMPARE(mode->itemText(0), QStringLiteral("Moyenne"));
            QCOMPARE(mode->itemText(10), QStringLiteral("Entropie"));
            for (int k = 0; k < mode->count(); ++k) QCOMPARE(mode->itemText(k), MainWindow::stackModeNames()[mode->itemData(k).toInt()]);
            // OK et Aligner attendent deux fichiers
            auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            auto* align = dlg->findChild<QCheckBox*>(QStringLiteral("stackAlign"));
            auto* files = dlg->findChild<QListWidget*>();
            QVERIFY(!ok->isEnabled() && !align->isEnabled());
            files->addItem(QStringLiteral("a.png"));
            QVERIFY(!ok->isEnabled());
            files->addItem(QStringLiteral("b.png"));
            QVERIFY(ok->isEnabled() && align->isEnabled());
            dlg->reject();
        });
        w.command(QStringLiteral("file.scripts.statistics"))->trigger();
    }

    // Légendes : styles de la police choisie, corps de 4 à 72 points (PhotoCraft 28e5932a98, 2e91a4ae2d)
    void contactSheetCaption()
    {
        ContactSheetSettings st;
        st.caption = true;
        st.resolution = 72;
        st.fontSize = 200;
        QCOMPARE(contactSheetLayout(st).captionH, 72 * 1.1);
        st.fontSize = 1;
        QCOMPARE(contactSheetLayout(st).captionH, 4 * 1.1);
        ContactSheetDialog dlg(st, false, nullptr);
        auto* font = dlg.findChild<QFontComboBox*>(QStringLiteral("sheetFont"));
        auto* style = dlg.findChild<QComboBox*>(QStringLiteral("sheetFontStyle"));
        auto* size = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("sheetFontSize"));
        QVERIFY(font && style && size);
        QCOMPARE(size->minimum(), 4.0);
        QCOMPARE(size->maximum(), 72.0);
        font->setCurrentFont(QFont(QStringLiteral("DejaVu Sans")));
        const QStringList styles = QFontDatabase::styles(font->currentFont().family());
        QStringList shown;
        for (int i = 0; i < style->count(); ++i) shown << style->itemText(i);
        QCOMPARE(shown, styles.isEmpty() ? QStringList{QStringLiteral("Regular")} : styles);
    }

    // Planche contact II : bornes, changement d'unité, fichier de réglages, OK sans dossier (PhotoCraft 307b3691f7, 65ce7248c8, #13692, #13698)
    void contactSheetSettingsFile()
    {
        ContactSheetSettings s;
        s.folder = QStringLiteral("/images/été");
        s.columns = 4;
        s.width = 12.5;
        s.flatten = true;
        s.fontSize = 9;
        const QString xml = s.toXml();
        QVERIFY(xml.contains(QStringLiteral("<ContactSheetIISettings>")) && xml.contains(QStringLiteral("cols=\"4\"")) && xml.contains(QStringLiteral("horz=\"0.058 in\"")));
        const auto back = ContactSheetSettings::fromXml(xml, ContactSheetSettings());
        QVERIFY(back);
        QCOMPARE(back->folder, s.folder);
        QCOMPARE(back->columns, 4);
        QCOMPARE(back->width, 12.5);
        QVERIFY(back->flatten);
        QCOMPARE(back->fontSize, 9.0);
        QVERIFY(!ContactSheetSettings::fromXml(QStringLiteral("<autre/>"), s));
        // Une valeur que le fichier n'a pas, ou illisible, reste celle de la boîte
        const auto partial = ContactSheetSettings::fromXml(QStringLiteral("<ContactSheetIISettings><thumbnail cols=\"1,5\" rows=\"8\"/></ContactSheetIISettings>"), s);
        QVERIFY(partial && partial->columns == 4 && partial->rows == 8);
        // Mode, profondeur et unité de la résolution vont et viennent par le fichier
        s.mode = 0;
        s.depth = 16;
        s.resolutionPerCm = false;
        const QString xml2 = s.toXml();
        QVERIFY(xml2.contains(QStringLiteral("mode=\"Grayscale\"")) && xml2.contains(QStringLiteral("bitDepth=\"16-bit\"")) &&
                xml2.contains(QStringLiteral("resUnits=\"pixels/inch\"")) && xml2.contains(QStringLiteral("colorProfile=\"Working Gray\"")));
        const auto back2 = ContactSheetSettings::fromXml(xml2, ContactSheetSettings());
        QVERIFY(back2 && back2->mode == 0 && back2->depth == 16 && !back2->resolutionPerCm && back2->resolution == 300);
        // Boîte par défaut (PhotoCraft #13685) : 20,32 × 25,4 cm, 118,11 pixels/cm, RVB 8 bits, aplatie
        ContactSheetDialog dlg(ContactSheetSettings(), false, nullptr);
        auto* width = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("sheetWidth"));
        auto* units = dlg.findChild<QComboBox*>(QStringLiteral("sheetUnits"));
        auto* res = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("sheetResolution"));
        auto* resUnit = dlg.findChild<QComboBox*>(QStringLiteral("sheetResolutionUnit"));
        QCOMPARE(units->count(), 3);
        QCOMPARE(units->currentText(), QStringLiteral("cm"));
        QCOMPARE(width->value(), 20.32);
        QCOMPARE(resUnit->currentIndex(), 1);
        QVERIFY(std::abs(res->value() - 118.11) < 0.001);
        QCOMPARE(dlg.findChild<QComboBox*>(QStringLiteral("sheetMode"))->currentText(), QStringLiteral("Couleurs RVB"));
        QVERIFY(dlg.findChild<QCheckBox*>(QStringLiteral("sheetFlatten"))->isChecked());
        resUnit->setCurrentIndex(0);
        QVERIFY(std::abs(res->value() - 300) < 0.01);
        units->setCurrentIndex(0);
        QCOMPARE(width->maximum(), 96.667);
        QVERIFY(std::abs(width->value() - 8) < 0.001);
        units->setCurrentIndex(2);
        QCOMPARE(width->value(), 2400.0);
        QCOMPARE(width->minimum(), 100.0);
        dlg.findChild<QComboBox*>(QStringLiteral("sheetMode"))->setCurrentIndex(2);
        QCOMPARE(dlg.findChild<QComboBox*>(QStringLiteral("sheetProfile"))->currentText(), QStringLiteral("CMJN de travail"));
        // OK sans dossier : l'alerte, et la boîte reste
        bool alerted = false;
        QTimer::singleShot(0, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                alerted = true;
                box->accept();
            }
        });
        for (QPushButton* b : dlg.findChildren<QPushButton*>())
            if (b->text() == QStringLiteral("OK")) b->click();
        QVERIFY(alerted);
        QCOMPARE(dlg.result(), 0);
    }

    // Accents et jambages d'une légende entre la vignette et le bas de la case (PhotoCraft 97b9e5b6a2)
    void contactSheetTallCaption()
    {
        ContactSheetSettings st;
        st.units = 3;
        st.width = st.height = 400;
        st.resolution = 72;
        st.columns = st.rows = 1;
        st.autoSpacing = false;
        st.vertical = 60;
        st.flatten = false;
        st.fontSize = 60;
        const ContactSheetLayout l = contactSheetLayout(st);
        const auto pages = makeContactSheets({{QStringLiteral("ÉÅjg"), QStringLiteral("a"), {}, [](img::Document& d) {
                                                   d = img::Document(20, 20);
                                                   d.addLayer("a");
                                                   d.layer(0).pixels.fillRect(d.bounds(), {255, 0, 0, 255});
                                                   return true;
                                               }}}, st);
        QCOMPARE(int(pages.size()), 1);
        for (const img::Layer& layer : pages[0].layers())
            if (layer.text) {
                const img::Rect ink = img::contentBounds(layer);
                QVERIFY(!ink.empty());
                QVERIFY2(ink.y >= l.vs + l.boxH - 1 && ink.bottom() <= l.cellH + 1, qPrintable(QStringLiteral("%1 %2").arg(ink.y).arg(ink.bottom())));
                return;
            }
        QFAIL("pas de légende");
    }

    void contactSheet()
    {
        // Mise en page de PhotoCraft (#13699) : 8 × 10 pouces à 300 ppp, 5 colonnes, 6 rangées, cases de 115 × 120 points sans
        // marge extérieure, retrait de 1 % du petit côté de la case
        ContactSheetSettings st;
        ContactSheetLayout l = contactSheetLayout(st);
        QCOMPARE(l.width, 2400);
        QCOMPARE(l.height, 3000);
        QCOMPARE(l.cellW, 115 * 300 / 72.0);
        QCOMPARE(l.cellH, 500.0);
        QCOMPARE(l.hs, l.cellW * 0.01);
        QCOMPARE(l.boxW, l.cellW * 0.98);
        QCOMPARE(l.captionH, 12 * 300 / 72.0 * 1.1); // 1,1 fois la taille de police
        QCOMPARE(l.boxH, l.cellH - 2 * l.vs - l.captionH);
        QCOMPARE(l.perPage, 30);
        QCOMPARE(l.cell(6).first, l.cellW + l.hs); // d'abord horizontalement : 2e colonne, 2e rangée
        QCOMPARE(l.cell(6).second, l.cellH + l.vs);
        st.acrossFirst = false;
        QCOMPARE(contactSheetLayout(st).cell(6).first, l.cellW + l.hs); // d'abord verticalement : 6 = colonne 1, rangée 0
        QCOMPARE(contactSheetLayout(st).cell(6).second, l.vs);
        st.units = 3; // pixels
        st.width = 300;
        st.height = 200;
        st.columns = 2;
        st.rows = 1;
        st.caption = false;
        st.acrossFirst = true;
        l = contactSheetLayout(st);
        QCOMPARE(l.width, 300);
        QCOMPARE(l.cellW, 150.0);
        QCOMPARE(l.hs, 1.5); // 1 % de 150
        // Trois images : deux pages, vignettes centrées dans leur case, proportions gardées
        QTemporaryDir dir;
        for (const auto& [name, w, h, color] : {std::tuple{"a", 100, 50, Qt::red}, std::tuple{"b", 50, 100, Qt::green}, std::tuple{"c", 80, 80, Qt::blue}}) {
            QImage im(w, h, QImage::Format_RGB32);
            im.fill(color);
            QVERIFY(im.save(dir.filePath(QLatin1String(name) + QStringLiteral(".png"))));
        }
        st.source = 1;
        st.folder = dir.path();
        st.flatten = false;
        MainWindow w;
        w.show();
        QCOMPARE(w.contactSheet(st), 2);
        Session* page = w.currentSession();
        QCOMPARE(page->title(), QStringLiteral("ContactSheet-002"));
        QVERIFY(page->isModified()); // jamais enregistré (PhotoCraft #29212)
        QCOMPARE(page->doc().layerCount(), 2); // Arrière-plan et c
        QCOMPARE(QString::fromStdString(page->doc().layer(1).name), QStringLiteral("c"));
        const int side = 147; // 80 × 80 agrandi au cadre
        const img::Rect b = img::contentBounds(page->doc().layer(1));
        QCOMPARE(b.w, side);
        QCOMPARE(b.h, side);
        QCOMPARE(b.x, 2);
        // Un masque noir hors de la case (PhotoCraft #13701)
        const auto& mask = page->doc().layer(1).mask;
        QVERIFY(mask);
        QCOMPARE(int(mask->pixels.pixel(148, 100).r), 255);
        QCOMPARE(int(mask->pixels.pixel(160, 100).r), 0);
        // Aplatie, avec les légendes : un seul calque « Planche contact II », légende en noir sous la vignette
        st.flatten = true;
        st.caption = true;
        st.fontSize = 10;
        st.resolution = 72;
        st.columns = 3;
        QCOMPARE(w.contactSheet(st), 1);
        page = w.currentSession();
        QCOMPARE(page->doc().layerCount(), 1);
        QCOMPARE(QString::fromStdString(page->doc().layer(0).name), QStringLiteral("Planche contact II"));
        QVERIFY(!page->doc().layer(0).background);
        // Calques non aplatis : la légende est un calque de texte
        st.flatten = false;
        w.contactSheet(st);
        page = w.currentSession();
        QCOMPARE(page->doc().layerCount(), 7);
        QVERIFY(page->doc().layer(2).text);
        QCOMPARE(QString::fromStdString(page->doc().layer(2).text->text), QStringLiteral("a.png")); // le nom complet du fichier
        QVERIFY(!page->doc().layer(2).text->box);
        // À 12 points, la légende est un texte de paragraphe de la largeur du cadre (PhotoCraft #13700)
        st.fontSize = 12;
        w.contactSheet(st);
        page = w.currentSession();
        QVERIFY(page->doc().layer(2).text->box);
        QCOMPARE(page->doc().layer(2).text->boxW, contactSheetLayout(st).boxW);
        QCOMPARE(page->doc().layer(2).text->boxH, 16.0);
        // Mode et profondeur : la page est en niveaux de gris 16 bits
        st.mode = 0;
        st.depth = 16;
        w.contactSheet(st);
        page = w.currentSession();
        QCOMPARE(page->doc().color.format.mode, img::ColorMode::Grayscale);
        QCOMPARE(page->doc().color.format.sample, img::SampleType::U16);
        QCOMPARE(page->doc().layerCount(), 7);
        st.mode = 1;
        st.depth = 8;
        // Grouper les images par dossier : un dossier commence une page
        QDir(dir.path()).mkdir(QStringLiteral("sous"));
        QImage im(10, 10, QImage::Format_RGB32);
        im.fill(Qt::white);
        QVERIFY(im.save(dir.filePath(QStringLiteral("sous/d.png"))));
        st.groupByFolder = true;
        QCOMPARE(w.contactSheet(st), 2);
        st.groupByFolder = false;
        QCOMPARE(w.contactSheet(st), 2); // 4 images, 3 par page
        // La boîte rend les réglages choisis
        ContactSheetSettings opened;
        opened.source = 0; // un dossier vide garderait la boîte ouverte
        opened.flatten = true;
        ContactSheetDialog dlg(opened, true, nullptr);
        dlg.show();
        dlg.findChild<QSpinBox*>(QStringLiteral("sheetColumns"))->setValue(4);
        dlg.findChild<QCheckBox*>(QStringLiteral("sheetFlatten"))->setChecked(false);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) dlg.grab().save(out + QStringLiteral("/planche-contact.png"));
        for (QPushButton* b : dlg.findChildren<QPushButton*>())
            if (b->text() == QStringLiteral("OK")) b->click();
        QCOMPARE(dlg.result(), int(QDialog::Accepted));
        QCOMPARE(dlg.settings().columns, 4);
        QVERIFY(!dlg.settings().flatten);
    }

    void openAs()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.dat")); // une image PNG sous une extension inconnue
        QImage im(30, 20, QImage::Format_RGB32);
        im.fill(QColor(10, 200, 30));
        QVERIFY(im.save(path, "PNG"));
        MainWindow w;
        w.show();
        // Le mauvais format : refusé
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        QVERIFY(!w.openFile(path, QStringLiteral("jpg")));
        // Le format choisi (PNG) : ouvert, quelle que soit l'extension
        QVERIFY(w.openFile(path, QStringLiteral("png")));
        QVERIFY(w.currentSession());
        QCOMPARE(w.currentSession()->doc().width(), 30);
        QVERIFY(w.command(QStringLiteral("file.openAs"))->isEnabled()); // sans document
        QCOMPARE(w.currentSession()->path(), path);
    }

    void fitImage()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(400, 200, true);
        QSettings().remove(QStringLiteral("fitImage"));
        const auto run = [&](int bw, int bh, bool noEnlarge) {
            QTimer::singleShot(0, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QSpinBox*>(QStringLiteral("fitWidth"))->setValue(bw);
                dlg->findChild<QSpinBox*>(QStringLiteral("fitHeight"))->setValue(bh);
                dlg->findChild<QCheckBox*>(QStringLiteral("fitNoEnlarge"))->setChecked(noEnlarge);
                dlg->accept();
            });
            w.command(QStringLiteral("file.automate.fitImage"))->trigger();
        };
        run(100, 100, false); // 400 × 200 dans 100 × 100 : 100 × 50
        QCOMPARE(c->session()->doc().width(), 100);
        QCOMPARE(c->session()->doc().height(), 50);
        run(1000, 1000, true); // Ne pas agrandir
        QCOMPARE(c->session()->doc().width(), 100);
        run(1000, 300, false); // agrandie jusqu'à la hauteur
        QCOMPARE(c->session()->doc().width(), 600);
        QCOMPARE(c->session()->doc().height(), 300);
        QSettings().remove(QStringLiteral("fitImage"));
    }

    // Une image qui dépasse la vue sur un axe défile sur les deux, jusqu'à 100 pixels visibles (PhotoCraft 42820ae13a)
    void aspectScrollBounds()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(4000, 200, true);
        QTRY_VERIFY(c->width() > 100);
        auto* h = c->findChild<QScrollBar*>("canvasHScroll");
        auto* v = c->findChild<QScrollBar*>("canvasVScroll");
        QVERIFY(h && v);
        const auto display = [&](QPointF p) { return c->viewRotation().map(c->fromDoc(p)); };
        c->zoomTo(1., QRectF(c->rect()).center());
        for (const double ratio : {2., .5, 1.4587}) {
            c->setPixelAspect(ratio, true);
            c->centerOn({-9000, -9000});
            QVERIFY(std::abs(display({0, 0}).x() - (h->width() - 100)) < .001);
            QVERIFY(std::abs(display({0, 0}).y() - (v->height() - 100)) < .001);
            c->centerOn({9000, 9000});
            QVERIFY(std::abs(display({4000, 200}).x() - 100) < .001);
            h->setValue(400);
            QVERIFY(std::abs(display({0, 0}).x() + 400) < .001);
            h->setValue(h->maximum());
            QVERIFY(std::abs(display({4000, 200}).x() - 100) <= .51);
            c->keepInEdges();
            QVERIFY(std::abs(display({4000, 200}).x() - h->width()) < .001);
        }
        c->setPixelAspect(2., false);
        c->centerOn({9000, 9000});
        QCOMPARE(display({4000, 200}).x(), 100.);
        c->setPixelAspect(.5, true);
        c->zoomTo(.05, QRectF(c->rect()).center());
        c->centerOn({900000, 900000});
        QVERIFY(std::abs(display({2000, 100}).x() - h->width() / 2.) <= 1);
        QVERIFY(!h->isEnabled() && !v->isEnabled());
    }

    void imageScrollBounds()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(4000, 200, true);
        QTRY_VERIFY(c->width() > 100);
        const int bar = c->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, c);
        c->zoomTo(1.0, QPointF(c->rect().center()));
        c->centerOn({-9000, -9000});
        QTRY_COMPARE(c->fromDoc({0, 0}).x(), double(c->width() - bar - 100));
        QCOMPARE(c->fromDoc({0, 0}).y(), double(c->height() - bar - 100));
        c->centerOn({9000, 9000});
        QTRY_COMPARE(c->fromDoc({4000, 200}).x(), 100.0);
        QCOMPARE(c->fromDoc({4000, 200}).y(), 100.0);
        // Une image qui tient dans la vue reste centrée
        c->zoomTo(0.1, QPointF(c->rect().center()));
        c->centerOn({9000, 9000});
        QTRY_VERIFY(std::abs(c->fromDoc({2000, 100}).x() - (c->width() - bar) / 2.0) <= 1);
    }

    // Déformation : un calque à la fois, ni plusieurs calques, ni un groupe, ni un plan de travail (PhotoCraft #18500, #25371)
    void warpOneLayer()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 200, false);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 50, 50}, {255, 0, 0, 255});
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({80, 80, 50, 50}, {0, 0, 255, 255});
        emit s->layersChanged();
        QAction* warp = w.command(QStringLiteral("edit.transform.warp"));
        QVERIFY(warp->isEnabled());
        s->selectLayerRange(s->doc().active() - 1, {s->doc().active(), s->doc().active() - 1});
        QCOMPARE(s->doc().selectedBlocks().size(), size_t(2));
        QVERIFY(!warp->isEnabled() && w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        warp->trigger();
        QVERIFY(!c->isTransforming());
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        QVERIFY(s->doc().activeLayer()->group && !warp->isEnabled());
        w.command(QStringLiteral("layer.new.artboardFromGroup"))->trigger();
        QVERIFY(s->doc().activeLayer()->artboard && !warp->isEnabled());
        // Un calque dans le plan de travail se déforme
        s->setActiveLayer(s->doc().active() - 1);
        emit s->layersChanged();
        QVERIFY(!s->doc().activeLayer()->group && warp->isEnabled());
        warp->trigger();
        QVERIFY(c->isTransforming());
        c->cancelTransform();
        // Objet dynamique masqué (#25418) ou à la position verrouillée (#25417) : Édition › Transformation est grisé (#26493)
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        QVERIFY(on("edit.transform.flipHorizontal") && on("edit.transform.scale") && on("edit.freeTransform"));
        s->doc().activeLayer()->visible = false;
        emit s->layersChanged();
        QVERIFY(!on("edit.transform.flipHorizontal") && !on("edit.transform.scale") && !on("edit.freeTransform"));
        s->doc().activeLayer()->visible = true;
        s->setLayerLocks(s->doc().active(), img::LockPosition);
        QVERIFY(!on("edit.transform.flipHorizontal") && !on("edit.transform.rotate90Cw") && !on("edit.freeTransform"));
    }

    // Un calque lié à l'arrière-plan se transforme sans lui, mais ne se déforme pas (PhotoCraft #28320)
    void warpLinkedToBackground()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        QVERIFY(s->doc().hasBackground());
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 50, 50}, {255, 0, 0, 255});
        emit s->layersChanged();
        QAction *warp = w.command(QStringLiteral("edit.transform.warp")), *split = w.command(QStringLiteral("edit.transform.splitWarpCrosswise"));
        QVERIFY(warp->isEnabled() && split->isEnabled());
        s->doc().layer(0).link = s->doc().activeLayer()->link = 7;
        emit s->layersChanged();
        QVERIFY(s->linkedToBackground() && !warp->isEnabled() && !split->isEnabled());
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Free));
        QApplication::processEvents();
        QVERIFY(!w.findChild<QToolButton*>(QStringLiteral("toWarp"))->isEnabled());
        c->toggleWarp();
        c->warpSplit(img::WarpSplit::Crosswise);
        QVERIFY(c->isTransforming() && !w.tools().transform.warp);
        c->cancelTransform();
        s->doc().layer(0).link = s->doc().activeLayer()->link = 0;
        emit s->layersChanged();
        QVERIFY(warp->isEnabled());
    }

    // Calque de pixels masqué : transformations et déformations grisées et refusées (PhotoCraft #28115) ; un calque que seul
    // son groupe masque, un texte, plusieurs calques et une couche alpha gardent les leurs
    void hiddenLayerTransform()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 200, false);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 50, 30}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        const int layer = s->doc().active();
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        constexpr const char* ids[] = {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.distort",
                                       "edit.transform.perspective", "edit.transform.warp", "edit.transform.splitWarpCrosswise", "edit.transform.again",
                                       "edit.transform.rotate180", "edit.transform.flipHorizontal", "edit.puppetWarp", "edit.perspectiveWarp"};
        const auto all = [&](bool want) { return std::ranges::all_of(ids, [&](const char* id) { return on(id) == want; }); };
        QVERIFY(all(true));
        s->setLayerVisible(layer, false);
        QVERIFY(all(false));
        const int steps = s->history().index();
        emit c->freeTransformRequested();
        QVERIFY(!c->isTransforming());
        w.turnLayerOrBox(img::Turn::FlipHorizontal);
        QCOMPARE(s->history().index(), steps);
        // Son masque, délié et ciblé, est refusé avec lui
        s->doc().layer(layer).mask.emplace(255);
        s->doc().layer(layer).mask->linked = false;
        s->setEditingMask(true);
        emit s->layersChanged();
        QVERIFY(s->maskTransformTarget() && !on("edit.freeTransform") && !on("edit.transform.flipHorizontal"));
        s->setEditingMask(false);
        // Une couche alpha se transforme à la place du calque
        QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
        QVERIFY(!s->hiddenForTransform());
        s->selectChannel(-1, false);
        QVERIFY(s->hiddenForTransform());
        s->selectChannel(1, false); // une couche de couleur est celle du calque
        QVERIFY(s->hiddenForTransform());
        s->selectChannel(-1, false);
        // Masqué par son groupe seul
        s->doc().layer(layer).visible = true;
        const int group = s->doc().groupLayers(layer, layer, "Groupe");
        s->doc().layer(group).visible = false;
        s->setActiveLayer(layer);
        emit s->layersChanged();
        QVERIFY(!s->hiddenForTransform() && on("edit.freeTransform"));
    }

    // Calque masqué : Couper, Effacer, Remplir, Contour et les filtres sont grisés et refusés, son masque visé compris ; Copier
    // reste (PhotoCraft #10476, #27088). Un calque que seul son groupe masque se modifie
    void hiddenLayerEdits()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(60, 60, false);
        Session* s = c->session();
        s->addLayer();
        img::Document& d = s->doc();
        const int layer = d.active();
        d.layer(layer).pixels.fillRect({10, 10, 40, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        s->combineSelection(img::Mask::rect(60, 60, {20, 20, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        constexpr const char* ids[] = {"edit.cut", "edit.clear", "edit.fill", "edit.stroke", "filter.blur.gaussianBlur", "filter.liquify", "filter.noise.addNoise"};
        const auto all = [&](bool want) {
            return std::ranges::all_of(ids, [&](const char* id) {
                if (on(id) != want) qWarning() << id << "attendu" << want;
                return on(id) == want;
            });
        };
        QVERIFY(all(true) && on("edit.copy"));
        s->setLayerVisible(layer, false);
        QVERIFY(all(false) && on("edit.copy") && on("filter.convertForSmartFilters"));
        const int steps = s->history().index();
        w.tools().foreground = Qt::blue;
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier); // Remplir avec le premier plan, sans menu
        w.command(QStringLiteral("edit.cut"))->trigger();
        QCOMPARE(s->history().index(), steps);
        QCOMPARE(d.layer(layer).pixels.pixel(25, 25), (img::Rgba8{255, 0, 0, 255}));
        // Son masque visé est refusé avec lui ; une couche alpha se modifie à la place du calque
        s->addMask(Session::MaskKind::RevealAll);
        s->setEditingMask(true);
        emit s->layersChanged();
        QVERIFY(!on("edit.fill") && !on("filter.blur.gaussianBlur"));
        s->setEditingMask(false);
        QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
        QVERIFY(on("edit.fill") && on("filter.blur.gaussianBlur"));
        s->selectChannel(-1, false);
        QVERIFY(!on("edit.fill"));
        // Masqué par son groupe seul
        d.layer(layer).visible = true;
        const int group = d.groupLayers(layer, layer, "Groupe");
        d.layer(group).visible = false;
        s->setActiveLayer(layer);
        s->combineSelection(img::Mask::rect(60, 60, {20, 20, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        emit s->layersChanged();
        QVERIFY(on("edit.cut") && on("edit.fill") && on("filter.blur.gaussianBlur"));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        QCOMPARE(d.layer(layer).pixels.pixel(25 - d.layer(layer).x, 25 - d.layer(layer).y), (img::Rgba8{0, 0, 255, 255}));
        s->setUnsaved(false);
    }

    // La boîte entoure tout le calque, un masque qui n'en montre qu'une partie compris (PhotoCraft #28490)
    void transformBoxIgnoresMask()
    {
        MainWindow w;
        CanvasWidget* c = w.newDocument(100, 100, true);
        Session* s = c->session();
        s->addLayer();
        const int k = s->doc().active();
        img::Layer& l = s->doc().layer(k);
        l.pixels.fillRect({10, 10, 60, 40}, {255, 0, 0, 255});
        l.mask.emplace(0);
        l.mask->pixels.fillRect({10, 10, 20, 40}, {255, 255, 255, 255});
        s->commit(QStringLiteral("Masque"));
        QVERIFY(c->beginTransform());
        QCOMPARE(w.tools().transform.box, QRectF(10, 10, 60, 40));
        c->cancelTransform();
        // La symétrie tourne autour du calque entier : la partie visible passe à droite
        s->turnLayer(img::Turn::FlipHorizontal);
        const img::Layer& after = s->doc().layer(k);
        QCOMPARE(img::contentBounds(after), (img::Rect{10, 10, 60, 40}));
        QCOMPARE(int(after.mask->value(65, 20)), 255);
        QCOMPARE(int(after.mask->value(15, 20)), 0);
    }

    // Verrous et transformation (PhotoCraft #28136) : une sélection sur un calque de pixels ne craint que le verrou de ses
    // pixels, le reste ne craint que celui de la position ; les menus sont grisés par la même règle
    void transformLocksAndSelection()
    {
        MainWindow w;
        CanvasWidget* c = w.newDocument(100, 100, true);
        Session* s = c->session();
        img::Document& d = s->doc();
        s->addLayer();
        const int a = d.active();
        d.layer(a).pixels.fillRect({30, 30, 20, 20}, {255, 0, 0, 255});
        d.layer(a).pixels.fillRect({30, 30, 20, 5}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 100, 100));
        s->commit(QStringLiteral("Carré"));
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        constexpr const char* ids[] = {"edit.freeTransform", "edit.transform.warp", "edit.transform.scale", "edit.transform.distort", "edit.transform.flipHorizontal"};
        const auto all = [&](bool want) { return std::ranges::all_of(ids, [&](const char* id) { return on(id) == want; }); };
        // Ouvre la boîte et dit si elle s'est ouverte ; une alerte est fermée et retenue
        QString alert;
        const auto opens = [&](const char* id) {
            alert.clear();
            QTimer closer;
            closer.setInterval(20);
            connect(&closer, &QTimer::timeout, &closer, [&alert] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    alert = box->text();
                    box->accept();
                }
            });
            closer.start();
            w.command(QLatin1String(id))->trigger();
            const bool open = c->isTransforming();
            c->cancelTransform();
            return open;
        };
        const auto flips = [&] { // la symétrie change les pixels et garde les verrous
            const auto state = [&] { return s->history().stateId(s->history().index()); }; // l'indice plafonne à 50 états
            const auto before = state();
            const uint8_t locks = d.activeLayer()->locks;
            s->turnLayer(img::Turn::FlipVertical);
            const bool done = state() != before;
            if (done) {
                if (d.activeLayer()->locks != locks) return false;
                s->undo();
                emit s->layersChanged();
            }
            return done;
        };
        const auto select = [&](bool yes) {
            if (!yes) return s->deselect();
            s->selectMask(img::Mask::rect(100, 100, {30, 30, 10, 20}), QStringLiteral("Sélection"));
        };
        struct Case { bool selection; uint8_t locks; bool runs; };
        for (const auto& [selection, locks, runs] : {Case{true, img::LockPosition, true}, Case{true, img::LockTransparency, true}, Case{true, img::LockPixels, false},
                                                      Case{true, img::LockAll, false}, Case{false, img::LockPosition, false}, Case{false, img::LockPixels, true},
                                                      Case{false, img::LockAll, false}}) {
            s->setLayerLocks(a, 0);
            select(selection);
            s->setLayerLocks(a, locks);
            QCOMPARE(s->transformLocked(a), !runs);
            QVERIFY(all(runs)); // un calque de pixels verrouillé grise la transformation, sélection ou non (PhotoCraft #29665, #29740)
            QCOMPARE(flips(), runs);
            QCOMPARE(opens("edit.freeTransform"), runs);
            QVERIFY(alert.isEmpty());
            QCOMPARE(opens("edit.transform.warp"), runs);
        }
        // Une déformation de la sélection se valide sur un calque à la position verrouillée, en un état, et le verrou reste
        s->setLayerLocks(a, 0);
        select(true);
        s->setLayerLocks(a, img::LockPosition);
        const int step = s->history().index();
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QVERIFY(c->isTransforming() && w.tools().transform.warp);
        w.tools().transform.warp->style = img::WarpStyle::Arc;
        w.tools().transform.warp->bend = 50;
        c->commitTransform();
        QCOMPARE(s->history().index(), step + 1);
        QCOMPARE(int(d.layer(a).locks), int(img::LockPosition));
        s->undo();
        // Un masque vectoriel lié bouge en entier : la position le retient aussi ; délié, non
        s->setLayerLocks(a, 0);
        select(true);
        d.layer(a).vmask = img::VectorMask{};
        for (const bool linked : {true, false}) {
            d.layer(a).vmask->linked = linked;
            s->setLayerLocks(a, img::LockPosition);
            QCOMPARE(s->transformLocked(a), linked);
            s->setLayerLocks(a, img::LockPixels);
            QVERIFY(s->transformLocked(a));
        }
        d.layer(a).vmask.reset();
        // À nouveau suit la même règle
        s->setLayerLocks(a, 0);
        select(true);
        QVERIFY(c->beginTransform());
        w.tools().transform.x += 10;
        c->commitTransform();
        QVERIFY(on("edit.transform.again"));
        s->setLayerLocks(a, img::LockPosition);
        QVERIFY(on("edit.transform.again"));
        s->setLayerLocks(a, img::LockPixels);
        QVERIFY(!on("edit.transform.again"));
        s->deselect();
        QVERIFY(on("edit.transform.again"));
        s->setLayerLocks(a, 0);
        d.layer(a).pixels.fillRect({30, 30, 20, 20}, {255, 0, 0, 255}); // sous la sélection, de nouveau des pixels
        d.layer(a).pixels.fillRect({30, 30, 20, 5}, {0, 0, 255, 255});
        // Un masque visé : lié, la position le retient ; délié, rien ; À nouveau reste réglé sur le calque
        s->setLayerLocks(a, 0);
        s->addMask(Session::MaskKind::RevealAll);
        for (const bool linked : {true, false})
            for (const uint8_t lock : {img::LockPosition, img::LockPixels, img::LockAll}) {
                select(true);
                s->setMaskLinked(linked);
                s->setEditingMask(true);
                s->setLayerLocks(a, lock);
                QVERIFY(s->maskTransformTarget());
                const bool runs = !linked || lock == img::LockPixels;
                QVERIFY2(all(runs), qPrintable(QStringLiteral("masque lié %1, verrou %2").arg(linked).arg(lock)));
                QCOMPARE(on("edit.transform.again"), lock == img::LockPosition);
                QCOMPARE(opens("edit.freeTransform"), runs);
            }
        s->setLayerLocks(a, 0);
        s->setEditingMask(false);
        s->deleteMask();
        // Plusieurs calques choisis, ou liés : un seul calque aux pixels verrouillés suffit avec une sélection
        s->duplicateLayer();
        const int b = d.active();
        QVERIFY(b != a);
        for (const bool linked : {false, true}) {
            d.layer(a).link = d.layer(b).link = linked ? 7 : 0;
            s->setActiveLayer(b);
            d.setLayerSelected(a, !linked);
            for (const auto& [selection, locks, runs] : {Case{true, img::LockPixels, false}, Case{true, img::LockPosition, true}, Case{false, img::LockPixels, true}}) {
                select(selection);
                s->setLayerLocks(a, locks);
                QCOMPARE(s->transformBlocks().size(), size_t(2));
                for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.distort", "edit.transform.flipHorizontal"}) QCOMPARE(on(id), runs);
                const bool opened = opens("edit.freeTransform");
                QVERIFY2(opened == runs, qPrintable(QStringLiteral("liés %1, sélection %2, verrou %3 : %4").arg(linked).arg(selection).arg(locks).arg(alert)));
                QCOMPARE(flips(), runs);
            }
        }
        d.layer(a).link = d.layer(b).link = 0;
        // Dans un groupe transformé, tout bouge en entier : la sélection ne libère pas la position
        s->setLayerLocks(a, 0);
        s->setActiveLayer(b);
        s->groupSelected(QStringLiteral("Groupe"));
        QVERIFY(d.activeLayer()->group);
        const int group = d.active();
        d.layer(group - 1).locks = img::LockPosition;
        select(true);
        QVERIFY(s->transformLocked(group - 1));
        QVERIFY(!opens("edit.freeTransform") && alert.contains(QStringLiteral("verrouillé")));
        d.layer(group - 1).locks = img::LockPixels;
        QVERIFY(!s->transformLocked(group - 1) && opens("edit.freeTransform"));
    }

    // Le masque vectoriel visé seul : sa vignette, sa rotation et ses symétries, son déplacement s'il est délié (PhotoCraft
    // #12283, #16783, #28136)
    void vectorMaskTarget()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        s->addLayer();
        const int at = s->doc().active();
        s->doc().layer(at).pixels.fillRect({20, 20, 100, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        img::Path triangle;
        triangle.subpaths.push_back({true, {img::Knot::corner(40, 30), img::Knot::corner(100, 30), img::Knot::corner(100, 70)}});
        s->newPath(QStringLiteral("Tracé"));
        s->doc().paths.back().path = triangle;
        // Un masque ajouté devient la cible, et son tracé le tracé choisi
        QVERIFY(s->addVectorMask(2));
        QVERIFY(s->editingVectorMask() && !s->editingMask() && s->activePath() == Session::kLayerPath);
        const auto layer = [&]() -> const img::Layer& { return s->doc().layer(at); };
        const auto points = [&] {
            std::vector<std::pair<double, double>> out;
            for (const auto& k : layer().vmask->path.subpaths[0].knots) out.emplace_back(k.anchor.x, k.anchor.y);
            return out;
        };
        using Points = std::vector<std::pair<double, double>>;
        const img::Rect pixels = img::contentBounds(layer());
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        run("edit.transform.flipHorizontal");
        QCOMPARE(points(), (Points{{100, 30}, {40, 30}, {40, 70}}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Transformer le tracé"));
        run("edit.transform.flipVertical");
        QCOMPARE(points(), (Points{{100, 70}, {40, 70}, {40, 30}}));
        run("edit.transform.rotate180");
        QCOMPARE(points(), (Points{{40, 30}, {100, 30}, {100, 70}}));
        run("edit.transform.rotate90Cw"); // autour de (70, 50)
        QCOMPARE(points(), (Points{{90, 20}, {90, 80}, {50, 80}}));
        run("edit.transform.rotate90Ccw");
        QCOMPARE(points(), (Points{{40, 30}, {100, 30}, {100, 70}}));
        QCOMPARE(img::contentBounds(layer()), pixels);
        // Les verrous de position et de pixels ne retiennent pas le tracé ; Tout verrouiller, si
        for (const auto& [locks, runs] : {std::pair<uint8_t, bool>{img::LockPosition, true}, {img::LockPixels, true}, {img::LockAll, false}}) {
            s->setLayerLocks(at, locks);
            QCOMPARE(w.command(QStringLiteral("edit.transform.flipHorizontal"))->isEnabled(), runs);
            const auto before = points();
            s->turnLayer(img::Turn::FlipHorizontal);
            QCOMPARE(points() != before, runs);
            if (runs) s->turnLayer(img::Turn::FlipHorizontal);
        }
        s->setLayerLocks(at, 0);
        // Délié, il se déplace seul ; lié, avec le calque
        s->setVectorMaskLinked(false);
        s->moveActiveLayerBy(5, 7);
        QCOMPARE(points().front(), (std::pair{45., 37.}));
        QCOMPARE(img::contentBounds(layer()), pixels);
        s->moveActiveLayerBy(-5, -7);
        s->setVectorMaskLinked(true);
        s->moveActiveLayerBy(5, 7);
        QCOMPARE(points().front(), (std::pair{45., 37.}));
        QCOMPARE(img::contentBounds(layer()), pixels.translated(5, 7));
        s->moveActiveLayerBy(-5, -7);
        // Propriétés montre le masque vectoriel seul
        auto* properties = w.findChild<PropertiesPanel*>();
        QVERIFY(properties);
        QTRY_VERIFY(properties->findChild<QWidget*>(QStringLiteral("vectorMaskRefine")));
        QVERIFY(!properties->findChild<QWidget*>(QStringLiteral("maskRefine")));
        // La vignette : un clic vise le masque, un second rend la cible au calque et retire son tracé
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>();
        QVERIFY(list);
        s->setEditingMask(false);
        QVERIFY(!s->editingVectorMask());
        QTRY_COMPARE(list->count(), 2);
        const int y = list->visualItemRect(list->item(0)).center().y();
        int x = 60;
        for (; x < 200 && !s->editingVectorMask(); x += 6) {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, {x, y});
            QTest::qWait(10); // l'action de la vignette suit le clic
        }
        x -= 6;
        QVERIFY(s->editingVectorMask() && s->activePath() == Session::kLayerPath);
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, {x, y});
        QTRY_VERIFY(!s->editingVectorMask() && s->activePath() == -1);
        // Calque visé : la symétrie prend les pixels et le masque lié
        s->turnLayer(img::Turn::FlipHorizontal);
        QCOMPARE(points().front(), (std::pair{100., 30.}));
        // Un autre calque et le retour : la cible reste aux pixels
        s->setEditingVectorMask(true);
        s->setActiveLayer(0);
        s->setActiveLayer(at);
        QVERIFY(!s->editingVectorMask());
        // La corbeille supprime le masque visé, pas le calque
        s->setEditingVectorMask(true);
        const int layers = s->doc().layerCount();
        auto* trash = panel->findChild<QToolButton*>(QStringLiteral("deleteLayerButton"));
        QCOMPARE(trash->toolTip(), QStringLiteral("Supprimer le masque vectoriel"));
        trash->click();
        QVERIFY(!layer().vmask && s->doc().layerCount() == layers && !s->editingVectorMask());
        s->markSaved({});
    }

    // Masque vectoriel dans la liste des calques : ses clics avec Ctrl, Maj et Alt, et son chaînon (PhotoCraft #196, #16788)
    void vectorMaskClicks()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        s->addLayer();
        const int at = s->doc().active();
        s->doc().layer(at).pixels.fillRect({0, 0, 100, 80}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Fond rouge"));
        const auto box = [](double x, double y, double w, double h) {
            img::Path p;
            p.subpaths.push_back({true, {img::Knot::corner(x, y), img::Knot::corner(x + w, y), img::Knot::corner(x + w, y + h), img::Knot::corner(x, y + h)}});
            return p;
        };
        s->newPath(QStringLiteral("Tracé"));
        s->doc().paths.back().path = box(20, 10, 40, 30);
        QVERIFY(s->addVectorMask(2));
        s->setEditingVectorMask(false);
        s->setActiveLayer(0);
        const auto mask = [&]() -> const img::VectorMask& { return *s->doc().layer(at).vmask; };
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 2);
        const QRect row = list->visualItemRect(list->item(0));
        const auto click = [&](int x, Qt::KeyboardModifiers mods = {}) {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, {x, row.center().y()});
            QTest::qWait(5); // l'action de la vignette suit le clic
        };
        // Le chaînon : premier point de la ligne qui délie le masque ; l'autre calque reste actif
        int x = row.left() + 30;
        for (; x < row.right() && mask().linked; x += 4) click(x);
        x -= 4;
        QVERIFY(!mask().linked);
        s->setActiveLayer(0);
        const auto chain = [&] { return list->viewport()->grab(QRect(x - 4, row.top() + 2, 8, row.height() - 4)).toImage(); };
        QTest::mouseMove(list->viewport(), {row.right() - 4, row.center().y()});
        QTest::qWait(20);
        const QImage rest = chain();
        QTest::mouseMove(list->viewport(), {x, row.center().y()});
        QTRY_VERIFY(chain() != rest); // montré au survol
        click(x);
        QVERIFY(mask().linked && s->doc().active() == 0);
        // Maj : désactivé puis activé, sans choisir le calque
        x += 16;
        click(x, Qt::ShiftModifier);
        QVERIFY(!mask().enabled && s->doc().active() == 0);
        // Ctrl : sa forme en sélection, même désactivé, sans densité ni contour progressif
        s->doc().layer(at).vmask->density = 0.5f;
        s->doc().layer(at).vmask->feather = 4;
        click(x, Qt::ControlModifier);
        const auto bounds = [&] { return s->doc().hasSelection() ? s->doc().selection().bounds() : img::Rect{}; };
        QCOMPARE(bounds(), (img::Rect{20, 10, 40, 30}));
        QCOMPARE(int(s->doc().selection().at(30, 20)), 255);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modification de la sélection"));
        s->selectMask(img::Mask::rect(100, 80, {50, 0, 50, 80}), QStringLiteral("Rectangle"));
        click(x, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(bounds(), (img::Rect{20, 0, 80, 80}));
        s->selectMask(img::Mask::rect(100, 80, {50, 0, 50, 80}), QStringLiteral("Rectangle"));
        click(x, Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
        QCOMPARE(bounds(), (img::Rect{50, 10, 10, 30}));
        s->selectMask(img::Mask::rect(100, 80, {20, 10, 60, 30}), QStringLiteral("Rectangle"));
        click(x, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(bounds(), (img::Rect{60, 10, 20, 30}));
        QVERIFY(!s->editingVectorMask());
        click(x, Qt::ShiftModifier);
        QVERIFY(mask().enabled);
        // Alt n'a pas de vue pour ce masque : un simple clic (#19600)
        click(x, Qt::AltModifier);
        QVERIFY(s->editingVectorMask() && s->maskView() == 0);
        s->markSaved({});
    }

    // Dégradé d'un document en niveaux de gris : l'outil et le calque prennent les gris d'Édition › Remplir (PhotoCraft #32934)
    void gradientInGrayDocument()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 60, true);
        Session* s = c->session();
        QVERIFY(img::convertMode(s->doc(), img::ColorMode::Grayscale, false, "Fond"));
        const int red = img::swatchInDocument(s->doc().color, {255, 0, 0, 255}).r, blue = img::swatchInDocument(s->doc().color, {0, 0, 255, 255}).r;
        QVERIFY(std::abs(red - 129) <= 2 && std::abs(blue - 71) <= 2);
        w.setTool(Tool::Gradient);
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::blue;
        w.tools().gradient.classic = true;
        const auto drag = [&] {
            const auto at = [&](double x) { return c->fromDoc({x, 30}).toPoint(); };
            QTest::mousePress(c, Qt::LeftButton, {}, at(20));
            QTest::mouseMove(c, at(100));
            QTest::mouseMove(c, at(180));
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(180));
        };
        drag();
        const img::Layer& flat = *s->doc().activeLayer();
        QVERIFY(std::abs(flat.pixels.pixel(5, 30).r - red) <= 2 && std::abs(flat.pixels.pixel(195, 30).r - blue) <= 2);
        w.tools().gradient.classic = false;
        drag();
        const auto stop = [&](size_t i) { return std::lround(s->doc().activeLayer()->fill->stops[i].second[0] * 255); };
        QVERIFY(s->doc().activeLayer()->fill && s->doc().activeLayer()->fill->stops.size() >= 2);
        QVERIFY(std::abs(stop(0) - red) <= 1);
        // Un arrêt recoloré dans le calque aussi
        img::FillContent fill = *s->doc().activeLayer()->fill;
        fill.stops[0].second = {0, 0, 1};
        s->setLayerFill(s->doc().active(), fill);
        QVERIFY(std::abs(stop(0) - blue) <= 1 && s->doc().activeLayer()->fill->stops[0].second[2] == s->doc().activeLayer()->fill->stops[0].second[0]);
        s->markSaved({});
    }

    // Tout faire apparaître : grisé quand l'arrière-plan est le seul calque ; une étape d'action le lance (PhotoCraft #30442)
    void revealAllOnBackground()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 30, true)->session();
        QCOMPARE(s->doc().layerCount(), 1);
        s->doc().layer(0).background = true;
        emit s->layersChanged();
        QAction* reveal = w.command(QStringLiteral("image.revealAll"));
        QTRY_VERIFY(!reveal->isEnabled());
        auto* actions = w.findChild<ActionsPanel*>();
        actions->askContinue = [](const QString&) { return false; };
        QVERIFY(actions->playSteps({img::ActionStep{.command = "image.revealAll"}}));
        s->addLayer();
        QTRY_VERIFY(reveal->isEnabled());
        s->markSaved({});
    }

    // Un masque vectoriel sans tracé chargé comme sélection : toute la zone de travail, même « Tout masquer » (PhotoCraft
    // #31394) ; combiné à une sélection, il garde ses valeurs
    void emptyVectorMaskSelection()
    {
        using Op = img::Mask::Op;
        for (const int kind : {0, 1}) {
            Session s(img::Document(40, 30), QStringLiteral("Ouvrir"));
            s.addLayer();
            QVERIFY(s.addVectorMask(kind));
            const int at = s.doc().active();
            const auto bounds = [&] { return s.doc().hasSelection() ? s.doc().selection().bounds() : img::Rect{}; };
            for (const Op op : {Op::Replace, Op::Add, Op::Subtract, Op::Intersect}) {
                s.deselect();
                s.selectFromVectorMask(at, op);
                QCOMPARE(bounds(), (img::Rect{0, 0, 40, 30}));
            }
            const auto left = [&] { s.selectMask(img::Mask::rect(40, 30, {0, 0, 20, 30}), QStringLiteral("Rectangle")); };
            left();
            s.selectFromVectorMask(at);
            QCOMPARE(bounds(), (img::Rect{0, 0, 40, 30}));
            left();
            s.selectFromVectorMask(at, Op::Add);
            QCOMPARE(bounds(), (kind == 1 ? img::Rect{0, 0, 20, 30} : img::Rect{0, 0, 40, 30}));
        }
    }

    // Un calque de remplissage ou de réglage créé avec un tracé choisi est masqué par lui (PhotoCraft #1419, takes_path_mask)
    void fillMaskedByPath()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        const auto box = [](double x, double y, double w, double h) {
            img::Path p;
            p.subpaths.push_back({true, {img::Knot::corner(x, y), img::Knot::corner(x + w, y), img::Knot::corner(x + w, y + h), img::Knot::corner(x, y + h)}});
            return p;
        };
        s->newPath(QStringLiteral("Tracé"));
        s->doc().paths.back().path = box(20, 10, 40, 30);
        const int saved = s->activePath();
        QVERIFY(saved >= 0);
        s->selectMask(img::Mask::rect(100, 80, {0, 0, 10, 10}), QStringLiteral("Rectangle"));
        const auto menu = [&](const char* id) {
            QTimer::singleShot(0, &w, [] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
            });
            w.command(QLatin1String(id))->trigger();
        };
        menu("layer.newAdjustmentLayer.invert");
        const img::Layer* l = s->doc().activeLayer();
        QVERIFY(l->adjustment && !l->mask && l->vmask);
        QCOMPARE(l->vmask->path.controlBounds()->at(2), 60.);
        QVERIFY(s->doc().hasSelection()); // la sélection reste : elle n'est pas devenue un masque
        QVERIFY(s->editingVectorMask() && s->activePath() == Session::kLayerPath);
        // Propriétés garde le réglage, jusqu'au clic sur la vignette (#3369)
        QVERIFY(!s->vectorMaskShown());
        s->setEditingVectorMask(false);
        s->setEditingVectorMask(true);
        QVERIFY(s->vectorMaskShown());
        // Le tracé n'est plus choisi : le calque suivant prend la sélection
        menu("layer.newAdjustmentLayer.threshold");
        l = s->doc().activeLayer();
        QVERIFY(l->adjustment && l->mask && !l->vmask && !s->doc().hasSelection());
        // Annuler la création rend le tracé et retire le calque
        s->setActivePath(saved);
        const int layers = s->doc().layerCount();
        const int index = s->newFillLayer(img::FillContent{}, QStringLiteral("Uni"), QStringLiteral("Uni"), img::BlendMode::Normal, 100, false, true);
        QVERIFY(s->doc().layer(index).vmask && !s->doc().layer(index).mask);
        s->revert();
        QVERIFY(s->doc().layerCount() == layers && !s->editingVectorMask());
        // Sans byPath (dégradé déposé, pinceau de réglage) : pas de tracé pris
        s->setActivePath(saved);
        QVERIFY(!s->doc().layer(s->newFillLayer(img::FillContent{}, QStringLiteral("Uni"), QStringLiteral("Uni"))).vmask);
        s->markSaved({});
    }

    void arrangeShapePresets()
    {
        auto& library = ShapeLibrary::instance();
        library.reset();
        const auto initial = library.groups();
        QVERIFY(initial.size() >= 2 && initial[0].items.size() > 2);
        ShapePicker panel, other;
        panel.enablePanelActions();
        panel.resize(420, 600);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        const int groupCount = int(initial.size());
        QMenu menu;
        panel.fillMenu(menu);
        auto* create = menu.findChild<QAction*>(QStringLiteral("newShapeGroup"));
        QVERIFY(create);
        create->trigger();
        QCOMPARE(panel.topLevelItemCount(), groupCount + 1);
        auto* editor = panel.findChild<QLineEdit*>();
        QVERIFY(editor);
        editor->setText(QStringLiteral("À classer"));
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_COMPARE(library.groups().back().name, std::string("À classer"));
        QCOMPARE(QSettings().value(QStringLiteral("shapes/library")).toStringList().last(), QStringLiteral("À classer\t\t"));
        panel.setCurrentItem(panel.topLevelItem(0)->child(0));
        QMenu selected;
        panel.fillMenu(selected);
        auto* move = selected.findChild<QMenu*>(QStringLiteral("moveShapeToGroup"));
        QVERIFY(move && !move->actions().first()->isEnabled());
        move->actions().last()->trigger();
        QCOMPARE(library.groups().front().items.size(), initial[0].items.size() - 1);
        QVERIFY(library.groups().back().items.front().path == initial[0].items[0].path);
        QCOMPARE(other.topLevelItem(groupCount)->childCount(), 1);
        auto* model = panel.model();
        const auto drag = [&](int group, int row, int target, int before) {
            const QModelIndex from = model->index(group, 0);
            std::unique_ptr<QMimeData> data(model->mimeData({row < 0 ? from : model->index(row, 0, from)}));
            if (!data || bool(ShapePicker::presetFromMime(data.get())) != (row >= 0)) return false;
            const QModelIndex dest = target < 0 ? QModelIndex() : model->index(target, 0);
            return model->dropMimeData(data.get(), Qt::CopyAction, before, 0, dest);
        };
        QVERIFY(drag(0, 0, groupCount, 0));
        QCOMPARE(library.groups().back().items.size(), size_t(2));
        QVERIFY(library.groups().back().items[0].path == initial[0].items[1].path);
        QVERIFY(drag(groupCount, 0, groupCount, 2));
        QVERIFY(library.groups().back().items[0].path == initial[0].items[0].path);
        QVERIFY(drag(groupCount, -1, -1, 0));
        QCOMPARE(other.topLevelItem(0)->text(0), QStringLiteral("À classer"));
        QCOMPARE(other.topLevelItem(0)->childCount(), 2);
        QCOMPARE(library.groups().size(), initial.size() + 1);
        const auto stale = model->index(0, 0);
        std::unique_ptr<QMimeData> old(model->mimeData({model->index(1, 0, stale)}));
        library.renameGroup(0, QStringLiteral("Favoris"));
        QVERIFY(!model->dropMimeData(old.get(), Qt::CopyAction, 0, 0, model->index(1, 0)));
        QVERIFY(ShapePicker::presetFromMime(old.get())->path == initial[0].items[1].path);
        auto saved = QSettings().value(QStringLiteral("shapes/library")).toStringList();
        QVERIFY(saved.front().startsWith(QStringLiteral("Favoris\t") + QString::fromStdString(initial[0].items[0].name) + QLatin1Char('\t')));
        // Relire la liste avec le même lecteur que lors de l'ouverture d'une nouvelle session.
        QTemporaryDir tmp;
        QSettings copy(tmp.filePath(QStringLiteral("shapes.ini")), QSettings::IniFormat);
        copy.setValue(QStringLiteral("shapes/library"), saved << QStringLiteral("Vide\t\t"));
        library.reset();
        QCOMPARE(library.migrateFrom(copy), 2);
        QCOMPARE(library.groups().back().name, std::string("Vide"));
        QVERIFY(library.groups().back().items.empty());
        QCOMPARE(library.groups()[groupCount].items.size(), size_t(2));
        QCOMPARE(library.groups()[groupCount].items[0].name, initial[0].items[0].name);
        library.reset();
    }

    void organizeShapePanel()
    {
        auto& library = ShapeLibrary::instance();
        library.reset();
        const auto initial = library.groups();
        QVERIFY(initial.size() >= 2 && initial.front().items.size() > 1);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* panel = w.panel(QStringLiteral("shapes"))->findChild<ShapePicker*>();
        QVERIFY(panel);
        ShapePicker picker;
        const auto first = [&] { return panel->topLevelItem(0)->child(0); };
        const auto count = int(initial[0].items.size());
        const auto name = QStringLiteral("Cœur bleu");
        panel->choose(0, 0);
        panel->setCurrentItem(first());
        QMenu actions;
        panel->fillMenu(actions);
        QVERIFY(actions.findChild<QAction*>(QStringLiteral("renameShapePreset")));
        QVERIFY(actions.findChild<QAction*>(QStringLiteral("deleteShapePreset")));
        QVERIFY(first()->flags() & Qt::ItemIsEditable);
        QVERIFY(!(picker.topLevelItem(0)->child(0)->flags() & Qt::ItemIsEditable));
        first()->setText(0, QStringLiteral("  Cœur bleu "));
        QTRY_COMPARE(library.names().front(), name);
        QCOMPARE(picker.topLevelItem(0)->child(0)->text(0), name);
        QCOMPARE(QString::fromStdString(ToolState::customShape(w.tools().shape).name), name);
        panel->topLevelItem(0)->setText(0, QStringLiteral("Favoris"));
        QTRY_COMPARE(library.groups().front().name, std::string("Favoris"));
        QCOMPARE(picker.topLevelItem(0)->text(0), QStringLiteral("Favoris"));
        panel->topLevelItem(0)->setText(0, panel->topLevelItem(1)->text(0));
        QTRY_COMPARE(panel->topLevelItem(0)->text(0), QStringLiteral("Favoris"));
        first()->setText(0, QStringLiteral("   "));
        QTRY_COMPARE(first()->text(0), name);
        const auto saved = QSettings().value(QStringLiteral("shapes/library")).toStringList();
        QVERIFY(!saved.isEmpty() && saved.front().startsWith(QStringLiteral("Favoris\tCœur bleu\t")));
        const auto remove = [&](QTreeWidgetItem* item, bool yes) {
            panel->setCurrentItem(item);
            QTimer::singleShot(0, this, [yes] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
            });
            QTest::keyClick(panel, Qt::Key_Delete);
        };
        remove(first(), false);
        QCOMPARE(panel->topLevelItem(0)->childCount(), count);
        remove(first(), true);
        QCOMPARE(panel->topLevelItem(0)->childCount(), count - 1);
        QVERIFY(library.groups()[0].items.front().path == initial[0].items[1].path);
        remove(panel->topLevelItem(0), true);
        QCOMPARE(library.groups().size(), initial.size() - 1);
        QCOMPARE(library.groups()[0].name, initial[1].name);
        QCOMPARE(picker.topLevelItemCount(), int(initial.size()) - 1);
        library.reset();
    }

    void dropShapePreset()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 200, false);
        QTRY_VERIFY(c->width() > 350);
        auto* s = c->session();
        const int before = s->doc().layerCount();
        w.setTool(Tool::Move);
        w.tools().shape.fill = QColor(16, 49, 201);
        w.tools().shape.mode = ToolState::ShapeMode::Pixels;
        auto* panel = w.panel(QStringLiteral("shapes"))->findChild<ShapePicker*>();
        QVERIFY(panel && panel->dragEnabled());
        const auto group = panel->model()->index(0, 0);
        const auto row = panel->model()->index(0, 0, group);
        std::unique_ptr<QMimeData> mime(panel->model()->mimeData({row}));
        const auto* preset = ShapePicker::presetFromMime(mime.get());
        QVERIFY(preset && !preset->path.empty());
        const auto drop = [&](QPoint p) {
            QDragEnterEvent enter(p, Qt::CopyAction, mime.get(), Qt::LeftButton, {});
            QApplication::sendEvent(c, &enter);
            QDragMoveEvent move(p, Qt::CopyAction, mime.get(), Qt::LeftButton, {});
            QApplication::sendEvent(c, &move);
            QDropEvent ev(QPointF(p), Qt::CopyAction, mime.get(), Qt::LeftButton, {});
            QApplication::sendEvent(c, &ev);
            return enter.isAccepted() && move.isAccepted() && ev.isAccepted() && ev.dropAction() == Qt::CopyAction;
        };
        c->zoomActual();
        c->centerOn({160, 100});
        // Hors du document : pas de calque, l'outil Forme personnalisée prend la forme (PhotoCraft 99ccaed182)
        QVERIFY(drop(c->fromDoc({-10, 100}).toPoint()));
        QCOMPARE(s->doc().layerCount(), before);
        QCOMPARE(w.tools().tool, Tool::CustomShape);
        QVERIFY(w.tools().shape.custom && w.tools().shape.custom->path == preset->path);
        w.setTool(Tool::Move);
        c->setViewAngle(27);
        c->setViewFlipped(true);
        c->setPixelAspect(1.25, true);
        const QPoint p = c->viewRotation().map(c->fromDoc({130, 70})).toPoint();
        const QPointF at = c->toDoc(c->unrotate(p));
        QVERIFY(QLineF(at, QPointF(130, 70)).length() < 1);
        QVERIFY(drop(p));
        QCOMPARE(s->doc().layerCount(), before + 1);
        QCOMPARE(s->history().label(s->history().index()), std::string("Créer une forme à partir du tracé")); // PhotoCraft #31961
        const auto& layer = *s->doc().activeLayer();
        QVERIFY(layer.shape && layer.fill && layer.vmask);
        QCOMPARE(layer.name, preset->name + " 1");
        QCOMPARE(layer.fill->color[2], 201.f / 255);
        const auto expected = img::fitPath(preset->path, at.x() - 30, at.y() - 30, 60, 60, true);
        QVERIFY(layer.vmask->path == expected);
        QCOMPARE(w.tools().tool, Tool::Move);
        QVERIFY(drop(p));
        QCOMPARE(s->doc().activeLayer()->name, preset->name + " 2");
        s->undo();
        s->undo();
        QCOMPARE(s->doc().layerCount(), before);
        s->redo();
        QVERIFY(s->doc().activeLayer()->vmask && s->doc().activeLayer()->vmask->path == expected);
    }

    void createLineDialog()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 240, false);
        QTRY_VERIFY(c->width() > 100);
        auto* s = c->session();
        const int before = s->doc().layerCount();
        w.setTool(Tool::Line);
        auto& settings = w.tools().shape;
        settings.mode = ToolState::ShapeMode::Shape;
        settings.newLayer = true;
        settings.weight = 4;
        settings.arrowEnd = true;
        settings.arrowLength = 12;
        settings.arrowWidth = 9;
        bool visited = false;
        const auto open = [&](bool accept, bool center, double length, double angle, QPointF at = {150, 100}) {
            visited = false;
            QTimer::singleShot(0, this, [&, accept, center, length, angle] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* len = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lineLength"));
                auto* dir = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lineAngle"));
                auto* thick = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lineWeight"));
                auto* centred = dlg->findChild<QCheckBox*>(QStringLiteral("fromCenter"));
                if (!len || !dir || !thick || !centred) {
                    dlg->reject();
                    QFAIL("Champs du trait absents");
                }
                visited = len->value() == length && dir->value() == angle && thick->value() == settings.weight && !centred->isChecked();
                len->setValue(center ? 80.5 : 76.25);
                dir->setValue(center ? -90 : 30);
                thick->setValue(accept ? 6.5 : 99);
                centred->setChecked(center);
                if (accept) dlg->accept();
                else dlg->reject();
            });
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc(at).toPoint());
        };
        const auto live = [&] { return img::liveShape(*s->doc().activeLayer()->vmask); };
        open(false, false, 100, 0);
        QVERIFY(visited);
        QCOMPARE(s->doc().layerCount(), before);
        QCOMPARE(settings.weight, 4.);
        open(true, true, 100, 0);
        QVERIFY(visited);
        QCOMPARE(s->doc().layerCount(), before + 1);
        QVERIFY(s->doc().activeLayer()->vmask && live() && live()->arrowEnd && live()->weight == 6.5);
        const auto first = *live();
        QCOMPARE(first.from[0], first.to[0]);
        QCOMPARE(first.from[1] - first.to[1], 80.5);
        const QPointF mid(first.from[0], (first.from[1] + first.to[1]) / 2);
        QVERIFY(QLineF(mid, QPointF(150, 100)).length() < 1);
        open(true, false, 80.5, -90, {150, 120}); // pas au milieu du premier trait, où sont ses poignées de côté (PhotoCraft #33981)
        QVERIFY(visited);
        QCOMPARE(s->doc().layerCount(), before + 2);
        QVERIFY(s->doc().activeLayer()->vmask && live() && live()->arrowEnd);
        QVERIFY(std::abs(img::lineAngle(*live()) - 30) < 1e-9);
        QVERIFY(std::abs(img::lineFrameSize(*live())->first - 76.25) < 1e-9);
        // Le clic ne s'aimante pas au premier trait, dont l'axe est à x = 150,5 (PhotoCraft #16864)
        const img::Rect painted = img::shapeFrame(s->doc().layer(s->doc().activeOrNone() - 1), s->doc().color.format.sample, s->doc().bounds());
        QVERIFY(painted.contains(150, 120));
        QCOMPARE(QPointF(live()->from[0], live()->from[1]), QPointF(150, 120));
        s->undo();
        QVERIFY(live() && *live() == first);
        s->redo();
        QVERIFY(live() && std::abs(img::lineAngle(*live()) - 30) < 1e-9);
    }
};

static const UiTestsIn<UiTest04> registered;

#include "test_04.moc"
