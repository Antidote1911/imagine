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
};

static const UiTestsIn<UiTest477ObjetsA> registered;
#include "test_477_objetsa.moc"
