#include "common.h"

#include "psdfiles.h"
#include "typefields.h"

// Les longueurs du texte se montrent et se tapent en points à la résolution du document ; le calque garde des pixels
class UiTest434ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, double resolution = 300, int width = 600, int height = 400)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true, Qt::white, resolution);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        w.setTool(Tool::Type);
        for (const char* id : {"window.panel.character", "window.panel.paragraph"})
            if (QAction* a = w.command(QLatin1String(id)); !a->isChecked()) a->trigger();
        c->setFocus();
        return c;
    }
    static void click(CanvasWidget* c, QPointF at)
    {
        const QPointF p = c->fromDoc(at);
        for (const auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
            QApplication::sendEvent(c, &e);
        }
        QTest::qWait(QApplication::doubleClickInterval() / 40);
    }
    static img::TextContent content(const std::string& text, float size)
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = {1, 0, 0, 1, 40, 150};
        return t;
    }
    static int addText(Session* s, const img::TextContent& t)
    {
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    static const img::TextContent& active(const Session* s) { return *s->doc().activeLayer()->text; }
    static void enter(QComboBox* box, const QString& value)
    {
        box->setEditText(value);
        emit box->lineEdit()->editingFinished();
    }
    static QString pt(double v)
    {
        QString s = QLocale().toString(v, 'f', 2);
        while (s.contains(QLocale().decimalPoint()) && (s.endsWith(QLatin1Char('0')) || s.endsWith(QLocale().decimalPoint()))) s.chop(1);
        return s + QStringLiteral(" pt");
    }
    static QComboBox* barSize(MainWindow& w)
    {
        for (auto* box : w.findChildren<QComboBox*>(QStringLiteral("textSize")))
            if (box->isVisible()) return box;
        return nullptr;
    }
    // Une boîte modale ouverte par run : change la lit et la ferme
    static bool inDialog(const QString& name, const std::function<void(QDialog*)>& change, const std::function<void()>& run)
    {
        bool seen = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            seen = d->objectName() == name;
            if (seen) change(d);
            if (d->isVisible()) d->reject();
        });
        run();
        return seen;
    }
    static bool inParagraphDialog(MainWindow& w, const char* action, const QString& name, const std::function<void(QDialog*)>& change)
    {
        QMenu menu;
        w.paragraphPanel()->fillMenu(menu);
        auto* a = menu.findChild<QAction*>(QLatin1String(action));
        return a && inDialog(name, change, [&] { a->trigger(); });
    }

