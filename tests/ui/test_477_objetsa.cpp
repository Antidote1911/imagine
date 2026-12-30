#include "common.h"

#include "core/geometry.h"
#include "core/variables.h"
#include "opentype.h"
#include "patternpicker.h"
#include "propertiespanel.h"
#include "textrender.h"
#include "typefields.h"

#include <QFontDatabase>
#include <QListView>
#include <QRawFont>

class UiTest477ObjetsA : public UiTests {
    Q_OBJECT
    static img::TextContent textIn(const QString& family, const QString& text, const char* language, bool vertical = false)
    {
        img::TextContent t;
        t.text = text.toStdString();
        t.family = family.toStdString();
        t.antialias = img::TextContent::AntiAlias::Smooth;
        t.m = {1, 0, 0, 1, 100, 100};
        t.size = 60;
        t.vertical = vertical;
        t.language = language;
        return t;
    }
    static QImage drawn(const img::TextContent& t)
    {
        QImage im(900, 700, QImage::Format_RGBA8888_Premultiplied);
        im.setDotsPerMeterX(2835);
        im.setDotsPerMeterY(2835);
        im.fill(Qt::transparent);
        QPainter p(&im);
        p.translate(100, 100);
        paintText(p, t, *layoutText(t));
        return im;
    }
    static double ink(const QImage& im)
    {
        double sum = 0;
        for (int y = 0; y < im.height(); ++y)
            for (int x = 0; x < im.width(); ++x) sum += im.pixelColor(x, y).alphaF();
        return sum;
    }
    // Jusqu'à trois polices où ce texte n'a pas la même mise en forme dans cette langue
    static QStringList families(const std::function<bool(const QRawFont&)>& own)
    {
        QStringList out;
        for (const QString& family : QFontDatabase::families()) {
            if (out.size() == 3) break;
            if (!QFontDatabase::isSmoothlyScalable(family)) continue;
            const img::TextContent t = textIn(family, QStringLiteral("a"), "");
            const QRawFont raw = QRawFont::fromFont(textFont(t, t.antialias, false));
            if (raw.isValid() && raw.familyName() == family && own(raw)) out << family;
        }
        return out;
    }

private slots:
    // Texte vertical : chaque caractère prend aussi les formes de sa langue, à l'écran comme par ses contours
    void verticalLanguageForms477()
    {
        const QString text = QStringLiteral("aş");
        const QStringList found = families([&](const QRawFont& f) { return !localForms(f, QStringLiteral("ş"), 0, 1, "ro").empty(); });
        if (found.isEmpty()) QSKIP("aucune police avec des formes roumaines");
        for (const QString& family : found) {
            const img::TextContent plain = textIn(family, text, "", true), own = textIn(family, text, "ro", true);
            const auto a = layoutText(plain), b = layoutText(own);
            QVERIFY(a->localForms.empty());
            QCOMPARE(b->localForms.size(), size_t(1));
            QCOMPARE(b->localForms.begin()->first.first, 1);
            QCOMPARE(b->lines[0].carets, a->lines[0].carets);
            const QImage one = drawn(plain), two = drawn(own);
            QVERIFY2(one != two, qPrintable(family));
            const int half = 100 + static_cast<int>(a->lines[0].carets[1]);
            QCOMPARE(one.copy(0, 0, 900, half), two.copy(0, 0, 900, half)); // le « a » ne bouge pas
            QVERIFY(std::abs(ink(two) / ink(one) - 1) < 0.1);
            const auto before = textGlyphs(*a), after = textGlyphs(*b);
            QCOMPARE(after.size(), before.size());
            QVERIFY(after[0].path == before[0].path && after[1].path != before[1].path);
        }
    }

    // Une langue qui ne lie pas « fi » (le turc distingue i et ı) reçoit les deux lettres, et leur largeur
    void languageUnbindsLigature477()
    {
        const QString text = QStringLiteral("fi");
        const QStringList found = families([&](const QRawFont& f) { return unboundLetters(f, text, 0, 2, "tr") == std::vector<int>{1}; });
        if (found.isEmpty()) QSKIP("aucune police avec une ligature que le turc défait");
        for (const QString& family : found) {
            const auto count = [&](const char* language) { return textGlyphs(*layoutText(textIn(family, text, language))).size(); };
            QCOMPARE(count(""), size_t(1));
            QCOMPARE(count("fr"), size_t(1));
            QCOMPARE(count("tr"), size_t(2));
            const auto turkish = layoutText(textIn(family, text, "tr")), i = layoutText(textIn(family, QStringLiteral("i"), "tr"));
            QVERIFY(std::abs(turkish->lines[0].carets[2] - turkish->lines[0].carets[1] - i->lines[0].carets[1]) < 0.6);
            // Un seul mot en turc : l'autre garde sa ligature
            img::TextContent two = textIn(family, QStringLiteral("fi fi"), "tr");
            const img::TextContent plain = textIn(family, text, "");
            two.runs = {{0, two}, {3, plain}};
            QCOMPARE(textGlyphs(*layoutText(two)).size(), size_t(3));
        }
    }

