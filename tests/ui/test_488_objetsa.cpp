#include "common.h"

#include "glyphspanel.h"
#include "imageio.h"

#include "textrender.h"
#include "textstylespanel.h"
#include "typefields.h"
#include "typetaskbar.h"

#include <QFontDatabase>
#include <QStatusBar>

#include <thread>

class UiTest488ObjetsA : public UiTests {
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

private slots:
    // Vu à l'écran : le menu des familles donnait la moitié de sa hauteur à la case « polices similaires », et coupait les exemples
    void familyListRoom488()
    {
        TypeFields::FamilyBox box;
        box.view()->setMinimumWidth(340);
        box.resize(190, 28);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        QVERIFY(box.view()->window()->width() >= 340);
        box.showPopup();
        QApplication::processEvents();
        auto* similar = box.view()->window()->findChild<QCheckBox*>(QStringLiteral("similarFonts"));
        QVERIFY(similar && similar->isVisible());
        QCOMPARE(similar->parentWidget()->height(), similar->parentWidget()->sizeHint().height());
        QVERIFY(similar->parentWidget()->autoFillBackground());
        const int row = box.view()->sizeHintForRow(0);
        QVERIFY2(box.view()->viewport()->height() >= std::min(box.count(), box.maxVisibleItems()) * row - 2, qPrintable(QString::number(box.view()->viewport()->height())));
        box.hidePopup();
    }

    // Vu à l'écran : avec des polices récentes en tête, la première ouverture ne montrait pas la famille du texte
    void familyListShowsCurrent488()
    {
        QSettings settings;
        const QVariant before = settings.value(QStringLiteral("fonts/recent"));
        const auto put = qScopeGuard([&] { settings.setValue(QStringLiteral("fonts/recent"), before); });
        TypeFields::FamilyBox box;
        if (box.count() < 3 * box.maxVisibleItems()) QSKIP("trop peu de polices");
        settings.setValue(QStringLiteral("fonts/recent"), QStringList{box.itemText(box.count() - 1)});
        box.setCurrentFont(QFont(box.itemText(box.count() / 2)));
        const QString family = box.currentText();
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        box.showPopup();
        QApplication::processEvents();
        const QModelIndex now = box.view()->currentIndex();
        QCOMPARE(now.data().toString(), family);
        QVERIFY(box.view()->viewport()->rect().contains(box.view()->visualRect(now).center()));
        box.hidePopup();
    }