private slots:
    // 24 points à 300 ppp : 100 pixels, pour un nouveau texte et dans tous les champs
    void pointsFollowResolution434()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        CharacterPanel* chars = w.characterPanel();
        ParagraphPanel* paras = w.paragraphPanel();
        enter(chars->sizeBox(), QStringLiteral("24"));
        click(c, {60, 200});
        QVERIFY(c->isEditingText());
        QCOMPARE(c->editedContent()->size, 100.f);
        QCOMPARE(chars->sizeBox()->currentText(), QStringLiteral("24 pt"));
        c->commitText();
        QCOMPARE(active(s).size, 100.f);
        QVERIFY(barSize(w));
        QCOMPARE(barSize(w)->currentText(), QStringLiteral("24 pt"));
        const auto* properties = w.findChild<QWidget*>(QStringLiteral("propertiesCharacter"));
        if (properties) QCOMPARE(static_cast<const CharacterPanel*>(properties)->sizeBox()->currentText(), QStringLiteral("24 pt"));
        enter(chars->leadingBox(), QStringLiteral("30"));
        QCOMPARE(active(s).leading, 125.f);
        QCOMPARE(chars->leadingBox()->currentText(), QStringLiteral("30 pt"));
        chars->baselineShift()->setValue(6);
        QCOMPARE(active(s).baselineShift, 25.f);
        const float img::ParaStyle::* lengths[] = {&img::ParaStyle::indentLeft, &img::ParaStyle::indentRight, &img::ParaStyle::indentFirst, &img::ParaStyle::spaceBefore, &img::ParaStyle::spaceAfter};
        for (int k = 0; k < 5; ++k) {
            paras->field(k)->setValue(12);
            QCOMPARE(active(s).firstPara().*lengths[k], 50.f);
            QCOMPARE(paras->field(k)->value(), 12.);
        }
        enter(barSize(w), QStringLiteral("12"));
        QCOMPARE(active(s).size, 50.f);
        // Les autres réglages n'ont pas bougé en faisant l'aller et retour
        QCOMPARE(active(s).leading, 125.f);
        QCOMPARE(active(s).firstPara().spaceAfter, 50.f);
        // Un calque agrandi montre la taille qu'on lui voit
        img::TextContent t = active(s);
        t.m = {2, 0, 0, 2, 40, 150};
        s->setLayerText(s->doc().active(), t);
        s->commitText(QStringLiteral("Agrandir"));
        QCOMPARE(chars->sizeBox()->currentText(), QStringLiteral("24 pt"));
        enter(chars->sizeBox(), QStringLiteral("36"));
        QCOMPARE(active(s).size, 75.f);
        s->setUnsaved(false);
    }

    // En pixels, la valeur du calque telle quelle ; en millimètres, celle du papier : une seule conversion
    void otherTypeUnits434()
    {
        const auto initial = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(initial); });
        for (const int unit : {1, 2}) {
            Preferences p = initial;
            p.typeUnit = unit;
            p.save();
            MainWindow w;
            CanvasWidget* c = open(w);
            QVERIFY(c);
            Session* s = c->session();
            img::TextContent t = content("Titre", 100);
            t.indentLeft = 50;
            addText(s, t);
            QComboBox* size = w.characterPanel()->sizeBox();
            QCOMPARE(size->currentText(), unit == 1 ? QStringLiteral("100 px") : QLocale().toString(8.47, 'f', 2) + QStringLiteral(" mm"));
            enter(size, unit == 1 ? QStringLiteral("60") : QLocale().toString(25.4, 'f', 1));
            QCOMPARE(active(s).size, unit == 1 ? 60.f : 300.f);
            enter(size, QStringLiteral("24 pt")); // une unité tapée
            QCOMPARE(active(s).size, 100.f);
            QVERIFY(std::abs(w.paragraphPanel()->field(0)->value() - (unit == 1 ? 50 : 50 * 25.4 / 300)) < 1e-3);
            w.paragraphPanel()->field(0)->setValue(unit == 1 ? 75 : 12.7);
            QCOMPARE(active(s).indentLeft, unit == 1 ? 75.f : 150.f);
            s->setUnsaved(false);
        }
    }

    // La zone de césure se compte en pixels du document, quelle que soit la résolution, comme dans PhotoCraft
    void hyphenationZoneKeepsItsPixels434()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Titre", 100);
        t.hyphenate = true;
        addText(s, t);
        double shown = 0;
        QVERIFY(inParagraphDialog(w, "paragraphHyphenation", QStringLiteral("hyphenationDialog"), [&](QDialog* d) {
            auto* zone = d->findChild<QDoubleSpinBox*>(QStringLiteral("hyphenZone"));
            shown = zone->value();
            zone->setValue(48);
            d->accept();
        }));
        QCOMPARE(shown, 36.);
        QCOMPARE(active(s).hyphenation.zone, 48.f);
        s->setUnsaved(false);
    }

    // Corps automatique : 50 pixels d'écran, en points entiers
    void automaticTypeSize434()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        const double screen = 50 / (c->zoom() * c->devicePixelRatioF());
        QCOMPARE(c->newTextSize(), static_cast<float>(std::round(screen * 72 / 300)));
        click(c, {60, 200});
        QVERIFY(c->isEditingText());
        QCOMPARE(c->editedContent()->size, static_cast<float>(std::round(screen * 72 / 300) * 300 / 72));
        c->cancelText();
        c->session()->setUnsaved(false);
    }

    // Raccourcis de mise en forme pendant la saisie : des pas en points, au texte choisi et au point d'insertion
    void typeKeysStepPoints434()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int i = addText(s, content("Titre", 100));
        QVERIFY(c->editTextLayer(i));
        c->selectAllText();
        QTest::keyClick(c, Qt::Key_Period, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(std::abs(c->editedContent()->size - 25 * 300 / 72.) < 1e-3);
        QTest::keyClick(c, Qt::Key_Up, Qt::AltModifier | Qt::ShiftModifier);
        QVERIFY(std::abs(c->editedContent()->baselineShift - 300 / 72.) < 1e-3);
        QTest::keyClick(c, Qt::Key_Down, Qt::AltModifier); // l'interlignage automatique (30 pt) et un point
        QVERIFY(std::abs(c->editedContent()->leading - 31 * 300 / 72.) < 1e-3);
        c->setTextCaret(5);
        enter(w.characterPanel()->sizeBox(), QStringLiteral("12")); // aux caractères tapés ensuite
        c->setFocus();
        QTest::keyClicks(c, QStringLiteral("s"));
        QCOMPARE(c->editedContent()->styleAt(5).size, 50.f);
        QVERIFY(std::abs(c->editedContent()->styleAt(5).leading - 31 * 300 / 72.) < 1e-3); // le reste vient du voisin, tel quel
        QCOMPARE(c->editedContent()->styleAt(5).baselineShift, c->editedContent()->styleAt(4).baselineShift);
        c->cancelText();
        s->setUnsaved(false);
    }

    // Taille de l'image sans rééchantillonnage : le corps montré change, pas l'image
    void resolutionOnlyChangesShownSize434()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 72);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Titre", 24);
        t.indentLeft = 12;
        addText(s, t);
        QCOMPARE(w.characterPanel()->sizeBox()->currentText(), QStringLiteral("24 pt"));
        const img::TextContent was = active(s);
        const auto drawn = [&] {
            QImage image(s->doc().width(), s->doc().height(), QImage::Format_RGBA8888);
            s->doc().composite(s->doc().bounds(), image.bits(), image.bytesPerLine());
            return image;
        };
        const QImage before = drawn();
        s->resizeImage(s->doc().width(), s->doc().height(), img::Resample::Nearest, 288);
        QCOMPARE(s->doc().resolution, 288.);
        QVERIFY(active(s) == was);
        QCOMPARE(drawn(), before);
        QTRY_COMPARE(w.characterPanel()->sizeBox()->currentText(), QStringLiteral("6 pt"));
        QCOMPARE(w.paragraphPanel()->field(0)->value(), 3.);
        s->undo();
        QTRY_COMPARE(w.characterPanel()->sizeBox()->currentText(), QStringLiteral("24 pt"));
        s->setUnsaved(false);
    }

    // Styles : gardés en pixels comme les textes, montrés et réglés en points ; un style sans calque va à l'outil Texte
    void typeStylesInPoints434()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.command(QStringLiteral("type.panels.characterStyles"))->trigger();
        TextStylesPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->window() && p->list()->objectName() == QStringLiteral("characterStylesList")) panel = p;
        QVERIFY(panel);
        img::TextStyle style;
        style.name = "Titre";
        style.chars.fields = img::CharPatch::Size | img::CharPatch::Leading | img::CharPatch::Shift;
        style.chars.value.size = 100, style.chars.value.leading = 125, style.chars.value.baselineShift = 25;
        s->editTextStyleList([&](img::Document& d) { return d.textStyles.character.push_back(style), true; });
        QTRY_COMPARE(panel->list()->count(), 2);
        // Sans calque de texte : au prochain texte
        emit panel->list()->itemClicked(panel->list()->item(1));
        QCOMPARE(w.tools().text.leading, 30.f);
        QCOMPARE(w.tools().text.baselineShift, 6.f);
        enter(w.characterPanel()->sizeBox(), QStringLiteral("24")); // le corps de l'outil restait un remplacement du style
        click(c, {60, 200});
        c->commitText();
        QVERIFY(active(s).size == 100 && active(s).leading == 125 && active(s).baselineShift == 25);
        QCOMPARE(active(s).charStyle, std::string("Titre"));
        // Un texte aux longueurs du style : pas de « + », et le corps qui s'en écarte puis y revient non plus
        img::TextContent t = content("Titre", 100);
        t.leading = 125, t.baselineShift = 25, t.charStyle = "Titre";
        addText(s, t);
        QTRY_COMPARE(panel->list()->item(1)->text(), QStringLiteral("Titre"));
        enter(w.characterPanel()->sizeBox(), QStringLiteral("23"));
        QTRY_COMPARE(panel->list()->item(1)->text(), QStringLiteral("Titre+"));
        enter(w.characterPanel()->sizeBox(), QStringLiteral("24"));
        QTRY_COMPARE(panel->list()->item(1)->text(), QStringLiteral("Titre"));
        // Options de style
        emit panel->list()->itemDoubleClicked(panel->list()->item(1));
        auto* size = panel->options()->findChild<QDoubleSpinBox*>(QStringLiteral("styleSize"));
        auto* leading = panel->options()->findChild<QComboBox*>(QStringLiteral("styleLeading"));
        auto* shift = panel->options()->findChild<QDoubleSpinBox*>(QStringLiteral("styleShift"));
        QVERIFY(size && leading && shift);
        QCOMPARE(size->value(), 24.);
        QCOMPARE(leading->currentText(), QStringLiteral("30 pt"));
        QCOMPARE(shift->value(), 6.);
        size->setValue(48);
        enter(leading, QStringLiteral("60"));
        shift->setValue(12);
        panel->options()->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        const img::CharStyle& now = s->doc().textStyles.character[0].chars.value;
        QVERIFY(now.size == 200 && now.leading == 250 && now.baselineShift == 50);
        QCOMPARE(active(s).size, 200.f);
        s->setUnsaved(false);
    }

    // Réglages de l'outil et outils prédéfinis : des points, les mêmes dans des documents ouverts à plusieurs résolutions
    void toolSizeAcrossDocuments434()
    {
        MainWindow w;
        CanvasWidget* low = open(w, 72);
        QVERIFY(low);
        CanvasWidget* high = w.newDocument(600, 400, true, Qt::white, 300);
        const auto show = [&](CanvasWidget* c) { w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(c)); };
        w.setTool(Tool::VerticalType); // sans corps automatique : la taille est celle de l'outil dans tous les documents
        enter(w.characterPanel()->sizeBox(), QStringLiteral("24"));
        const QVariantMap preset = captureToolOptions(w.tools(), Tool::Type);
        QCOMPARE(preset.value(QStringLiteral("textSize")).toDouble(), 24.);
        for (CanvasWidget* c : {low, high, low}) {
            show(c);
            QCOMPARE(w.characterPanel()->sizeBox()->currentText(), QStringLiteral("24 pt"));
            c->session()->setActiveLayer(0);
            click(c, {60, 120});
            QVERIFY(c->isEditingText());
            QCOMPARE(c->editedContent()->size, c == high ? 100.f : 24.f);
            c->commitText();
        }
        // Deux textes de 24 points, l'un à côté de l'autre : le panneau suit le document actif
        enter(w.characterPanel()->sizeBox(), QStringLiteral("12")); // celui de 72 ppp
        for (CanvasWidget* c : {high, low}) {
            show(c);
            QCOMPARE(w.tools().textUnits.dpi, c->session()->doc().resolution);
            QCOMPARE(w.characterPanel()->sizeBox()->currentText(), c == high ? QStringLiteral("24 pt") : QStringLiteral("12 pt"));
        }
        for (CanvasWidget* c : {low, high}) c->session()->setUnsaved(false);
    }

    // Une étape garde des points : le même corps sur le papier à toute résolution, décalage, retraits et espaces compris
    void recordedTypeLengths434()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addText(s, content("Titre", 40));
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Texte"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        enter(w.characterPanel()->sizeBox(), QStringLiteral("24"));
        w.characterPanel()->baselineShift()->setValue(6);
        w.paragraphPanel()->field(3)->setValue(12);
        panel->stop();
        const auto steps = panel->sets()[0].actions[0].steps;
        QVERIFY(!steps.empty());
        QVERIFY(QString::fromStdString(steps[0].details[0]).contains(QStringLiteral("24 pt")));
        // Le fichier .atn les garde
        img::atn::Report out, in;
        panel->setSets(img::atn::read(img::atn::write(panel->sets(), out), in));
        for (const double resolution : {72., 300., 600.}) {
            CanvasWidget* d = w.newDocument(300, 200, true, Qt::white, resolution);
            addText(d->session(), content("Autre", 40));
            QVERIFY(panel->playAction(0, 0));
            const double k = resolution / 72;
            QVERIFY(std::abs(active(d->session()).size - 24 * k) < 1e-3);
            QVERIFY(std::abs(active(d->session()).baselineShift - 6 * k) < 1e-3);
            QVERIFY(std::abs(active(d->session()).spaceBefore - 12 * k) < 1e-3);
            d->session()->setUnsaved(false);
        }
        s->setUnsaved(false);
    }

    // Un PSD de 300 ppp : ouvert sans rien changer, retouché en points, enregistré, relu
    void psdAt300Dpi434()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.psd"));
        QString error;
        {
            img::Document d(600, 400);
            d.resolution = 300;
            Session made(std::move(d), QStringLiteral("Nouveau"));
            img::TextContent t = content("Titre", 100);
            t.leading = 125, t.baselineShift = 25, t.indentLeft = 50, t.spaceAfter = 25;
            addText(&made, t);
            QVERIFY(psdfiles::write(path, made.doc(), error));
        }
        MainWindow w;
        QVERIFY(open(w, 72));
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        QCOMPARE(s->doc().resolution, 300.);
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).text) s->setActiveLayer(i);
        QVERIFY(s->doc().activeLayer()->text);
        const auto near = [](double a, double b) { return std::abs(a - b) < 0.01; };
        QVERIFY(near(active(s).size, 100) && near(active(s).leading, 125) && near(active(s).baselineShift, 25) && near(active(s).indentLeft, 50) && near(active(s).spaceAfter, 25));
        QTRY_COMPARE(w.characterPanel()->sizeBox()->currentText(), QStringLiteral("24 pt"));
        QCOMPARE(w.characterPanel()->leadingBox()->currentText(), QStringLiteral("30 pt"));
        QVERIFY(near(w.paragraphPanel()->field(0)->value(), 12));
        const img::TextContent was = active(s);
        enter(w.characterPanel()->sizeBox(), QStringLiteral("12"));
        QVERIFY(near(active(s).size, 50));
        QVERIFY(active(s).leading == was.leading && active(s).firstPara() == was.firstPara());
        QVERIFY(psdfiles::write(path, s->doc(), error));
        s->setUnsaved(false);
        img::Document back(1, 1);
        QVERIFY(psdfiles::read(path, back, error));
        const img::TextContent* t = nullptr;
        for (int i = 0; i < back.layerCount(); ++i)
            if (back.layer(i).text) t = back.layer(i).text.get();
        QVERIFY(t && near(t->size, 50) && near(t->leading, 125) && near(t->baselineShift, 25) && near(t->indentLeft, 50) && near(t->spaceAfter, 25));
    }

    // Panneau Paragraphe : une saisie hors des bornes ou effacée le dit, une fois ; sans un mot dans une autre unité (#31463).
    // Le nom du champ se lit au survol, pas pendant la saisie (#31467)
    void paragraphFieldAlerts434()
    {
        const auto initial = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(initial); });
        for (const int unit : {0, 1}) {
            Preferences p = initial;
            p.typeUnit = unit;
            p.save();
            MainWindow w;
            CanvasWidget* c = open(w, 72);
            QVERIFY(c);
            Session* s = c->session();
            img::TextContent t = content("Titre", 40);
            t.indentLeft = 12;
            addText(s, t);
            QStringList alerts;
            QTimer timer;
            connect(&timer, &QTimer::timeout, &timer, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) alerts << box->text(), box->accept();
            });
            timer.start(5);
            QDoubleSpinBox* field = w.paragraphPanel()->field(0);
            const auto type = [&](const QString& text) {
                alerts.clear();
                field->setFocus();
                field->selectAll();
                if (text.isEmpty()) QTest::keyClick(field, Qt::Key_Backspace);
                else QTest::keyClicks(field, text);
                QTest::keyClick(field, Qt::Key_Return);
                QTest::qWait(60);
                return alerts.size();
            };
            const int states = s->history().count();
            QCOMPARE(type(QStringLiteral("5000")), unit ? 0 : 1);
            QCOMPARE(active(s).indentLeft, 1296.f);
            QCOMPARE(s->history().count(), states + 1);
            if (!unit) QVERIFY(alerts[0].contains(QStringLiteral("296 pt")) && alerts[0].contains(QStringLiteral("La valeur la plus proche")));
            QCOMPARE(type(QStringLiteral("30")), 0);
            QCOMPARE(active(s).indentLeft, 30.f);
            QCOMPARE(type(QString()), unit ? 0 : 1);
            if (!unit) QVERIFY(alerts[0].contains(QStringLiteral("rétablie")));
            QCOMPARE(active(s).indentLeft, 30.f);
            QCOMPARE(field->value(), 30.);
            QCOMPARE(s->history().count(), states + 2);
            timer.stop();
            const auto tip = [&] {
                QToolTip::hideText();
                QHelpEvent help(QEvent::ToolTip, field->rect().center(), field->mapToGlobal(field->rect().center()));
                QApplication::sendEvent(field, &help);
                return QToolTip::text();
            };
            field->window()->activateWindow();
            field->setFocus();
            QTRY_VERIFY(field->hasFocus());
            QVERIFY(tip().isEmpty());
            c->window()->activateWindow();
            c->setFocus();
            QTRY_VERIFY(!field->hasFocus());
            QCOMPARE(tip(), field->toolTip());
            QToolTip::hideText();
            s->setUnsaved(false);
        }
    }

    // Boîte Justification : la valeur optimale suit un minimum ou un maximum qui la dépasse et revient avec lui, l'aperçu
    // pendant la saisie, un texte verrouillé garde la boîte ouverte (PhotoCraft #29164)
    void justificationDialog434()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 72);
        QVERIFY(c);
        Session* s = c->session();
        const int i = addText(s, content("Un mot\nDeux", 40));
        const QString name = QStringLiteral("justificationDialog");
        const auto field = [](QDialog* d, const char* n) { return d->findChild<QDoubleSpinBox*>(QLatin1String(n)); };
        QList<double> ideal;
        bool grey = false;
        QVERIFY(inParagraphDialog(w, "paragraphJustification", name, [&](QDialog* d) {
            grey = !d->findChild<QCheckBox*>(QStringLiteral("justificationPreview"))->isEnabled();
            for (const double least : {120., 80.}) field(d, "wordSpacingLeast")->setValue(least), ideal << field(d, "wordSpacingIdeal")->value();
            for (const double most : {90., 133.}) field(d, "wordSpacingMost")->setValue(most), ideal << field(d, "wordSpacingIdeal")->value();
            // Glisser le libellé, puis Échap
            QLabel* label = nullptr;
            for (QLabel* l : d->findChildren<QLabel*>())
                if (l->text() == QStringLiteral("Espacement des mots :")) label = l;
            if (!label) return;
            const auto mouse = [&](QEvent::Type type, double x) {
                const QPointF p(x, 5);
                QMouseEvent e(type, p, label->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, Qt::LeftButton, {});
                QApplication::sendEvent(label, &e);
            };
            mouse(QEvent::MouseButtonPress, 5);
            mouse(QEvent::MouseMove, 10);
            mouse(QEvent::MouseMove, 55);
            ideal << field(d, "wordSpacingIdeal")->value();
            QTest::keyClick(d, Qt::Key_Escape);
            ideal << field(d, "wordSpacingLeast")->value() << field(d, "wordSpacingIdeal")->value();
        }));
        QVERIFY(grey);
        QCOMPARE(ideal.mid(0, 4), (QList<double>{120, 100, 90, 100}));
        QCOMPARE(ideal.size(), 7);
        QVERIFY(ideal[4] > 100);
        QCOMPARE(ideal.mid(5), (QList<double>{80, 100}));
        // Verrouillé : la raison, puis la boîte reste avec ses valeurs
        s->doc().layer(i).locks = img::LockAll;
        const int states = s->history().count();
        QString why;
        bool stays = false;
        QVERIFY(inParagraphDialog(w, "paragraphJustification", name, [&](QDialog* d) {
            field(d, "autoLeading")->setValue(200);
            QTimer::singleShot(0, d, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) why = box->text(), box->accept();
            });
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            stays = d->isVisible() && field(d, "autoLeading")->value() == 200;
        }));
        QVERIFY(stays && why.contains(QStringLiteral("verrouillé")));
        QCOMPARE(s->history().count(), states);
        s->doc().layer(i).locks = 0;
        // En saisie : l'aperçu sur la vue, le texte tel quel jusqu'à OK, au seul paragraphe du point d'insertion
        QVERIFY(c->editTextLayer(i));
        c->setTextCaret(2);
        bool before = false, during = false, after = false;
        const auto view = [&] { return c->grab().toImage(); };
        QVERIFY(inParagraphDialog(w, "paragraphJustification", name, [&](QDialog* d) {
            const QImage plain = view();
            field(d, "wordSpacingMost")->setValue(500);
            field(d, "wordSpacingIdeal")->setValue(500);
            before = c->editedContent()->spacing.word.ideal == 1;
            during = QTest::qWaitFor([&] { return view() != plain; }, 5000);
            d->findChild<QCheckBox*>(QStringLiteral("justificationPreview"))->setChecked(false);
            after = QTest::qWaitFor([&] { return view() == plain; }, 5000);
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        }));
        QVERIFY(before && during && after);
        QCOMPARE(c->editedContent()->paraAt(0).spacing.word.ideal, 5.f);
        QCOMPARE(c->editedContent()->paraAt(1).spacing.word.ideal, 1.f);
        c->cancelText();
        s->setUnsaved(false);
    }

    // Texte déformé, Style sur Aucun : le reste est grisé et ses champs vides ; un style les ramène (PhotoCraft #32425)
    void warpNoneEmptiesFields434()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 72);
        QVERIFY(c);
        Session* s = c->session();
        const int i = addText(s, content("Vague", 40));
        QStringList seen;
        QVERIFY(inDialog(QStringLiteral("warpTextDialog"), [&](QDialog* d) {
            auto* style = d->findChild<QComboBox*>(QStringLiteral("warpTextStyle"));
            const auto note = [&] {
                QString all = d->findChild<QRadioButton*>(QStringLiteral("warpTextHorizontal"))->isEnabled() ? QStringLiteral("actif") : QStringLiteral("gris");
                for (const char* n : {"warpTextBend", "warpTextHDistort", "warpTextVDistort"}) {
                    auto* f = d->findChild<QSpinBox*>(QLatin1String(n));
                    all += QLatin1Char('|') + f->text().remove(QLatin1Char('%')).trimmed();
                    if (f->isEnabled() != style->currentData().toBool()) all += QStringLiteral("?");
                }
                seen << all;
            };
            note();
            style->setCurrentIndex(style->findData(2)); // Arc
            note();
            d->findChild<QSpinBox*>(QStringLiteral("warpTextHDistort"))->setValue(20);
            style->setCurrentIndex(0);
            note();
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click(); // des champs vides et gris n'arrêtent pas OK
            if (d->isVisible()) seen << QStringLiteral("ouverte");
        }, [&] { w.command(QStringLiteral("type.warpText"))->trigger(); }));
        QCOMPARE(seen, (QStringList{QStringLiteral("gris|||"), QStringLiteral("actif|50|0|0"), QStringLiteral("gris|||")}));
        QVERIFY(!s->doc().layer(i).text->warped());
        s->setUnsaved(false);
    }

    // Taille de l'aperçu de la police › Aucune : le nom seul, à la hauteur d'une ligne ordinaire (PhotoCraft #32324)
    void fontPreviewNone434()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("type/fontPreview")); });
        MainWindow w;
        QVERIFY(open(w, 72));
        auto* family = w.findChild<QFontComboBox*>(QStringLiteral("textFamily"));
        QVERIFY(family && family->count() > 0);
        const auto line = [&] {
            QStyleOptionViewItem o;
            o.widget = family->view();
            o.rect = QRect(0, 0, 500, 40);
            QImage image(500, 40, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter p(&image);
            family->view()->itemDelegate()->paint(&p, o, family->model()->index(0, 0));
            p.end();
            const QImage sample = image.copy(400, 0, 100, 40);
            QImage blank(sample.size(), sample.format());
            blank.fill(sample.pixelColor(0, 0));
            return std::pair(family->view()->itemDelegate()->sizeHint(QStyleOptionViewItem(), family->model()->index(0, 0)).height(), sample != blank);
        };
        const auto large = line();
        QVERIFY(large.second);
        QAction* none = w.command(QStringLiteral("type.fontPreviewSize.off"));
        QVERIFY(none);
        none->trigger();
        QVERIFY(none->isChecked() && !w.command(QStringLiteral("type.fontPreviewSize.large"))->isChecked());
        QVERIFY(line().first < large.first && !line().second);
        MainWindow other;
        QVERIFY(other.command(QStringLiteral("type.fontPreviewSize.off"))->isChecked());
    }
};

static const UiTestsIn<UiTest434ObjetsA> registered;
#include "test_434_objetsa.moc"
