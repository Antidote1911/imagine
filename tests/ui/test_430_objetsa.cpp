#include "common.h"

#include "similarfonts.h"
#include "textlayeroptions.h"
#include "textrender.h"
#include "typefields.h"

class UiTest430ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static void mouse(CanvasWidget* c, QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods = {})
    {
        const QPointF p = c->fromDoc(doc);
        const bool move = type == QEvent::MouseMove;
        QMouseEvent e(type, p, c->mapToGlobal(p), move ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }
    static void click(CanvasWidget* c, QPointF at)
    {
        mouse(c, QEvent::MouseMove, at);
        mouse(c, QEvent::MouseButtonPress, at);
        mouse(c, QEvent::MouseButtonRelease, at);
        QTest::qWait(QApplication::doubleClickInterval() / 40);
    }
    static img::TextContent content(const std::string& text, double x = 40, double y = 100, float size = 40)
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = {1, 0, 0, 1, x, y};
        return t;
    }
    static int addText(Session* s, const img::TextContent& t)
    {
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    static QAction* cmd(MainWindow& w, const char* id) { return w.command(QLatin1String(id)); }

private slots:
    // Un réglage de texte posé hors saisie est une étape, rejouée sur les textes choisis d'un autre document en un seul état
    void actionRecordsTextOptions430()
    {
        using Kind = img::atn::Op::Kind;
        using List = img::TextContent::List;
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int one = addText(s, content("un\ndeux", 40, 80)), two = addText(s, content("trois", 40, 220, 20));
        w.setTool(Tool::Type);
        auto* panel = w.findChild<ActionsPanel*>();
        CharacterPanel* chars = w.characterPanel();
        ParagraphPanel* paras = w.paragraphPanel();
        const auto record = [&](const std::function<void()>& run) {
            w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(c));
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Texte"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            run();
            panel->stop();
            return panel->sets()[0].actions[0].steps;
        };
        const auto options = [](const img::ActionStep& step) {
            const auto op = img::atn::op(step.values);
            return op && op->kind == Kind::TextOptions ? img::atn::textOptions(*op) : std::nullopt;
        };
        // Rejouée sur deux calques à 144 ppp : un état, tous les paragraphes
        const auto replay = [&](std::vector<img::TextContent>& out) {
            CanvasWidget* d = w.newDocument(300, 200, true);
            Session* t = d->session();
            t->doc().resolution = 144;
            const int a = addText(t, content("a\nb", 20, 60, 20)), b = addText(t, content("c", 20, 120, 30));
            t->setLayerSelection({a, b}, b);
            const int count = t->history().count();
            const bool played = panel->playAction(0, 0);
            out = {*t->doc().layer(a).text, *t->doc().layer(b).text};
            const bool once = t->history().count() == count + 1;
            t->setUnsaved(false);
            return played && once;
        };
        // Si l'évènement de Photoshop dit tout, l'étape traverse le fichier .atn sous cette forme ; sinon sous celle d'Imagine
        const auto written = [&](bool event) {
            img::atn::Report out, in;
            const auto kept = panel->sets();
            const auto back = img::atn::read(img::atn::write(kept, out), in);
            return back.size() == 1 && back[0].actions[0].steps[0].values == kept[0].actions[0].steps[0].values && out.own.empty() == event;
        };
        std::vector<img::TextContent> played;
        const double shown = c->session()->doc().resolution;

        // Corps
        s->setLayerSelection({one, two}, two);
        // Le champ du panneau, comme au clavier
        auto steps = record([&] {
            chars->sizeBox()->setCurrentText(QStringLiteral("36"));
            emit chars->sizeBox()->activated(chars->sizeBox()->currentIndex());
            if (s->doc().layer(one).text->size == 40) QTest::keyClick(chars->sizeBox()->lineEdit(), Qt::Key_Return);
        });
        const double set = s->doc().layer(one).text->size;
        QVERIFY(set != 40 && s->doc().layer(two).text->size == set);
        QCOMPARE(steps.size(), size_t(1));
        auto o = options(steps[0]);
        QVERIFY(o && o->chars.fields == img::CharPatch::Size && !o->paras.fields && !o->list && std::abs(o->chars.value.size - set * 72 / shown) < 1e-3);
        QCOMPARE(QString::fromStdString(steps[0].label), QStringLiteral("Définir le style de caractère"));
        QVERIFY(!steps[0].details.empty() && QString::fromStdString(steps[0].details[0]).startsWith(QStringLiteral("Corps : ")));
        QVERIFY(written(true));
        QVERIFY(replay(played));
        for (const auto& t : played) QVERIFY(std::abs(t.size - set * 144 / shown) < 1e-2);

        // Approche et retrait : l'un au caractère, l'autre au paragraphe
        s->setLayerSelection({one, two}, two);
        steps = record([&] {
            chars->trackingBox()->setCurrentText(QStringLiteral("75"));
            emit chars->trackingBox()->activated(chars->trackingBox()->currentIndex());
            if (s->doc().layer(one).text->tracking != 75) QTest::keyClick(chars->trackingBox()->lineEdit(), Qt::Key_Return);
            paras->field(0)->setValue(8);
            paras->field(0)->setValue(12); // une valeur qui glisse ne laisse que la dernière
        });
        QCOMPARE(s->doc().layer(one).text->tracking, 75);
        QCOMPARE(s->doc().layer(one).text->indentLeft, 12.f);
        QCOMPARE(steps.size(), size_t(2));
        o = options(steps[1]);
        QVERIFY(o && o->chars.empty() && o->paras.fields == img::ParaPatch::IndentLeft && o->paras.value.indentLeft == 12);
        QCOMPARE(QString::fromStdString(steps[1].label), QStringLiteral("Définir le style de paragraphe"));
        QVERIFY(written(true));

        // Un alignement et une liste posés ensemble, avec une couleur : une seule étape, propre à Imagine
        s->setLayerSelection({one, two}, two);
        steps = record([&] {
            showLayerTextOptions(w.tools(), s->doc());
            w.tools().setTextAlign(1);
            w.tools().setTextList(List::Decimal);
            w.tools().setTextColor(QColor(200, 30, 60));
            QVERIFY(applyLayerTextOptions(w.tools(), *s, {}));
        });
        QCOMPARE(steps.size(), size_t(1));
        o = options(steps[0]);
        QVERIFY(o && o->list == List::Decimal && o->paras.fields == img::ParaPatch::Alignment && o->chars.fields == img::CharPatch::Color);
        QCOMPARE(QString::fromStdString(steps[0].label), QStringLiteral("Modifier le calque de texte"));
        QVERIFY(written(false));
        QVERIFY(replay(played));
        QCOMPARE(played[0].lists, (std::vector<List>{List::Decimal, List::Decimal}));
        QCOMPARE(played[1].lists, std::vector<List>{List::Decimal});
        for (const auto& t : played) {
            QVERIFY(t.color == s->doc().layer(one).text->color);
            for (const auto& p : t.paraStyles()) QVERIFY(p.align == img::ParaStyle::Align::Center);
        }

        // Sans texte choisi, verrouillé, ou d'un contenu illisible : l'étape s'arrête, rien ne change
        CanvasWidget* d = w.newDocument(300, 200, true);
        const int there = addText(d->session(), content("a", 20, 60, 20));
        const auto was = *d->session()->doc().layer(there).text;
        const auto stops = [&](const std::string& value) {
            img::ActionStep step = steps[0];
            step.values = {value};
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Texte", .steps = {step}}}}});
            bool asked = false;
            QTimer::singleShot(0, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) asked = true, box->reject();
            });
            const bool done = panel->playAction(0, 0);
            return !done && asked && *d->session()->doc().layer(there).text == was;
        };
        d->session()->doc().layer(there).locks = img::LockAll;
        QVERIFY(stops(steps[0].values[0]));
        d->session()->doc().layer(there).locks = 0;
        QVERIFY(stops(img::atn::value({.kind = Kind::TextOptions, .v = {-1, -1}, .text = "AAAA"})));
        QVERIFY(stops(img::atn::value({.kind = Kind::TextOptions, .v = {99, -1}})));
        d->session()->setActiveLayer(0);
        QVERIFY(stops(steps[0].values[0]));
        d->session()->setUnsaved(false);
        s->setUnsaved(false);
    }

    // Dupliquer vers un nouveau document n'emporte que les styles de texte dont se servent les calques, et le style de base (PhotoCraft #10500)
    void newDocumentTakesUsedStyles430()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        for (const char* name : {"Libre", "Titre", "Corps"}) {
            img::TextStyle style;
            style.name = name;
            style.chars.fields = img::CharPatch::Tracking;
            style.chars.value.tracking = 50;
            s->doc().textStyles.character.push_back(style);
            s->doc().textStyles.paragraph.push_back(style);
        }
        s->doc().textStyles.basic.chars.fields = img::CharPatch::Tracking;
        s->doc().textStyles.basic.chars.value.tracking = 10;
        img::TextContent t = content("Bonjour");
        t.charStyle = "Titre";
        t.paraStyle = "Corps";
        const int one = addText(s, t);
        addText(s, content("Autre", 40, 200));
        s->setActiveLayer(one);
        QTimer::singleShot(0, &w, [] {
            QWidget* d = QApplication::activeModalWidget();
            auto* to = d ? d->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument")) : nullptr;
            if (to) to->setCurrentIndex(to->count() - 1), static_cast<QDialog*>(d)->accept();
        });
        cmd(w, "layer.duplicate")->trigger();
        Session* d = w.currentCanvas()->session();
        QVERIFY(d != s && d->doc().layerCount() == 1);
        const auto names = [](const std::vector<img::TextStyle>& list) {
            QStringList out;
            for (const auto& x : list) out << QString::fromStdString(x.name);
            return out;
        };
        QCOMPARE(names(d->doc().textStyles.character), QStringList{QStringLiteral("Titre")});
        QCOMPARE(names(d->doc().textStyles.paragraph), QStringList{QStringLiteral("Corps")});
        QVERIFY(d->doc().textStyles.basic == s->doc().textStyles.basic);
        QCOMPARE(names(s->doc().textStyles.character).size(), 3); // la source garde les siens
        d->setUnsaved(false);
        s->setUnsaved(false);
    }

    // Afficher les polices similaires : le menu des familles ne montre que les plus proches de la famille survolée, sinon de celle
    // du texte, jusqu'à sa fermeture (PhotoCraft #17347)
    void similarFamilies430()
    {
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("fonts/recent")); });
        QSettings().remove(QStringLiteral("fonts/recent"));
        TypeFields::FamilyBox box;
        const int all = box.count();
        std::atomic<bool> cancel{false};
        QString reference;
        QStringList near;
        for (int i = 0; i < all && near.size() < 3; ++i) near = similarfonts::nearest(reference = box.itemText(i), cancel);
        if (near.size() < 3) QSKIP("moins de quatre polices latines");
        QVERIFY(!near.contains(reference) && near.size() <= similarfonts::kMost);
        QCOMPARE(similarfonts::nearest(reference, cancel), near); // toujours le même ordre
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        box.setCurrentFont(QFont(reference));
        QCOMPARE(box.currentText(), reference);
        box.showPopup();
        auto* list = qobject_cast<QListView*>(box.view());
        auto* similar = box.view()->window()->findChild<QCheckBox*>(QStringLiteral("similarFonts"));
        auto* named = box.view()->window()->findChild<QLabel*>(QStringLiteral("similarFontsTo"));
        QVERIFY(list && similar && named && similar->isVisible() && !similar->isChecked() && named->text().isEmpty());
        const auto visible = [&] {
            QStringList out;
            for (int i = 0; i < box.count(); ++i)
                if (!list->isRowHidden(i)) out << box.itemText(i);
            return out;
        };
        QTest::mouseClick(similar, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(visible(), QStringList{reference} + near, 30000);
        QVERIFY(box.view()->isVisible());
        QCOMPARE(named->text(), QStringLiteral("Similaires à %1").arg(reference));
        QCOMPARE(box.currentText(), reference); // rien n'est choisi
        QTest::mouseClick(similar, Qt::LeftButton);
        QCOMPARE(visible().size(), all);
        QVERIFY(named->text().isEmpty());
        // La ligne survolée en dernier sert de référence ; le choix d'une police similaire ferme le menu, qui revient entier
        const QString other = near[0];
        const QModelIndex row = box.model()->index(box.findText(other), 0);
        list->scrollTo(row);
        const QPointF at = list->visualRect(row).center();
        QMouseEvent move(QEvent::MouseMove, at, list->viewport()->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &move);
        QTest::mouseClick(similar, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(named->text(), QStringLiteral("Similaires à %1").arg(other), 30000);
        const QString picked = box.itemText(1);
        box.view()->setCurrentIndex(box.model()->index(1, 0));
        QTest::keyClick(box.view(), Qt::Key_Return);
        QTRY_COMPARE(box.count(), all);
        QCOMPARE(box.currentText(), picked);
        QVERIFY(!list->isRowHidden(all - 1));
        QCOMPARE(QSettings().value(QStringLiteral("fonts/recent")).toStringList(), QStringList{picked});
    }

    // Une ligne justifiée prend aussi sur la largeur de ses glyphes, après les mots et les lettres, et le dessin suit ; avec une
    // ponctuation marginale, elle s'étire sans se serrer (PhotoCraft #29162)
    void justifiedGlyphWidths430()
    {
        img::TextContent t;
        t.firstStyle().size = 20;
        t.justify = img::ParaStyle::Justify::LastLeft;
        t.box = true;
        t.boxH = 400;
        t.boxW = 2000;
        t.text = "nn nn nn nn nn nn nn nn nn nn nn nn";
        t.spacing.word = {1, 1, 1};
        const auto whole = layoutText(t);
        const auto& c = whole->lines[0].carets;
        const double six = c[17] - c[0], space = c[3] - c[2], letter = c[1] - c[0];
        t.boxW = float(six - space / 2);
        const auto plain = layoutText(t);
        QCOMPARE(plain->lines[0].end, 15);
        QCOMPARE(plain->lines[0].widen, 1.);
        // Serrée : un mot de plus, des lettres plus étroites
        t.spacing.glyph = {0.9f, 1, 1};
        const auto tight = layoutText(t);
        QCOMPARE(tight->lines[0].end, 18);
        const auto& l = tight->lines[0];
        QVERIFY2(l.widen < 1 && std::abs(l.widen - t.boxW / six) < 0.01, qPrintable(QString::number(l.widen)));
        QVERIFY(std::abs(l.carets[17] - l.carets[0] - t.boxW) < 0.05);
        QVERIFY(std::abs(l.carets[1] - l.carets[0] - letter * l.widen) < 0.05);
        // Étirée : jusqu'au plus, le reste va aux espaces
        t.spacing.glyph = {1, 1, 1.05f};
        const auto wide = layoutText(t);
        const auto& m = wide->lines[0];
        QCOMPARE(m.end, 15);
        QVERIFY(std::abs(m.widen - 1.05) < 1e-6);
        QVERIFY(std::abs(m.carets[14] - m.carets[0] - t.boxW) < 0.05 && m.carets[3] - m.carets[2] > space * 1.05);
        // Le dessin et les contours remplissent la même largeur
        for (const auto* info : {tight.get(), wide.get()}) {
            const auto& line = info->lines[0];
            QRectF drawn;
            for (const TextGlyph& g : textGlyphs(*info))
                if (g.path.boundingRect().bottom() < line.base + 1) drawn |= g.path.boundingRect();
            QImage im(int(t.boxW) + 40, int(line.base) + 6, QImage::Format_ARGB32_Premultiplied);
            im.fill(Qt::transparent);
            {
                QPainter p(&im);
                p.translate(20, 0);
                img::TextContent flat = t;
                flat.m = {1, 0, 0, 1, 0, 0};
                paintText(p, flat, *info);
            }
            int left = im.width(), right = -1;
            for (int y = 0; y < im.height(); ++y)
                for (int x = 0; x < im.width(); ++x)
                    if (qAlpha(im.pixel(x, y)) > 100) left = std::min(left, x), right = std::max(right, x);
            QVERIFY2(std::abs(left - 20 - drawn.left()) < 2 && std::abs(right + 1 - 20 - drawn.right()) < 2, qPrintable(QStringLiteral("%1 %2 / %3 %4").arg(left - 20).arg(right - 19).arg(drawn.left()).arg(drawn.right())));
            QVERIFY(drawn.right() > t.boxW - 4 && drawn.right() < t.boxW + 1);
        }
        // Ponctuation marginale
        t.hangingPunctuation = true;
        t.spacing.glyph = {0.9f, 1, 1.05f};
        const auto hung = layoutText(t);
        QCOMPARE(hung->lines[0].end, 15);
        QVERIFY(std::abs(hung->lines[0].widen - 1.05) < 1e-6);
        // Une tabulation : les espacements restent ceux de l'idéal
        t.hangingPunctuation = false;
        t.text = "nn\tnn nn nn nn nn nn nn nn nn nn nn";
        QCOMPARE(layoutText(t)->lines[0].widen, 1.);
    }

    // Un saut entre tous les états d'une suite de modes, Multicouche et Couleurs indexées compris, rend chaque fois la même image à
    // l'écran, les mêmes couches et la même ligne cochée du menu Mode
    void historyJumpAcrossAllModes430()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 60, 40);
        QVERIFY(c);
        Session* s = c->session();
        QSettings().setValue(QStringLiteral("confirmFlatten"), false);
        QListWidget* rows = nullptr; // le panneau peut être hors de la fenêtre
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        if (!panel) {
            w.command(QStringLiteral("window.panel.channels"))->trigger();
            for (QWidget* x : QApplication::allWidgets())
                if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        }
        rows = panel ? panel->findChild<QListWidget*>() : nullptr;
        QVERIFY(rows);
        s->doc().layer(0).pixels.fillRect({10, 10, 20, 15}, {200, 40, 90, 255});
        s->notifyPixels(QRect(0, 0, 60, 40));
        s->commit(QStringLiteral("Bloc"));
        const auto indexed = [&] {
            img::Document doc = s->doc();
            img::IndexedOptions o;
            o.palette = img::PaletteKind::Exact;
            o.forced = img::ForcedColors::None;
            o.dither = img::DitherKind::None;
            QVERIFY(img::convertToIndexed(doc, o, "Index", "Arrière-plan"));
            s->replaceColors(std::move(doc), QStringLiteral("Couleurs indexées"));
        };
        struct State {
            QImage image, canvas;
            QStringList channels;
            QString mode;
        };
        const auto look = [&] {
            QCoreApplication::processEvents();
            QTest::qWait(30);
            State out{s->render(), c->grab().toImage(), {}, {}};
            // Hors des fourmis et des panneaux flottants : l'image seule
            const QPointF a = c->fromDoc({0, 0}), b = c->fromDoc({60, 40});
            out.canvas = out.canvas.copy(QRectF(a, b).toRect().adjusted(2, 2, -2, -2));
            for (int i = 0; i < rows->count(); ++i) out.channels << rows->item(i)->text() + QLatin1Char('|') + rows->item(i)->data(Qt::UserRole + 2).toString() + (rows->item(i)->isSelected() ? QStringLiteral("*") : QString());
            for (const char* id : {"grayscale", "rgb", "cmyk", "lab", "indexedColor", "multichannel"})
                if (w.command(QStringLiteral("image.mode.") + QLatin1String(id))->isChecked()) out.mode += QLatin1String(id);
            return out;
        };
        std::vector<State> seen;
        std::vector<int> at;
        const auto note = [&] {
            seen.push_back(look());
            at.push_back(s->history().index());
        };
        note();
        for (const auto& [id, mode] : {std::pair{"image.mode.cmyk", img::ColorMode::Cmyk}, {"image.mode.lab", img::ColorMode::Lab}, {"image.mode.rgb", img::ColorMode::Rgb}}) {
            cmd(w, id)->trigger();
            QCOMPARE(s->doc().color.format.mode, mode);
            note();
        }
        indexed();
        note();
        cmd(w, "image.mode.rgb")->trigger();
        cmd(w, "image.mode.multichannel")->trigger();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Multichannel);
        note();
        const QStringList modes{QStringLiteral("rgb"), QStringLiteral("cmyk"), QStringLiteral("lab"), QStringLiteral("rgb"), QStringLiteral("indexedColor"), QStringLiteral("multichannel")};
        for (size_t i = 0; i < seen.size(); ++i) {
            QCOMPARE(seen[i].mode, modes[static_cast<qsizetype>(i)]);
        }
        const qsizetype channels[] = {4, 5, 4, 4, 1, 3}; // avec la composite, sauf en Couleurs indexées et en Multicouche
        for (size_t i = 0; i < seen.size(); ++i) QCOMPARE(seen[i].channels.size(), channels[i]);
        for (size_t from = 0; from < seen.size(); ++from)
            for (size_t to = 0; to < seen.size(); ++to) {
                s->jumpTo(at[from]);
                s->jumpTo(at[to]);
                QCOMPARE(s->history().index(), at[to]);
                const State now = look();
                const QByteArray where = QByteArray::number(int(from)) + " -> " + QByteArray::number(int(to));
                QVERIFY2(now.mode == seen[to].mode, where + now.mode.toUtf8());
                QVERIFY2(now.channels == seen[to].channels, where + ' ' + now.channels.join(u',').toUtf8() + " / " + seen[to].channels.join(u',').toUtf8());
                QVERIFY2(now.image == seen[to].image, where);
                QVERIFY2(now.canvas == seen[to].canvas, where);
            }
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest430ObjetsA> registered;
#include "test_430_objetsa.moc"
