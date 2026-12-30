#include "common.h"

#include "imageio.h"

#include "textrender.h"
#include "textstylespanel.h"
#include "typefields.h"
#include "typetaskbar.h"
#include "optionsbar.h"

#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTextBoundaryFinder>

class UiTest491ObjetsA : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width = 600, int height = 400)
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
    static void drag(CanvasWidget* c, QPointF a, QPointF b)
    {
        const auto mouse = [c](QEvent::Type type, QPointF doc) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(c, &e);
        };
        mouse(QEvent::MouseButtonPress, a);
        mouse(QEvent::MouseMove, (a + b) / 2);
        mouse(QEvent::MouseMove, b);
        mouse(QEvent::MouseButtonRelease, b);
    }
    static img::TextContent content(const std::string& text, float size, std::array<double, 6> m = {1, 0, 0, 1, 60, 180})
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = m;
        return t;
    }
    static int addText(Session* s, const img::TextContent& t)
    {
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    static std::vector<uint8_t> read(const img::Layer& l, img::Rect r)
    {
        std::vector<uint8_t> out(size_t(r.w) * r.h * 4);
        l.pixels.readRect(r.translated(-l.x, -l.y), out.data(), std::ptrdiff_t(r.w) * 4);
        return out;
    }

private slots:
    // Options de style de caractère : crénage, casse, position et alignement romain (PhotoCraft #28052)
    void styleBasicFormats491()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.command(QStringLiteral("window.panel.characterStyles"))->trigger();
        TextStylesPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QStringLiteral("characterStylesList")) panel = p;
        QVERIFY(panel);
        using K = img::CharStyle::Kerning;
        using P = img::CharPatch;
        img::TextStyles styles;
        styles.character.push_back({"Fort", {.fields = P::Size, .value = {.size = 20}}, {}});
        // Le style de paragraphe dessous : un crénage de 35 et des caractères romains couchés
        styles.basic.chars = {.fields = P::Kern, .openType = img::CharStyle::RotateRoman, .value = {.kerning = K::Zero, .kern = 35, .openType = img::CharStyle::RotateRoman}};
        const int layer = addText(s, content("Hello", 40));
        s->editTextStyles([&](img::Document& d) { d.textStyles = styles; return img::applyTextStyle(d, false, "Fort", {layer}, true); }, QStringLiteral("Styles"));
        panel->setSession(s);
        panel->editOptions("Fort");
        const auto* o = panel->options();
        const auto include = [&](const char* key) { return o->findChild<QCheckBox*>(QStringLiteral("include") + QLatin1String(key)); };
        auto* kerning = o->findChild<QComboBox*>(QStringLiteral("styleKerning"));
        auto* cases = o->findChild<QComboBox*>(QStringLiteral("styleCase"));
        auto* position = o->findChild<QComboBox*>(QStringLiteral("stylePosition"));
        auto* roman = o->findChild<QCheckBox*>(QStringLiteral("styleRoman"));
        QVERIFY(kerning && cases && position && roman);
        for (const char* key : {"Kerning", "Case", "Position", "Roman"}) QVERIFY2(include(key) && !include(key)->isChecked(), key);
        QCOMPARE(kerning->count(), 2);
        QCOMPARE(cases->count(), 3);
        QCOMPARE(position->count(), 3);
        QCOMPARE(kerning->currentText(), QStringLiteral("35")); // hérité, grisé
        QVERIFY(!kerning->isEnabled() && !roman->isChecked());
        const auto type = [&](const QString& text) {
            kerning->setEditText(text);
            emit kerning->lineEdit()->editingFinished();
            return kerning->currentText();
        };
        for (const char* key : {"Kerning", "Case", "Position", "Roman"}) include(key)->click();
        QVERIFY(kerning->isEnabled() && roman->isChecked()); // l'inclure redresse, malgré le style de paragraphe
        QCOMPARE(type(QStringLiteral("20000")), QStringLiteral("10000"));
        QCOMPARE(type(QStringLiteral("-2000")), QStringLiteral("-1000"));
        QCOMPARE(type(QStringLiteral("rien")), QStringLiteral("-1000"));
        QCOMPARE(type(QStringLiteral("optique")), QStringLiteral("Optique"));
        cases->setCurrentIndex(2);
        emit cases->activated(2);
        cases->setCurrentIndex(1);
        emit cases->activated(1);
        position->setCurrentIndex(2);
        emit position->activated(2);
        o->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        const img::TextStyle* kept = img::findTextStyle(s->doc().textStyles, false, "Fort");
        QVERIFY(kept);
        const P& p = kept->chars;
        QCOMPARE(p.fields, uint32_t(P::Size | P::Kern));
        QVERIFY(p.value.kerning == K::Optical && p.value.kern == 0); // le nombre du paragraphe ne reste pas
        QCOMPARE(p.styles, uint8_t(img::CharStyle::AllCaps | img::CharStyle::SmallCaps | img::CharStyle::Superscript | img::CharStyle::Subscript));
        QCOMPARE(p.value.styles & p.styles, img::CharStyle::AllCaps | img::CharStyle::Subscript);
        QVERIFY((p.openType & img::CharStyle::RotateRoman) && !p.value.hasFeature(img::CharStyle::RotateRoman));
        const auto shown = s->doc().layer(layer).text->charRuns()[0].style;
        QVERIFY(shown.kerning == K::Optical && shown.kern == 0 && shown.has(img::CharStyle::AllCaps) && shown.has(img::CharStyle::Subscript) && !shown.hasFeature(img::CharStyle::RotateRoman));
        // Retirés, les réglages ne sont plus fixés ; la case du romain décochée à la main couche les lettres
        panel->editOptions("Fort");
        QCOMPARE(kerning->currentText(), QStringLiteral("Optique"));
        roman->click();
        for (const char* key : {"Kerning", "Case", "Position"}) include(key)->click();
        o->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        kept = img::findTextStyle(s->doc().textStyles, false, "Fort");
        QVERIFY(kept && kept->chars.fields == P::Size && !kept->chars.styles && kept->chars.value.hasFeature(img::CharStyle::RotateRoman));
        s->setUnsaved(false);
    }

    // La fin d'un caractère se trouve sans relire tout le texte quand les deux voisins sont des lettres seules ; pareille partout
    void nextCharacterShortWay491()
    {
        const QString s = QStringLiteral("Aé e\u0301\r\nœ1\u00ad\u200dか\u3099がガ。漢字\ufe00吾 👨\u200d👩\u200d👧 🇫🇷ß\u0600a\u0b95\u0bbfカ\u309aー");
        for (int i = 0; i < s.size(); ++i) {
            QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, s);
            f.setPosition(i);
            const int n = static_cast<int>(f.toNextBoundary());
            QCOMPARE(nextCharacter(s, i), n > i ? n : std::min(i + 1, static_cast<int>(s.size())));
        }
    }

    // Avec une approche, les arrêts de tabulation tombaient un tiers trop loin ; avec un Tsume, la tabulation n'avait pas de largeur
    void tabStopsWithSpacing491()
    {
        for (int kind = 0; kind < 4; ++kind)
            for (const float every : {36.f, 90.f}) {
                img::TextContent t = content("Un\tdeux\ttrois", 40);
                t.tabs.every = every;
                if (kind == 1) t.tracking = 50;
                if (kind == 2) t.tsume = 0.4f;
                if (kind == 3) t.tsume = 0.4f, t.tracking = -40, t.box = true, t.boxW = 900, t.boxH = 200, t.indentLeft = 7;
                const auto info = layoutText(t);
                const auto& carets = info->lines[0].carets;
                for (const size_t tab : {size_t(2), size_t(7)}) {
                    const double to = carets[tab + 1], from = carets[tab];
                    const double stop = (std::floor(from / every + 1e-6) + 1) * every;
                    QVERIFY2(std::abs(to - stop) < 0.6, qPrintable(QStringLiteral("cas %1, tous les %2 : %3 -> %4").arg(kind).arg(every).arg(from).arg(to)));
                }
            }
    }

    // Le calque se dessine d'après la mise en page que la saisie vient de faire : le même qu'en la refaisant
    void typedLayoutSharedWithLayer491()
    {
        img::TextContent t = content("Un\tdeux ffi\ntrois, quatre", 40);
        t.tsume = 0.4f;
        t.box = true, t.boxW = 400, t.boxH = 300;
        const auto drawn = [](const img::TextContent& one) {
            img::Layer l;
            l.text = std::make_shared<const img::TextContent>(one);
            renderTextLayer(l);
            return read(l, {0, 0, 600, 600});
        };
        const auto alone = drawn(t);
        const auto info = layoutText(t);
        img::TextContent wide = t, other = t;
        wide.tabs.every = 90;
        other.text += "!";
        const auto wideAlone = drawn(wide), otherAlone = drawn(other);
        QVERIFY(alone != wideAlone);
        QVERIFY(alone != otherAlone);
        {
            const KnownTextLayout known(t, *info);
            QCOMPARE(KnownTextLayout::of(t), info.get());
            QVERIFY(!KnownTextLayout::of(wide) && !KnownTextLayout::of(other)); // des arrêts de tabulation différents aussi
            QVERIFY(drawn(t) == alone && drawn(wide) == wideAlone && drawn(other) == otherAlone);
        }
        QVERIFY(!KnownTextLayout::of(t));
    }

    // En petits caractères, les vagues de l'orthographe se touchent toutes : une page mal orthographiée se peignait en 0,7 s
    void manyMisspelledWords491()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 1400, 1400);
        QVERIFY(c);
        std::string text;
        for (int i = 0; i < 5000; ++i) text += "xqz" + std::string(1, char('a' + i % 26)) + (i % 60 == 59 ? "\n" : " ");
        img::TextContent t = content(text, 6, {1, 0, 0, 1, 40, 40});
        t.box = true, t.boxW = 1300, t.boxH = 1300;
        QVERIFY(c->editTextLayer(addText(c->session(), t)));
        QTest::keyClick(c, Qt::Key_Left);
        QApplication::processEvents();
        const auto grabbed = [&](bool spelling) {
            w.tools().textPrefs.spelling = spelling;
            QElapsedTimer e;
            e.start();
            const QImage im = c->grab().toImage();
            return std::pair(im, e.nsecsElapsed() / 1e6);
        };
        const auto [plain, before] = grabbed(false);
        const auto [waved, after] = grabbed(true);
        if (plain == waved) QSKIP("Aucun dictionnaire français");
        QVERIFY2(after - before < 400, qPrintable(QStringLiteral("%1 ms au lieu de %2").arg(after).arg(before)));
        c->commitText();
        c->session()->setUnsaved(false);
    }

    // Vu à l'écran, à 1,5 : trop large pour la fenêtre, la barre d'options disparaissait en entier. Celle de chaque outil défile
    void narrowOptionsBars491()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        auto* bar = w.findChild<OptionsBar*>();
        auto* stack = bar->findChild<QStackedWidget*>();
        const auto check = [&](const QString& what) {
            QApplication::processEvents();
            QWidget* page = stack->currentWidget();
            const auto* view = page->findChild<QScrollArea*>(QString(), Qt::FindDirectChildrenOnly);
            if (!view) return page->findChildren<QWidget*>().isEmpty() ? QString() : what + QStringLiteral(" sans flèches");
            if (!page->isVisible() || page->width() < 200) return what + QStringLiteral(" masquée");
            auto* next = page->findChild<QToolButton*>(QStringLiteral("optionsNext"));
            const bool wide = view->widget()->width() > page->width();
            if (next->isVisible() != wide) return what + QStringLiteral(" flèches");
            for (int i = 0; i < 40 && wide && next->isEnabled(); ++i) next->click();
            if (view->widget()->mapTo(page, QPoint(view->widget()->width(), 0)).x() > page->width()) return what + QStringLiteral(" coupée");
            return QString();
        };
        QStringList wrong;
        for (const int width : {1000, 800, 650}) {
            w.resize(width, 700);
            QApplication::processEvents();
            for (int t = 0; t <= static_cast<int>(Tool::OutlineFill); ++t) {
                w.setTool(static_cast<Tool>(t));
                QString s;
                if (!QTest::qWaitFor([&] { return (s = check(QStringLiteral("%1 px (%2), outil %3").arg(width).arg(w.width()).arg(t))).isEmpty(); }, 1000)) wrong << s;
            }
        }
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join(QLatin1Char('\n'))));
        c->session()->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest491ObjetsA> registered;
#include "test_491_objetsa.moc"
