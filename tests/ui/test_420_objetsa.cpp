#include "common.h"

#include "typefields.h"
#include "textrender.h"

#include <QContextMenuEvent>
#include <QRawFont>
#include <thread>

class UiTest420ObjetsA : public UiTests {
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
    static void drag(CanvasWidget* c, QPointF a, QPointF b, Qt::KeyboardModifiers mods = {})
    {
        mouse(c, QEvent::MouseButtonPress, a, mods);
        mouse(c, QEvent::MouseMove, (a + b) / 2, mods);
        mouse(c, QEvent::MouseMove, b, mods);
        mouse(c, QEvent::MouseButtonRelease, b, mods);
    }
    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }
    static void select(Session* s, QRect r)
    {
        s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {r.x(), r.y(), r.width(), r.height()}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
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
    // Le texte d'un calque tel que ses réglages le dessinent
    static img::Layer drawn(const img::Layer& l)
    {
        img::Layer out;
        out.pixels.setColor(l.pixels.color());
        out.text = l.text;
        renderTextLayer(out);
        return out;
    }
    static bool samePixels(const img::Layer& a, const img::Layer& b)
    {
        const img::Rect r = img::contentBounds(a).united(img::contentBounds(b));
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x)
                if (!(a.pixelAt(x, y) == b.pixelAt(x, y))) return false;
        return !r.empty();
    }
    // Les lignes du menu qu'ouvre un clic droit ; vide : aucun menu
    static QStringList menuAt(CanvasWidget* c, QPointF doc, Qt::KeyboardModifiers mods = {}, QStringList* greyed = nullptr)
    {
        QStringList rows;
        QTimer look;
        connect(&look, &QTimer::timeout, c, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            for (const QAction* a : menu->actions()) {
                if (a->isSeparator()) continue;
                rows << a->text().remove(QLatin1Char('&')).section(QLatin1Char('\t'), 0, 0);
                if (greyed && !a->isEnabled()) *greyed << rows.back();
            }
            menu->close();
        });
        look.start(20);
        const QPoint p = c->fromDoc(doc).toPoint();
        QContextMenuEvent e(QContextMenuEvent::Mouse, p, c->mapToGlobal(p), mods);
        QApplication::sendEvent(c, &e);
        return rows;
    }
    static void addLayer(Session* s, const QString& name) { s->newLayer(name, 0, img::BlendMode::Normal, 100, false, {}); }
    static CanvasWidget* openIn(MainWindow& w, img::ColorMode mode)
    {
        img::Document doc(200, 150);
        doc.color.format = {mode, img::SampleType::U8};
        img::Layer& l = doc.layer(doc.addLayer("Fond"));
        l.pixels.fillRect({0, 0, 200, 150}, img::Rgba8{255, 255, 255, 255});
        l.background = true;
        CanvasWidget* c = w.addDocument(std::move(doc), {});
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static img::Layer render(const img::TextContent& t)
    {
        img::Layer l;
        l.text = std::make_shared<const img::TextContent>(t);
        renderTextLayer(l);
        return l;
    }

private slots:
    // Texte vertical agrandi : toujours les mêmes pixels, quoi qu'on ait dessiné entre-temps ; ses lettres ont la forme de
    // l'horizontal
    void verticalTypeDrawsTheSame420()
    {
        const auto shape = [](double scale, double angle, bool rotate) {
            img::TextContent t = content("Net g", 150, 60, 20);
            t.vertical = true;
            if (rotate) t.openType |= img::CharStyle::RotateRoman;
            const double a = angle * 3.14159265358979 / 180;
            t.m = {scale * std::cos(a), scale * std::sin(a), -scale * std::sin(a), scale * std::cos(a), 150, 60};
            return t;
        };
        for (const bool rotate : {false, true})
            for (const double scale : {1., 1.5, 3., 6.})
                for (const double angle : {0., 20.}) {
                    const img::TextContent t = shape(scale, angle, rotate);
                    const img::Layer first = render(t);
                    for (const double other : {1., 2.5, 4., 8.}) render(shape(other, angle, rotate));
                    QVERIFY2(samePixels(first, render(t)), qPrintable(QStringLiteral("%1 × %2°").arg(scale).arg(angle)));
                    img::Layer apart;
                    std::thread([&] { apart = render(t); }).join();
                    QVERIFY2(samePixels(first, apart), qPrintable(QStringLiteral("%1 × %2°, autre fil").arg(scale).arg(angle)));
                }
        // Une lettre seule, agrandie : le même contour qu'en horizontal, à sa place près
        img::TextContent flat = content("e", 50, 200, 200), column = flat;
        flat.m = column.m = {2, 0, 0, 2, 50, 200};
        column.vertical = true;
        const auto path = [](const img::TextContent& t) {
            std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
            for (const img::Subpath& sp : textOutline(t).subpaths) {
                const auto s = img::subpathBounds(sp);
                b = {std::min(b[0], s[0]), std::min(b[1], s[1]), std::max(b[2], s[2]), std::max(b[3], s[3])};
            }
            return b;
        };
        const auto a = path(flat), b = path(column);
        QVERIFY2(std::abs((a[2] - a[0]) - (b[2] - b[0])) < 0.05 && std::abs((a[3] - a[1]) - (b[3] - b[1])) < 0.05,
                 qPrintable(QStringLiteral("%1 × %2, %3 × %4").arg(a[2] - a[0]).arg(a[3] - a[1]).arg(b[2] - b[0]).arg(b[3] - b[1])));
        QVERIFY(a[2] - a[0] > 50);
    }

    // Une colonne finie par une espace et un liant invisible garde l'ancre du texte (PhotoCraft #12326)
    void verticalJoinersHang420()
    {
        for (const auto align : {img::TextContent::Align::Right, img::TextContent::Align::Center}) {
            const auto of = [&](const char* text) {
                img::TextContent t = content(text, 100, 200, 30);
                t.vertical = true;
                t.align = align;
                return render(t);
            };
            const img::Layer plain = of("AB");
            for (const char* text : {"AB ", "AB \u200D", "AB \u2060", "AB  \u2060"}) QVERIFY2(samePixels(plain, of(text)), text);
        }
    }

    // L'espacement des mots vaut pour chaque espace, même de suite ; sans espacement, rien ne change
    void wordSpacingEachSpace420()
    {
        const auto width = [](const char* text, float word) {
            img::TextContent t = content(text, 20, 100, 40);
            t.spacing.word.ideal = word;
            t.spacing.word.most = std::max(t.spacing.word.most, word);
            return img::contentBounds(render(t)).right();
        };
        const double one = width("a b", 2) - width("a b", 1), three = width("a   b", 2) - width("a   b", 1);
        QVERIFY2(one > 5 && std::abs(three - 3 * one) <= 2, qPrintable(QStringLiteral("%1, %2").arg(one).arg(three)));
    }
};

static const UiTestsIn<UiTest420ObjetsA> registered;
#include "test_420_objetsa.moc"
