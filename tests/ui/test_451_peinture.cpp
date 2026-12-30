#include "common.h"

#include "mainwindow_p.h"

#include "actionspanel.h"
#include "adjustdialogs.h"
#include "camerarawdialog.h"
#include "contentawarefilldialog.h"
#include "core/lutfile.h"
#include "imagedialogs.h"
#include "imagepick.h"
#include "paintcursors.h"
#include "selectmaskdialog.h"
#include "vanishingdialog.h"
#include "wideangledialog.h"

#include <QScrollArea>
#include <QScrollBar>

// Règles reprises de PhotoCraft : Annuler dans les espaces de travail, boîtes plus hautes que l'écran, aperçu du remplissage
class UiTest451Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width = 200, int height = 150)
    {
        w.resize(1500, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1., QRectF(c->rect()).center());
        return c;
    }

    // Lance la commande et fait agir body sur sa boîte ; faux si elle n'est pas venue
    template <class D> static bool withDialog(MainWindow& w, const char* id, const std::function<void(D*)>& body)
    {
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = dynamic_cast<D*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto closes = qScopeGuard([dlg = QPointer<QDialog>(dlg)] { if (dlg && dlg->isVisible()) dlg->reject(); });
            if (!stepsKept(dlg)) return dlg->reject();
            seen = true;
            body(dlg);
        });
        w.command(QLatin1String(id))->trigger();
        return seen;
    }

    static void key(QWidget* w, bool back)
    {
        QTest::keyClick(w, Qt::Key_Z, back ? Qt::KeyboardModifiers(Qt::ControlModifier) : Qt::ControlModifier | Qt::ShiftModifier);
    }
    static void rest()
    {
        for (int i = 0; i < 6; ++i) QTest::qWait(5);
    }

