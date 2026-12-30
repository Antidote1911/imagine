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
