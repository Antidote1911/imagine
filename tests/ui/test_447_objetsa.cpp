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
};

static const UiTestsIn<UiTest447ObjetsA> registered;

#include "test_447_objetsa.moc"
