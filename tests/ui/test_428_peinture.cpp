#include "common.h"

#include "mainwindow_p.h"

#include "core/xmp.h"

class UiTest428Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width, int height, int windowWidth = 1700)
    {
        w.resize(windowWidth, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return canvas->width() > 300; })) return nullptr;
        canvas->fitToWindow();
        return canvas;
    }
    static QToolButton* butterfly(MainWindow& w)
    {
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("symmetry")))
            if (b->isVisible()) return b;
        return nullptr;
    }
    static std::array<int, 4> inksAt(Session* s, int x, int y)
    {
        const img::Layer& l = *s->doc().activeLayer();
        std::array<float, 5> px{};
        img::readNative(l.pixels, *l.pixels.color(), {x - l.x, y - l.y, 1, 1}, px.data());
        return {qRound(px[0] * 100), qRound(px[1] * 100), qRound(px[2] * 100), qRound(px[3] * 100)};
    }
    static bool close(const std::array<int, 4>& a, const std::array<int, 4>& b)
    {
        for (size_t i = 0; i < 4; ++i)
            if (std::abs(a[i] - b[i]) > 1) return false;
        return true;
    }

private slots:
    // Symétrie : Ondulation, Cercle, Spirale et Lignes parallèles créent leur tracé, et le trait se reflète de l'autre côté
    void symmetryCurvesAreCreated()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 200);
        QVERIFY(canvas);
        Session* s = canvas->session();
        s->addLayer();
        w.setTool(Tool::Brush);
        QToolButton* b = butterfly(w);
        QVERIFY(b && b->menu());
        const QStringList names{QStringLiteral("Symétrie en ondulation 1"), QStringLiteral("Symétrie en cercle 1"), QStringLiteral("Symétrie en spirale 1"),
                                QStringLiteral("Symétrie en lignes parallèles 1")};
        ToolState& t = w.tools();
        t.brush.size = 10;
        t.brush.hardness = 1;
        t.brush.smoothing.enabled = false;
        t.foreground = Qt::black;
        for (int i = 0; i < 4; ++i) {
            QVERIFY(b->menu()->actions()[4 + i]->isEnabled());
            b->menu()->actions()[4 + i]->trigger();
            QCOMPARE(int(s->paths().size()), i + 1);
            QCOMPARE(QString::fromStdString(s->paths()[size_t(i)].name), names[i]);
            QVERIFY(s->symmetry() && s->symmetry()->mode == img::SymmetryMode::Path && b->isChecked());
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!canvas->isTransforming());
            // Un point de plus que sous le pointeur : son reflet
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({45.5, 100.5}).toPoint());
            const img::Layer& l = s->doc().layer(1);
            int columns = 0, last = -99;
            for (int x = 0; x < 200; ++x)
                for (int y = 0; y < 200; ++y)
                    if (l.pixelAt(x, y).a == 255 && std::hypot(x - 45, y - 100) > 12) {
                        if (x > last + 1) ++columns;
                        last = x;
                    }
            QVERIFY2(l.pixelAt(45, 100).a == 255 && columns >= 1, qPrintable(names[i]));
            s->undo();
        }
        // Un deuxième du même genre prend le numéro suivant
        w.chooseSymmetry(recorder::Op::SymmetryCurves + int(img::SymmetryCurve::Circle), -1, false);
        QCOMPARE(QString::fromStdString(s->paths().back().name), QStringLiteral("Symétrie en cercle 2"));
        // Une action la rejoue
        const size_t paths = s->paths().size();
        const recorder::Op spiral{.kind = recorder::Kind::Symmetry, .v = {recorder::Op::SymmetryPreset, double(recorder::Op::SymmetryCurves + int(img::SymmetryCurve::Spiral)), 1}};
        QVERIFY(w.actionsPanel()->playSteps({{.command = img::kActionPhotoshopStep, .label = "Étape", .values = {img::atn::value(spiral)}}}));
        QVERIFY(s->paths().size() == paths + 1 && s->paths().back().name == "Symétrie en spirale 2");
        s->setUnsaved(false);
    }

    // Éditeur de dégradé, type Bruit : ses réglages remplacent les arrêts, Uniforme retrouve les siens, et OK rend le bruit
    void noiseGradientInTheEditor()
    {
        const img::GradientPreset start{.name = "Départ", .colors = {{0, img::GradientPreset::Source::Rgb, {1, 0, 0}}, {1, img::GradientPreset::Source::Rgb, {0, 0, 1}}}};
        img::GradientPreset live;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* type = dlg->findChild<QComboBox*>(QStringLiteral("gradientType"));
            auto* bar = dlg->findChild<GradientBar*>(QStringLiteral("gradientBar"));
            auto* box = dlg->findChild<QWidget*>(QStringLiteral("gradientNoise"));
            QVERIFY(type && type->isEnabled() && bar && box && !box->isVisible());
            const auto choose = [&](int i) {
                type->setCurrentIndex(i);
                emit type->activated(i);
            };
            choose(1);
            QVERIFY(box->isVisible() && live.noise && live.colors.size() > 100);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("noiseRoughness"))->setValue(20);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("noiseHigh1"))->setValue(0);
            QVERIFY(std::abs(live.noise->roughness - 0.2f) < 1e-5f);
            QVERIFY(std::ranges::all_of(live.colors, [](const auto& stop) { return stop.rgb[1] < 1e-5f; }));
            const auto before = live.colors;
            dlg->findChild<QPushButton*>(QStringLiteral("noiseRandomize"))->click();
            QVERIFY(live.colors != before);
            // Un clic sur la barre n'y ajoute pas d'arrêt
            const size_t stops = bar->gradient().colors.size();
            QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(bar->barRect().center().x(), bar->barRect().bottom() + 8));
            QCOMPARE(bar->gradient().colors.size(), stops);
            const img::NoiseGradient noise = *live.noise;
            choose(0);
            QVERIFY(!live.noise && live.colors == start.colors && !box->isVisible());
            choose(1);
            QVERIFY(live.noise == noise);
            dlg->accept();
        });
        const auto result = editGradient(nullptr, start, Qt::red, Qt::white, img::GradientMethod::Classic, [&](const img::GradientPreset& now) { live = now; });
        QVERIFY(result && result->noise && result->colors == live.colors);
        // Un outil prédéfini le garde avec ses réglages
        ToolState from, to;
        from.gradient.preset = *result;
        applyToolOptions(to, Tool::Gradient, captureToolOptions(from, Tool::Gradient));
        QVERIFY(to.gradient.preset.noise == result->noise && to.gradient.preset.colors.size() == result->colors.size());
    }

    // Dégradé classique entre deux encres choisies : ses bouts les gardent aussi avec Simuler, un troisième arrêt ou un autre mode
    void otherClassicGradientsKeepPickedInks()
    {
        constexpr std::array<int, 4> fore{20, 80, 60, 40}, back{80, 60, 0, 40};
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 120);
        QVERIFY(canvas);
        Session* s = canvas->session();
        QVERIFY(img::convertMode(s->doc(), img::ColorMode::Cmyk, false, "Fond"));
        s->commit(QStringLiteral("CMJN"));
        ToolState& t = w.tools();
        t.foreground = QColor(204, 51, 51);
        t.background = QColor(51, 51, 204);
        t.picks[0] = ToolState::PickedValues{t.foreground, img::ColorMode::Cmyk, {0.2f, 0.8f, 0.6f, 0.4f}};
        t.picks[1] = ToolState::PickedValues{t.background, img::ColorMode::Cmyk, {0.8f, 0.6f, 0.0f, 0.4f}};
        w.setTool(Tool::Gradient);
        t.gradient = {};
        t.gradient.classic = true;
        t.gradient.method = img::GradientMethod::Classic;
        const img::GradientPreset plain = t.gradient.preset;
        const auto draw = [&] {
            QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({60, 60}).toPoint());
            QTest::mouseMove(canvas, canvas->fromDoc({140, 60}).toPoint());
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({140, 60}).toPoint());
        };
        t.gradient.dither = true;
        draw();
        QVERIFY(close(inksAt(s, 5, 60), fore) && close(inksAt(s, 195, 60), back));
        s->undo();
        // Blanc au milieu
        t.gradient.dither = false;
        t.gradient.preset.colors.insert(t.gradient.preset.colors.begin() + 1, {0.5f, img::GradientPreset::Source::Rgb, {1, 1, 1}});
        t.gradient.preset.colorMidpoints.clear();
        draw();
        QVERIFY(close(inksAt(s, 5, 60), fore) && close(inksAt(s, 195, 60), back));
        const auto middle = inksAt(s, 100, 60);
        QVERIFY(middle[0] + middle[1] + middle[2] + middle[3] < 30);
        s->undo();
        // Produit sur du blanc : la couleur elle-même
        t.gradient.preset = plain;
        t.gradient.mode = img::BlendMode::Multiply;
        draw();
        QVERIFY(close(inksAt(s, 5, 60), fore) && close(inksAt(s, 195, 60), back));
        s->setUnsaved(false);
    }

    // Correcteur en Aperçu du motif : un trait qui passe le bord droit ne laisse pas de couture (PhotoCraft #8883)
    void healingCrossesTheEdgeInOnePiece()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 120, 80);
        QVERIFY(canvas);
        Session* s = canvas->session();
        // Le fond passe d'un bord à l'autre sans saut ; une tache noire au bord droit
        const auto ground = [](int x) { return uint8_t(140 + 60 * std::sin(x * 2 * std::numbers::pi / 120)); };
        for (int x = 0; x < 120; ++x) s->doc().layer(0).pixels.fillRect({x, 0, 1, 80}, {ground(x), ground(x), ground(x), 255});
        s->doc().layer(0).pixels.fillRect({114, 34, 6, 12}, {0, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({0, 34, 6, 12}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Fond"));
        canvas->setPatternPreview(true);
        w.setTool(Tool::Healing);
        ToolState& t = w.tools();
        t.heal.brush.size = 24;
        t.heal.brush.hardness = 1;
        t.heal.brush.smoothing.enabled = false;
        t.heal.usePattern = false;
        CloneSlot& slot = t.clone.slot();
        slot = {};
        slot.source = QPointF(60, 40);
        slot.owner = s;
        t.clone.aligned = false;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(112, 40));
        QTest::mouseMove(canvas, at(128, 40));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(128, 40));
        QTRY_VERIFY(!s->healing());
        const auto value = [&](int x) { return int(s->doc().layer(0).pixels.pixel((x + 120) % 120, 40).r); };
        for (int x = 108; x < 133; ++x) QVERIFY2(std::abs(value(x) - value(x + 1)) <= 8, qPrintable(QStringLiteral("%1 : %2 %3").arg(x).arg(value(x)).arg(value(x + 1))));
        QVERIFY2(std::abs(value(119) - ground(119)) < 40, qPrintable(QString::number(value(119))));
        s->setUnsaved(false);
    }

    // Galerie d'effets de flou : chaque type de bruit garde ses réglages tant que la boîte est ouverte
    void blurNoiseKeepsEachKind()
    {
        QSettings().remove(QStringLiteral("filter/blurGallery"));
        const auto clear = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/blurGallery")); });
        MainWindow w;
        CanvasWidget* canvas = open(w, 80, 60);
        QVERIFY(canvas);
        bool seen = false;
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* kind = dlg->findChild<QComboBox*>(QStringLiteral("galleryNoiseKind"));
            auto* amount = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("galleryNoise"));
            auto* tint = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("galleryNoiseColor"));
            QVERIFY(kind && amount && tint);
            amount->setValue(30);
            tint->setValue(80);
            kind->setCurrentIndex(1);
            QCOMPARE(amount->value(), 30.); // jamais réglé : il part de ceux qu'on quitte
            amount->setValue(55);
            tint->setValue(10);
            kind->setCurrentIndex(0);
            QCOMPARE(amount->value(), 30.);
            QCOMPARE(tint->value(), 80.);
            kind->setCurrentIndex(1);
            QCOMPARE(amount->value(), 55.);
            QCOMPARE(tint->value(), 10.);
            seen = true;
        });
        w.command(QStringLiteral("filter.blurGallery.fieldBlur"))->trigger();
        QVERIFY(seen);
        canvas->session()->setUnsaved(false);
    }

    // Au bout de la barre d'options : la loupe ouvre et ferme la recherche (PhotoCraft #16800)
    void optionsBarSearchButton()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 100, 80, 1900);
        QVERIFY(canvas);
        w.setTool(Tool::Hand);
        auto* bar = w.findChild<OptionsBar*>();
        auto* loupe = bar->findChild<QToolButton*>(QStringLiteral("optionsSearch"));
        auto* end = bar->findChild<QWidget*>(QStringLiteral("optionsEnd"));
        QVERIFY(loupe && end);
        QTRY_VERIFY(loupe->isVisible());
        QCOMPARE(end->mapTo(bar, QPoint(end->width(), 0)).x(), bar->width());
        QTest::mouseClick(loupe, Qt::LeftButton);
        auto* panel = w.findChild<SearchPanel*>();
        QVERIFY(panel && panel->isVisible() && loupe->isChecked());
        QTest::mouseClick(loupe, Qt::LeftButton);
        QVERIFY(!panel->isVisible() && !loupe->isChecked());
        // La commande du menu met aussi le bouton à jour
        w.command(QStringLiteral("edit.search"))->trigger();
        QVERIFY(loupe->isChecked());
        w.command(QStringLiteral("edit.search"))->trigger();
        QVERIFY(!loupe->isChecked());
        // Une barre trop étroite pour la page de l'outil et ces boutons garde la page
        w.setTool(Tool::Brush);
        w.resize(700, 700);
        QTRY_VERIFY2(!end->isVisible(), qPrintable(QStringLiteral("%1 %2 %3").arg(w.width()).arg(bar->width()).arg(bar->sizeHint().width())));
        QCOMPARE(bar->contentsMargins(), QMargins());
        w.resize(1900, 1000);
        w.setTool(Tool::Hand);
        QTRY_VERIFY(end->isVisible());
        canvas->session()->setUnsaved(false);
    }

    // Puis l'espace de travail : les prédéfinis par nom, ceux de l'utilisateur, Réinitialiser, Nouveau et Supprimer (PhotoCraft #16799)
    void optionsBarWorkspaceMenu()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 100, 80, 1900);
        QVERIFY(canvas);
        w.setTool(Tool::Hand);
        auto* button = w.findChild<OptionsBar*>()->findChild<QToolButton*>(QStringLiteral("optionsWorkspace"));
        QVERIFY(button);
        QTRY_VERIFY(button->isVisible());
        QMenu* menu = button->menu();
        emit menu->aboutToShow();
        QList<QAction*> first = menu->actions();
        QStringList names;
        int checked = 0;
        for (QAction* a : first) {
            if (a->isSeparator()) break;
            names << a->text();
            checked += a->isChecked();
        }
        QVERIFY(names.size() >= 5);
        QCOMPARE(checked, 1);
        QStringList sorted = names;
        std::ranges::stable_sort(sorted, [](const QString& a, const QString& b) { return QString::localeAwareCompare(a, b) < 0; });
        QCOMPARE(names, sorted);
        QCOMPARE(first.last(), w.command(QStringLiteral("workspace.delete")));
        QCOMPARE(first[first.size() - 2], w.command(QStringLiteral("workspace.new")));
        QCOMPARE(first[first.size() - 3], w.command(QStringLiteral("workspace.reset")));
        // Rouvrir ne double rien, et le sous-menu Fenêtre › Espace de travail garde ses commandes
        emit menu->aboutToShow();
        const auto entries = [menu] { // les séparateurs sont refaits à chaque ouverture : leur place compte, pas leur adresse
            QList<QAction*> all = menu->actions();
            for (QAction*& a : all) if (a->isSeparator()) a = nullptr;
            return all;
        };
        const QList<QAction*> once = entries();
        emit menu->aboutToShow();
        QCOMPARE(entries(), once);
        first = menu->actions();
        // Choisir un espace : la coche et Réinitialiser suivent
        QAction* other = nullptr;
        for (QAction* a : first)
            if (!a->isSeparator() && a->isCheckable() && !a->isChecked()) other = a;
        QAction* was = nullptr;
        for (QAction* a : first)
            if (a->isChecked()) was = a;
        QVERIFY(other && was);
        other->trigger();
        emit menu->aboutToShow();
        QVERIFY(other->isChecked() && !was->isChecked());
        QVERIFY(w.command(QStringLiteral("workspace.reset"))->text().contains(other->text().remove(QLatin1Char('&'))));
        was->trigger();
        canvas->session()->setUnsaved(false);
    }

    // Journal de l'historique dans les métadonnées : il suit celui que garde le fichier, et Annuler ne l'efface pas
    void historyLogInMetadata()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        QTemporaryDir dir;
        MainWindow w;
        CanvasWidget* canvas = open(w, 40, 30);
        QVERIFY(canvas);
        const auto choose = [&](int to, const QString& file) {
            QTimer::singleShot(0, &w, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto closeAnyway = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* on = dlg->findChild<QCheckBox*>(QStringLiteral("prefHistoryLog"));
                auto* target = dlg->findChild<QComboBox*>(QStringLiteral("prefHistoryLogTo"));
                auto* field = dlg->findChild<QLineEdit*>(QStringLiteral("prefHistoryLogFile"));
                QVERIFY(on && target && field);
                field->setText(file);
                on->setChecked(true);
                target->setCurrentIndex(to);
                QCOMPARE(field->isEnabled(), to != 0);
                dlg->findChild<QComboBox*>(QStringLiteral("prefHistoryLogDetail"))->setCurrentIndex(1);
                dlg->accept();
            });
            w.command(QStringLiteral("edit.preferences.historyLog"))->trigger();
        };
        Session* s = canvas->session();
        s->doc().xmp = img::xmpWithHistory(s->doc().xmp, "Avant");
        choose(0, {});
        s->fill(img::Rgba8{255, 0, 0, 255}, {}, QStringLiteral("Remplir"));
        w.command(QStringLiteral("edit.undo"))->trigger();
        const QString path = dir.filePath(QStringLiteral("journal.psd"));
        QVERIFY(w.writeSessionFile(s, path, false));
        const auto kept = [](const std::string& xmp) { return xmpHistory(QString::fromStdString(xmp)).split(QLatin1Char('\n'), Qt::SkipEmptyParts); };
        QCOMPARE(kept(s->doc().xmp), (QStringList{QStringLiteral("Avant"), QStringLiteral("Remplir"), QStringLiteral("Annuler")}));
        // Les deux : la ligne va aussi dans le fichier texte, et l'enregistrement suivant ne répète pas les premières
        const QString text = dir.filePath(QStringLiteral("journal.txt"));
        choose(2, text);
        s->fill(img::Rgba8{0, 0, 255, 255}, {}, QStringLiteral("Remplir en <bleu>"));
        const QString second = dir.filePath(QStringLiteral("suite.psd"));
        QVERIFY(w.writeSessionFile(s, second, true));
        QVERIFY(w.openFile(second));
        CanvasWidget* again = w.currentCanvas();
        QVERIFY(again && again != canvas);
        QCOMPARE(kept(again->session()->doc().xmp).mid(0, 4),
                 (QStringList{QStringLiteral("Avant"), QStringLiteral("Remplir"), QStringLiteral("Annuler"), QStringLiteral("Remplir en <bleu>")}));
        QFile f(text);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(f.readAll()).startsWith(QStringLiteral("Remplir en <bleu>\n")));
        s->setUnsaved(false);
        again->session()->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest428Peinture> registered;
#include "test_428_peinture.moc"