private slots:
    // Correspondance de couleurs : Ctrl+Z rend la table, les ordres et Simuler d'avant, sans ouvrir de fichier (PhotoCraft #4697)
    void undoColorLookup451()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        c->session()->doc().layer(0).pixels.fillRect({20, 20, 60, 60}, {200, 90, 40, 255});
        const int state = c->session()->history().index();
        QVERIFY(withDialog<AdjustDialog>(w, "image.adjustments.colorLookup", [](AdjustDialog* dlg) {
            rest();
            auto* luts = dlg->findChild<QComboBox*>(QStringLiteral("luts"));
            const auto now = [dlg] { return img::encodeAdjustment(*dlg->adjustment()); };
            const auto pick = [&](const char* look) {
                const int row = luts->findData(QStringList{QStringLiteral("look"), QString::fromUtf8(look)});
                QVERIFY(row > 0);
                luts->setCurrentIndex(row);
                emit luts->activated(row);
                rest();
            };
            QCheckBox* dither = nullptr;
            for (auto* b : dlg->findChildren<QCheckBox*>())
                if (b->text() == QStringLiteral("Simuler")) dither = b;
            QVERIFY(dither);
            std::vector<std::vector<uint8_t>> states{now()};
            QStringList shown{luts->currentText()};
            const auto keep = [&] {
                QVERIFY(now() != states.back());
                states.push_back(now());
                shown << luts->currentText();
            };
            pick(img::kBuiltinLooks[0].id);
            keep();
            dither->click();
            rest();
            keep();
            pick(img::kBuiltinLooks[1].id);
            keep();
            QCOMPARE(states.size(), size_t(4));
            for (size_t i = states.size() - 1; i-- > 0;) {
                key(luts, true);
                rest();
                QVERIFY(now() == states[i]);
                QCOMPARE(luts->currentText(), shown[qsizetype(i)]);
            }
            for (size_t i = 1; i < states.size(); ++i) {
                key(luts, false);
                rest();
                QVERIFY(now() == states[i]);
                QCOMPARE(luts->currentText(), shown[qsizetype(i)]);
            }
        }));
        QCOMPARE(c->session()->history().index(), state);
        c->session()->setUnsaved(false);
    }

    // Un champ numérique sans saisie en cours laisse Ctrl+Z et Maj+Ctrl+Z à l'espace de travail (PhotoCraft #18553)
    void fieldsLeaveUndoToWorkspaces451()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 150}, {200, 90, 40, 255});
        s->doc().layer(0).pixels.fillRect({60, 40, 60, 60}, {40, 90, 200, 255});
        s->commit(QStringLiteral("Pinceau"));
        // Le champ garde sa saisie, puis l'espace a son tour
        const auto tries = [](QAbstractSpinBox* field, const std::function<int()>& count, int with) {
            QVERIFY(field && field->isEnabled());
            QCOMPARE(count(), with);
            field->setFocus();
            key(field, true);
            QCOMPARE(count(), 0);
            key(field, false);
            QCOMPARE(count(), with);
        };
        QVERIFY(withDialog<AdjustDialog>(w, "filter.filterGallery", [&](AdjustDialog* d) {
            const auto field = [d] {
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); // les champs refaits par le pas
                for (auto* f : d->findChildren<QSpinBox*>())
                    if (f->objectName().startsWith(QLatin1String("gallery_"))) return f;
                return static_cast<QSpinBox*>(nullptr);
            };
            QVERIFY(field());
            const int was = field()->value(), other = was == field()->maximum() ? was - 1 : was + 1;
            field()->setValue(other);
            field()->setFocus();
            key(field(), true);
            QCOMPARE(field()->value(), was);
            QCOMPARE(d->focusWidget(), field());
            key(field(), false);
            QCOMPARE(field()->value(), other);
        }));
        QVERIFY(withDialog<CameraRawDialog>(w, "filter.cameraRaw", [&](CameraRawDialog* d) {
            auto* field = d->findChild<QDoubleSpinBox*>(QStringLiteral("cr_exposure"));
            field->setValue(1);
            tries(field, [d] { return qRound(d->settings().exposure); }, 1);
        }));
        QVERIFY(withDialog<VanishingDialog>(w, "filter.vanishingPoint", [&](VanishingDialog* d) {
            QVERIFY(d->addPlane({{{20, 20}, {120, 20}, {120, 100}, {20, 100}}}));
            tries(d->findChild<QDoubleSpinBox*>(QStringLiteral("vpPasteWidth")), [d] { return int(d->state().planes.size()); }, 1);
        }));
        QVERIFY(withDialog<WideAngleDialog>(w, "filter.adaptiveWideAngle", [&](WideAngleDialog* d) {
            d->addConstraint({{30, 20}, {150, 30}, img::WideOrientation::Horizontal});
            tries(d->findChild<QDoubleSpinBox*>(QStringLiteral("wideScale")), [d] { return int(d->settings().constraints.size()); }, 1);
        }));
        s->selectMask(img::Mask::rect(200, 150, {60, 40, 30, 30}), QStringLiteral("Sélection"));
        QVERIFY(withDialog<SelectMaskDialog>(w, "select.selectAndMask", [&](SelectMaskDialog* d) {
            d->setTool(SelectMaskDialog::Tool::Brush);
            d->press(QPointF(150, 20), false, false, 1, 1);
            d->move(QPointF(150, 60), false, 1);
            d->release(QPointF(150, 100), 1);
            tries(d->findChild<QAbstractSpinBox*>(QStringLiteral("selectMaskSize")), [d] { return int(d->state().edits.size()); }, 1);
        }));
        QVERIFY(withDialog<ContentAwareFillDialog>(w, "edit.contentAwareFill", [&](ContentAwareFillDialog* d) {
            d->waitPreview();
            d->press(QPointF(150, 20), {});
            d->move(QPointF(150, 60));
            d->release(QPointF(150, 60));
            tries(d->findChild<QAbstractSpinBox*>(QStringLiteral("cafBrushSize")), [d] { return int(d->state().strokes.size()); }, 1);
        }));
        c->fitToWindow();
        QVERIFY(withDialog<QDialog>(w, "select.focusArea", [&](QDialog* d) {
            auto* undo = d->findChild<QToolButton*>(QStringLiteral("focusAreaUndo"));
            QVERIFY(undo);
            const auto at = [&](double x) { return c->mapToGlobal(c->fromDoc({x, 75.}).toPoint()); };
            imagepick::dragAt(d, at(30), at(90));
            QVERIFY(undo->isEnabled());
            auto* field = d->findChild<QSpinBox*>(QStringLiteral("focusAreaSize"));
            field->setFocus();
            key(field, true);
            QVERIFY(!undo->isEnabled());
        }));
        s->setUnsaved(false);
    }

    // Une boîte plus haute que l'écran fait défiler ses réglages ; OK et Annuler restent en vue, l'ordre des champs aussi (PhotoCraft #1822)
    void tallDialogScrolls451()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        const auto values = [](AdjustDialog& d) {
            std::vector<std::string> v, details;
            ActionsPanel::captureDialog(&d, v, details);
            return v;
        };
        const auto area = [](AdjustDialog& d) { return d.findChild<QScrollArea*>(QStringLiteral("formScroll")); };
        const auto fits = [](AdjustDialog& d) {
            const QRect room = d.screen()->availableGeometry();
            for (auto* b : d.findChildren<QPushButton*>())
                if (b->isDefault() || b->text() == QStringLiteral("Annuler"))
                    if (!d.rect().contains(QRect(b->mapTo(&d, QPoint()), b->size()))) return false;
            return d.height() <= room.height();
        };
        for (const bool later : {false, true}) { // haute dès l'ouverture, ou par des lignes montrées ensuite
            AdjustDialog dlg(&w, c->session(), QStringLiteral("Haute"));
            for (int i = 0; i < 40; ++i) {
                dlg.addSlider(QStringLiteral("Réglage %1").arg(i), 0, 100, i);
                if (i == 20) (new QLineEdit(QStringLiteral("caché"), &dlg))->hide();
            }
            if (later) dlg.showRows(4, dlg.rowCount(), false);
            const auto before = values(dlg);
            bool seen = false;
            QTimer::singleShot(100, &dlg, [&] {
                const auto closes = qScopeGuard([&] { dlg.reject(); });
                if (later) {
                    QVERIFY(!area(dlg));
                    dlg.showRows(4, dlg.rowCount(), true);
                }
                QTRY_VERIFY(area(dlg));
                QTRY_VERIFY(fits(dlg));
                QTRY_VERIFY(area(dlg)->verticalScrollBar()->maximum() > 0);
                QCOMPARE(area(dlg)->horizontalScrollBar()->maximum(), 0);
                QVERIFY(values(dlg) == before);
                const auto fields = dlg.findChildren<QDoubleSpinBox*>();
                QCOMPARE(fields.size(), 40);
                QTRY_VERIFY((area(dlg)->ensureWidgetVisible(fields.last()), !fields.last()->visibleRegion().isEmpty())); // la disposition peut suivre
                seen = true;
            });
            dlg.run(QStringLiteral("Haute"));
            QVERIFY(seen);
        }
        QVERIFY(withDialog<AdjustDialog>(w, "image.adjustments.brightnessContrast", [&](AdjustDialog* d) { QVERIFY(!area(*d)); }));
        c->session()->setUnsaved(false);
    }

    // Remplissage d'après le contenu : au-delà de 4096 px, l'aperçu montre les pixels mêmes qu'Appliquer écrit (PhotoCraft #6530)
    void wideFillPreviewsItsOwnPixels451()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 4600, 48);
        QVERIFY(c);
        Session* s = c->session();
        for (int x = 0; x < 4600; x += 2) s->doc().layer(0).pixels.fillRect({x, 0, 1, 48}, {20, 60, 200, 255});
        for (int x = 1; x < 4600; x += 2) s->doc().layer(0).pixels.fillRect({x, 0, 1, 48}, {230, 200, 40, 255});
        s->commit(QStringLiteral("Rayures"));
        s->selectMask(img::Mask::rect(4600, 48, {100, 20, 4400, 4}), QStringLiteral("Sélection"));
        QVERIFY(withDialog<ContentAwareFillDialog>(w, "edit.contentAwareFill", [&](ContentAwareFillDialog* d) {
            d->waitPreview();
            QVERIFY(d->previewReady());
            const img::Rect r = d->previewRect();
            QVERIFY(r.w > 4096);
            QCOMPARE(d->previewImage().size(), QSize(r.w, r.h));
            QCOMPARE(d->smallPreview().width(), 4096);
            const QImage shown = d->previewImage();
            d->setOutput(ContentAwareFillDialog::Output::Current);
            QVERIFY(d->apply());
            const img::Layer& px = *s->doc().activeLayer();
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    const img::Rgba8 p = px.pixelAt(r.x + x, r.y + y);
                    if (shown.pixelColor(x, y) != QColor(p.r, p.g, p.b, p.a)) QFAIL(qPrintable(QStringLiteral("%1, %2").arg(x).arg(y)));
                }
        }));
        s->setUnsaved(false);
    }

    // Maj de la Pipette : la croix, point actif au centre ; sur un échantillon, les ciseaux avec Alt (PhotoCraft #11748, #17570, #22807)
    void samplerCursors451()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 400, 300);
        QVERIFY(c);
        const qreal ratio = c->devicePixelRatioF();
        c->session()->setSamplers({QPoint(200, 100)});
        const auto hover = [&](double x, double y) {
            QTest::mouseMove(c, c->fromDoc({x, y}).toPoint());
            return c->cursor();
        };
        const auto held = [&](Qt::KeyboardModifiers mods, double x, double y) {
            if (mods & Qt::ShiftModifier) QTest::keyPress(c, Qt::Key_Shift, Qt::ShiftModifier);
            if (mods & Qt::AltModifier) QTest::keyPress(c, Qt::Key_Alt, mods);
            hover(x + 1, y);
            const QCursor got = hover(x, y);
            if (mods & Qt::AltModifier) QTest::keyRelease(c, Qt::Key_Alt, mods & ~Qt::AltModifier);
            if (mods & Qt::ShiftModifier) QTest::keyRelease(c, Qt::Key_Shift, Qt::NoModifier);
            return got;
        };
        const QCursor scissors = paintcursors::arrowWithIcon(QStringLiteral("scissors"), ratio);
        const Qt::KeyboardModifiers both = Qt::ShiftModifier | Qt::AltModifier;
        w.setTool(Tool::Eyedropper);
        QCOMPARE(hover(50, 50).hotSpot(), QPoint(2, 20));
        QCOMPARE(held(Qt::ShiftModifier, 50, 50).hotSpot(), QPoint(11, 11));
        QCOMPARE(held(both, 50, 50).hotSpot(), QPoint(11, 11));
        QCOMPARE(held(both, 200.5, 100.5), scissors);
        QCOMPARE(hover(50, 50).hotSpot(), QPoint(2, 20));
        w.setTool(Tool::ColorSampler);
        QCOMPARE(hover(50, 50).hotSpot(), QPoint(11, 11));
        QCOMPARE(held(Qt::AltModifier, 200.5, 100.5), scissors);
        QCOMPARE(held(Qt::AltModifier, 50, 50).hotSpot(), QPoint(11, 11));
        c->session()->setUnsaved(false);
    }

    // Gomme sur une seule couche de couleur : elle peint le gris de l'arrière-plan, sans toucher à la transparence, même sur
    // un calque ordinaire (PhotoCraft #20010, #17705)
    void eraserPaintsOneChannel451()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Eraser);
        w.tools().activeBrush() = {};
        w.tools().activeBrush().size = 20;
        w.tools().activeBrush().hardness = 1;
        w.tools().background = QColor(0, 0, 255);
        const int gray = img::maskGray({0, 0, 255, 255}).r;
        for (const bool background : {true, false}) {
            if (!background) s->duplicateLayer();
            img::Layer& layer = s->doc().layer(s->doc().active());
            QCOMPARE(layer.background, background);
            layer.pixels.fillRect({0, 0, 200, 150}, {200, 90, 40, 255});
            s->commit(QStringLiteral("Pinceau"));
            for (const int opacity : {100, 50}) {
                w.tools().activeBrush().opacity = float(opacity) / 100;
                s->selectChannel(0, false);
                const QPoint at = c->fromDoc({40. + opacity, 60}).toPoint();
                QTest::mouseClick(c, Qt::LeftButton, {}, at);
                const img::Rgba8 p = s->doc().activeLayer()->pixelAt(40 + opacity, 60);
                const int want = opacity == 100 ? gray : (200 + gray) / 2;
                QVERIFY2(std::abs(p.r - want) <= 1 && p.g == 90 && p.b == 40 && p.a == 255,
                         qPrintable(QStringLiteral("%1 %2 : %3 %4 %5 %6").arg(background).arg(opacity).arg(p.r).arg(p.g).arg(p.b).arg(p.a)));
            }
            // Toutes les couches : la gomme retrouve son geste
            s->selectChannel(-1, false);
            w.tools().activeBrush().opacity = 1;
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({30, 100}).toPoint());
            const img::Rgba8 p = s->doc().activeLayer()->pixelAt(30, 100);
            QVERIFY(background ? p.r == 0 && p.b == 255 && p.a == 255 : p.a == 0);
        }
        s->setUnsaved(false);
    }

    // Nouveau calque rempli du neutre de son mode : en CMJN 8 bits l'image garde ses encres (PhotoCraft #17368)
    void neutralLayerKeepsTheInks451()
    {
        using B = img::BlendMode;
        for (const B mode : {B::Multiply, B::ColorBurn, B::Screen, B::ColorDodge, B::Difference, B::Overlay, B::SoftLight, B::HardLight}) {
            img::Document doc(20, 20);
            doc.addLayer("Fond");
            doc.layer(0).pixels.fillRect({0, 0, 20, 20}, {40, 160, 90, 255});
            QVERIFY(img::convertMode(doc, img::ColorMode::Cmyk, false, "Fond"));
            Session s(std::move(doc), QStringLiteral("Neutre"));
            const auto before = s.sampleValues({5, 5}, 1);
            const auto neutral = neutralColor(mode);
            QVERIFY(before && neutral);
            s.newLayer({}, 0, mode, 100, false, neutral->first);
            const auto after = s.sampleValues({5, 5}, 1);
            QVERIFY(after);
            for (size_t k = 0; k < 4; ++k)
                QVERIFY2(std::abs(after->cmyk[k] - before->cmyk[k]) < 1.5f / 255,
                         qPrintable(QStringLiteral("%1 encre %2 : %3 %4").arg(int(mode)).arg(k).arg(before->cmyk[k]).arg(after->cmyk[k])));
            s.setUnsaved(false);
        }
    }
};

static const UiTestsIn<UiTest451Peinture> registered;
#include "test_451_peinture.moc"