    // Vu à l'écran : l'icône « Centrer le texte » de la barre contextuelle restait horizontale pour un texte vertical
    void verticalCentreIcon488()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        const auto look = [&] {
            const auto* centre = w.typeTaskBar() ? w.typeTaskBar()->findChild<QToolButton*>(QStringLiteral("typeTaskBarAlign1")) : nullptr;
            return centre ? centre->icon().pixmap(18, 18).toImage() : QImage();
        };
        img::TextContent t = content("Essai", 40);
        const int flat = addText(c->session(), t);
        t.vertical = true;
        const int tall = addText(c->session(), t);
        c->session()->setActiveLayer(flat);
        QApplication::processEvents();
        const QImage across = look();
        QVERIFY(!across.isNull());
        c->session()->setActiveLayer(tall);
        QTRY_VERIFY(look() != across);
        c->session()->setActiveLayer(flat);
        QTRY_VERIFY(look() == across);
        c->session()->setUnsaved(false);
    }

    // Vu à l'écran : un PNG RVB 16 bits à couleur transparente s'ouvrait rayé, aux trois quarts de sa largeur (Qt)
    void pngDeepColorKey488()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("clef.png"));
        {
            QFile f(path); // 8 × 4 : la colonne 0 noire, transparente ; ailleurs 200, 20 x, 40 y
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAgAAAAEEAIAAABsPzXkAAAABnRSTlMAAAAAAABupgeRAAAAVklEQVR4nD3NQRHAMAhE0YiICEQgYkUgYkWssMjq/LYTDu/Eh7XeOWdvrMJulHAGbUy+7T+oIsBulHAGbUw4eAOJALtRwhm0MeHrDWwC7EYJZ9DGxH4AWCtKYYsS3uEAAAAASUVORK5CYII="));
        }
        img::Document doc(1, 1);
        QString error;
        QVERIFY2(imageio::read(path, {}, doc, error), qPrintable(error));
        QCOMPARE(doc.width(), 8);
        QCOMPARE(doc.height(), 4);
        QVERIFY(doc.color.format.sample == img::SampleType::U16 && !doc.layer(0).background);
        const QImage shown = imageio::filePreview(doc);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 8; ++x) QCOMPARE(shown.pixelColor(x, y), x ? QColor(200, 20 * x, 40 * y) : QColor(0, 0, 0, 0));
    }

    // Vu à l'écran : avec l'outil Texte, un clic droit dans la boîte de transformation ouvrait le menu du texte
    void typeToolTransformMenu488()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        addText(c->session(), content("Essai", 80));
        w.setTool(Tool::Type);
        const auto has = [&](const QString& label) { return std::ranges::any_of(w.canvasContextItems({80, 170}), [&](const auto& i) { return i.label == label || i.id == label; }); };
        QVERIFY(has(QStringLiteral("type.rasterizeTypeLayer")) && !has(QStringLiteral("edit.transform.warp")));
        c->beginTransform();
        QVERIFY(c->isTransforming());
        QVERIFY(has(QStringLiteral("edit.transform.warp")) && !has(QStringLiteral("type.rasterizeTypeLayer")));
        c->cancelTransform();
        QVERIFY(has(QStringLiteral("type.rasterizeTypeLayer")));
        c->session()->setUnsaved(false);
    }

    // Vu à l'écran : le lissage ne portait pas les mêmes noms dans la barre d'options et dans le menu
    void antialiasNames488()
    {
        MainWindow w;
        const auto* list = w.findChild<OptionsBar*>()->findChild<QComboBox*>(QStringLiteral("textAntialias"));
        QVERIFY(list);
        int i = 0;
        for (const char* id : {"none", "sharp", "crisp", "strong", "smooth", "windowsLcd", "windows"})
            QCOMPARE(list->itemText(i++), w.command(QStringLiteral("type.antiAlias.") + QLatin1String(id))->text().remove(QLatin1Char('&')));
        QCOMPARE(list->count(), i);
    }

    // Vus à l'écran : le panneau Glyphes gardait la police d'avant pour un texte à la police par défaut, et la fin de ses rangées
    // était coupée dans un volet étroit
    void glyphsPanelFont488()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        GlyphsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<GlyphsPanel*>(x)) panel = p;
        QVERIFY(panel);
        auto* family = panel->findChild<QFontComboBox*>(QStringLiteral("glyphsFamily"));
        QString other;
        for (int i = 0; i < family->count() && other.isEmpty(); ++i)
            if (family->itemText(i) != defaultFontFamily()) other = family->itemText(i);
        if (other.isEmpty()) QSKIP("une seule police");
        img::TextContent t = content("Essai", 40);
        const int usual = addText(c->session(), t);
        t.family = other.toStdString();
        const int special = addText(c->session(), t);
        c->session()->setActiveLayer(special);
        QTRY_COMPARE(family->currentFont().family(), other);
        c->session()->setActiveLayer(usual);
        QTRY_COMPARE(family->currentFont().family(), defaultFontFamily());

        auto* area = panel->findChild<QScrollArea*>(QStringLiteral("glyphsScroll"));
        QVERIFY(area && area->widget());
        QVERIFY2(area->widget()->minimumSizeHint().width() <= 260, qPrintable(QString::number(area->widget()->minimumSizeHint().width())));
        c->session()->setUnsaved(false);
    }

    // Vu à l'écran : la police entière restait vide quand son premier glyphe n'a pas de caractère (Noto Sans)
    void glyphsPanelCells488()
    {
        GlyphsPanel panel;
        panel.resize(300, 400);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* grid = panel.findChild<QListView*>(QStringLiteral("glyphsGrid"));
        QVERIFY(grid);
        QTRY_VERIFY(grid->model()->rowCount() > 20);
        grid->doItemsLayout();
        for (const int row : {0, 1, 20}) QCOMPARE(grid->visualRect(grid->model()->index(row, 0)).size(), grid->gridSize());
    }

    // Vu à l'écran : un nom sans police restait dans le champ, comme si le texte l'avait pris
    void unknownFamilyGoesBack488()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        const int layer = addText(c->session(), content("Essai", 40));
        w.setTool(Tool::Type);
        auto* box = w.findChild<OptionsBar*>()->findChild<QFontComboBox*>(QStringLiteral("textFamily"));
        QVERIFY(box);
        const QString shown = box->currentText();
        QVERIFY(!shown.isEmpty());
        for (const bool enter : {true, false}) {
            box->lineEdit()->selectAll();
            QTest::keyClicks(box->lineEdit(), QStringLiteral("zzqqxx"));
            QCOMPARE(box->currentText(), QStringLiteral("zzqqxx"));
            if (enter) QTest::keyClick(box->lineEdit(), Qt::Key_Return);
            else {
                QFocusEvent out(QEvent::FocusOut, Qt::MouseFocusReason);
                QApplication::sendEvent(box, &out);
            }
            QCOMPARE(box->currentText(), shown);
        }
        QCOMPARE(QString::fromStdString(c->session()->doc().layer(layer).text->family), QString());
        c->session()->setUnsaved(false);
    }

    // Vu à l'écran : l'esperluette d'un calque ou d'un fichier soulignait la lettre suivante au lieu de se montrer
    void tabTitleAmpersand488()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        addText(c->session(), content("Noir & blanc", 40));
        auto* tabs = w.documentArea()->tabs();
        QTRY_VERIFY(tabs->tabText(0).contains(QStringLiteral("Noir && blanc")));
        QVERIFY(tabs->tabToolTip(0).contains(QStringLiteral("Noir & blanc")));
        c->session()->setUnsaved(false);
    }

    // Vu à l'écran : le premier clic refaisait la liste, et le second n'était plus un double-clic
    void styleDoubleClick488()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        addText(c->session(), content("Essai", 40));
        TextStylesPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QLatin1String("characterStylesList")) panel = p;
        QVERIFY(panel);
        panel->findChild<QToolButton*>(QStringLiteral("styleNew"))->click();
        QTRY_COMPARE(panel->list()->count(), 2);
        QListWidget* list = panel->list();
        const QPoint at = list->visualItemRect(list->item(1)).center();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at);
        QVERIFY(!panel->options()->isVisible());
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, at);
        QTRY_VERIFY(QApplication::activeModalWidget() == panel->options());
        QTest::keyClick(panel->options(), Qt::Key_Escape);
        QVERIFY(!QApplication::activeModalWidget());
        c->session()->setUnsaved(false);
    }

    // Le Tsume d'un paragraphe se garde d'une frappe à l'autre : le même résultat que dans un fil qui n'a encore rien gardé
    void tightenedParagraphsKept488()
    {
        img::TextContent t = content("Le vif renard AVATAR\nsaute par-dessus\nle chien. Le vif renard AVATAR", 30);
        t.box = true;
        t.boxW = 200;
        t.boxH = 2000;
        t.tsume = 0.6f;
        const auto carets = [](const img::TextContent& text) {
            std::vector<double> out;
            const auto info = layoutText(text);
            for (const auto& line : info->lines) {
                out.push_back(line.start);
                out.push_back(line.base);
                out.insert(out.end(), line.carets.begin(), line.carets.end());
            }
            return out;
        };
        const auto check = [&](const char* what) {
            const std::vector<double> kept = carets(t);
            std::vector<double> fresh;
            std::thread([&] { fresh = carets(t); }).join();
            QVERIFY2(!kept.empty() && kept == fresh, what);
            QVERIFY2(carets(t) == kept, what);
        };
        check("départ");
        t.text += " AV";
        check("frappe");
        t.text.insert(0, "AV\n");
        check("paragraphe de plus");
        t.boxW = 60;
        check("cadre étroit");
        t.tsume = 0.2f;
        check("autre Tsume");
        t.size = 40;
        check("autre corps");
        t.tracking = 200;
        check("approche");
        t.style = "Bold";
        check("style");
        t.runs = {{6, t}};
        t.runs.front().style.tsume = 1;
        check("une plage");
        t.paras.assign(4, {});
        t.paras.back().direction = img::ParaStyle::Direction::Rtl;
        check("sens");
    }

    // Vu à l'écran : pendant un message, la flèche des informations se peignait sur lui
    void statusArrowUnderMessage488()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        auto* arrow = w.findChild<QToolButton*>(QStringLiteral("statusInfoMenu"));
        QVERIFY(arrow && arrow->isVisible());
        w.statusBar()->showMessage(QStringLiteral("Un message"));
        QVERIFY(!arrow->isVisible());
        w.command(QStringLiteral("view.zoomIn"))->trigger(); // la barre se remet à jour
        QApplication::processEvents();
        QVERIFY(!arrow->isVisible());
        w.statusBar()->clearMessage();
        QVERIFY(arrow->isVisible());
        c->session()->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest488ObjetsA> registered;
#include "test_488_objetsa.moc"
