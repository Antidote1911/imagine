#include "common.h"

// Calque verrouillé tiré, formes à combiner, filtres non appliqués : lot 418
class UiTest418Calques : public UiTests {
    Q_OBJECT

    static QMessageBox* lockedBox(MoveBench& b) { return b.c->findChild<QMessageBox*>(QStringLiteral("lockedDrag")); }

private slots:
    // Un calque verrouillé qu'on tire montre où il irait ; le message vient au relâchement (#19855)
    void lockedLayerDrag()
    {
        MoveBench b;
        QVERIFY(b.open());
        b.box(700, 500, 100, 100);
        const int i = b.box(200, 200, 100, 100);
        b.s->editLayers([&](img::Document& d) {
            d.layer(i).locks = img::LockPosition;
            return true;
        }, QStringLiteral("Test"));
        const int steps = b.s->history().index();
        QStringList said;
        connect(b.c, &CanvasWidget::message, this, [&](const QString& text) { said << text; });
        const auto across = [&](double x) { return std::ranges::any_of(b.c->smartGuides(), [x](const QLineF& l) { return l.x1() == x && l.x2() == x; }); };
        // Un clic ne dit rien
        b.send(QEvent::MouseButtonPress, {250, 250});
        b.send(QEvent::MouseButtonRelease, {250, 250});
        QVERIFY(said.isEmpty() && !lockedBox(b));
        b.send(QEvent::MouseButtonPress, {250, 250});
        b.send(QEvent::MouseMove, {500, 350});
        b.send(QEvent::MouseMove, {746, 390}); // 496 : le bord gauche est attiré à 700
        QVERIFY(across(700));
        const auto rows = b.c->readoutRows();
        QVERIFY(!rows.empty() && rows.front().second.startsWith(QStringLiteral("500")));
        QVERIFY(said.isEmpty() && !lockedBox(b));
        QCOMPARE(img::contentBounds(b.s->doc().layer(i)), (img::Rect{200, 200, 100, 100}));
        b.send(QEvent::MouseButtonRelease, {746, 390});
        QVERIFY(lockedBox(b) && across(700)); // les repères restent sous le message
        lockedBox(b)->accept();
        QVERIFY(b.c->smartGuides().empty());
        QCOMPARE(img::contentBounds(b.s->doc().layer(i)), (img::Rect{200, 200, 100, 100}));
        QCOMPARE(b.s->history().index(), steps);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        // Un masque : le message vient dès le premier mouvement, sans repère
        b.s->editLayers([&](img::Document& d) {
            d.layer(i).mask.emplace();
            return true;
        }, QStringLiteral("Test"));
        b.send(QEvent::MouseButtonPress, {250, 250});
        QVERIFY(said.isEmpty());
        b.send(QEvent::MouseMove, {746, 390});
        QCOMPARE(said.size(), 1);
        QVERIFY(b.c->smartGuides().empty());
        b.send(QEvent::MouseMove, {700, 390});
        b.send(QEvent::MouseButtonRelease, {700, 390});
        QCOMPARE(said.size(), 1);
        QVERIFY(!lockedBox(b));
        QCOMPARE(img::contentBounds(b.s->doc().layer(i)), (img::Rect{200, 200, 100, 100}));
        // L'arrière-plan parmi d'autres calques : le message seul, au relâchement ; pas de conversion proposée
        said.clear();
        QSignalSpy asked(b.c, &CanvasWidget::convertBackgroundRequested);
        b.s->setActiveLayer(0);
        b.send(QEvent::MouseButtonPress, {50, 50});
        b.send(QEvent::MouseMove, {90, 80});
        QVERIFY(said.isEmpty());
        b.send(QEvent::MouseButtonRelease, {90, 80});
        QCOMPARE(said.size(), 1);
        QVERIFY(asked.isEmpty());
    }

