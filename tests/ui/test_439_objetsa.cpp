#include "common.h"

#include "glyphspanel.h"
#include "psdfiles.h"
#include "spellingdialog.h"
#include "textstylespanel.h"

// Masque de texte hors de l'image, étapes d'action et restes de texte comparés à PhotoCraft
class UiTest439ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 600, int height = 400)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true, Qt::white, 72);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static img::TextContent content(const std::string& text, float size, double x, double y)
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = {1, 0, 0, 1, x, y};
        return t;
    }

private slots:
    // Masque de texte : les lettres hors de l'image restent au contour, que montre un déplacement (PhotoCraft #12074)
    void typeMaskOutside439()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        using Op = img::Mask::Op;
        const QString label = QStringLiteral("Outil Masque de texte");
        const auto moved = [&](int dx, int dy) {
            s->moveOutlineTo(img::Mask(s->doc().selection()), dx, dy);
            s->endMoveOutline();
            return img::Mask(s->doc().selection());
        };
        const auto alone = [&](const img::TextContent& t) { return textMask(t, 600, 400); };
        // Vers la gauche, puis tapé là où il arrive : pixel pour pixel
        s->combineText(content("MASQUE", 60, -100, 300), Op::Replace, label);
        const img::Mask shown = s->doc().selection();
        QVERIFY(shown == alone(content("MASQUE", 60, -100, 300)));
        QVERIFY(shown.bounds().x == 0);
        QVERIFY(moved(150, 0) == alone(content("MASQUE", 60, 50, 300)));
        s->undo();
        QVERIFY(s->doc().selection() == shown);
        QVERIFY(moved(150, -20) == alone(content("MASQUE", 60, 50, 280)));
        // Texte vertical, coupé en bas
        img::TextContent down = content("MAS", 60, 300, 250), up = content("MAS", 60, 300, 50);
        down.vertical = up.vertical = true;
        s->combineText(down, Op::Replace, label);
        QVERIFY(s->doc().selection().bounds().y + s->doc().selection().bounds().h > 350);
        QVERIFY(moved(0, -200) == alone(up));
        // Ajouté ou retiré, le contour d'avant garde sa partie du dehors ; remplacé, non
        for (const Op op : {Op::Add, Op::Subtract, Op::Replace}) {
            s->combineText(content("MASQUE", 60, -100, 300), Op::Replace, label);
            s->combineText(content("I", 60, 500, 100), op, label);
            img::Mask want = op == Op::Replace ? img::Mask(600, 400) : alone(content("MASQUE", 60, 10, 300));
            if (op != Op::Subtract) want.combine(alone(content("I", 60, 610, 100)), Op::Add);
            QVERIFY2(moved(110, 0) == want, QByteArray::number(int(op)));
        }
        // Tout entier dans l'image : rien ne change
        s->combineText(content("MASQUE", 60, 50, 300), Op::Replace, label);
        QVERIFY(s->doc().selection() == alone(content("MASQUE", 60, 50, 300)));
        // Avec l'outil lui-même
        s->deselect();
        w.setTool(Tool::HorizontalTypeMask);
        const QPointF at = c->fromDoc({560, 200});
        for (const auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, at, c->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
            QApplication::sendEvent(c, &e);
        }
        QVERIFY(c->editingTextMask());
        QTest::keyClicks(c, QStringLiteral("MMMMMMMM"));
        c->commitText();
        QVERIFY(s->doc().hasSelection());
        const img::Rect cut = s->doc().selection().bounds();
        moved(-300, 0);
        QVERIFY(s->doc().selection().bounds().w > cut.w);
        s->setUnsaved(false);
    }

    // Options de style de caractère : la page OpenType fixe chaque fonction, que suit le texte du style
    void styleOpenType439()
    {
        using OT = img::CharStyle;
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.command(QStringLiteral("window.panel.characterStyles"))->trigger();
        auto* panel = [] {
            for (QWidget* x : QApplication::allWidgets())
                if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QStringLiteral("characterStylesList")) return p;
            return static_cast<TextStylesPanel*>(nullptr);
        }();
        QVERIFY(panel);
        img::TextContent t = content("office 1/2", 40, 40, 150);
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        panel->setSession(s);
        panel->findChild<QToolButton*>(QStringLiteral("styleNew"))->click();
        QApplication::processEvents();
        emit panel->list()->itemClicked(panel->list()->item(1));
        const auto text = [&]() -> const img::TextContent& { return *s->doc().layer(layer).text; };
        QVERIFY(!text().charStyle.empty() && !text().hasFeature(OT::Frac));
        const auto box = [&](const QString& name) { return panel->options()->findChild<QCheckBox*>(name); };
        const int start = s->history().index();
        panel->editOptions(text().charStyle);
        auto* pages = panel->options()->findChild<QListWidget*>(QStringLiteral("stylePages"));
        QVERIFY(pages && pages->count() == 3);
        pages->setCurrentRow(2);
        for (const char* key : {"Liga", "Calt", "Dlig", "Swsh", "Onum", "Salt", "Titl", "Ornm", "Ordn", "Frac"}) {
            auto* include = box(QStringLiteral("include") + QLatin1String(key));
            auto* on = box(QStringLiteral("style") + QLatin1String(key));
            QVERIFY2(include && on && include->isVisible() && !include->isChecked() && !on->isEnabled(), key);
        }
        QVERIFY(box(QStringLiteral("styleLiga"))->isChecked() && !box(QStringLiteral("styleFrac"))->isChecked()); // ce dont il hérite
        box(QStringLiteral("includeFrac"))->click();
        QVERIFY(box(QStringLiteral("styleFrac"))->isEnabled() && !text().hasFeature(OT::Frac));
        box(QStringLiteral("styleFrac"))->click();
        QVERIFY(text().hasFeature(OT::Frac)); // l'aperçu
        box(QStringLiteral("includeLiga"))->click();
        box(QStringLiteral("styleLiga"))->click();
        QVERIFY(!text().hasFeature(OT::Liga) && text().hasFeature(OT::Calt));
        panel->options()->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QCOMPARE(s->history().index(), start + 1);
        QVERIFY(text().hasFeature(OT::Frac) && !text().hasFeature(OT::Liga));
        // Le PSD garde ce que dit le style
        QTemporaryDir dir;
        QString error;
        img::Document back(1, 1);
        QVERIFY(psdfiles::write(dir.filePath(QStringLiteral("a.psd")), s->doc(), error) && psdfiles::read(dir.filePath(QStringLiteral("a.psd")), back, error));
        const img::TextStyle* kept = img::findTextStyle(back.textStyles, false, text().charStyle);
        QVERIFY(kept && kept->chars.openType == (OT::Frac | OT::Liga) && (kept->chars.value.openType & (OT::Frac | OT::Liga)) == OT::Frac);
        // Décochée, la fonction revient à ce dont le style hérite
        panel->editOptions(text().charStyle);
        box(QStringLiteral("includeFrac"))->click();
        QVERIFY(!text().hasFeature(OT::Frac));
        panel->options()->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel)->click();
        QVERIFY(text().hasFeature(OT::Frac));
        s->setUnsaved(false);
    }

    // Vérifier l'orthographe hors saisie : le mot montré est choisi dans la saisie de son calque, sans étape d'historique (PhotoCraft #14188)
    void spelledWordShown439()
    {
        const QStringList savedWords = SpellingDialog::userWords();
        const auto restore = qScopeGuard([&] { SpellingDialog::setUserWords(savedWords); });
        SpellingDialog::setUserWords({});
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        int layers[2];
        for (int k = 0; k < 2; ++k) {
            img::TextContent t = content(k ? "brwn dog" : "a recieve cat", 40, 40, 100 + 100 * k);
            t.language = "en-US";
            layers[k] = s->newTextLayer(t);
            s->commitText(QStringLiteral("Texte"));
        }
        s->setActiveLayer(layers[0]);
        const int states = s->history().count();
        SpellingDialog dlg(&w, s, c);
        dlg.findChild<QCheckBox*>(QStringLiteral("spellingAllLayers"))->setChecked(true);
        QVERIFY(dlg.start());
        const auto shown = [&](int layer, int from, int to) {
            const auto& m = c->textMatch();
            return m && m->layer == s->doc().layer(layer).uid && m->start == from && m->end == to && s->doc().activeOrNone() == layer && c->isEditingText() && c->textSelection() == std::pair(from, to);
        };
        QVERIFY(shown(layers[0], 2, 9));
        dlg.findChild<QPushButton*>(QStringLiteral("spellingIgnore"))->click();
        QVERIFY(shown(layers[1], 0, 4));
        QCOMPARE(s->history().count(), states);
        dlg.finish();
        QVERIFY(!c->textMatch() && !c->isEditingText());
        QCOMPARE(s->doc().activeOrNone(), layers[0]);
        s->setUnsaved(false);
    }

    // Glyphes récents : cases à la taille de départ, quelle que soit celle de la grille (PhotoCraft #30333)
    void recentGlyphCells439()
    {
        QSettings settings;
        const QVariant size = settings.value(QStringLiteral("glyphs/size")), recent = settings.value(QStringLiteral("glyphs/recent"));
        const auto restore = qScopeGuard([&] {
            size.isValid() ? settings.setValue(QStringLiteral("glyphs/size"), size) : settings.remove(QStringLiteral("glyphs/size"));
            recent.isValid() ? settings.setValue(QStringLiteral("glyphs/recent"), recent) : settings.remove(QStringLiteral("glyphs/recent"));
        });
        settings.setValue(QStringLiteral("glyphs/size"), 64);
        settings.setValue(QStringLiteral("glyphs/recent"), QStringList{QStringLiteral("A"), QStringLiteral("é")});
        GlyphsPanel panel;
        panel.resize(400, 500);
        panel.show();
        auto* row = panel.findChild<QListWidget*>(QStringLiteral("glyphsRecent"));
        auto* grid = panel.findChild<QListView*>(QStringLiteral("glyphsGrid"));
        QTRY_COMPARE(row->count(), 2);
        QTRY_COMPARE(grid->gridSize(), QSize(64, 64));
        QCOMPARE(row->item(0)->sizeHint(), QSize(30, 30));
        QCOMPARE(row->item(0)->font().pixelSize(), 20);
        QVERIFY(row->visualItemRect(row->item(0)).bottom() < row->viewport()->height());
    }

    // Outil Texte, bouton tenu sur un tracé : le pointeur annonce le texte que posera le relâchement (PhotoCraft #6230)
    void heldTypePointer439()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::Path path;
        img::Subpath line;
        line.knots = {img::Knot::corner(100, 200), img::Knot::corner(400, 200)};
        path.subpaths.push_back(line);
        img::NamedPath work;
        work.path = path, work.work = true;
        s->doc().paths = {work};
        s->doc().activePath = 0;
        emit s->pathsChanged();
        c->setShowTargetPath(true);
        w.setTool(Tool::Type);
        const auto mouse = [&](QEvent::Type type, QPointF at) {
            const QPointF p = c->fromDoc(at);
            const bool up = type == QEvent::MouseButtonRelease;
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, up ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(c, &e);
        };
        const auto image = [&] { return c->cursor().pixmap().toImage(); };
        QEnterEvent enter(c->fromDoc({250, 200}), c->fromDoc({250, 200}), c->mapToGlobal(c->fromDoc({250, 200})));
        QApplication::sendEvent(c, &enter);
        QMouseEvent hover(QEvent::MouseMove, c->fromDoc({250, 200}), c->mapToGlobal(c->fromDoc({250, 200})), Qt::NoButton, Qt::NoButton, {});
        QApplication::sendEvent(c, &hover);
        const QImage onPath = image();
        QVERIFY2(c->cursor().shape() == Qt::BitmapCursor, QByteArray::number(int(c->cursor().shape())));
        QVERIFY(!onPath.isNull());
        mouse(QEvent::MouseButtonPress, {250, 200});
        mouse(QEvent::MouseMove, {280, 201});
        QCOMPARE(image(), onPath);
        mouse(QEvent::MouseMove, {320, 260}); // un cadre
        QVERIFY(image() != onPath);
        mouse(QEvent::MouseMove, {252, 201});
        QCOMPARE(image(), onPath);
        mouse(QEvent::MouseButtonRelease, {252, 201});
        QVERIFY(c->isEditingText() && c->editedContent()->onPath());
        c->cancelText();
        s->setUnsaved(false);
    }

    // Saisie, Ctrl tenue : le centre de rotation du cadre se déplace, suit le texte, et la rotation tourne autour de lui
    void textPivot439()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("", 40, 200, 150);
        t.text = "Pivot du cadre";
        t.box = true, t.boxW = 200, t.boxH = 100;
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        QVERIFY(c->editTextLayer(layer));
        const auto drag = [&](QPointF from, QPointF to) {
            for (const auto& [type, at] : {std::pair{QEvent::MouseButtonPress, from}, std::pair{QEvent::MouseMove, (from + to) / 2}, std::pair{QEvent::MouseMove, to}, std::pair{QEvent::MouseButtonRelease, to}}) {
                const QPointF p = c->fromDoc(at);
                QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::ControlModifier);
                QApplication::sendEvent(c, &e);
            }
        };
        const auto at = [&](double x, double y) { // un point du texte, dans le document
            const auto& m = c->editedContent()->m;
            return QPointF(m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]);
        };
        const auto same = [](QPointF a, QPointF b) { return QLineF(a, b).length() < 1.; };
        // Au départ, le milieu reste en place
        drag({412, 200}, {410, 260});
        QVERIFY(std::abs(c->editedContent()->m[1]) > .1 && same(at(100, 50), {300, 200}));
        c->cancelText();
        QVERIFY(c->editTextLayer(layer));
        // Le centre posé sur le coin haut gauche : le texte ne bouge pas, puis tourne autour de ce coin
        drag({300, 200}, {230, 170});
        QCOMPARE(c->editedContent()->m, t.m);
        drag({412, 200}, {410, 260});
        QVERIFY(std::abs(c->editedContent()->m[1]) > .1 && same(at(30, 20), {230, 170}) && !same(at(100, 50), {300, 200}));
        // Déplacé avec le texte
        const QPointF inside = at(150, 60);
        drag(inside, inside + QPointF(40, 30));
        const QPointF kept = at(30, 20), outside = at(212, 50);
        QVERIFY(same(kept, {270, 200}));
        drag(outside, outside + QPointF(-20, 50));
        QVERIFY(same(at(30, 20), kept));
        c->cancelText();
        s->setUnsaved(false);
    }

    // « ArialRoundedMTBold » : le style après la marque MT reste dans le nom de la famille (PhotoCraft #608)
    void psdFontNames439()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Titre", 40, 40, 150);
        t.family = "Abcdefghij", t.style = "Regular";
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.psd"));
        QString error;
        QVERIFY(psdfiles::write(path, s->doc(), error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        const auto wide = [](const char* name) {
            QByteArray out;
            for (const char* p = name; *p; ++p) out.append('\0').append(*p);
            return out;
        };
        const auto read = [&](const char* name) {
            QByteArray changed = bytes;
            changed.replace(wide("Abcdefghij-Regular"), wide(name));
            img::Document d(1, 1);
            std::string why;
            if (changed == bytes || !img::readPsd({reinterpret_cast<const uint8_t*>(changed.constData()), size_t(changed.size())}, d, why)) return std::string("illisible");
            for (const img::Layer& l : d.layers())
                if (l.text) return l.text->family + "/" + l.text->style;
            return std::string();
        };
        QCOMPARE(read("ArialRoundedMTBold"), std::string("Arial Rounded MT Bold/Regular"));
        QCOMPARE(read("AbcGmarketSansBold"), std::string("Abc Gmarket Sans/Bold"));
        s->setUnsaved(false);
    }

    // Petites capitales : celles de la police si elle en a, sinon des capitales réduites (PhotoCraft #1644)
    void nativeSmallCaps439()
    {
        std::string with, without;
        for (const QString& f : QFontDatabase::families()) {
            if (!with.empty() && !without.empty()) break;
            if (!QFontDatabase::isSmoothlyScalable(f) || !QFontDatabase::writingSystems(f).contains(QFontDatabase::Latin)) continue;
            const QRawFont raw = QRawFont::fromFont(QFont(f));
            if (raw.familyName() != f || !raw.supportsCharacter(QLatin1Char('a'))) continue;
            (raw.fontTable("GSUB").contains("smcp") ? with : without) = f.toStdString();
        }
        const auto glyphs = [](const std::string& family, const std::string& text, uint8_t styles) {
            img::TextContent t = content(text, 100, 0, 0);
            t.family = family, t.styles = styles;
            std::vector<QPainterPath> out;
            for (const TextGlyph& g : textGlyphs(*layoutText(t))) out.push_back(g.path);
            return out;
        };
        using S = img::CharStyle;
        QVERIFY(without.empty() || glyphs(without, "a", S::SmallCaps) != glyphs(without, "a", 0));
        if (with.empty()) QSKIP("aucune police avec ses petites capitales");
        img::CharStyle own;
        own.family = with, own.size = 100, own.styles = S::SmallCaps;
        QVERIFY(textFont(own, img::TextContent::AntiAlias::Sharp, false).capitalization() == QFont::MixedCase);
        own.family = without;
        QVERIFY(without.empty() || textFont(own, img::TextContent::AntiAlias::Sharp, false).capitalization() == QFont::SmallCaps);
        QVERIFY(glyphs(with, "a", S::SmallCaps) != glyphs(with, "a", 0));
        QVERIFY(glyphs(with, "A", S::SmallCaps) == glyphs(with, "A", 0)); // une majuscule reste entière
    }

    // Un nouveau texte à puces enregistré dans une action garde ses puces, dans un autre document aussi
    void recordedListText439()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Texte"}}}});
        panel->select({0, 0, -1});
        w.setTool(Tool::Type);
        panel->startRecording();
        const QPointF at = c->fromDoc({60, 100});
        for (const auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, at, c->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
            QApplication::sendEvent(c, &e);
        }
        QVERIFY(c->isEditingText());
        QTest::keyClicks(c, QStringLiteral("un"));
        w.paragraphPanel()->listButton(0)->click();
        QVERIFY(!c->editedContent()->lists.empty());
        c->commitText();
        panel->stop();
        const auto lists = s->doc().activeLayer()->text->lists;
        const auto steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(int(steps.size()), 1);
        CanvasWidget* other = w.newDocument(300, 200, true, Qt::white, 72);
        QTRY_VERIFY(w.currentCanvas() == other);
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(other->session()->doc().activeLayer() && other->session()->doc().activeLayer()->text);
        QCOMPARE(other->session()->doc().activeLayer()->text->text, std::string("un"));
        QVERIFY(other->session()->doc().activeLayer()->text->lists == lists && !lists.empty());
        s->setUnsaved(false);
        other->session()->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest439ObjetsA> registered;
#include "test_439_objetsa.moc"