    // Catalan : le point de « l·l » tient entre les deux lettres, le texte tapé reste
    void catalanGeminate477()
    {
        const QString text = QStringLiteral("al·la");
        const QStringList found = families([&](const QRawFont& f) { return geminate(f, text, 1, "ca"); });
        if (found.isEmpty()) QSKIP("aucune police avec le l géminé");
        for (const QString& family : found) {
            const img::TextContent t = textIn(family, text, "ca");
            const auto plain = layoutText(textIn(family, text, "")), own = layoutText(t), joined = layoutText(textIn(family, QStringLiteral("aŀla"), ""));
            QVERIFY2(own->lines[0].carets.back() < plain->lines[0].carets.back() - 1, qPrintable(family));
            QVERIFY(std::abs(own->lines[0].carets.back() - joined->lines[0].carets.back()) < 0.01);
            QCOMPARE(own->lines[0].carets.size(), size_t(6)); // un point d'insertion par caractère tapé
            QCOMPARE(QString::fromStdString(textLines(t).at(0).text), text); // copié en SVG tel que tapé
            QCOMPARE(exportedText(QStringLiteral("AĿ\u200CLA ŀa")), QStringLiteral("AL·LA ŀa"));
            img::TextContent wide = t, wideJoined = textIn(family, QStringLiteral("aŀla"), "");
            wide.tracking = wideJoined.tracking = 200;
            QVERIFY(std::abs(layoutText(wide)->lines[0].carets.back() - layoutText(wideJoined)->lines[0].carets.back()) < 0.01);
        }
    }

    // Un caractère que la langue compose de plusieurs dessins (les deux accents du vietnamien) les prend tous
    void languageAddsMarks477()
    {
        const QString text = QStringLiteral("ấ");
        const auto forms = [&](const QRawFont& f) { return localForms(f, text, 0, 1, "vi"); };
        const QStringList found = families([&](const QRawFont& f) { return std::ranges::any_of(forms(f), [](const LocalForm& l) { return l.local.size() > 1; }); });
        if (found.isEmpty()) QSKIP("aucune police qui compose les accents du vietnamien");
        for (const QString& family : found)
            for (const bool vertical : {false, true}) {
                const img::TextContent plain = textIn(family, text, "", vertical), own = textIn(family, text, "vi", vertical);
                const auto a = layoutText(plain), b = layoutText(own);
                QCOMPARE(b->lines[0].carets, a->lines[0].carets);
                const QImage one = drawn(plain), two = drawn(own);
                QVERIFY2(one != two, qPrintable(family));
                QVERIFY(ink(two) > ink(one) * 0.8 && ink(two) < ink(one) * 1.25); // la lettre et ses deux accents
            }
    }

    // La liste des polices s'ouvre sur celle du texte, visible et marquée (PhotoCraft #32328)
    void fontListOpensOnFont477()
    {
        const QStringList kept = QSettings().value(QStringLiteral("fonts/recent")).toStringList();
        const auto restore = qScopeGuard([&] { QSettings().setValue(QStringLiteral("fonts/recent"), kept); });
        TypeFields::FamilyBox box;
        TypeFields::watchFamily(&box, [] {}, [](const QString&) {});
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        const int all = box.count();
        if (all < 40) QSKIP("trop peu de polices");
        const QString first = box.itemText(0);
        for (const QStringList& recents : {QStringList(), QStringList{first}}) {
            QSettings().setValue(QStringLiteral("fonts/recent"), recents);
            const int row = all * 2 / 3;
            box.setCurrentIndex(row);
            const QString family = box.currentText();
            box.showPopup();
            const QModelIndex at = box.view()->currentIndex();
            QCOMPARE(at.data().toString(), family);
            QTRY_VERIFY(box.view()->viewport()->rect().intersects(box.view()->visualRect(at)));
            box.hidePopup();
            QTRY_COMPARE(box.count(), all);
        }
    }

    // Un contour de sélection tiré avec le Lasso magnétique s'aligne sur les repères (PhotoCraft #34458)
    void magneticLassoDragSnaps477()
    {
        MoveBench b;
        QVERIFY(b.open());
        b.s->addGuide({.vertical = true, .position = 400}, QStringLiteral("Repère"));
        b.s->doc().setSelection(img::Mask::rect(1000, 800, {200, 200, 100, 100}));
        b.w.setTool(Tool::MagneticLasso);
        b.drag({250, 250}, {97, 40}); // le bord droit à 397
        const img::Rect r = b.s->doc().selection().bounds();
        QCOMPARE(r.x, 300);
        QCOMPARE(r.y, 240);
        QCOMPARE(r.w, 100);
    }

