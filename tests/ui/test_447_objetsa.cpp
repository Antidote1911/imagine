#include "common.h"

#include "colordialogs.h"
#include "findreplace.h"

class UiTest447ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 600, int height = 400)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true, Qt::white, 72);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static int addText(Session* s, const char* text, double y, bool vertical = false)
    {
        img::TextContent t;
        t.text = text;
        t.size = 24;
        t.vertical = vertical;
        t.m = {1, 0, 0, 1, 40, y};
        const int i = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        return i;
    }

private slots:
    // Rechercher et remplacer choisit l'occurrence dans la saisie de son calque, avec l'outil Texte ; regarder ne fait aucune
    // étape, et les remplacements une seule (PhotoCraft #14667)
    void findOpensEdit447()
    {
        QSettings().remove(QStringLiteral("findReplace"));
        const auto reset = qScopeGuard([] { QSettings().remove(QStringLiteral("findReplace")); });
        QSettings().setValue(QStringLiteral("findReplace/skipEnd"), true);
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int a = addText(s, "un chat, un chat", 100), b = addText(s, "le chat", 200, true);
        s->setActiveLayer(a);
        w.setTool(Tool::Brush);
        const auto tool = [&] { return w.tools().tool; };
        const auto text = [&](int i) { return QString::fromStdString(s->doc().layer(i).text->text); };
        const auto state = [&] { return std::pair(s->history().count(), s->history().index()); };
        const auto chosen = [&] {
            const auto [from, to] = c->textSelection();
            return c->editedText().mid(from, to - from);
        };
        const auto openDialog = [&] {
            w.command(QStringLiteral("edit.findAndReplaceText"))->trigger();
            FindReplaceDialog* shown = nullptr;
            for (auto* d : w.findChildren<FindReplaceDialog*>())
                if (d->isVisible()) shown = d;
            return shown;
        };
        const auto click = [](FindReplaceDialog* d, const char* name) { d->findChild<QPushButton*>(QLatin1String(name))->click(); };
        const auto enabled = [](FindReplaceDialog* d, const char* name) { return d->findChild<QPushButton*>(QLatin1String(name))->isEnabled(); };
        const auto before = state();

        QPointer<FindReplaceDialog> dlg = openDialog();
        QVERIFY(dlg);
        dlg->findChild<QLineEdit*>(QStringLiteral("findWhat"))->setText(QStringLiteral("chat"));
        dlg->findChild<QLineEdit*>(QStringLiteral("changeTo"))->setText(QStringLiteral("chien"));
        click(dlg, "findNext");
        QVERIFY(c->isEditingText());
        QCOMPARE(s->doc().active(), a);
        QCOMPARE(c->textSelection(), std::pair(3, 7));
        QCOMPARE(chosen(), QStringLiteral("chat"));
        QCOMPARE(tool(), Tool::Type);
        // La recherche va toujours dans tous les calques : ce n'est pas la saisie d'un texte par l'utilisateur
        QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("findAllLayers"))->isEnabled());
        click(dlg, "findNext");
        QCOMPARE(c->textSelection(), std::pair(12, 16));
        click(dlg, "findNext");
        QCOMPARE(s->doc().active(), b);
        QCOMPARE(chosen(), QStringLiteral("chat"));
        QCOMPARE(tool(), Tool::VerticalType); // l'outil du sens de ce texte
        QCOMPARE(state(), before);
        // La sélection a changé : plus d'occurrence à remplacer ; la saisie reste ouverte
        c->setTextSelection(0, 2);
        QVERIFY(!enabled(dlg, "findReplace") && c->isEditingText());
        // Fermer la fenêtre rend l'outil et le calque, sans étape
        dlg->accept();
        QVERIFY(!c->isEditingText() && !c->textMatch());
        QCOMPARE(tool(), Tool::Brush);
        QCOMPARE(s->doc().active(), a);
        QCOMPARE(state(), before);

        // Remplacer, Rechercher/Remplacer et Tout remplacer : un seul état
        dlg = openDialog();
        QVERIFY(dlg);
        click(dlg, "findNext");
        click(dlg, "findReplace");
        QVERIFY(!c->isEditingText());
        QCOMPARE(text(a), QStringLiteral("un chien, un chat"));
        click(dlg, "findNext");
        QCOMPARE(chosen(), QStringLiteral("chat"));
        c->commitText(); // validée par l'utilisateur sans rien y taper : pas d'étape non plus
        QVERIFY(!enabled(dlg, "findReplaceFind"));
        QCOMPARE(tool(), Tool::Brush);
        QCOMPARE(state().first, before.first + 1);
        click(dlg, "findReplaceAll");
        QCOMPARE(text(a), QStringLiteral("un chien, un chien"));
        QCOMPARE(text(b), QStringLiteral("le chien"));
        QVERIFY(!dlg || !dlg->isVisible());
        QCOMPARE(state().first, before.first + 1);
        QVERIFY(!c->isEditingText());
        s->undo();
        QCOMPARE(text(a), QStringLiteral("un chat, un chat"));
        QCOMPARE(text(b), QStringLiteral("le chat"));

        // Ce qui est tapé dans cette saisie est gardé, en une étape à lui, et la recherche repart du texte changé
        const auto still = state();
        dlg = openDialog();
        QVERIFY(dlg);
        click(dlg, "findNext");
        c->pasteText(QStringLiteral("rat"));
        QVERIFY(!enabled(dlg, "findReplace"));
        click(dlg, "findNext");
        QCOMPARE(text(a), QStringLiteral("un rat, un chat"));
        QCOMPARE(state().second, still.second + 1);
        QCOMPARE(chosen(), QStringLiteral("chat"));
        QCOMPARE(c->textSelection(), std::pair(11, 15));
        click(dlg, "findReplaceFind");
        QCOMPARE(text(a), QStringLiteral("un rat, un chien"));
        QCOMPARE(s->doc().active(), b);
        QVERIFY(c->isEditingText());
        c->cancelText(); // Échap : la saisie se ferme, les remplacements restent
        QCOMPARE(text(a), QStringLiteral("un rat, un chien"));
        QVERIFY(!enabled(dlg, "findReplaceFind"));
        QCOMPARE(state().second, still.second + 2);
        dlg->accept();
        QCOMPARE(state().second, still.second + 2);
    }

    // « Exporter le presse-papiers » décoché : les pixels copiés restent dans Imagine, où ils se collent comme avant
    // (PhotoCraft #1986)
    void exportClipboard447()
    {
        const Preferences kept = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(kept); });
        Preferences prefs = kept;
        QVERIFY(prefs.exportClipboard); // coché au départ
        prefs.exportClipboard = false;
        prefs.save();
        QVERIFY(!Preferences::load().exportClipboard);
        MainWindow w;
        CanvasWidget* c = open(w, 60, 40);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(s->doc().addLayer("Rouge")).pixels.fillRect({5, 5, 20, 10}, {200, 10, 20, 255});
        s->setActiveLayer(1);
        s->commit(QStringLiteral("Calque"));
        const QMimeData* clip = nullptr;
        const auto copy = [&] {
            w.command(QStringLiteral("edit.copy"))->trigger();
            clip = QApplication::clipboard()->mimeData();
        };
        copy();
        QVERIFY(clip && !clip->hasImage() && !clip->hasUrls() && !clip->hasText());
        QTRY_VERIFY(w.command(QStringLiteral("edit.paste"))->isEnabled());
        const int layers = s->doc().layerCount();
        w.command(QStringLiteral("edit.paste"))->trigger();
        QCOMPARE(s->doc().layerCount(), layers + 1);
        // Des pixels choisis, dans un autre document
        s->setActiveLayer(1);
        s->selectMask(img::Mask::rect(60, 40, {5, 5, 8, 4}), QStringLiteral("Sélection"));
        copy();
        QVERIFY(clip && !clip->hasImage());
        CanvasWidget* other = w.newDocument(60, 40, true);
        const int before = other->session()->doc().layerCount();
        w.command(QStringLiteral("edit.paste"))->trigger();
        const img::Document& d = other->session()->doc();
        QCOMPARE(d.layerCount(), before + 1);
        QCOMPARE(img::contentBounds(d.layer(d.active())).w, 8);
        // Une copie faite ailleurs la remplace
        QImage outside(3, 2, QImage::Format_RGB32);
        outside.fill(Qt::green);
        QApplication::clipboard()->setImage(outside);
        w.command(QStringLiteral("edit.paste"))->trigger();
        QCOMPARE(img::contentBounds(d.layer(d.active())).w, 3);
        // Purger le presse-papiers l'oublie aussi
        copy();
        QTRY_VERIFY(w.command(QStringLiteral("edit.purge.clipboard"))->isEnabled());
        QSettings().setValue(QStringLiteral("purge/skipQuestion"), true);
        w.command(QStringLiteral("edit.purge.clipboard"))->trigger();
        QSettings().remove(QStringLiteral("purge/skipQuestion"));
        QTRY_VERIFY(!w.command(QStringLiteral("edit.paste"))->isEnabled());
    }

    // « Mémoriser ce choix » dans Non-concordance du profil incorporé : la réponse devient la règle du mode dans Couleurs…, et
    // les images suivantes s'ouvrent sans question (PhotoCraft #5208)
    void rememberOpenProfile447()
    {
        const img::ColorSettings kept = img::colorSettings();
        const auto restore = qScopeGuard([&] {
            img::colorSettings() = kept;
            colorui::saveSettings();
        });
        img::colorSettings().askMismatch = true;
        img::colorSettings().policyRgb = img::ColorPolicy::Preserve;
        const img::ColorPolicy gray = img::colorSettings().policyGray;
        const img::IccProfilePtr p3 = img::IccProfile::builtin("display-p3");
        QVERIFY(p3);
        const auto document = [&] {
            img::Document d(4, 4);
            d.addLayer("Fond");
            d.color.setProfile(p3);
            return d;
        };
        int asked = 0;
        const auto ask = [&](img::Document& d, bool remember) {
            QTimer::singleShot(0, this, [&asked, remember] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                ++asked;
                dlg->findChild<QRadioButton*>(QStringLiteral("open%1").arg(int(img::OpenAction::Convert)))->setChecked(true);
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("openRemember"));
                if (box && !box->isHidden()) box->setChecked(remember);
                dlg->accept();
            });
            const bool ok = colorui::askOpenProfile(nullptr, QStringLiteral("a.png"), d);
            QCoreApplication::processEvents();
            return ok && !(d.color.profile && d.color.profile->hash() == p3->hash());
        };
        img::Document one = document(), two = document(), three = document();
        QVERIFY(ask(one, false));
        QCOMPARE(asked, 1);
        QVERIFY(img::colorSettings().askMismatch); // sans la case, la question revient
        QVERIFY(ask(two, true));
        QCOMPARE(asked, 2);
        QVERIFY(ask(three, true)); // convertie sans question
        QCOMPARE(asked, 2);
        img::colorSettings() = {};
        colorui::loadSettings(); // et retenu d'un lancement à l'autre
        QVERIFY(!img::colorSettings().askMismatch);
        QCOMPARE(img::colorSettings().policyRgb, img::ColorPolicy::Convert);
        QCOMPARE(img::colorSettings().policyGray, gray);
    }

    // « Le zoom redimensionne les fenêtres » : 100 % et 200 % ajustent la fenêtre flottante comme Zoom avant (PhotoCraft #18194)
    void zoomFitsWindow447()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        w.newDocument(120, 80, true);
        CanvasWidget* c = w.newDocument(300, 200, true);
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        auto* area = w.findChild<DocumentArea*>();
        QVERIFY(area && area->floatingFrame(c));
        const auto size = [&] { return area->floatingFrame(c)->size(); };
        c->zoomTo(0.5, QPointF(c->rect().center()));
        const QSize free = size();
        w.tools().zoomResizesWindows = false;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        QCOMPARE(size(), free);
        w.tools().zoomResizesWindows = true;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        const QSize whole = size();
        QVERIFY(whole != free);
        w.command(QStringLiteral("view.twoHundredPercent"))->trigger();
        QCOMPARE(c->zoom(), 2.0);
        QVERIFY(size().width() > whole.width() && size().height() > whole.height());
        w.tools().zoomResizesWindows = false;
    }
};

static const UiTestsIn<UiTest447ObjetsA> registered;

#include "test_447_objetsa.moc"
