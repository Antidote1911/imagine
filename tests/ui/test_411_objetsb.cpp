#include "common.h"

// Règles reprises de PhotoCraft : début d'un plan vidéo, segments avec la Conversion de point
class UiTest411ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }
    static void send(CanvasWidget* c, QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods = Qt::NoModifier)
    {
        const QPointF p = c->fromDoc(doc);
        QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }
    static void drag(CanvasWidget* c, const std::vector<QPointF>& points, Qt::KeyboardModifiers mods = Qt::NoModifier, Qt::KeyboardModifiers later = Qt::NoModifier)
    {
        send(c, QEvent::MouseMove, points.front(), mods);
        send(c, QEvent::MouseButtonPress, points.front(), mods);
        for (size_t i = 1; i < points.size(); ++i) send(c, QEvent::MouseMove, points[i], mods | later);
        send(c, QEvent::MouseButtonRelease, points.back(), mods | later);
    }

private slots:
    // Avant le début de son plan, un calque vidéo ne se peint ni ne se remplit, et la barre d'état le dit (PhotoCraft 5e7375a4d4)
    void beforeVideoClip()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(60, 60, true);
        Session* s = c->session();
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        QVERIFY(img::isVideo(*s->doc().activeLayer()));
        auto later = std::make_shared<img::VideoData>(*s->doc().activeLayer()->video);
        later->start = 2;
        s->doc().activeLayer()->video = later;
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineProps(d, {.duration = 4}); }));
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 3); }));
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 1); }));
        auto* raster = w.command(QStringLiteral("layer.videoLayers.rasterize"));
        QTRY_VERIFY(!raster->isEnabled());
        QSignalSpy refused(s, &Session::refused);
        const int at = s->history().index();
        QVERIFY(!s->fill(img::ToolColor(img::Rgba8{200, 0, 0, 255}), {}, QStringLiteral("Remplir")));
        QCOMPARE(refused.count(), 1);
        QCOMPARE(refused.last().first().toString(), QString::fromStdString(img::beforeClipRefusal()));
        w.setTool(Tool::Brush);
        drag(c, {{20, 20}, {30, 30}});
        QCOMPARE(refused.count(), 2);
        QCOMPARE(s->history().index(), at);
        QCOMPARE(s->doc().activeLayer()->pixelAt(20, 20).a, 0);
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 2); }));
        QTRY_VERIFY(raster->isEnabled());
        drag(c, {{20, 20}, {30, 30}});
        QCOMPARE(refused.count(), 2);
        QCOMPARE(s->history().index(), at + 1);
        QVERIFY(s->doc().activeLayer()->pixelAt(20, 20).a > 0);

        // Vidéo modifiée masquée : le calque ne montre plus ses images, la retouche se perdrait (PhotoCraft #30675)
        auto* altered = w.command(QStringLiteral("layer.videoLayers.showAlteredVideo"));
        altered->trigger();
        QCOMPARE(s->doc().activeLayer()->pixelAt(20, 20).a, 0);
        const int hidden = s->history().index();
        drag(c, {{40, 40}, {50, 50}});
        QCOMPARE(refused.count(), 3);
        QCOMPARE(s->history().index(), hidden);
        altered->trigger();
        QVERIFY(s->doc().activeLayer()->pixelAt(20, 20).a > 0);
        drag(c, {{40, 40}, {50, 50}});
        QCOMPARE(refused.count(), 3);
        QVERIFY(s->doc().activeLayer()->pixelAt(40, 40).a > 0);
    }
};
static const UiTestsIn<UiTest411ObjetsB> registered;
#include "test_411_objetsb.moc"