    // Déplacement : les cadres des autres calques, lus une fois par geste, attirent à chaque mouvement ; un calque peint entre deux
    // gestes attire par ses nouveaux bords
    void moveReadsFramesOnce477()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int other = b.box(600, 100, 100, 100);
        const int moved = b.box(100, 300, 100, 100);
        b.s->setActiveLayer(moved);
        const auto x = [&] { return img::contentBounds(b.s->doc().layer(moved)).x; };
        b.send(QEvent::MouseButtonPress, {150, 350});
        for (const double by : {100., 250., 397., 300., 397.}) b.send(QEvent::MouseMove, {150 + by, 350}); // le bord droit à 597
        QCOMPARE(x(), 500);
        b.send(QEvent::MouseMove, {150 + 380, 350});
        QCOMPARE(x(), 480);
        b.send(QEvent::MouseButtonRelease, {150 + 380, 350});
        b.s->doc().layer(other).pixels.fillRect({-50, 0, 60, 100}, {10, 20, 30, 255});
        QCOMPARE(img::contentBounds(b.s->doc().layer(other)).x, 550);
        b.drag({530, 350}, {-33, 0}); // le bord droit à 547
        QCOMPARE(x(), 450);
    }

    // Une section des Propriétés repliée le reste pour les autres calques de texte (PhotoCraft #31507)
    void sectionsShareFold477()
    {
        MainWindow w;
        w.resize(1300, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        int at[2];
        for (int k = 0; k < 2; ++k) {
            img::TextContent t;
            t.text = "Texte";
            t.family = QApplication::font().family().toStdString();
            t.size = 20;
            t.m = {1, 0, 0, 1, 20, 40.0 + 60 * k};
            at[k] = s->newTextLayer(t);
            QVERIFY(at[k] >= 0);
        }
        auto* panel = w.findChild<PropertiesPanel*>();
        QVERIFY(panel);
        const auto section = [&](const QString& title) -> QToolButton* {
            for (auto* b : panel->findChildren<QToolButton*>(QStringLiteral("propertiesSection")))
                if (b->text() == title && b->parentWidget()) return b;
            return nullptr;
        };
        s->setActiveLayer(at[0]);
        QTRY_VERIFY(section(QStringLiteral("Transformer")));
        QCOMPARE(section(QStringLiteral("Transformer"))->arrowType(), Qt::DownArrow);
        section(QStringLiteral("Transformer"))->click();
        QCOMPARE(section(QStringLiteral("Transformer"))->arrowType(), Qt::RightArrow);
        s->setActiveLayer(at[1]);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QTRY_VERIFY(section(QStringLiteral("Transformer")) && section(QStringLiteral("Transformer"))->arrowType() == Qt::RightArrow);
    }

    // Jeux de données importés : deux lignes du même nom donnent deux noms (PhotoCraft 3ce929d8ea)
    void dataSetNames477()
    {
        img::Variables vars;
        vars.defs = {{"Title", 1, img::VarKind::Text}};
        std::vector<img::DataSet> sets;
        img::DataImportProblem problem{};
        const auto names = [&] {
            QStringList out;
            for (const auto& s : sets) out << QString::fromStdString(s.name);
            return out;
        };
        QVERIFY(img::readDataSets(vars, "DataSet,Title\nUn,A\nUn,B\nEnsemble de données 4,C\n,D\n", {true, true, 0}, sets, problem));
        QCOMPARE(names(), (QStringList{QStringLiteral("Un"), QStringLiteral("Ensemble de données 2"), QStringLiteral("Ensemble de données 4"), QStringLiteral("Ensemble de données 5")}));
        // Ajoutés à d'autres : un numéro déjà pris est passé
        vars.dataSets = {{"Ensemble de données 2", {}}};
        QVERIFY(img::readDataSets(vars, "Title\nA\nB\n", {false, false, 0}, sets, problem));
        QCOMPARE(names(), (QStringList{QStringLiteral("Ensemble de données 3"), QStringLiteral("Ensemble de données 4")}));
    }

    // L'info-bulle d'un motif donne son mode, RVB compris (PhotoCraft)
    void patternTooltipMode477()
    {
        PatternPicker picker;
        QVERIFY(picker.topLevelItemCount() > 0);
        const auto& groups = PatternLibrary::instance().groups();
        int seen = 0;
        for (int g = 0; g < picker.topLevelItemCount(); ++g)
            for (int i = 0; i < picker.topLevelItem(g)->childCount(); ++i) {
                const img::Pattern& p = groups[size_t(g)].items[size_t(i)];
                if (p.exact || p.table) continue;
                ++seen;
                QCOMPARE(picker.topLevelItem(g)->child(i)->toolTip(0), QStringLiteral("%1 (%2 × %3 pixels, mode RVB)").arg(QString::fromStdString(p.name)).arg(p.width).arg(p.height));
            }
        QVERIFY(seen > 0);
    }
};

static const UiTestsIn<UiTest477ObjetsA> registered;
#include "test_477_objetsa.moc"