    // Menu de l'image : une forme de plusieurs composants change d'opération, quoi qu'on ait choisi avec elle (#18450)
    void combineActiveShapeAmongOthers()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int pixels = b.box(10, 10, 20, 20);
        const int other = b.rectangle(400, 400, 40, 40, 0);
        const int shape = b.rectangle(100, 100, 40, 40, 0);
        b.s->editLayers([&](img::Document& d) {
            auto& subs = d.layer(shape).vmask->path.subpaths;
            subs.push_back(img::rectShape(120, 120, 40, 40).subpaths.front());
            return true;
        }, QStringLiteral("Test"));
        b.s->setLayerSelection({pixels, other, shape}, shape);
        b.w.setTool(Tool::Pen);
        const int count = b.s->doc().layerCount();
        const auto items = b.w.canvasContextItems({130, 130});
        const auto row = std::ranges::find_if(items, [](const auto& i) { return i.label == QStringLiteral("Soustraire la forme du premier plan"); });
        QVERIFY(row != items.end() && row->enabled);
        row->run();
        QCOMPARE(b.s->doc().layerCount(), count);
        QCOMPARE(b.s->doc().layer(shape).vmask->path.subpaths.at(1).op, img::PathOp::Subtract);
        QVERIFY(!b.w.command(QStringLiteral("layer.combineShapes.subtractFrontShape"))->isEnabled());
    }

    // Un contenu remplacé recalcule l'objet : les filtres qu'on ne sait pas calculer sont nommés (#19463)
    void skippedSmartFiltersAreNamed()
    {
        MoveBench b;
        QVERIFY(b.open());
        QTemporaryDir dir;
        QImage image(40, 30, QImage::Format_RGB32);
        image.fill(Qt::red);
        const QString path = dir.filePath(QStringLiteral("neuf.png"));
        QVERIFY(image.save(path));
        const int i = b.box(100, 100, 40, 30);
        b.w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(b.s->doc().layer(i).smart);
        b.w.statusBar()->clearMessage();
        b.w.replaceSmartContents(path);
        QVERIFY(!b.w.statusBar()->currentMessage().contains(QStringLiteral("non appliqués")));
        b.s->editLayers([&](img::Document& d) {
            auto sm = std::make_shared<img::SmartObject>(*d.layer(i).smart);
            img::SmartFilter f;
            f.command = "psd.unsupportedFilter";
            f.name = "Mystère";
            sm->filters.push_back(f);
            f.name = "Caché";
            f.visible = false;
            sm->filters.push_back(f);
            d.layer(i).smart = std::move(sm);
            return true;
        }, QStringLiteral("Test"));
        b.w.replaceSmartContents(path);
        const QString said = b.w.statusBar()->currentMessage();
        QVERIFY2(said.contains(QStringLiteral("Mystère")) && !said.contains(QStringLiteral("Caché")), qPrintable(said));
        b.w.statusBar()->clearMessage();
        b.w.relinkSmartObject(path);
        QVERIFY(b.w.statusBar()->currentMessage().contains(QStringLiteral("Mystère")));
    }

    // Plusieurs calques : tous sauf le plus bas sont écrêtés, puis tous libérés (#1248)
    void clipSeveralLayers()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int one = b.box(10, 10, 20, 20), two = b.box(20, 10, 20, 20), three = b.box(30, 10, 20, 20);
        const auto& d = b.s->doc();
        QAction* clip = b.w.command(QStringLiteral("layer.createClippingMask"));
        b.s->setLayerSelection({one, two, three}, three);
        QVERIFY(clip->isEnabled());
        const int steps = b.s->history().index();
        clip->trigger();
        QVERIFY(!d.layer(one).clipped && d.layer(two).clipped && d.layer(three).clipped);
        QCOMPARE(b.s->history().index(), steps + 1);
        QVERIFY(clip->text().contains(QStringLiteral("Annuler")));
        clip->trigger();
        QVERIFY(!d.layer(one).clipped && !d.layer(two).clipped && !d.layer(three).clipped);
        QCOMPARE(b.s->history().index(), steps + 2);
        // La ligne entre deux calques : écrêter garde les calques choisis, libérer choisit celui du dessus (#1642)
        b.s->setActiveLayer(one);
        QVERIFY(b.s->toggleClippingAt(two) && b.s->toggleClippingAt(three));
        QCOMPARE(d.active(), one);
        QVERIFY(d.layer(two).clipped && d.layer(three).clipped);
        QVERIFY(b.s->toggleClippingAt(two));
        QCOMPARE(d.active(), two);
        QVERIFY(!d.layer(two).clipped && !d.layer(three).clipped);
        QVERIFY(!b.s->toggleClippingAt(0));
    }

    // Un masque désactivé coupe quand on l'applique (#30521)
    void applyDisabledMask()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int i = b.box(100, 100, 40, 40);
        b.s->combineSelection(img::Mask::rect(1000, 800, {100, 100, 20, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(b.s->addMask(Session::MaskKind::RevealSelection));
        b.s->setMaskEnabled(false);
        QVERIFY(b.s->doc().layer(i).mask && !b.s->doc().layer(i).mask->shown());
        b.s->applyMask();
        QVERIFY(!b.s->doc().layer(i).mask);
        QCOMPARE(img::contentBounds(b.s->doc().layer(i)), (img::Rect{100, 100, 20, 40}));
    }

    // Chaque document garde la place de sa liste de calques (#5522)
    void layerListScrollPerDocument()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* first = w.newDocument(100, 100, true);
        for (int k = 0; k < 60; ++k) first->session()->addLayer();
        QCoreApplication::processEvents();
        auto* bar = w.findChild<LayersPanel*>()->findChild<QListWidget*>()->verticalScrollBar();
        QTRY_VERIFY(bar->maximum() > 10);
        bar->setValue(7);
        CanvasWidget* second = w.newDocument(100, 100, true);
        for (int k = 0; k < 60; ++k) second->session()->addLayer();
        QCoreApplication::processEvents();
        QCOMPARE(bar->value(), 0);
        w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(first));
        QCoreApplication::processEvents();
        QCOMPARE(bar->value(), 7);
    }

    // Nouveau calque, plusieurs calques choisis : au-dessus du plus haut (#19635)
    void newLayerAboveTopmostSelected()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int one = b.box(10, 10, 20, 20), two = b.box(20, 10, 20, 20), three = b.box(30, 10, 20, 20);
        b.s->setLayerSelection({one, three}, one);
        b.s->addLayer();
        QCOMPARE(b.s->doc().active(), three + 1);
        QCOMPARE(b.s->doc().selectedLayers().size(), size_t(1));
        b.s->undo();
        b.s->setLayerSelection({one, two}, one);
        b.s->addLayer(true); // sous le calque actif
        QCOMPARE(b.s->doc().active(), one);
    }

    // Ctrl+Alt+T : la boîte sur une copie, en un état ; Échap retire la copie (#352, #11243)
    void transformCopy()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int i = b.box(100, 100, 40, 40);
        const auto& d = b.s->doc();
        QAction* copy = b.w.findChild<QAction*>(QStringLiteral("freeTransformCopy"));
        QAction* again = b.w.findChild<QAction*>(QStringLiteral("transformAgainCopy"));
        QVERIFY(copy && again);
        QCOMPARE(copy->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_T));
        QCOMPARE(again->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_T));
        const int count = d.layerCount(), steps = b.s->history().index();
        copy->trigger();
        QVERIFY(b.c->isTransforming());
        QCOMPARE(d.layerCount(), count + 1);
        b.c->cancelTransform();
        QCOMPARE(d.layerCount(), count);
        QCOMPARE(b.s->history().index(), steps);
        copy->trigger();
        b.w.tools().transform.x += 60;
        QVERIFY(b.c->commitTransform());
        QCOMPARE(d.layerCount(), count + 1);
        QCOMPARE(b.s->history().index(), steps + 1);
        QCOMPARE(img::contentBounds(d.layer(i)), (img::Rect{100, 100, 40, 40}));
        QCOMPARE(img::contentBounds(d.layer(i + 1)), (img::Rect{160, 100, 40, 40}));
        QCOMPARE(d.active(), i + 1);
        QVERIFY(!QString::fromStdString(b.s->history().label(steps + 1)).startsWith(QStringLiteral("Dupliquer")));
        // Répéter sur une copie : un état de plus à chaque fois
        again->trigger();
        again->trigger();
        QCOMPARE(d.layerCount(), count + 3);
        QCOMPARE(b.s->history().index(), steps + 3);
        QCOMPARE(img::contentBounds(d.layer(i + 3)), (img::Rect{280, 100, 40, 40}));
        // Validée sans être touchée : la copie reste
        copy->trigger();
        QVERIFY(b.c->commitTransform());
        QCOMPARE(d.layerCount(), count + 4);
        QCOMPARE(QString::fromStdString(b.s->history().label(b.s->history().index())), QStringLiteral("Dupliquer le calque"));
        // Une sélection : ses pixels seuls, sur un nouveau calque ; Échap rend la sélection
        b.s->setActiveLayer(i);
        b.s->combineSelection(img::Mask::rect(1000, 800, {100, 100, 10, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        copy->trigger();
        QVERIFY(b.c->isTransforming());
        b.c->cancelTransform();
        QVERIFY(d.hasSelection());
        QCOMPARE(d.layerCount(), count + 4);
        copy->trigger();
        b.w.tools().transform.y += 100;
        QVERIFY(b.c->commitTransform());
        QCOMPARE(img::contentBounds(d.layer(i)), (img::Rect{100, 100, 40, 40}));
        QCOMPARE(img::contentBounds(d.layer(i + 1)), (img::Rect{100, 200, 10, 40}));
        // Un calque lié n'est pas copié : la boîte prend tout le lien
        b.s->deselect();
        b.s->setLayerSelection({i, i + 1}, i);
        b.s->toggleLinkLayers();
        b.s->setLayerSelection({i}, i);
        const int linked = d.layerCount();
        copy->trigger();
        QVERIFY(b.c->isTransforming());
        QCOMPARE(d.layerCount(), linked);
        b.c->cancelTransform();
        // Une position verrouillée refuse, sans laisser de copie
        b.s->editLayers([&](img::Document& doc) {
            doc.layer(i).link = doc.layer(i + 1).link = 0;
            doc.layer(i).locks = img::LockPosition;
            return true;
        }, QStringLiteral("Test"));
        QTimer::singleShot(0, [] { if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) box->accept(); });
        copy->trigger();
        QVERIFY(!b.c->isTransforming());
        QCOMPARE(d.layerCount(), linked);
    }

    // Nouveau calque : la pastille montre la couleur neutre du mode, barrée quand il n'en a pas (#17371)
    void neutralSwatch()
    {
        MoveBench b;
        QVERIFY(b.open());
        QColor none, grey;
        QTimer::singleShot(100, &b.w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* chip = dlg->findChild<QLabel*>(QStringLiteral("neutralSwatch"));
            auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("layerMode"));
            if (chip && mode) {
                none = chip->pixmap().toImage().pixelColor(4, 4);
                selectBlendMode(mode, img::BlendMode::Overlay);
                grey = chip->pixmap().toImage().pixelColor(4, 4);
            }
            dlg->reject();
        });
        b.w.command(QStringLiteral("layer.new.layer"))->trigger();
        QVERIFY(none.isValid());
        QCOMPARE(grey, QColor(128, 128, 128));
        QVERIFY(none != grey);
    }
};

static const UiTestsIn<UiTest418Calques> registered;
#include "test_418_calques.moc"
