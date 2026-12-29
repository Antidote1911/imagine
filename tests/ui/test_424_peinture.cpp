#include "common.h"

#include "core/colormode.h"
#include "core/gradientpresets.h"
#include "core/nativepixels.h"
#include "mainwindow_p.h"

class UiTest424Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width, int height)
    {
        w.resize(1700, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(width, height, true);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }
    static bool toCmyk(Session* s)
    {
        if (!img::convertMode(s->doc(), img::ColorMode::Cmyk, false, "Fond")) return false;
        s->commit(QStringLiteral("CMJN"));
        return s->doc().color.format.mode == img::ColorMode::Cmyk;
    }
    static std::array<int, 4> inksAt(Session* s, int x, int y)
    {
        const img::Layer& l = *s->doc().activeLayer();
        std::array<float, 5> px{};
        img::readNative(l.pixels, *l.pixels.color(), {x - l.x, y - l.y, 1, 1}, px.data());
        return {qRound(px[0] * 100), qRound(px[1] * 100), qRound(px[2] * 100), qRound(px[3] * 100)};
    }
    // Premier plan et arrière-plan d'encres que leur couleur d'écran ne redonne pas
    static void pick(ToolState& t)
    {
        t.foreground = QColor(204, 51, 51);
        t.background = QColor(51, 51, 204);
        t.picks[0] = ToolState::PickedValues{t.foreground, img::ColorMode::Cmyk, {0.2f, 0.8f, 0.6f, 0.4f}};
        t.picks[1] = ToolState::PickedValues{t.background, img::ColorMode::Cmyk, {0.8f, 0.6f, 0.0f, 0.4f}};
    }
    static constexpr std::array<int, 4> kFore{20, 80, 60, 40}, kBack{80, 60, 0, 40};
    static bool modal(MainWindow& w, const std::function<void(QDialog*)>& act)
    {
        QTimer::singleShot(0, &w, [act] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                const auto close = qScopeGuard([dlg = QPointer(dlg)] { if (dlg && dlg->isVisible()) dlg->reject(); });
                act(dlg);
            }
        });
        return true;
    }
    static void square(Session* s, double x, double y, double side)
    {
        const int index = s->newPath(QStringLiteral("Carré"));
        s->pathAt(index)->subpaths = {{true, {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)}}};
        s->commit(QStringLiteral("Carré"));
    }

private slots:
    // « Dégradés hérités » ajouté deux fois garde son nom, les dégradés par défaut sont numérotés ; le groupe fermé le reste
    // (PhotoCraft #17550)
    void legacyGradientsTwiceKeepTheirName()
    {
        GradientStore& store = GradientStore::instance();
        store.reset();
        const auto restore = qScopeGuard([&] { store.reset(); });
        const size_t defaults = store.groups().size();
        const std::string first = store.groups().front().name;
        store.append(img::builtinGradients());
        QCOMPARE(store.groups()[defaults].name, first + " 1");
        store.reset();
        MainWindow w;
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel);
        const auto append = [&] {
            QMenu menu;
            panel->fillMenu(menu);
            menu.findChild<QAction*>(QStringLiteral("gradientsAppendLegacy"))->trigger();
        };
        append();
        panel->topLevelItem(static_cast<int>(defaults))->setExpanded(true);
        append();
        QCOMPARE(store.groups().size(), defaults + 2);
        QCOMPARE(store.groups()[defaults].name, img::legacyGradients().name);
        QCOMPARE(store.groups()[defaults + 1].name, img::legacyGradients().name);
        QVERIFY(panel->topLevelItem(static_cast<int>(defaults))->isExpanded());
        QVERIFY(!panel->topLevelItem(static_cast<int>(defaults) + 1)->isExpanded());
        // Et d'une séance à l'autre, les deux groupes restent deux
        store.reload();
        QCOMPARE(store.groups().size(), defaults + 2);
        QCOMPARE(store.groups()[defaults + 1].name, img::legacyGradients().name);
    }

    // Un .act de 772 octets qui dit « 0 couleur » : une seule entrée, blanche, sans transparence (PhotoCraft #14374)
    void actWithoutColoursIsOneWhiteEntry()
    {
        const auto file = [](int count, int transparent) {
            QByteArray b(772, '\x20');
            b[768] = static_cast<char>(count >> 8), b[769] = static_cast<char>(count);
            b[770] = static_cast<char>(transparent >> 8), b[771] = static_cast<char>(transparent);
            return b;
        };
        for (const int transparent : {0, 0xffff}) {
            const auto t = colorui::readTable(file(0, transparent), QStringLiteral("act"));
            QVERIFY(t);
            QCOMPARE(t->colors.size(), size_t(1));
            QCOMPARE(t->colors[0], (std::array<uint8_t, 3>{255, 255, 255}));
            QCOMPARE(t->transparent, -1);
        }
        const auto three = colorui::readTable(file(3, 1), QStringLiteral("act"));
        QVERIFY(three && three->colors.size() == 3 && three->transparent == 1);
        QCOMPARE(colorui::readTable(file(3, 1).first(768), QStringLiteral("act"))->colors.size(), size_t(256));
    }
};

static const UiTestsIn<UiTest424Peinture> registered;
#include "test_424_peinture.moc"
