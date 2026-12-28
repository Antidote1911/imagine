#include "common.h"

#include "smartlink.h"

class UiTest403Calques : public UiTests {
    Q_OBJECT

    static QString label(const Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }
    // Un calque rempli d'une couleur, au-dessus des autres ; rend son index
    static int paint(Session* s, const char* name, const QRect& r, img::Rgba8 color)
    {
        int at = -1;
        s->editLayers([&](img::Document& d) {
            at = d.addLayer(name);
            d.layer(at).pixels.fillRect({r.x(), r.y(), r.width(), r.height()}, color);
            d.setActive(at);
            return true;
        }, QStringLiteral("Scène"));
        return at;
    }
    static void convert(MainWindow& w, int layer)
    {
        w.currentSession()->setActiveLayer(layer);
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(w.currentSession()->doc().layer(layer).smart);
    }

private slots:
    // Un nouveau style va après les groupes, hors d'eux ; il s'applique, se renomme et se supprime comme les autres (#32118)
    void newStyleOutsideGroups()
    {
        StyleLibrary& lib = StyleLibrary::instance();
        lib.resetForTests();
        const auto restore = qScopeGuard([&] { lib.resetForTests(); });
        const size_t builtin = lib.groups().size();
        StylePicker picker;
        picker.resize(420, 540);
        picker.show();
        QVERIFY(QTest::qWaitForWindowExposed(&picker));
        auto* tree = picker.findChild<QTreeWidget*>();
        auto* filter = picker.findChild<QComboBox*>(QStringLiteral("styleGridGroup"));
        QVERIFY(tree && filter);
        const int entries = filter->count();
        img::StylePreset p = lib.groups().front().items.front();
        for (const char* name : {"Un", "Deux"}) {
            p.name = name;
            lib.add(p);
        }
        QCOMPARE(tree->topLevelItemCount(), int(builtin) + 2);
        QCOMPARE(filter->count(), entries); // pas un groupe
        auto* row = tree->topLevelItem(int(builtin) + 1);
        QCOMPARE(row->text(0), QStringLiteral("Deux"));
        QCOMPARE(row->childCount(), 0);
        tree->setCurrentItem(row);
        QCOMPARE(picker.selectedStyle()->name, std::string("Deux"));
        // Un groupe créé ensuite se range avant eux
        const int group = lib.newGroup();
        QCOMPARE(group, int(builtin));
        QCOMPARE(tree->topLevelItem(group)->text(0), QString::fromStdString(lib.groups()[size_t(group)].name));
        QCOMPARE(tree->topLevelItem(group + 2)->text(0), QStringLiteral("Deux"));
        std::string name;
        connect(&picker, &StylePicker::chosen, &picker, [&](const img::StylePreset& style, bool) { name = style.name; });
        tree->scrollToItem(tree->topLevelItem(group + 1));
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, tree->visualItemRect(tree->topLevelItem(group + 1)).center());
        QCOMPARE(name, std::string("Un"));
        // Gardés dans les réglages ; le dernier retiré, il ne reste que les groupes
        QCOMPARE(QSettings().value(QStringLiteral("styles/groups")).toList().size(), 2);
        QVERIFY(lib.remove(group + 1, 0) && lib.remove(group + 1, 0));
        QCOMPARE(lib.groups().size(), builtin + 1);
        QCOMPARE(tree->topLevelItemCount(), int(builtin) + 1);
    }

    // Le mode de fusion survolé dans la liste se voit sur l'image, sans étape ; Échap le retire, le choisir l'enregistre (#22767)
    void hoveredBlendModePreview()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        paint(s, "Dessous", {0, 0, 60, 40}, {200, 100, 50, 255});
        const int top = paint(s, "Dessus", {0, 0, 60, 40}, {100, 200, 128, 255});
        auto* blend = w.findChild<LayersPanel*>()->findChild<QComboBox*>(QStringLiteral("layerBlendMode"));
        QVERIFY(blend && blend->isEnabled());
        const QImage before = s->render();
        const int state = s->history().index(), multiply = blend->findData(int(img::BlendMode::Multiply));
        QVERIFY(multiply > 0);
        const auto open = [&] {
            blend->showPopup();
            QVERIFY(blend->view()->isVisible());
            blend->view()->setCurrentIndex(blend->model()->index(multiply, blend->modelColumn(), blend->rootModelIndex()));
            QCOMPARE(s->doc().layer(top).blend, img::BlendMode::Multiply);
            QVERIFY(s->render() != before);
            QCOMPARE(s->history().index(), state);
        };
        open();
        QTest::keyClick(blend->view(), Qt::Key_Escape);
        QVERIFY(!blend->view()->isVisible());
        QCOMPARE(s->doc().layer(top).blend, img::BlendMode::Normal);
        QCOMPARE(s->render(), before);
        QCOMPARE(s->history().index(), state);
        open();
        QTest::keyClick(blend->view(), Qt::Key_Return);
        QCOMPARE(s->doc().layer(top).blend, img::BlendMode::Multiply);
        QCOMPARE(s->history().index(), state + 1);
        s->undo();
        QCOMPARE(s->render(), before);
        // Entièrement verrouillé : rien ne change
        s->setLayerLocks(top, img::LockAll);
        s->previewBlend(img::BlendMode::Multiply);
        QCOMPARE(s->doc().layer(top).blend, img::BlendMode::Normal);
    }

    // Clic droit sur l'œil : masquer ou afficher ce calque, puis tous les autres, comme Alt + clic ; les couleurs suivent (#17359, #18489)
    void eyeMenuAndAltClick()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        paint(s, "Milieu", {0, 0, 20, 20}, {255, 0, 0, 255});
        paint(s, "Haut", {20, 0, 20, 20}, {0, 0, 255, 255});
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        const auto shown = [&] {
            QString out;
            for (const img::Layer& l : s->doc().layers()) out += l.visible ? QLatin1Char('1') : QLatin1Char('0');
            return out;
        };
        const auto eye = [&](Qt::MouseButton button, Qt::KeyboardModifiers mods = {}, int choice = -1) {
            panel->colorChoice_ = choice;
            const QRect r = list->visualItemRect(list->item(1));
            QTest::mousePress(list->viewport(), button, mods, {r.left() + 10, r.center().y()});
            QTest::mouseRelease(list->viewport(), button, mods, {r.left() + 10, r.center().y()});
            QTest::qWait(20); // le clic se joue après l'appui
            panel->colorChoice_ = -1;
        };
        const int state = s->history().index();
        eye(Qt::RightButton, {}, 0);
        QCOMPARE(shown(), QStringLiteral("101"));
        QCOMPARE(s->history().index(), state + 1);
        eye(Qt::RightButton, {}, 0);
        QCOMPARE(shown(), QStringLiteral("111"));
        eye(Qt::RightButton, {}, 1);
        QCOMPARE(shown(), QStringLiteral("010"));
        eye(Qt::RightButton, {}, 1);
        QCOMPARE(shown(), QStringLiteral("111"));
        eye(Qt::LeftButton, Qt::AltModifier);
        QCOMPARE(shown(), QStringLiteral("010"));
        eye(Qt::LeftButton, Qt::AltModifier);
        QCOMPARE(shown(), QStringLiteral("111"));
        eye(Qt::RightButton, {}, 4); // après les deux lignes, le séparateur et « Aucune »
        QCOMPARE(s->doc().layer(1).color, 1);
        QCOMPARE(s->doc().layer(2).color, 0);
    }

    // Calque d'après l'arrière-plan montre un arrière-plan masqué ; annuler le rend masqué (#14822)
    void layerFromHiddenBackground()
    {
        Session s(img::Document(40, 30), QStringLiteral("Nouveau"));
        s.editLayers([](img::Document& d) {
            d.addLayer("Arrière-plan");
            d.layer(0).pixels.fillRect({0, 0, 40, 30}, {255, 0, 0, 255});
            d.layer(0).background = true;
            d.layer(0).visible = false;
            d.setActive(0);
            return true;
        }, QStringLiteral("Scène"));
        s.layerFromBackground(QStringLiteral("Calque 0"));
        QVERIFY(!s.doc().layer(0).background && s.doc().layer(0).visible);
        s.undo();
        QVERIFY(s.doc().layer(0).background && !s.doc().layer(0).visible);
    }

    // Mettre les effets à l'échelle ne prend qu'un calque (#14993) ; Calque par Couper est grisé dans un groupe tout verrouillé (#18277)
    void scaleEffectsAndViaCutStates()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        const int a = paint(s, "A", {0, 0, 20, 20}, {255, 0, 0, 255}), b = paint(s, "B", {20, 0, 20, 20}, {0, 0, 255, 255});
        s->applyStylePreset(StyleLibrary::instance().groups()[0].items[1], false);
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        s->setLayerSelection({b}, b);
        QVERIFY(on("layer.layerStyle.scaleEffects"));
        s->setLayerSelection({a, b}, b);
        QVERIFY(!on("layer.layerStyle.scaleEffects"));

        s->setLayerSelection({b}, b);
        QVERIFY(on("layer.new.layerViaCut"));
        s->setLayerLocks(b, img::LockAll);
        QVERIFY(on("layer.new.layerViaCut")); // son propre verrou n'y fait rien
        s->setLayerLocks(b, 0);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        const int group = s->doc().active();
        s->setLayerLocks(group, img::LockPosition);
        s->setLayerSelection({group - 1}, group - 1);
        QVERIFY(on("layer.new.layerViaCut"));
        s->setLayerLocks(group, img::LockAll);
        QVERIFY(!on("layer.new.layerViaCut"));
    }

    // Calque › Objets dynamiques : l'état de chaque commande selon les calques choisis (#18287, #18459, #18460, #18462)
    void smartObjectMenuStates()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        for (int i = 0; i < 3; ++i) paint(s, "Calque", {10 * i, 0, 10, 10}, {255, 0, 0, 255});
        // 1 et 2 sont des objets, 3 des pixels
        const auto on = [&](const char* id) { return w.command(QStringLiteral("layer.smartObjects.") + QLatin1String(id))->isEnabled(); };
        QVERIFY(!on("embedAllLinked") && !on("updateAllModifiedContent"));
        convert(w, 1);
        convert(w, 2);
        s->setLayerSelection({1}, 1);
        for (const char* id : {"newSmartObjectViaCopy", "editContents", "resetTransform", "convertToLayers", "rasterize", "convertToLinked", "embedAllLinked", "updateAllModifiedContent"})
            QVERIFY2(on(id), id);
        QVERIFY(!on("convertToEmbedded") && !on("updateModifiedContent"));
        // Deux objets
        s->setLayerSelection({1, 2}, 1);
        QVERIFY(on("editContents") && on("convertToLayers") && on("rasterize") && !on("newSmartObjectViaCopy") && !on("resetTransform"));
        // Un objet et des pixels actifs, plus haut
        s->setLayerSelection({2, 3}, 3);
        QVERIFY(on("convertToLayers") && on("convertToLinked") && !on("editContents") && !on("rasterize") && !on("newSmartObjectViaCopy"));
        // Rien que des pixels
        s->setLayerSelection({3}, 3);
        QVERIFY(!on("convertToLayers") && !on("editContents") && on("embedAllLinked"));
        // Un des deux tout verrouillé
        s->setLayerLocks(1, img::LockAll);
        s->setLayerSelection({1, 2}, 2);
        QVERIFY(!on("convertToLayers") && !on("rasterize") && on("editContents"));
        s->setLayerSelection({1}, 1);
        QVERIFY(!on("newSmartObjectViaCopy") && !on("editContents") && !on("resetTransform"));
        s->setLayerLocks(1, 0);
        // Un groupe choisi qui contient un objet : seul le calque actif compte
        s->setLayerSelection({1}, 1);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        const int group = s->doc().active();
        s->setLayerSelection({group, group + 1}, group);
        QCOMPARE(smartPick(s->doc()).layers, std::vector<int>{group});
        QVERIFY(!on("convertToLayers") && !on("rasterize"));
    }

    // Pixelliser et Convertir en calques prennent tous les objets choisis, en une étape (#18287, #18467)
    void smartObjectCommandsOnSelection()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        for (int i = 0; i < 3; ++i) paint(s, "Calque", {10 * i, 0, 10, 10}, {255, 0, 0, 255});
        convert(w, 1);
        convert(w, 2);
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const int state = s->history().index();
        s->setLayerSelection({1, 2}, 2);
        run("layer.rasterize.smartObject");
        QVERIFY(!s->doc().layer(1).smart && !s->doc().layer(2).smart);
        QCOMPARE(s->history().index(), state + 1);
        s->undo();
        QVERIFY(s->doc().layer(1).smart && s->doc().layer(2).smart);
        // Le calque de pixels est actif ; l'objet choisi avec lui se convertit
        s->setLayerSelection({1, 3}, 3);
        run("layer.smartObjects.convertToLayers");
        QVERIFY(!s->doc().layer(1).smart && s->doc().layer(2).smart && !s->doc().layer(1).group);
        s->undo();
        // Deux calques dans un objet : un groupe à son nom
        s->setLayerSelection({1, 2}, 2);
        run("layer.smartObjects.convertToSmartObject");
        const int at = s->doc().active();
        s->renameLayer(at, QStringLiteral("SO-PSD"));
        run("layer.smartObjects.convertToLayers");
        const img::Layer& group = *s->doc().activeLayer();
        QVERIFY(group.group);
        QCOMPARE(QString::fromStdString(group.name), QStringLiteral("SO-PSD - Groupe d'objets dynamiques"));
        QCOMPARE(group.blend, img::BlendMode::Normal);
    }

    // Les objets liés : tous ceux choisis s'incorporent en une étape ; les noms de l'historique (#18459, #18460, #18466, #18295, #26923)
    void linkedSmartObjectsHistory()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        for (int i = 0; i < 3; ++i) paint(s, "Calque", {10 * i, 0, 10, 10}, {255, 0, 0, 255});
        convert(w, 1);
        convert(w, 2);
        const auto run = [&](const char* id) { w.command(QStringLiteral("layer.smartObjects.") + QLatin1String(id))->trigger(); };
        // Rien de lié : l'étape seule
        const img::Document before = s->doc();
        run("embedAllLinked");
        QCOMPARE(label(s), QStringLiteral("Incorporer tous les objets dynamiques liés"));
        run("updateAllModifiedContent");
        QCOMPARE(label(s), QStringLiteral("Mettre à jour tous les objets dynamiques modifiés"));
        QCOMPARE(s->doc().layer(1).smart, before.layer(1).smart);
        // Avec un calque de pixels actif, Convertir en objet lié prend l'objet choisi avec lui
        s->setLayerSelection({1, 3}, 3);
        w.convertToLinked(dir.filePath(QStringLiteral("un.png")));
        QVERIFY(s->doc().layer(1).smart->linked() && !s->doc().layer(2).smart->linked());
        s->setLayerSelection({2}, 2);
        w.convertToLinked(dir.filePath(QStringLiteral("deux.png")));
        QVERIFY(s->doc().layer(2).smart->linked());
        QVERIFY(!w.command(QStringLiteral("layer.smartObjects.newSmartObjectViaCopy"))->isEnabled()); // un objet lié
        run("updateModifiedContent");
        QCOMPARE(label(s), QStringLiteral("Mettre à jour l'objet dynamique modifié"));
        s->setLayerSelection({1, 2}, 2);
        const int state = s->history().index();
        run("convertToEmbedded");
        QVERIFY(!s->doc().layer(1).smart->linked() && !s->doc().layer(2).smart->linked());
        QCOMPARE(s->history().index(), state + 1);
        s->setLayerSelection({2}, 2);
        run("stackMode.median");
        QCOMPARE(label(s), QStringLiteral("Rendu de la pile d'images Médiane"));
        run("stackMode.none");
        QCOMPARE(label(s), QStringLiteral("Mode d'empilement : Aucun"));
    }

    // Remplacement de couleur : la case Couleur à droite des pipettes, Résultat à droite des trois curseurs (#26058)
    void replaceColorLayout()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        paint(s, "Rouge", {0, 0, 60, 40}, {255, 0, 0, 255});
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto rect = [dlg](QWidget* x) { return QRect(x->mapTo(dlg, QPoint()), x->size()); };
            const QRect pick = rect(dlg->findChild<QToolButton*>(QStringLiteral("replacePick2"))), color = rect(dlg->findChild<QPushButton*>(QStringLiteral("color"))),
                        result = rect(dlg->findChild<QPushButton*>(QStringLiteral("replaceResult")));
            QVERIFY(color.left() > pick.right() && color.top() < pick.bottom() && pick.top() < color.bottom());
            QRect sliders;
            for (QDoubleSpinBox* b : dlg->findChildren<QDoubleSpinBox*>())
                if (b->minimum() < 0) sliders |= rect(b);
            QVERIFY(result.left() > sliders.right() && result.top() >= sliders.top() - 30 && result.bottom() <= sliders.bottom() + 40);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/remplacement.png"));
            seen = true;
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.replaceColor"))->trigger();
        QVERIFY(seen);
    }
};

static const UiTestsIn<UiTest403Calques> registered;

#include "test_403_calques.moc"
