#include "common.h"

class UiTest01 : public UiTests {
    Q_OBJECT
private slots:
    void darkTheme()
    {
        // Même palette et mêmes champs que dans l'application, dès la première capture.
        QCOMPARE(qApp->palette().color(QPalette::Window), QColor(50, 50, 50));
        QCOMPARE(qApp->palette().color(QPalette::WindowText), QColor(222, 222, 222));
        QCOMPARE(qApp->palette().color(QPalette::Highlight), QColor(55, 142, 240));
        QLineEdit edit;
        edit.resize(120, 32);
        const QImage field = edit.grab().toImage();
        QCOMPARE(field.pixelColor(field.width() / 2, field.height() / 2), QColor(36, 36, 36));
    }

    void diagnosticPreferences()
    {
        QVERIFY(!diagnostics::enabled());
        QVERIFY(!Preferences::load().crashReports);
        const auto reset = qScopeGuard([] {
            diagnostics::stop();
            QSettings().remove(QStringLiteral("prefs/crashReports"));
        });
        MainWindow w;
        auto* prefs = w.command(QStringLiteral("edit.preferences.performance"));
        QVERIFY(prefs);
        const auto change = [&](bool on, bool accept) {
            bool shown = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (accept) dlg->accept(); else dlg->reject(); });
                auto* option = dlg->findChild<QCheckBox*>(QStringLiteral("crashReports"));
                QVERIFY(option);
                option->setChecked(on);
                shown = true;
            });
            prefs->trigger();
            QVERIFY(shown);
        };
        change(true, false);
        QVERIFY(!diagnostics::enabled() && !Preferences::load().crashReports);
        change(true, true);
        QVERIFY(diagnostics::enabled() && Preferences::load().crashReports);
        auto* canvas = w.newDocument(80, 60, true);
        w.setTool(Tool::CloneStamp);
        canvas->session()->newGroup(QStringLiteral("CONFIDENTIEL"));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->fromDoc({20, 20}).toPoint());
        auto* action = w.findChild<QAction*>(QStringLiteral("diagnosticReportsAction"));
        QVERIFY(action);
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            const auto* json = dlg->findChild<QPlainTextEdit*>(QStringLiteral("diagnosticJson"));
            QVERIFY(json && json->isReadOnly());
            const auto* timeline = dlg->findChild<QTreeWidget*>(QStringLiteral("diagnosticTimeline"));
            QVERIFY(timeline && timeline->topLevelItemCount() > 0);
            const auto clicks = timeline->findItems("Alt + ", Qt::MatchStartsWith, 1);
            QCOMPARE(clicks.size(), 1);
            QVERIFY(!clicks.first()->text(2).isEmpty() && !clicks.first()->text(3).isEmpty());
            const auto data = json->toPlainText().toUtf8();
            QVERIFY(!data.contains("CONFIDENTIEL"));
            QVERIFY(data.contains("pointer.press") && data.contains("clone.source.refused") && data.contains("group"));
            QCOMPARE(timeline->topLevelItemCount(), QJsonDocument::fromJson(data).object().value("events").toArray().size());
            QCOMPARE(QJsonDocument::fromJson(data).object().value("status").toString(), QStringLiteral("running"));
            auto* copy = dlg->findChild<QPushButton*>(QStringLiteral("diagnosticCopy"));
            QVERIFY(copy);
            copy->click();
            QCOMPARE(QApplication::clipboard()->text(), json->toPlainText());
            seen = true;
        });
        action->trigger();
        QVERIFY(seen);
        change(false, true);
        QVERIFY(!diagnostics::enabled() && !Preferences::load().crashReports);
        QVERIFY(diagnostics::current().isEmpty());
    }

    void diagnosticRecovery()
    {
        QTemporaryDir storage;
        QVERIFY(storage.isValid());
        const QString path = storage.path();
        const auto reset = qScopeGuard([] { diagnostics::stop(); });
        QVERIFY(diagnostics::start(path));
        QCOMPARE(diagnostics::fileType("CONFIDENTIEL.PSD"), QStringLiteral("psd"));
        QCOMPARE(diagnostics::fileType("photo.CONFIDENTIEL"), QStringLiteral("other"));
        img::Adjustment adj;
        adj.kind = img::Adjustment::Kind::HueSaturation;
        adj.hue = 32;
        adj.lutName = "CONFIDENTIEL";
        const auto params = diagnostics::adjustment(adj);
        QCOMPARE(params.value("hue").toInt(), 32);
        QVERIFY(!QJsonDocument(params).toJson().contains("CONFIDENTIEL"));
        for (int i = 0; i < 145; ++i) diagnostics::record("test.action", nullptr, nullptr, {{"index", i}});
        const auto events = diagnostics::current().value("events").toArray();
        QCOMPARE(events.size(), 100);
        QCOMPARE(events.first().toObject().value("details").toObject().value("index").toInt(), 45);
        QCOMPARE(events.last().toObject().value("details").toObject().value("index").toInt(), 144);
        QVERIFY(diagnostics::recover(path).isEmpty());
        // Autre processus, autre verrou. Une sortie brutale laisse le dernier geste sur disque.
        const auto probe = [&](const QString& mode) {
            QProcess child;
            child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--diagnostic-probe"), path, mode});
            QVERIFY(child.waitForFinished(30000));
            if (mode == "interrupt") QCOMPARE(child.exitCode(), 42);
            else QCOMPARE(child.exitStatus(), QProcess::CrashExit);
        };
        probe(QStringLiteral("interrupt"));
        QCOMPARE(diagnostics::current().value("events").toArray().size(), 100);
        diagnostics::stop();
        const auto recovered = diagnostics::recover(path);
        QCOMPARE(recovered.size(), 1);
        QVERIFY(diagnostics::recover(path).isEmpty());
        const auto read = [&](const QString& file) {
            QFile f(QDir(path).filePath(file));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const auto raw = read(recovered.first());
        QVERIFY(!raw.contains("CONFIDENTIEL") && !raw.contains(path.toUtf8()));
        const auto data = QJsonDocument::fromJson(raw).object();
        QCOMPARE(data.value("status").toString(), QStringLiteral("interrupted"));
        QVERIFY(!data.contains("fault"));
        const auto last = data.value("events").toArray().last().toObject();
        QCOMPARE(last.value("step").toString(), QStringLiteral("pointer.press"));
        QVERIFY(last.value("details").toObject().value("alt").toBool());
        QCOMPARE(last.value("tool").toObject().value("sample").toString(), QStringLiteral("current"));
        QCOMPARE(last.value("document").toObject().value("active").toObject().value("type").toString(), QStringLiteral("group"));
#ifdef Q_OS_LINUX
        if (QFileInfo::exists("/proc/self/status"))
            QVERIFY(last.value("memoryMiB").toObject().value("resident").toInteger() > 0);
        // La sonde n'est pas le processus des tests. Le noyau ne produira pas de fichier mémoire.
        if (data.value("native").toObject().value("signals").toArray().contains(SIGABRT)) {
            probe(QStringLiteral("signal"));
            const auto crashed = diagnostics::recover(path);
            QCOMPARE(crashed.size(), 1);
            const auto incident = QJsonDocument::fromJson(read(crashed.first())).object();
            QCOMPARE(incident.value("status").toString(), QStringLiteral("crash"));
            const auto fault = incident.value("fault").toObject();
            QCOMPARE(fault.value("reason").toString(), QStringLiteral("SIGABRT"));
            QVERIFY(fault.value("thread").toInteger() > 0);
            if (incident.value("native").toObject().value("capture") == "libunwind")
                QVERIFY(QJsonDocument(fault).toJson().contains("imagine+0x"));
        }
        if (data.value("native").toObject().value("signals").toArray().contains(SIGSEGV)) {
            probe(QStringLiteral("read"));
            const auto crashed = diagnostics::recover(path);
            QCOMPARE(crashed.size(), 1);
            const auto fault = QJsonDocument::fromJson(read(crashed.first())).object().value("fault").toObject();
            QCOMPARE(fault.value("reason").toString(), QStringLiteral("SIGSEGV"));
            QVERIFY(fault.contains("nearNull") && !fault.value("nearNull").toBool());
#if defined(__x86_64__)
            QCOMPARE(fault.value("access").toString(), QStringLiteral("read"));
            QVERIFY(fault.value("instruction").toString().startsWith("imagine+0x"));
#endif
        }
#endif
        // Une écriture tronquée n'efface pas les gestes précédents.
        probe(QStringLiteral("interrupt"));
        const QDir folder(path);
        const auto pending = folder.entryList({"pending-*"}, QDir::Dirs);
        QCOMPARE(pending.size(), 1);
        QFile journal(folder.filePath(pending.first() + "/events.bin"));
        QVERIFY(journal.open(QIODevice::ReadWrite) && journal.size() > 1);
        QVERIFY(journal.resize(journal.size() - 1));
        journal.close();
        const auto partial = diagnostics::recover(path);
        QCOMPARE(partial.size(), 1);
        const auto preserved = QJsonDocument::fromJson(read(partial.first())).object().value("events").toArray();
        QCOMPARE(preserved.size(), data.value("events").toArray().size() - 1);
        QCOMPARE(preserved.first().toObject().value("step").toString(), QStringLiteral("session.start"));
        // La rotation des archives ne supprime pas un export choisi par l'utilisateur.
        const auto custom = folder.filePath("report-perso.json");
        QVERIFY(QFile::copy(folder.filePath(partial.first()), custom));
        for (int i = 0; i < 12; ++i) {
            const auto name = QStringLiteral("report-20000101-%1-4041d060-9d02-45aa-ba4e-9e7bd7110ce9.json").arg(i, 9, 10, QChar('0'));
            QVERIFY(QFile::copy(custom, folder.filePath(name)));
        }
        QVERIFY(diagnostics::recover(path).isEmpty());
        QCOMPARE(diagnostics::reports(path).size(), 10);
        QVERIFY(QFileInfo::exists(custom));
        QVERIFY(diagnostics::reports(path).contains(partial.first()));
    }

    void appIcon()
    {
        // Icône de l'application (papillon) : toutes ses tailles dans les ressources, coins transparents
        for (int size : {16, 32, 48, 64, 128, 256, 512}) {
            const QImage img(QStringLiteral(":/app/imagine-%1.png").arg(size));
            QCOMPARE(img.size(), QSize(size, size));
            QCOMPARE(img.pixelColor(0, 0).alpha(), 0);
            QVERIFY(img.pixelColor(size / 2, size / 2).alpha() > 0);
        }
        // La boîte « À propos d'Imagine » : papillon animé, version, onglets, liens et copie des informations
        MainWindow w;
        bool shown = false;
        QTimer::singleShot(0, [&] {
            auto* box = qobject_cast<AboutDialog*>(QApplication::activeModalWidget());
            QVERIFY(box);
            const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); });
            QTRY_VERIFY(box->isActiveWindow());
            QCOMPARE(box->objectName(), QStringLiteral("aboutBox"));
            QCOMPARE(box->windowTitle(), QStringLiteral("À propos d'Imagine"));
            auto* butterfly = box->findChild<QLabel*>(QStringLiteral("aboutButterfly"));
            QVERIFY(butterfly);
            QCOMPARE(butterfly->pixmap().deviceIndependentSize().toSize(), QSize(88, 88));
            QVERIFY(box->width() < 600 && box->height() < 520);
            auto* version = box->findChild<QLabel*>(QStringLiteral("aboutVersion"));
            QVERIFY(!QApplication::applicationVersion().isEmpty());
            QVERIFY(version && version->text() == QStringLiteral("Version ") + QApplication::applicationVersion());
            auto* tabs = box->findChild<QTabWidget*>(QStringLiteral("aboutTabs"));
            QVERIFY(tabs);
            QStringList titles;
            for (int i = 0; i < tabs->count(); ++i) titles << tabs->tabText(i);
            QCOMPARE(titles, (QStringList{QStringLiteral("Présentation"), QStringLiteral("Informations système"),
                                          QStringLiteral("Crédits"), QStringLiteral("Licences")}));
            QCOMPARE(tabs->currentIndex(), 0);
            auto* website = box->findChild<QLabel*>(QStringLiteral("aboutWebsite"));
            auto* github = box->findChild<QLabel*>(QStringLiteral("aboutGithub"));
            QVERIFY(website && website->toolTip() == QStringLiteral("https://antidote1911.github.io/imagine/fr/"));
            QVERIFY(github && github->toolTip() == QStringLiteral("https://github.com/Antidote1911/imagine"));
            QCOMPARE(website->geometry().center().y(), github->geometry().center().y());
            QVERIFY(website->geometry().right() < github->geometry().left());
            for (auto* link : {website, github}) {
                QVERIFY(link->isVisible() && link->openExternalLinks() && !link->wordWrap());
                QVERIFY(link->textInteractionFlags().testFlag(Qt::LinksAccessibleByKeyboard));
                link->setOpenExternalLinks(false); // intercepter l'activation sans lancer de navigateur
                QSignalSpy opened(link, &QLabel::linkActivated);
                link->setFocus(Qt::TabFocusReason);
                QTest::keyClick(link, Qt::Key_Return);
                QCOMPARE(opened.count(), 1);
                QCOMPARE(opened.takeFirst().first().toString(), link->toolTip());
                QVERIFY(box->isVisible());
                QTest::mouseClick(link, Qt::LeftButton, {}, link->rect().center());
                QCOMPARE(opened.count(), 1);
                QCOMPARE(opened.first().first().toString(), link->toolTip());
                link->setOpenExternalLinks(true);
            }
            auto* system = box->findChild<QTextBrowser*>(QStringLiteral("aboutSystem"));
            QVERIFY(system && system->toPlainText().contains(QSettings().fileName()));
            QVERIFY(system->toPlainText().contains(QStringLiteral("Carte graphique")));
            // PhotoCraft est remercié dans l'onglet Crédits
            auto* credits = box->findChild<QTextBrowser*>(QStringLiteral("aboutCredits"));
            QVERIFY(credits && credits->openExternalLinks() && credits->toHtml().contains(QStringLiteral("https://github.com/storytold/photocraft")));
            QVERIFY(!box->findChild<QLabel*>(QStringLiteral("aboutThanks")));
            auto* closeButton = box->findChild<QPushButton*>(QStringLiteral("aboutClose"));
            QVERIFY(closeButton && closeButton->isDefault());
            // Licences : NOTICE d'abord, puis les licences d'Imagine et des éléments tiers
            auto* choice = box->findChild<QComboBox*>(QStringLiteral("aboutLicenceChoice"));
            QVERIFY(choice && choice->count() >= 4 && choice->itemText(0) == QStringLiteral("NOTICE"));
            QVERIFY(choice->findText(QStringLiteral("LICENSE-lucide.txt")) >= 0);
            auto* licence = box->findChild<QPlainTextEdit*>(QStringLiteral("aboutLicence"));
            QVERIFY(licence && licence->toPlainText().contains(QStringLiteral("Antidote1911")));
            choice->setCurrentIndex(choice->findText(QStringLiteral("LICENSE-APACHE")));
            QVERIFY(licence->toPlainText().contains(QStringLiteral("Apache License")));
            // Copier les informations : version, rendu et système
            box->findChild<QPushButton*>(QStringLiteral("aboutCopy"))->click();
            const QString copied = QApplication::clipboard()->text();
            QVERIFY(copied.startsWith(QStringLiteral("Imagine ") + QApplication::applicationVersion()));
            QVERIFY(copied.contains(QStringLiteral("Accélération de l'affichage : ")) && copied.contains(QStringLiteral("Système : ")));
            // Le papillon bat des ailes : l'image change
            auto* wings = box->findChild<QTimer*>(QStringLiteral("aboutWings"));
            QVERIFY(wings && wings->isActive());
            const QImage first = butterfly->pixmap().toImage();
            QTRY_VERIFY_WITH_TIMEOUT(butterfly->pixmap().toImage() != first, 3000);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
                for (int i = 0; i < tabs->count(); ++i) {
                    tabs->setCurrentIndex(i);
                    box->grab().save(dir + QStringLiteral("/a-propos-%1.png").arg(i + 1));
                }
            }
            shown = true;
        });
        for (QAction* menu : w.menuBar()->actions())
            if (menu->menu() && menu->menu()->title() == QStringLiteral("Aide"))
                for (QAction* a : menu->menu()->actions())
                    if (a->text().startsWith(QStringLiteral("À propos"))) a->trigger();
        QVERIFY(shown);
    }

    void butterflyMotion()
    {
        AboutDialog box;
        auto* butterfly = box.findChild<QLabel*>(QStringLiteral("aboutButterfly"));
        auto* timer = box.findChild<QTimer*>(QStringLiteral("aboutWings"));
        QVERIFY(butterfly && timer);
        timer->stop(); // avancer image par image, indépendamment de la vitesse de la machine
        const QImage open = butterfly->pixmap().toImage();
        const auto area = [](const QImage& image) {
            qint64 sum = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x) sum += qAlpha(image.pixel(x, y));
            return sum;
        };
        const qint64 full = area(open);
        qint64 minimum = full;
        QList<qint64> beats;
        for (int i = 0; i < 100; ++i) {
            QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
            const QImage frame = butterfly->pixmap().toImage();
            QCOMPARE(frame.size(), open.size());
            // Antenne, tête, thorax et abdomen, repérés sur l'icône de 512 px.
            for (QPoint point : {QPoint(211, 113), QPoint(257, 178), QPoint(270, 201), QPoint(304, 262)}) {
                const QPoint at = point * (open.width() / 512.0);
                const QRgb a = open.pixel(at), b = frame.pixel(at);
                QVERIFY(qAlpha(a) > 0);
                // L'aile passe sous les pixels partiellement transparents du corps.
                QVERIFY(std::abs(qAlpha(a) - qAlpha(b)) <= 2 && std::abs(qRed(a) - qRed(b)) <= 2 &&
                        std::abs(qGreen(a) - qGreen(b)) <= 2 && std::abs(qBlue(a) - qBlue(b)) <= 2);
            }
            minimum = std::min(minimum, area(frame));
            if (frame == open) {
                beats << minimum;
                minimum = full;
            }
            if (timer->interval() > 500) break;
        }
        QCOMPARE(butterfly->pixmap().toImage(), open);
        QCOMPARE(beats.size(), 2);
        QVERIFY(beats[0] < full * 0.6 && beats[0] < beats[1] && beats[1] < full * 0.9);
    }

    void paintUndoLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().count(), 2); // « Nouveau », puis « Nouveau calque »

        // Menus de Photoshop : les dix menus (avec Modules externes) et Aide ; une commande faite est active, une autre grisée
        QCOMPARE(w.menuBar()->actions().size(), 11);
        QCOMPARE(w.menuBar()->actions().first()->text(), QStringLiteral("Fichier"));
        QVERIFY(w.command(QStringLiteral("file.new"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("layer.flattenImage"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("image.trap")) && !w.command(QStringLiteral("image.trap"))->isEnabled());

        // Le panneau Calques montre les deux calques, celui du haut en premier
        auto* layerList = w.findChild<QListWidget*>();
        QVERIFY(layerList);
        QTRY_COMPARE(layerList->count(), 2);
        QCOMPARE(layerList->item(0)->text(), QStringLiteral("Calque 1"));

        w.tools().brush.size = 30;
        w.tools().brush.hardness = 1;
        w.tools().brush.smoothing.amount = 0; // trait exact : les événements du test arrivent sans délai
        w.tools().foreground = QColor(255, 0, 0);

        // Trait horizontal au milieu du document
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 150));
        QTest::mouseMove(canvas, at(200, 150));
        QTest::mouseMove(canvas, at(300, 150));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(300, 150));

        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));
        QCOMPARE(s->render().pixelColor(200, 50), QColor(255, 255, 255));
        QCOMPARE(s->history().count(), 3);
        QVERIFY(s->isModified());

        // Le calque masqué ne se voit plus
        s->setLayerVisible(1, false);
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 255, 255));
        s->undo();
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));

        // Gomme, puis annulation du tout
        w.setTool(Tool::Eraser);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(200, 150));
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 255, 255));
        s->undo();
        s->undo();
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 255, 255));
        QCOMPARE(s->history().index(), 1); // il ne reste que la création du calque à annuler
        s->redo();
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));

        // Outil Zoom : un clic passe au palier suivant, Alt + clic au précédent
        w.setTool(Tool::Zoom);
        canvas->zoomActual();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QCOMPARE(canvas->zoom(), 2.0);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->rect().center());
        QCOMPARE(canvas->zoom(), 1.0);
        // Tous les outils de Photoshop sont faits
        for (int t = 0; t < static_cast<int>(Tool::Count); ++t) QVERIFY2(toolInfo(static_cast<Tool>(t)).done, qPrintable(toolName(static_cast<Tool>(t))));

        // Raccourcis des outils
        QTest::keyClick(&w, Qt::Key_B);
        QCOMPARE(w.tools().tool, Tool::Brush);
        QTest::keyClick(&w, Qt::Key_E);
        QCOMPARE(w.tools().tool, Tool::Eraser);

        // Pipette
        w.setTool(Tool::Eyedropper);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(w.tools().foreground, QColor(255, 255, 255));

        // Calques : ajout, fusion, aplatissement
        s->addLayer();
        QCOMPARE(s->doc().layerCount(), 3);
        s->flatten();
        QCOMPARE(s->doc().layerCount(), 1);
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));
        QTest::qWait(50); // laisse les panneaux se reconstruire

        // Captures pour contrôler l'aspect à l'œil : IMAGINE_CAPTURES=dossier ./ui_test
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            s->addLayer();
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/fenetre.png"));
            for (QAction* top : w.menuBar()->actions()) {
                top->menu()->adjustSize();
                top->menu()->grab().save(shots + QStringLiteral("/menu-%1.png").arg(top->text()));
            }
        }

        s->markSaved(QStringLiteral("/tmp/essai.png")); // pas de question à la fermeture
        w.close();
    }

    void selections()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        w.command(QStringLiteral("view.snap"))->trigger(); // tracés au pixel près, sans magnétisme
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            for (const QPoint p : {(from + to) / 2, to}) { // les touches restent enfoncées pendant le tracé
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto bounds = [&] { return toQRect(s->doc().selection().bounds()); };

        // Sans sélection : Désélectionner et Intervertir sont grisés
        QVERIFY(!w.command(QStringLiteral("select.deselect"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("select.inverse"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("select.all"))->isEnabled());

        // Rectangle de sélection (touche M), accroché aux pixels
        QTest::keyClick(&w, Qt::Key_M);
        QCOMPARE(w.tools().tool, Tool::RectMarquee);
        drag(at(100, 50), at(200, 150));
        QCOMPARE(bounds(), QRect(100, 50, 100, 100));
        QVERIFY(w.command(QStringLiteral("select.deselect"))->isEnabled());
        QCOMPARE(s->history().count(), 3);

        // Maj à l'appui : ajouter ; Alt : soustraire ; Maj + Alt : intersection
        drag(at(150, 50), at(300, 150), Qt::ShiftModifier);
        QCOMPARE(bounds(), QRect(100, 50, 200, 100));
        drag(at(90, 40), at(150, 160), Qt::AltModifier);
        QCOMPARE(bounds(), QRect(150, 50, 150, 100));
        drag(at(0, 0), at(200, 100), Qt::ShiftModifier | Qt::AltModifier);
        QCOMPARE(bounds(), QRect(150, 50, 50, 50));

        // Le pinceau ne peint que dans la sélection
        w.setTool(Tool::Brush);
        w.tools().brush.size = 40;
        w.tools().brush.hardness = 1;
        w.tools().brush.smoothing.amount = 0;
        w.tools().foreground = QColor(0, 0, 255);
        drag(at(120, 75), at(260, 75));
        QCOMPARE(s->render().pixelColor(175, 75), QColor(0, 0, 255));
        QCOMPARE(s->render().pixelColor(140, 75), QColor(255, 255, 255));
        QCOMPARE(s->render().pixelColor(210, 75), QColor(255, 255, 255));

        // Intervertir, tout sélectionner, désélectionner, resélectionner
        w.command(QStringLiteral("select.inverse"))->trigger();
        QCOMPARE(bounds(), QRect(0, 0, 400, 300));
        QCOMPARE(int(s->doc().selection().at(175, 75)), 0);
        w.command(QStringLiteral("select.all"))->trigger();
        QCOMPARE(int(s->doc().selection().at(175, 75)), 255);
        QVERIFY(!w.command(QStringLiteral("select.reselect"))->isEnabled());
        w.command(QStringLiteral("select.deselect"))->trigger();
        QVERIFY(!s->doc().hasSelection());
        QVERIFY(w.command(QStringLiteral("select.reselect"))->isEnabled());
        w.command(QStringLiteral("select.reselect"))->trigger();
        QCOMPARE(bounds(), QRect(0, 0, 400, 300));
        s->undo(); // la sélection suit l'historique
        QVERIFY(!s->doc().hasSelection());

        // Un simple clic avec l'outil désélectionne
        w.setTool(Tool::RectMarquee);
        drag(at(10, 10), at(60, 60));
        QVERIFY(s->doc().hasSelection());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(300, 200));
        QVERIFY(!s->doc().hasSelection());

        // Ellipse (Maj + M passe à l'outil suivant du groupe)
        QTest::keyClick(&w, Qt::Key_M, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::EllipseMarquee);
        drag(at(100, 100), at(200, 200));
        QCOMPARE(bounds(), QRect(100, 100, 100, 100));
        QCOMPARE(int(s->doc().selection().at(150, 150)), 255);
        QCOMPARE(int(s->doc().selection().at(102, 102)), 0);

        // Rangée et colonne d'un pixel
        w.setTool(Tool::SingleRowMarquee);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 20));
        QCOMPARE(bounds(), QRect(0, 20, 400, 1));
        w.setTool(Tool::SingleColumnMarquee);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 20));
        QCOMPARE(bounds(), QRect(50, 0, 1, 300));
        // Glisser hors de la sélection : la colonne suit le pointeur et se pose au relâchement
        drag(at(70, 20), at(120, 80));
        QCOMPARE(bounds(), QRect(120, 0, 1, 300));

        // L prend le premier outil du groupe, le Pinceau de sélection (ordre de PhotoCraft) ; Maj + L passe au Lasso
        QTest::keyClick(&w, Qt::Key_L);
        QCOMPARE(w.tools().tool, Tool::SelectionBrush);
        QTest::keyClick(&w, Qt::Key_L, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::Lasso);
        // Lasso : triangle tracé à main levée
        w.tools().selectionSettings().antialias = false;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(canvas, at(150, 50));
        QTest::mouseMove(canvas, at(50, 150));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(50, 150));
        QCOMPARE(int(s->doc().selection().at(60, 60)), 255);
        QCOMPARE(int(s->doc().selection().at(140, 140)), 0);

        // Lasso polygonal : trois clics, Entrée ferme ; puis Échap abandonne un tracé
        w.setTool(Tool::PolygonLasso);
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(200, 200));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(300, 200));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(300, 280));
        QCOMPARE(s->history().count(), states); // rien tant que le polygone est ouvert
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(int(s->doc().selection().at(290, 210)), 255);
        QCOMPARE(int(s->doc().selection().at(210, 270)), 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 10));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(int(s->doc().selection().at(290, 210)), 255);

        // Ctrl-clic : son point ferme le tracé (PhotoCraft #18112) ; avec un seul sommet, il l'abandonne (#21652)
        w.command(QStringLiteral("view.snap"))->trigger();
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        const auto step = [&] { return s->history().label(s->history().index()); };
        click(10, 10);
        click(110, 10);
        click(110, 110, Qt::ControlModifier);
        QCOMPARE(s->history().count(), states + 2);
        QCOMPARE(int(s->doc().selection().at(100, 50)), 255);
        QCOMPARE(int(s->doc().selection().at(20, 100)), 0);
        // Ajouter à la sélection : rien n'est enregistré, la sélection reste
        click(10, 200, Qt::ShiftModifier);
        click(60, 200, Qt::ControlModifier);
        QCOMPARE(s->history().count(), states + 2);
        QCOMPARE(int(s->doc().selection().at(100, 50)), 255);
        QTest::keyClick(canvas, Qt::Key_Return); // plus de tracé ouvert
        QCOMPARE(s->history().count(), states + 2);
        // Nouvelle sélection : une étape Désélectionner
        click(10, 200);
        click(60, 200, Qt::ControlModifier);
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->history().count(), states + 3);
        QCOMPARE(step(), QStringLiteral("Désélectionner"));
        // Sans sélection : rien
        click(10, 200);
        click(60, 200, Qt::ControlModifier);
        QCOMPARE(s->history().count(), states + 3);
        click(60, 200, Qt::ControlModifier | Qt::AltModifier); // le premier appui ne pose aucun point
        click(110, 200);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(s->history().count(), states + 3);
        s->undo();
        w.command(QStringLiteral("view.snap"))->trigger();

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/selection.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Le tracé bleu suit immédiatement le masque vectoriel. Vérifier aussi les couleurs de la vue,
    // déjà affichée avant le geste, pour détecter les tuiles qui garderaient l'ancienne position.
    void moveShapeLayer_data()
    {
        QTest::addColumn<int>("tool");
        QTest::newRow("rectangle") << int(Tool::Rectangle);
        QTest::newRow("ellipse") << int(Tool::EllipseShape);
        QTest::newRow("triangle") << int(Tool::Triangle);
        QTest::newRow("polygone") << int(Tool::Polygon);
    }

    void moveShapeLayer()
    {
        QFETCH(int, tool);
        MainWindow w;
        w.resize(1700, 980);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(480, 240, true);
        QTRY_VERIFY(canvas->width() > 480);
        Session* s = canvas->session();
        ViewExtras extras = canvas->extras();
        extras.snap = false;
        canvas->setExtras(extras);
        canvas->zoomTo(1, QPointF(canvas->rect().center()));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto seen = [&](int x, int y) { return canvasView(canvas).pixelColor(at(x, y) * canvas->devicePixelRatioF()); };
        w.setTool(Tool(tool));
        w.tools().shape.fill = Qt::red;
        if (Tool(tool) == Tool::Rectangle) {
            w.tools().shape.stroke = Qt::blue;
            w.tools().shape.strokeWidth = 6;
        }
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(40, 40));
        QTest::mouseMove(canvas, at(80, 80));
        QTest::mouseMove(canvas, at(120, 120));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(120, 120));
        QVERIFY(s->doc().activeLayer()->shape);
        w.setTool(Tool::Move);
        const int states = s->history().count();
        QCOMPARE(seen(80, 80), QColor(Qt::red));
        QCOMPARE(seen(355, 88), QColor(Qt::white));
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(80, 80));
        QTest::mouseMove(canvas, at(210, 100));
        QCOMPARE(s->render().pixelColor(210, 100), QColor(Qt::red));
        QCOMPARE(seen(80, 80), QColor(Qt::white));
        QCOMPARE(seen(210, 100), QColor(Qt::red));
        QTest::mouseMove(canvas, at(355, 88));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(355, 88));
        QCOMPARE(seen(210, 100), QColor(Qt::white));
        QCOMPARE(seen(355, 88), QColor(Qt::red));
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QCOMPARE(seen(80, 80), QColor(Qt::red));
        QCOMPARE(seen(355, 88), QColor(Qt::white));
        s->redo();
        QCOMPARE(seen(80, 80), QColor(Qt::white));
        QCOMPARE(seen(355, 88), QColor(Qt::red));
        if (Tool(tool) == Tool::Rectangle) {
            QCOMPARE(seen(318, 88), QColor(Qt::blue));
            QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
            QCOMPARE(seen(318, 88), QColor(Qt::white));
            QCOMPARE(seen(328, 88), QColor(Qt::blue));
            QCOMPARE(seen(338, 88), QColor(Qt::red));
        }
    }

    void moveAndNativeFile()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };

        // Un point rouge sur le calque 1, déplacé avec l'outil Déplacement (touche V)
        w.tools().brush.size = 20;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(255, 0, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 100));
        QCOMPARE(s->render().pixelColor(100, 100), QColor(255, 0, 0));
        QTest::keyClick(&w, Qt::Key_V);
        QCOMPARE(w.tools().tool, Tool::Move);
        w.tools().move.autoSelect = false; // le calque actif se déplace, où que l'on clique
        const int states = s->history().count();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 100));
        QTest::mouseMove(canvas, at(150, 120));
        QTest::mouseMove(canvas, at(200, 150));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(200, 150));
        QCOMPARE(s->doc().layer(1).x, 100);
        QCOMPARE(s->doc().layer(1).y, 50);
        QCOMPARE(s->render().pixelColor(100, 100), QColor(255, 255, 255));
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));
        QCOMPARE(s->history().count(), states + 1); // un seul état pour tout le déplacement

        // Flèches : un pixel, dix avec Maj ; un clic sans déplacement ne crée pas d'état
        QTest::keyClick(canvas, Qt::Key_Right);
        QTest::keyClick(canvas, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(s->doc().layer(1).x, 101);
        QCOMPARE(s->doc().layer(1).y, 60);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        QCOMPARE(s->history().count(), states + 2); // les deux flèches partagent leur état

        // Le calque sort du document puis revient : rien n'est perdu
        s->moveActiveLayerBy(-300, 0);
        QCOMPARE(s->render().pixelColor(201, 160), QColor(255, 255, 255));
        s->moveActiveLayerBy(300, 0);
        QCOMPARE(s->render().pixelColor(201, 160), QColor(255, 0, 0));
        s->undo();
        QCOMPARE(s->doc().layer(1).x, 100);

        // Format .imagine : calques, position, opacité et sélection reviennent à l'ouverture
        s->setLayerOpacity(1, 50);
        s->commitLayerOpacity();
        s->selectAll();
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("essai.imagine"));
        QString error;
        QVERIFY2(s->writeNative(path, error), qPrintable(error));
        const QImage before = s->render();
        QVERIFY(w.openFile(path));
        Session* opened = w.currentSession();
        QVERIFY(opened != s);
        QCOMPARE(opened->doc().layerCount(), 2);
        QCOMPARE(opened->doc().layer(1).x, 100);
        QCOMPARE(QString::fromStdString(opened->doc().layer(1).name), QStringLiteral("Calque 1"));
        QVERIFY(opened->doc().hasSelection());
        QCOMPARE(opened->render(), before);
        QVERIFY(!opened->isModified());
        QCOMPARE(opened->title(), QStringLiteral("essai.imagine"));

        // Un fichier qui n'est pas un document Imagine est refusé sans rien ouvrir
        img::Document none;
        QFile junk(dir.filePath(QStringLiteral("faux.imagine")));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("pas un document");
        junk.close();
        QVERIFY(!Session::readNative(junk.fileName(), none, error));
        QVERIFY(!error.isEmpty());

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void clipboardAndFills()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const QColor red(255, 0, 0), white(255, 255, 255), blue(0, 0, 255);

        // Sans sélection : couper et effacer sont grisés, comme dans Photoshop ; Copier prend le calque entier
        QVERIFY(w.command(QStringLiteral("edit.copy"))->isEnabled());
        for (const char* id : {"edit.cut", "edit.copyMerged", "edit.clear"}) QVERIFY(!w.command(QLatin1String(id))->isEnabled());
        QVERIFY(w.command(QStringLiteral("edit.fill"))->isEnabled());

        // Remplir la sélection avec la couleur de premier plan (Alt + Retour arrière)
        w.setTool(Tool::RectMarquee);
        drag(at(100, 100), at(200, 200));
        w.tools().foreground = red;
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        QCOMPARE(s->render().pixelColor(150, 150), red);
        QCOMPARE(s->render().pixelColor(90, 150), white);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Remplir"));
        QVERIFY(w.command(QStringLiteral("edit.copy"))->isEnabled());

        // Copier puis coller : nouveau calque au même endroit (centré sur la sélection), sélection retirée
        run("edit.copy");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(100, 100));
        QVERIFY(w.command(QStringLiteral("edit.paste"))->isEnabled());
        run("edit.paste");
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(s->doc().active(), 2);
        QCOMPARE(s->doc().layer(2).x, 100);
        QCOMPARE(s->doc().layer(2).y, 100);
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->doc().layer(2).pixelAt(150, 150).r, uint8_t(255));
        // Tout sélectionner copie les pixels du calque ; un rectangle net garde sa marge transparente (PhotoCraft #12522)
        s->selectAll();
        run("edit.copy");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(100, 100));
        s->deselect();
        drag(at(80, 80), at(220, 220));
        run("edit.copy");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(140, 140));
        s->selectAll();
        run("edit.copy"); // la suite reprend la copie de 100 × 100
        for (int i = 0; i < 4; ++i) s->undo();
        QVERIFY(!s->doc().hasSelection());

        // Sans sélection, une copie va au milieu de la zone de travail, entière à l'écran (PhotoCraft #29661).
        run("edit.paste");
        QCOMPARE(s->doc().layer(3).x, 150);
        QCOMPARE(s->doc().layer(3).y, 100);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Coller"));
        run("edit.pasteSpecial.pasteInPlace");
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Coller en place"));
        QCOMPARE(s->doc().layer(4).x, 100);
        s->undo();
        s->undo();
        QCOMPARE(s->doc().layerCount(), 3);
        // Coller dedans et dehors : le calque collé reçoit un masque non lié de la sélection
        QVERIFY(!w.command(QStringLiteral("edit.pasteSpecial.pasteInto"))->isEnabled()); // pas de sélection
        s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {120, 120, 20, 20}), img::Mask::Op::Replace,
                            QStringLiteral("Rectangle de sélection"));
        run("edit.pasteSpecial.pasteInto");
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Coller dedans"));
        QVERIFY(s->doc().layer(3).mask && !s->doc().layer(3).mask->linked);
        QCOMPARE(int(s->doc().layer(3).mask->value(130, 130)), 255);
        QCOMPARE(int(s->doc().layer(3).mask->value(100, 100)), 0);
        s->undo();
        run("edit.pasteSpecial.pasteOutside");
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Coller dehors"));
        QCOMPARE(int(s->doc().layer(3).mask->value(130, 130)), 0);
        QCOMPARE(int(s->doc().layer(3).mask->value(100, 100)), 255);
        s->undo();
        s->deselect();
        QCOMPARE(s->doc().layerCount(), 3);

        // Couper : les pixels partent du calque et vont dans le presse-papiers ; Suppr efface
        s->setActiveLayer(1);
        drag(at(100, 100), at(150, 200));
        run("edit.cut");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(50, 100));
        QCOMPARE(int(s->doc().layer(1).pixelAt(120, 150).a), 0);
        QCOMPARE(int(s->doc().layer(1).pixelAt(160, 150).a), 255);
        drag(at(150, 100), at(200, 150));
        QTest::keyClick(&w, Qt::Key_Delete);
        QCOMPARE(int(s->doc().layer(1).pixelAt(160, 120).a), 0);
        QCOMPARE(int(s->doc().layer(1).pixelAt(160, 180).a), 255);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Effacer"));

        // Copier avec fusion : l'image de tous les calques
        run("select.all");
        run("edit.copyMerged");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(400, 300));
        QCOMPARE(QApplication::clipboard()->image().pixelColor(5, 5), white);
        run("select.deselect");

        // Boîte Remplir : validée telle quelle, elle remplit tout le calque avec la couleur de premier plan
        s->setLayerVisible(2, false);
        w.tools().foreground = blue;
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (dlg) dlg->accept();
        });
        run("edit.fill");
        QCOMPARE(s->render().pixelColor(5, 5), blue);
        s->undo();
        QCOMPARE(s->render().pixelColor(5, 5), white);

        w.activateWindow(); // la boîte de dialogue avait pris le clavier
        QVERIFY(QTest::qWaitForWindowActive(&w));
        // Pot de peinture (touche G, Maj + G pour passer du dégradé au pot) : la zone transparente autour du reste rouge
        QTest::keyClick(&w, Qt::Key_G);
        if (w.tools().tool != Tool::PaintBucket) QTest::keyClick(&w, Qt::Key_G, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::PaintBucket);
        w.tools().bucket.antialias = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(s->render().pixelColor(20, 20), blue);
        QCOMPARE(s->render().pixelColor(120, 150), blue); // la partie coupée, transparente, touche le reste
        QCOMPARE(s->render().pixelColor(160, 180), red);  // le rouge restant n'est pas de la même couleur
        s->undo();
        // « Tous les calques » : la région se cherche dans l'image fusionnée (le blanc de l'arrière-plan)
        w.tools().bucket.allLayers = true;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(160, 180)); // sur le rouge : seul le rouge est rempli
        QCOMPARE(s->render().pixelColor(160, 180), blue);
        QCOMPARE(s->render().pixelColor(20, 20), white);
        // Dans une sélection : limité à la sélection ; un clic en dehors ne fait rien
        w.setTool(Tool::RectMarquee);
        drag(at(300, 0), at(400, 50));
        w.setTool(Tool::PaintBucket);
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(s->history().count(), states);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(350, 20));
        QCOMPARE(s->render().pixelColor(350, 20), blue);
        QCOMPARE(s->render().pixelColor(290, 20), white);
        run("select.deselect");

        // Dégradé du premier plan vers l'arrière-plan, tracé de gauche à droite (Dégradé classique : les pixels sont peints)
        w.tools().gradient.classic = true;
        w.setTool(Tool::Gradient);
        w.tools().foreground = Qt::black;
        w.tools().background = white;
        drag(at(100, 150), at(300, 150));
        QCOMPARE(s->render().pixelColor(50, 250), QColor(Qt::black));
        QCOMPARE(s->render().pixelColor(350, 250), white);
        // Méthode Lisse par défaut : 99 au milieu (mesure de PhotoCraft), tramage compris
        const int mid = s->render().pixelColor(200, 250).red();
        QVERIFY(mid > 92 && mid < 106);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Dessiner un dégradé classique"));
        // Un clic sans tracé ne fait rien
        const int after = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        QCOMPARE(s->history().count(), after);
        // Un clic tremblé (moins de 4 points d'écran) non plus
        const QPoint shaky = at(50, 50);
        QTest::mousePress(canvas, Qt::LeftButton, {}, shaky);
        QMouseEvent tremble(QEvent::MouseMove, QPointF(shaky + QPoint(3, 0)), canvas->mapToGlobal(QPointF(shaky + QPoint(3, 0))), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(canvas, &tremble);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, shaky + QPoint(3, 0));
        QCOMPARE(s->history().count(), after);

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/degrade.png"));
            w.setTool(Tool::PaintBucket);
            QTest::qWait(50);
            w.grab().save(shots + QStringLiteral("/pot.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Baguette magique (W) : région de couleur proche, modes de sélection, tous les calques, taille d'échantillonnage.
    void outlineFill()
    {
        MainWindow w;
        w.resize(1540, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 180, true);
        QTRY_VERIFY(canvas->width() > 200);
        Session* s = canvas->session();
        const auto& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, a);
            QTest::mouseMove(canvas, (a + b) / 2);
            QTest::mouseMove(canvas, b);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, b);
        };
        w.setTool(Tool::PaintBucket);
        QTest::keyClick(&w, Qt::Key_G, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::OutlineFill);
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::blue;
        const img::Rgba8 red{255, 0, 0, 255}, blue{0, 0, 255, 255}, white{255, 255, 255, 255};
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* shape = page->findChild<QComboBox*>(QStringLiteral("outlineShape"));
        auto* style = page->findChild<QComboBox*>(QStringLiteral("outlineStyle"));
        auto* width = page->findChild<QSpinBox*>(QStringLiteral("outlineWidth"));
        auto* location = page->findChild<QComboBox*>(QStringLiteral("outlinePosition"));
        auto* source = page->findChild<QComboBox*>(QStringLiteral("outlineSource"));
        auto* mode = page->findChild<QComboBox*>(QStringLiteral("outlineMode"));
        auto* all = page->findChild<QCheckBox*>(QStringLiteral("outlineAllLayers"));
        auto* fresh = page->findChild<QCheckBox*>(QStringLiteral("outlineNewLayer"));
        QVERIFY(shape && style && width && location && source && mode && all && fresh);
        // Une fenêtre étroite ne doit pas faire disparaître toute la page dans le chevron de QToolBar.
        auto* next = page->findChild<QToolButton*>(QStringLiteral("optionsNext"));
        auto* previous = page->findChild<QToolButton*>(QStringLiteral("optionsPrevious"));
        QVERIFY(next && previous);
        w.resize(1024, 800);
        QTRY_VERIFY(shape->isVisible() && next->isVisible() && next->isEnabled());
        auto* view = page->findChild<QScrollArea*>();
        QVERIFY(view);
        QTRY_COMPARE(view->viewport()->width(), page->width() - previous->width() - next->width());
        for (int i = 0; i < 5 && next->isEnabled(); ++i) next->click();
        QVERIFY(!next->isEnabled() && previous->isEnabled());
        QVERIFY(fresh->mapTo(page, fresh->rect().topRight()).x() < page->width());
        // La largeur des libellés dépend de la police et des marges du thème.
        w.resize(w.width() - page->width() + view->widget()->width() + 80, 850);
        QTRY_VERIFY(!previous->isVisible() && shape->mapTo(page, QPoint()).x() >= 0);
        QVERIFY(!width->isEnabled() && !location->isEnabled() && !all->isEnabled());
        QCOMPARE(width->value(), 3);
        QCOMPARE(location->currentIndex(), 1);
        const auto enabled = [&](img::BlendMode m) {
            return qobject_cast<QStandardItemModel*>(mode->model())->item(mode->findData(int(m)))->isEnabled();
        };
        QVERIFY(!enabled(img::BlendMode::Behind));
        // Main levée, sur l'arrière-plan. Le relâchement ferme la forme, un clic seul ne fait rien.
        const int start = s->history().index();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 40));
        QCOMPARE(s->history().index(), start);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(30, 30));
        for (auto v : {at(180, 30), at(180, 140), at(30, 140)}) QTest::mouseMove(canvas, v);
        QCOMPARE(d.layer(0).pixelAt(80, 80), white);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(30, 140));
        QCOMPARE(d.layer(0).pixelAt(80, 80), red);
        QCOMPARE(d.layer(0).pixelAt(10, 80), white);
        QCOMPARE(s->history().index(), start + 1);
        QVERIFY(!d.hasSelection());
        s->undo();
        // La sélection limite le dessin, y compris si l'appui tombe dedans. Le trait mixte prend le bleu.
        const img::Mask sel = img::Mask::rect(240, 180, {10, 10, 100, 145});
        s->combineSelection(sel, img::Mask::Op::Replace, QStringLiteral("Sélection"));
        const int before = s->history().index();
        shape->setCurrentIndex(1);
        style->setCurrentIndex(2);
        QVERIFY(width->isEnabled() && location->isEnabled());
        width->setValue(4);
        location->setCurrentIndex(0);
        fresh->setChecked(true);
        QVERIFY(enabled(img::BlendMode::Behind));
        drag(at(30, 30), at(180, 140));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.active(), 1);
        QCOMPARE(d.layer(1).pixelAt(31, 80), blue);
        QCOMPARE(d.layer(1).pixelAt(80, 80), red);
        QCOMPARE(d.layer(1).pixelAt(120, 80).a, 0);
        QCOMPARE(d.layer(0).pixelAt(80, 80), white);
        QVERIFY(d.selection() == sel);
        s->undo();
        QCOMPARE(d.layerCount(), 1);
        drag(at(130, 20), at(180, 140));
        QCOMPARE(s->history().index(), before);
        QCOMPARE(d.layerCount(), 1);
        s->redo();
        QCOMPARE(d.layerCount(), 2);
        s->undo();
        // Échap en cours de glisser et changement de forme avec un contour ouvert.
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(30, 30));
        QTest::mouseMove(canvas, at(130, 100));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(130, 100));
        QCOMPARE(s->history().index(), before);
        QVERIFY(d.selection() == sel);
        s->deselect();
        shape->setCurrentIndex(2);
        style->setCurrentIndex(0);
        drag(at(30, 30), at(180, 140));
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.layer(1).pixelAt(80, 80), red);
        QCOMPARE(d.layer(1).pixelAt(32, 32).a, 0);
        // Moyenne lue sur le calque existant avant l'insertion, sans y prendre les pixels transparents.
        source->setCurrentIndex(1);
        QVERIFY(all->isEnabled());
        shape->setCurrentIndex(1);
        drag(at(30, 30), at(180, 140));
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(d.layer(2).pixelAt(32, 32), red);
        s->undo();
        all->setChecked(true);
        drag(at(30, 30), at(180, 140));
        const auto mean = d.layer(2).pixelAt(32, 32);
        QVERIFY(mean.r == 255 && mean.g > 35 && mean.g < 85 && mean.g == mean.b);
        mode->setCurrentIndex(mode->findData(int(img::BlendMode::Clear)));
        QVERIFY(!fresh->isEnabled() && fresh->isChecked());
        drag(at(45, 50), at(95, 110));
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(d.layer(2).pixelAt(60, 70).a, 0);
        QCOMPARE(d.layer(2).pixelAt(32, 32), mean);
        mode->setCurrentIndex(mode->findData(int(img::BlendMode::Normal)));
        QVERIFY(fresh->isEnabled() && fresh->isChecked());
        source->setCurrentIndex(0);
        fresh->setChecked(false);
        // Le même outil sur un masque de fusion ne touche pas les pixels du calque.
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QVERIFY(s->editingMask() && !enabled(img::BlendMode::Clear));
        w.tools().foreground = Qt::black;
        drag(at(30, 30), at(120, 120));
        QCOMPARE(d.layer(2).mask->pixelAt(40, 40).r, 0);
        QCOMPARE(d.layer(2).mask->pixelAt(160, 40).r, 255);
        QCOMPARE(d.layer(2).pixelAt(40, 40), mean);
        s->undo();
        QCOMPARE(d.layer(2).mask->pixelAt(40, 40).r, 255);
    }

    void outlineFillSegments()
    {
        MainWindow w;
        w.resize(1360, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(180, 160, true);
        auto* s = canvas->session();
        const auto& d = s->doc();
        w.setTool(Tool::OutlineFill);
        w.tools().foreground = Qt::red;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto start = [&] {
            QTest::keyPress(canvas, Qt::Key_Alt);
            for (const QPoint& pt : {at(20, 20), at(120, 20), at(120, 110), at(20, 110)})
                QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, pt);
        };
        const int before = s->history().index();
        for (bool enter : {false, true}) {
            start();
            QCOMPARE(s->history().index(), before);
            if (enter) QTest::keyClick(canvas, Qt::Key_Return, Qt::AltModifier);
            QTest::keyRelease(canvas, Qt::Key_Alt);
            QCOMPARE(s->history().index(), before + 1);
            QCOMPARE(d.layer(0).pixelAt(80, 60), (img::Rgba8{255, 0, 0, 255}));
            QCOMPARE(d.layer(0).pixelAt(12, 12).g, 255);
            s->undo();
        }
        auto* shape = w.findChild<OptionsBar*>()->findChild<QComboBox*>(QStringLiteral("outlineShape"));
        QVERIFY(shape);
        for (int cancel = 0; cancel < 3; ++cancel) {
            start();
            if (cancel == 0) QTest::keyClick(canvas, Qt::Key_Escape, Qt::AltModifier);
            if (cancel == 1) w.setTool(Tool::Brush);
            if (cancel == 2) shape->setCurrentIndex(1);
            QTest::keyRelease(canvas, Qt::Key_Alt);
            QCOMPARE(s->history().index(), before);
            w.setTool(Tool::OutlineFill);
        }
        auto& o = w.tools().outlineFill;
        o.shape = OutlineFillSettings::Shape::Rectangle;
        o.newLayer = true;
        s->setLayerVisible(0, false);
        const int hidden = s->history().index();
        QSignalSpy status(canvas, &CanvasWidget::message);
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        disconnect(canvas, &CanvasWidget::refused, &w, nullptr);
        const auto draw = [&] {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 20));
            QTest::mouseMove(canvas, at(120, 100));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(120, 100));
        };
        o.mode = img::BlendMode::Clear;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 20));
        QVERIFY(!status.isEmpty() && status.last().at(0).toString().contains(QStringLiteral("masqué")));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(s->history().index(), hidden);
        o.mode = img::BlendMode::Normal;
        draw();
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(s->history().index(), hidden + 1);
        QCOMPARE(d.layer(1).pixelAt(60, 60), (img::Rgba8{255, 0, 0, 255}));
        s->addLayer();
        const int empty = s->history().index();
        o.average = true;
        draw();
        QCOMPARE(refused.size(), 1);
        QVERIFY(refused.last().at(0).toString().contains(QStringLiteral("Tous les calques")));
        QCOMPARE(s->history().index(), empty);
        QCOMPARE(d.layerCount(), 3);
        o.allLayers = true;
        draw();
        QCOMPARE(d.layerCount(), 4);
        QCOMPARE(d.layer(3).pixelAt(60, 60), (img::Rgba8{255, 0, 0, 255}));
    }

    void outlineFillOptions()
    {
        ToolState t;
        t.tool = Tool::OutlineFill;
        auto& o = t.outlineFill;
        o.shape = OutlineFillSettings::Shape::Ellipse;
        o.style = img::OutlineFillOptions::Style::FillStroke;
        o.width = 45;
        o.location = 2;
        o.antialias = false;
        o.feather = 2.5;
        o.mode = img::BlendMode::Multiply;
        o.opacity = 65;
        o.newLayer = o.average = o.allLayers = true;
        const QVariantMap preset = captureToolOptions(t, t.tool);
        QVERIFY(toolPaintsColor(t.tool));
        QTemporaryDir dir;
        QSettings settings(dir.filePath(QStringLiteral("tools.ini")), QSettings::IniFormat);
        saveToolSettings(settings, t);
        ToolState back;
        loadToolSettings(settings, back);
        QCOMPARE(back.tool, Tool::OutlineFill);
        QCOMPARE(captureToolOptions(back, back.tool), preset);
        resetTool(t, t.tool);
        QCOMPARE(o.shape, OutlineFillSettings::Shape::Freehand);
        QCOMPARE(o.width, 3);
        QVERIFY(!o.newLayer && o.antialias && !o.average);
        applyToolOptions(t, t.tool, preset);
        QCOMPARE(captureToolOptions(t, t.tool), preset);
        applyToolOptions(t, t.tool, {{QStringLiteral("width"), 999}, {QStringLiteral("feather"), -5}, {QStringLiteral("opacity"), 0}});
        QCOMPARE(o.width, 250);
        QCOMPARE(o.feather, 0.);
        QCOMPARE(o.opacity, 1);
        QCOMPARE(toolOfFileKey(toolFileKey(t.tool)), std::optional<Tool>(t.tool));
    }

    void magicWand()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        img::Document& d = s->doc();
        // Calque 1 : moitié gauche rouge, un carré bleu à droite, le reste transparent
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
        d.layer(1).pixels.fillRect({140, 30, 20, 20}, {0, 0, 255, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };

        QTest::keyClick(&w, Qt::Key_W);
        for (int i = 0; i < 3 && w.tools().tool != Tool::MagicWand; ++i) QTest::keyClick(&w, Qt::Key_W, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::MagicWand);
        QVERIFY(w.findChild<QCheckBox*>()); // la page de la barre d'options existe
        w.tools().wand.antialias = false;

        // Clic sur le rouge : la moitié gauche
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(30, 50));
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Baguette magique"));
        // Maj : ajoute le carré bleu
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(150, 40));
        QCOMPARE(d.selection().at(150, 40), uint8_t(255));
        QCOMPARE(d.selection().at(30, 50), uint8_t(255));
        QCOMPARE(d.selection().at(120, 50), uint8_t(0));
        // Alt : retire le rouge
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(30, 50));
        QCOMPARE(d.selection().bounds(), (img::Rect{140, 30, 20, 20}));
        // La Tolérance compte aussi l'écart des demi-paires en RVB (PhotoCraft #33313) ; une seule couche visée, elle seule
        {
            img::Layer& l = d.layer(1);
            const img::TileBuffer before = l.pixels;
            l.pixels.fillRect({0, 0, 100, 100}, {100, 100, 100, 255});
            l.pixels.fillRect({50, 0, 50, 100}, {120, 80, 100, 255});
            const auto takes = [&](int tolerance) {
                s->magicWand({10, 50}, 1, tolerance, true, false, false, img::Mask::Op::Replace);
                return d.selection().at(70, 50) == 255;
            };
            QVERIFY(!takes(30) && takes(40));
            l.pixels = before;
            s->undo();
            s->undo();
        }
        // Sans « Pixels contigus » : le transparent des deux côtés du carré
        w.tools().wand.contiguous = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(120, 10));
        QCOMPARE(d.selection().at(190, 90), uint8_t(255));
        QCOMPARE(d.selection().at(150, 40), uint8_t(0));
        // « Échantillonner tous les calques » : le transparent du calque devient le blanc de l'arrière-plan
        w.tools().wand.contiguous = true;
        w.tools().wand.allLayers = true;
        s->deselect(); // un clic dans la sélection la supprimerait (PhotoCraft #11782)
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(120, 10));
        QCOMPARE(d.selection().at(190, 90), uint8_t(255));
        QCOMPARE(d.selection().at(30, 50), uint8_t(0));
        // Taille d'échantillonnage : à la limite rouge/transparent, la moyenne 5 x 5 garde la couleur, et le transparent ne se
        // prend que cliqué (#33312) ; à la limite de deux couleurs, elle n'est ni l'une ni l'autre
        w.tools().wand.allLayers = false;
        w.tools().wand.tolerance = 10;
        w.tools().wand.sampleSize = 5;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(99, 50));
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 50));
        QCOMPARE(d.selection().at(99, 50), uint8_t(0));
        QCOMPARE(d.selection().at(120, 50), uint8_t(255));
        d.layer(1).pixels.fillRect({100, 40, 10, 20}, {0, 255, 0, 255});
        s->pixelsChanged(QRect(100, 40, 10, 20));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(99, 50));
        QVERIFY(!d.hasSelection() || d.selection().empty());
        d.layer(1).pixels.fillRect({100, 40, 10, 20}, {0, 0, 0, 0});
        s->pixelsChanged(QRect(100, 40, 10, 20));
        // Rien de sélectionné : un avertissement, avec « Ne plus afficher » (PhotoCraft #11781)
        const auto alert = [&] { return w.findChild<QMessageBox*>(QStringLiteral("wandNoPixels")); };
        QVERIFY(alert() && alert()->text() == QStringLiteral("Aucun pixel n'est sélectionné.") && !alert()->checkBox()->isChecked());
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
        w.tools().wand.sampleSize = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(99, 50));
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));
        QVERIFY(!alert());
        // Retirer tout : le même avertissement ; la case cochée le fait taire
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(30, 50));
        QVERIFY(alert() && !d.hasSelection());
        alert()->checkBox()->setChecked(true);
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
        // Sans sélection, Alt en fait une nouvelle ; un clic hors de l'image désélectionne (#11782)
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(30, 50));
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(30, 50));
        QVERIFY(!d.hasSelection() && !alert());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(30, 50));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(-10, 50));
        QVERIFY(d.hasSelection());
        // Au-dessus de la sélection, une flèche qui déplace le contour ; ni à côté, ni avec Maj (PhotoCraft #12572)
        const auto hover = [&](double x, double y, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = at(x, y);
            QEnterEvent enter(p, p, canvas->mapToGlobal(p));
            QApplication::sendEvent(canvas, &enter);
            QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(canvas, &move);
            return canvas->cursor().hotSpot() == QPoint(3, 3) && canvas->cursor().shape() == Qt::BitmapCursor;
        };
        for (const Tool tool : {Tool::MagicWand, Tool::RectMarquee, Tool::EllipseMarquee, Tool::Lasso, Tool::PolygonLasso, Tool::MagneticLasso}) {
            w.setTool(tool);
            QVERIFY2(hover(30, 50), qPrintable(QStringLiteral("%1 : %2 (%3, %4)").arg(toolName(tool)).arg(int(canvas->cursor().shape())).arg(canvas->cursor().hotSpot().x()).arg(int(w.tools().selectionOp))));
            QVERIFY(!hover(150, 50));
            QVERIFY(!hover(30, 50, Qt::ShiftModifier));
        }
        // Pendant le glisser, le rectangle garde la flèche seule, le lasso prend la flèche noire (PhotoCraft #19884)
        w.setTool(Tool::RectMarquee);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(30, 50));
        QCOMPARE(canvas->cursor().shape(), Qt::ArrowCursor);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(30, 50));
        s->combineSelection(img::Mask::rect(d.width(), d.height(), {0, 0, 100, 100}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        w.setTool(Tool::Lasso);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(30, 50));
        QCOMPARE(canvas->cursor().hotSpot(), QPoint(2, 2));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(30, 50));
        s->combineSelection(img::Mask::rect(d.width(), d.height(), {0, 0, 100, 100}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        w.setTool(Tool::MagicWand);
        // Chaque clic hors de l'image est une étape, même quand rien n'est sélectionné
        const int outside = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(-10, 50));
        QVERIFY(!d.hasSelection());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(-10, 50));
        QCOMPARE(s->history().count(), outside + 2);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Désélectionner"));
        QSettings().remove(QStringLiteral("magicWand/skipNoPixels"));
        {
            // Couche Bleu seule ciblée : la baguette ne compare que le bleu (PhotoCraft b040a945d8)
            img::Document& e = s->doc();
            const int top = e.active();
            e.layer(top).pixels.fillRect({0, 0, 10, 10}, {64, 191, 128, 255});
            e.layer(top).pixels.fillRect({10, 0, 10, 10}, {191, 64, 128, 255});
            s->pixelsChanged(QRect(0, 0, 20, 10));
            QVERIFY(s->magicWand(QPoint(2, 2), 1, 0, false, false, false, img::Mask::Op::Replace));
            QCOMPARE(e.selection().at(15, 5), uint8_t(0));
            s->selectChannel(2, false);
            QVERIFY(s->magicWand(QPoint(2, 2), 1, 0, false, false, false, img::Mask::Op::Replace));
            QCOMPARE(e.selection().at(15, 5), uint8_t(255));
            s->selectChannel(-1, false);
            // Sur les pixels du calque, l'opacité ne compte pas ; avec tous les calques, l'image composite les distingue (#33312)
            e.layer(top).pixels.fillRect({0, 0, 10, 10}, {40, 60, 200, 255});
            e.layer(top).pixels.fillRect({10, 0, 10, 10}, {16, 24, 78, 100}); // la même couleur à 39 %
            s->pixelsChanged(QRect(0, 0, 20, 10));
            QVERIFY(s->magicWand(QPoint(2, 2), 1, 10, false, false, false, img::Mask::Op::Replace));
            QCOMPARE(e.selection().at(15, 5), uint8_t(255));
            QCOMPARE(e.selection().at(25, 95), uint8_t(0));
            QVERIFY(s->magicWand(QPoint(2, 2), 1, 10, false, false, true, img::Mask::Op::Replace));
            QCOMPARE(e.selection().at(15, 5), uint8_t(0));
            s->deselect();
        }

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/baguette.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Sélection › Modifier (boîtes de dialogue), Etendre, Généraliser ; contour progressif de la barre d'options ;
    // les 27 modes de fusion dans le panneau Calques.
    void selectModify()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        img::Document& d = s->doc();
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        // Valide la prochaine boîte de dialogue avec la valeur donnée
        const auto answer = [&](double value, bool bounds = false) {
            QTimer::singleShot(0, &w, [value, bounds] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (auto* v = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("value"))) v->setValue(value);
                if (auto* c = dlg->findChild<QCheckBox*>()) c->setChecked(bounds);
                dlg->accept();
            });
        };

        // Sans sélection : grisées
        for (const char* id : {"select.modify.border", "select.modify.smooth", "select.modify.expand", "select.modify.contract",
                               "select.modify.feather", "select.grow", "select.similar"})
            QVERIFY(!w.command(QLatin1String(id))->isEnabled());

        s->combineSelection(img::Mask::rect(200, 100, {50, 30, 40, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(w.command(QStringLiteral("select.modify.expand"))->isEnabled());
        answer(5);
        run("select.modify.expand");
        QCOMPARE(d.selection().bounds(), (img::Rect{45, 25, 50, 50}));
        QCOMPARE(label(), QStringLiteral("Dilater"));
        answer(10);
        run("select.modify.contract");
        QCOMPARE(d.selection().bounds(), (img::Rect{55, 35, 30, 30}));
        QCOMPARE(label(), QStringLiteral("Contracter"));
        // Une étape d'un .atn qui ne dit pas le choix des limites l'enlève, quel que soit le dernier (PhotoCraft #26973)
        for (const auto& [values, atBounds] : {std::pair{std::vector<std::string>{"s:2"}, false}, {{"s:2", "b:1"}, true}}) {
            QTimer::singleShot(0, &w, [&, values] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                auto* bounds = dlg->findChild<QCheckBox*>(QStringLiteral("atCanvasBounds"));
                QVERIFY(bounds);
                bounds->setChecked(!atBounds);
                ActionsPanel::applyDialog(dlg, values);
                QCOMPARE(bounds->isChecked(), atBounds);
            });
            run("select.modify.contract");
        }
        answer(3);
        run("select.modify.border");
        QCOMPARE(d.selection().at(70, 50), uint8_t(0)); // l'intérieur n'est plus sélectionné
        QVERIFY(d.selection().at(55, 50) > 200);
        QCOMPARE(label(), QStringLiteral("Cadre"));
        s->undo();
        answer(4);
        run("select.modify.feather");
        QVERIFY(d.selection().at(55, 50) > 64 && d.selection().at(55, 50) < 192);
        QCOMPARE(label(), QStringLiteral("Contour progressif"));
        s->undo();
        answer(2);
        run("select.modify.smooth");
        QCOMPARE(label(), QStringLiteral("Lisser"));
        // Contour progressif qui ne laisse rien à plus de 50 % : avertissement de Photoshop, la sélection reste
        s->combineSelection(img::Mask::rect(200, 100, {100, 50, 2, 2}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        answer(10);
        QString warning;
        QTimer watch; // l'avertissement suit la boîte, plus ou moins vite selon la machine
        connect(&watch, &QTimer::timeout, &w, [&warning, &watch] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                watch.stop();
                warning = box->text();
                box->accept();
            }
        });
        watch.start(20);
        run("select.modify.feather");
        QVERIFY(warning.contains(QStringLiteral("aucun pixel n'est sélectionné à plus de 50 %")));
        QVERIFY(d.hasSelection() && d.selection().at(101, 51) > 0);
        s->undo();
        // Annuler la boîte ne change rien
        const int states = s->history().count();
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
        });
        run("select.modify.expand");
        QCOMPARE(s->history().count(), states);

        // Etendre et Généraliser (tolérance de la baguette) : moitié gauche rouge, un carré rouge à droite
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
        d.layer(1).pixels.fillRect({150, 40, 20, 20}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        s->combineSelection(img::Mask::rect(200, 100, {10, 10, 5, 5}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        run("select.grow");
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));
        QCOMPARE(label(), QStringLiteral("Etendre"));
        run("select.similar");
        QCOMPARE(d.selection().at(160, 50), uint8_t(255));
        QCOMPARE(d.selection().at(120, 50), uint8_t(0));
        QCOMPARE(label(), QStringLiteral("Généraliser"));

        // Etendre avec un groupe actif : il n'a pas de pixels, tout le canevas est pris, si la sélection retient la moitié
        // d'un pixel au moins (PhotoCraft #31857)
        const auto layers = d.layers();
        img::Layer inner = d.layer(1), folder;
        inner.depth = 1;
        folder.group = true;
        d.restore({d.layer(0), inner, folder}, 2, d.selection());
        for (const float value : {0.4f, 1.f}) {
            std::vector<uint8_t> bytes(200 * 100);
            for (int y = 10; y < 15; ++y)
                for (int x = 10; x < 15; ++x) bytes[static_cast<size_t>(y * 200 + x)] = static_cast<uint8_t>(value * 255);
            s->combineSelection(img::Mask::fromBytes(200, 100, bytes.data(), 200), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
            run("select.grow");
            QCOMPARE(d.selection().bounds(), value < 0.5f ? (img::Rect{10, 10, 5, 5}) : d.bounds());
        }
        QCOMPARE(label(), QStringLiteral("Etendre"));
        d.restore(layers, 1, d.selection());

        // Contour progressif de la barre d'options : appliqué au rectangle tracé
        w.setTool(Tool::RectMarquee);
        QDoubleSpinBox* feather = nullptr;
        for (QDoubleSpinBox* b : w.findChildren<QDoubleSpinBox*>())
            if (b->suffix() == QStringLiteral(" px") && b->isVisible()) feather = b;
        QVERIFY(feather && feather->isEnabled());
        feather->setValue(2.5); // au dixième de pixel ; le libellé avance d'un pixel par point (PhotoCraft #27212)
        QCOMPARE(w.tools().selectionSettings().feather, 2.5);
        QCOMPARE(ValueScrub::stepOf(feather), 1.0);
        QCOMPARE(feather->singleStep(), 0.1);
        feather->setValue(5);
        QCOMPARE(w.tools().selectionSettings().feather, 5.0);
        // Chaque outil garde son contour progressif : l'ellipse a le sien, le rectangle retrouve 5
        w.setTool(Tool::EllipseMarquee);
        QCOMPARE(feather->value(), 0);
        w.setTool(Tool::RectMarquee);
        QCOMPARE(feather->value(), 5);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        s->deselect(); // un appui dans la sélection déplacerait son contour
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(40, 20));
        QTest::mouseMove(canvas, at(80, 50));
        QTest::mouseMove(canvas, at(120, 80));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(120, 80));
        QVERIFY(d.selection().at(40, 50) > 64 && d.selection().at(40, 50) < 192); // bord adouci
        QCOMPARE(d.selection().at(80, 50), uint8_t(255));

        // Les 27 modes de Photoshop dans le panneau Calques (sans « Passe-transmission », réservé aux groupes)
        QComboBox* blend = nullptr;
        for (QComboBox* c : w.findChild<LayersPanel*>()->findChildren<QComboBox*>())
            if (c->toolTip() == QStringLiteral("Définir le mode de fusion du calque")) blend = c;
        QVERIFY(blend);
        int modes = 0;
        for (int i = 0; i < blend->count(); ++i) modes += blend->itemData(i).isValid() ? 1 : 0;
        QCOMPARE(modes, 27);
        const int lum = blend->findText(QStringLiteral("Luminosité"));
        blend->setCurrentIndex(lum);
        emit blend->activated(lum); // comme un choix de l'utilisateur
        QCOMPARE(d.layer(1).blend, img::BlendMode::Luminosity);

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Modes des outils de peinture (comme Photoshop) : la liste du pinceau et du pot avec « Derrière » et
    // « Effacer », celle du dégradé avec « Derrière » ; grisés là où la cible ne peut pas les prendre.
    void paintModes()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true); // arrière-plan blanc seulement
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // La liste des modes visible dans la barre d'options
        const auto modes = [&]() -> QComboBox* {
            for (QComboBox* c : w.findChild<OptionsBar*>()->findChildren<QComboBox*>())
                if (c->isVisible() && c->findText(QStringLiteral("Fondu")) >= 0) return c;
            return nullptr;
        };
        const auto enabled = [](QComboBox* c, const QString& text) {
            auto* model = qobject_cast<QStandardItemModel*>(c->model());
            return model->item(c->findText(text))->isEnabled();
        };

        w.setTool(Tool::Brush);
        QComboBox* brush = modes();
        QVERIFY(brush);
        QCOMPARE(brush->itemText(brush->findText(QStringLiteral("Fondu")) + 1), QStringLiteral("Derrière"));
        QCOMPARE(brush->itemText(brush->findText(QStringLiteral("Fondu")) + 2), QStringLiteral("Effacer"));
        // Sur l'arrière-plan : pas de transparence, « Derrière » et « Effacer » grisés
        QVERIFY(!enabled(brush, QStringLiteral("Derrière")) && !enabled(brush, QStringLiteral("Effacer")));
        QVERIFY(enabled(brush, QStringLiteral("Produit")));
        // « Effacer » choisi quand même : sur l'arrière-plan, le pinceau peint en Normal
        w.tools().brush.mode = img::BlendMode::Clear;
        w.tools().brush.size = 10;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(0, 0, 255);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(s->render().pixelColor(20, 20), QColor(0, 0, 255));

        // Sur un calque : « Effacer » rend transparent, « Produit » multiplie
        s->addLayer();
        QTRY_VERIFY(enabled(brush, QStringLiteral("Effacer")));
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {128, 128, 128, 255});
        s->pixelsChanged(QRect(0, 0, 100, 100));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 60));
        QCOMPARE(d.layer(1).pixels.pixel(60, 60).a, uint8_t(0));
        brush->setCurrentIndex(brush->findText(QStringLiteral("Produit")));
        QCOMPARE(w.tools().brush.mode, img::BlendMode::Multiply);
        w.tools().brush.hardness = 1; // la barre a repris sa propre dureté en appliquant le mode
        w.tools().foreground = QColor(255, 0, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 80));
        const img::Rgba8 p = d.layer(1).pixels.pixel(40, 80);
        QVERIFY(p.r == 128 && p.g == 0 && p.b == 0);
        // Sur un masque : les modes qui demandent de la couleur ou de la transparence sont grisés
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QTRY_VERIFY(!enabled(brush, QStringLiteral("Luminosité")));
        QVERIFY(!enabled(brush, QStringLiteral("Derrière")) && enabled(brush, QStringLiteral("Produit")));
        s->undo();
        QTRY_VERIFY(enabled(brush, QStringLiteral("Luminosité")));

        // Crayon en Derrière : sur un calque, la liste le montre ; sur un masque (pas de transparence), elle montre
        // Normal et le réglage reste Derrière ; Produit choisi là devient le réglage (PhotoCraft #20490)
        w.tools().pencil.mode = img::BlendMode::Behind;
        w.setTool(Tool::Pencil);
        QComboBox* pencil = modes();
        QVERIFY(pencil && pencil != brush);
        QTRY_COMPARE(blendModeOf(pencil), img::BlendMode::Behind);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QTRY_COMPARE(blendModeOf(pencil), img::BlendMode::Normal);
        w.tools().pencil.size = 4;
        w.findChild<OptionsBar*>()->refresh();
        QCOMPARE(blendModeOf(pencil), img::BlendMode::Normal);
        QCOMPARE(w.tools().pencil.mode, img::BlendMode::Behind);
        s->undo();
        QTRY_COMPARE(blendModeOf(pencil), img::BlendMode::Behind);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QTRY_COMPARE(blendModeOf(pencil), img::BlendMode::Normal);
        pencil->setCurrentIndex(pencil->findText(QStringLiteral("Produit")));
        QCOMPARE(w.tools().pencil.mode, img::BlendMode::Multiply);
        s->undo();

        // Pot de peinture : les deux ; dégradé : « Derrière » seulement
        w.setTool(Tool::PaintBucket);
        QComboBox* bucket = modes();
        QVERIFY(bucket && bucket != brush);
        QVERIFY(bucket->findText(QStringLiteral("Derrière")) >= 0 && bucket->findText(QStringLiteral("Effacer")) >= 0);
        w.tools().gradient.classic = true; // Mode et Opacité : ceux du Dégradé classique
        w.setTool(Tool::Gradient);
        QComboBox* gradient = modes();
        QVERIFY(gradient && gradient != bucket);
        QVERIFY(gradient->findText(QStringLiteral("Derrière")) >= 0 && gradient->findText(QStringLiteral("Effacer")) < 0);
        // Remplir : les deux, comme dans Photoshop
        QStringList fillModes;
        QTimer::singleShot(0, &w, [&fillModes] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            for (QComboBox* c : dlg->findChildren<QComboBox*>())
                for (int i = 0; i < c->count(); ++i) fillModes << c->itemText(i);
            dlg->reject();
        });
        w.command(QStringLiteral("edit.fill"))->trigger();
        QVERIFY(fillModes.contains(QStringLiteral("Derrière")) && fillModes.contains(QStringLiteral("Effacer")));

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Alt remplace Annuler par Réinitialiser dans la boîte, même depuis un champ numérique.
    void resetColorBalance()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, false)->session();
        const img::Rgba8 original{126, 87, 43, 255};
        s->fill(original, {}, QStringLiteral("Remplir"));
        const int before = s->history().index();
        const auto pixel = [&] { return s->doc().layer(0).pixels.pixel(12, 12); };
        const auto visit = [&](bool ok) {
            QTimer::singleShot(0, &w, [&, ok] {
                auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* cancel = dlg->findChild<QPushButton*>(QStringLiteral("adjustCancel"));
                QVERIFY(cancel);
                auto* preserve = dlg->findChild<QGroupBox*>(QStringLiteral("balanceTones"));
                QVERIFY(preserve);
                auto* luminosity = preserve->findChild<QCheckBox*>();
                const auto tones = preserve->findChildren<QRadioButton*>();
                QVERIFY(luminosity);
                QVERIFY(luminosity->isChecked());
                luminosity->setChecked(ok);
                QCOMPARE(tones.size(), 3);
                QVERIFY(tones[1]->isChecked());
                const auto fields = dlg->findChildren<QSpinBox*>();
                const auto tracks = dlg->findChildren<QSlider*>();
                QCOMPARE(fields.size(), 3);
                QCOMPARE(tracks.size(), 3);
                for (int t = 0; t < 3; ++t) {
                    tones[t]->click();
                    for (int i = 0; i < 3; ++i) fields[i]->setValue(60 - 25 * i + t);
                }
                QTRY_VERIFY(pixel() != original);
                fields[0]->setFocus();
                const QSize size = dlg->size();
                QTest::keyPress(fields[0], Qt::Key_Alt);
                QCOMPARE(cancel->text(), QStringLiteral("Réinitialiser"));
                QTest::mouseClick(cancel, Qt::LeftButton, Qt::AltModifier);
                QTest::keyRelease(fields[0], Qt::Key_Alt);
                QCOMPARE(cancel->text(), QStringLiteral("Annuler"));
                QVERIFY(dlg->isVisible());
                QCOMPARE(dlg->size(), size);
                QVERIFY(tones[1]->isChecked());
                QCOMPARE(luminosity->isChecked(), ok);
                QCOMPARE(dlg->adjustment()->preserveLuminosity, ok);
                QVERIFY(dlg->adjustment()->balance == img::Adjustment{}.balance);
                QTRY_VERIFY(pixel() == original);
                QCOMPARE(s->history().index(), before);
                for (int t : {2, 0, 1}) {
                    tones[t]->click();
                    QVERIFY(tones[t]->isChecked());
                    for (int i = 0; i < 3; ++i) {
                        QCOMPARE(fields[i]->value(), 0);
                        QCOMPARE(tracks[i]->value(), 0);
                    }
                }
                fields[0]->setValue(48);
                QTest::mouseClick(cancel, Qt::LeftButton, Qt::AltModifier);
                QVERIFY(dlg->isVisible());
                QCOMPARE(fields[0]->value(), 0);
                tracks[0]->setValue(35);
                QCOMPARE(dlg->adjustment()->balance[1][0], 35.f);
                if (ok) dlg->accept();
                else QTest::mouseClick(cancel, Qt::LeftButton);
                QVERIFY(!dlg->isVisible());
            });
            QCOMPARE(runColorBalance(&w, s), ok);
        };
        visit(false);
        QCOMPARE(s->history().index(), before);
        QVERIFY(pixel() == original);
        visit(true);
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(pixel() != original);
        s->undo();
        QVERIFY(pixel() == original);
    }

    // Réinitialiser repart des réglages par défaut même si la boîte rouvre un filtre déjà modifié.
    void resetAdjustments()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, true)->session();
        const int before = s->history().index();
        using K = img::Adjustment::Kind;
        const QColor from(0, 160, 0), to(216, 32, 96);
        struct Entry {
            K kind;
            bool (*open)(QWidget*, Session*);
        };
        for (const Entry entry : {Entry{K::BrightnessContrast, runBrightnessContrast}, Entry{K::Posterize, runPosterize},
                                  Entry{K::Threshold, runThreshold}, Entry{K::Exposure, runExposure}, Entry{K::Vibrance, runVibrance},
                                  Entry{K::HueSaturation, runHueSaturation}, Entry{K::Levels, runLevels}, Entry{K::Curves, runCurves},
                                  Entry{K::BlackWhite, runBlackWhite}, Entry{K::PhotoFilter, runPhotoFilter}, Entry{K::ChannelMixer, runChannelMixer},
                                  Entry{K::SelectiveColor, runSelectiveColor}, Entry{K::ColorLookup, runColorLookup}, Entry{K::GradientMap, nullptr}}) {
            img::Adjustment current = img::adjustmentBrushStart(entry.kind);
            img::Adjustment expected{.kind = entry.kind};
            expected.legacy = expected.kind == K::Vibrance; // la commande garde l'ancienne méthode
            switch (entry.kind) {
            case K::BrightnessContrast: current.legacy = true; current.brightness = 55; break;
            case K::Posterize: current.levels = 12; break;
            case K::Threshold: current.threshold = 199; break;
            case K::HueSaturation: current.ranges[3].hue = 21; img::setColorize(current, true); break;
            case K::Levels: current.levelsChannels[2].gamma = 1.4f; break;
            case K::Curves: img::setCurvesPencil(current, true); break;
            case K::BlackWhite: current.bwTint = true; current.bwWeights[0] = 90; current.tintColor = {1, 0, 0}; break;
            case K::PhotoFilter: current.filterColor = {0, 0, 1}; current.density = 0.6f; current.preserveLuminosity = expected.preserveLuminosity = false; break; // gardée (#25857)
            case K::ChannelMixer: current.monochrome = true; break;
            case K::SelectiveColor: current.relative = false; current.selective[8][0] = 56; break;
            case K::ColorLookup:
                current.dither = true;
                expected.tetrahedral = false;
                break;
            case K::GradientMap:
                current.gradientMethod = img::GradientMethod::Linear;
                current.reverse = current.dither = true;
                expected.gradientStops = {{0, {0, from.greenF(), 0}}, {1, {to.redF(), to.greenF(), to.blueF()}}};
                expected.gradientMidpoints = {0.5f};
                expected.gradientSmoothness = 1;
                break;
            default: break;
            }
            const AdjustDialog::SmartEdit edit(current);
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                auto* cancel = dlg->findChild<QPushButton*>(QStringLiteral("adjustCancel"));
                auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
                QVERIFY(cancel && preview);
                preview->setChecked(false);
                const QByteArray title = dlg->windowTitle().toUtf8();
                QVERIFY2(img::encodeAdjustment(*dlg->adjustment()) != img::encodeAdjustment(expected), title.constData());
                QTest::keyPress(dlg, Qt::Key_Alt);
                QCOMPARE(cancel->text(), QStringLiteral("Réinitialiser"));
                cancel->click();
                QTest::keyRelease(dlg, Qt::Key_Alt);
                QVERIFY(dlg->isVisible());
                QVERIFY(!preview->isChecked());
                QVERIFY2(img::encodeAdjustment(*dlg->adjustment()) == img::encodeAdjustment(expected), title.constData());
                QCOMPARE(s->history().index(), before);
            });
            QVERIFY(!(entry.open ? entry.open(&w, s) : runGradientMap(&w, s, from, to)));
            QCOMPARE(s->history().index(), before);
        }
    }

    void adjustmentReadouts()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, false)->session();
        const auto field = [](QWidget* dlg, const QString& name) -> QDoubleSpinBox* {
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->accessibleName() == name) return f;
            return nullptr;
        };
        // L'affichage tronqué ne doit changer ni les valeurs du filtre ni les saisies explicites.
        const int before = s->history().index();
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            auto* radius = field(dlg, QStringLiteral("Rayon :"));
            auto* strength = field(dlg, QStringLiteral("Intensité :"));
            QVERIFY(radius && strength);
            QCOMPARE(radius->text(), QStringLiteral("7 px"));
            QCOMPARE(strength->text(), strength->locale().toString(0.52, 'f', 2));
            radius->setFocus();
            radius->interpretText();
            strength->setFocus();
            strength->interpretText();
            radius->setFocus();
            QCOMPARE(radius->value(), 7.68);
            QCOMPARE(strength->value(), 0.5296);
            radius->selectAll();
            QTest::keyClicks(radius, "7");
            radius->interpretText();
            QCOMPARE(radius->value(), 7.0);
            strength->setValue(1.1599);
            QCOMPARE(strength->text(), strength->locale().toString(1.15, 'f', 2));
            strength->setValue(1.15);
            QCOMPARE(strength->text(), strength->locale().toString(1.15, 'f', 2));
        });
        QVERIFY(!runHdrToning(&w, s));
        QCOMPARE(s->history().index(), before);

        img::Adjustment a{.kind = img::Adjustment::Kind::Vibrance};
        a.vibrance = 21;
        a.vibranceSaturation = -13;
        s->newAdjustmentLayer(a, QStringLiteral("Vibrance 1"), QStringLiteral("Vibrance"));
        AdjustDialog* props = w.propertiesPanel()->adjustmentEditor();
        QVERIFY(props && props->embedded());
        auto* vibrance = field(props, QStringLiteral("Vibrance :"));
        auto* saturation = field(props, QStringLiteral("Saturation :"));
        QVERIFY(vibrance && saturation);
        QCOMPARE(vibrance->text(), QStringLiteral("+21"));
        QCOMPARE(saturation->text(), QStringLiteral("-13"));
        const QString range = QStringLiteral("Minimum : -100, Maximum : 100");
        for (auto* f : {vibrance, saturation}) {
            QCOMPARE(f->toolTip(), range);
            QCOMPARE(f->accessibleDescription(), range);
            QSlider* slider = nullptr;
            for (auto* track : props->findChildren<QSlider*>())
                if (track->accessibleName() == f->accessibleName()) slider = track;
            QVERIFY(slider);
            QCOMPARE(slider->toolTip(), range);
            QCOMPARE(slider->accessibleDescription(), range);
            QCOMPARE(slider->value(), static_cast<int>(f->value()));
            slider->setValue(f == vibrance ? 0 : 7);
        }
        QCOMPARE(vibrance->text(), QStringLiteral("0"));
        QCOMPARE(saturation->text(), QStringLiteral("+7"));
        QCOMPARE(props->adjustment()->vibrance, 0.f);
        QCOMPARE(props->adjustment()->vibranceSaturation, 7.f);
        saturation->selectAll();
        QTest::keyClicks(saturation, "-14");
        saturation->interpretText();
        QCOMPARE(props->adjustment()->vibranceSaturation, -14.f);
    }

    // Le filtre lit les pixels au-dessous, sur toute l'image. Le masque dose le résultat de la pile.
    void filterLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, false)->session();
        const img::Document& d = s->doc();
        s->doc().layer(0).pixels.fillRect({20, 0, 20, 30}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto source = d.layer(0).pixels.tile(0, 0);
        const auto red = [&](int y) {
            uint8_t px[4]{};
            d.composite({19, y, 1, 1}, px, 4);
            return int(px[0]);
        };
        s->combineSelection(img::Mask::rect(40, 30, {0, 0, 20, 15}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        const int start = s->history().index();
        QAction* create = w.command(QStringLiteral("layer.newFilterLayer.blur.gaussianBlur"));
        QAction* edit = w.command(QStringLiteral("layer.layerContentOptions"));
        QVERIFY(create && create->isEnabled());
        bool seen = false, rendered = false, previewOff = false;
        int previous = 0;
        const auto expect = [&](int radius, bool accept) {
            seen = rendered = previewOff = false;
            auto* watch = new QTimer(&w);
            watch->start(10); // le premier clic sur la vignette peut traiter les événements avant le double-clic
            connect(watch, &QTimer::timeout, &w, [&, watch, radius, accept] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                watch->stop();
                watch->deleteLater();
                auto* field = dlg->findChild<QDoubleSpinBox*>();
                auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
                if (!field || !preview) {
                    dlg->reject();
                    return;
                }
                seen = true;
                previous = qRound(field->value());
                field->setValue(radius);
                QApplication::processEvents();
                rendered = d.layerCount() == 2 && d.layer(1).filterLayer && d.layer(1).filterLayer->params[0] == radius && red(8) > 0 && red(20) == 0;
                preview->setChecked(false);
                QApplication::processEvents();
                previewOff = d.layerCount() == 1 ? d.hasSelection() && red(8) == 0 : d.layer(1).filterLayer->params[0] == previous;
                if (accept) dlg->accept();
                else dlg->reject();
            });
        };
        expect(2, false);
        create->trigger();
        QVERIFY(seen && rendered && previewOff);
        QVERIFY(d.hasSelection() && d.layerCount() == 1 && d.active() == 0);
        QCOMPARE(s->history().index(), start);
        expect(3, true);
        create->trigger();
        QVERIFY(seen && rendered && previewOff);
        QCOMPARE(s->history().index(), start + 1);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Flou gaussien 1"));
        QVERIFY(d.layer(1).mask && !d.hasSelection() && s->editingMask());
        QVERIFY(d.layer(1).mask->value(19, 8) == 255 && !d.layer(1).mask->value(20, 8));
        QVERIFY(red(8) > 0 && red(20) == 0);
        QVERIFY(d.layer(0).pixels.tile(0, 0) == source);
        const auto uid = d.layer(1).uid;
        QTRY_VERIFY(edit->isEnabled());
        expect(5, false);
        edit->trigger();
        QVERIFY(seen && rendered && previewOff && previous == 3);
        QCOMPARE(d.layer(1).filterLayer->params[0], 3.f);
        QCOMPARE(s->history().index(), start + 1);
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const QPoint thumb(58, list->visualItemRect(list->item(0)).center().y());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, thumb);
        expect(5, true);
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, thumb);
        QTest::mouseRelease(list->viewport(), Qt::LeftButton, {}, thumb);
        QTRY_VERIFY(seen);
        QCOMPARE(QApplication::mouseButtons(), Qt::NoButton);
        QVERIFY(rendered && previewOff && previous == 3);
        QCOMPARE(d.layer(1).filterLayer->params[0], 5.f);
        QCOMPARE(d.layer(1).uid, uid);
        QCOMPARE(s->history().index(), start + 2);
        expect(5, true);
        edit->trigger();
        QCOMPARE(s->history().index(), start + 2); // OK sans changement
        s->undo();
        QCOMPARE(d.layer(1).filterLayer->params[0], 3.f);
        s->undo();
        QVERIFY(d.hasSelection() && d.layerCount() == 1 && red(8) == 0);
        s->redo();
        s->redo();
        QCOMPARE(d.layer(1).filterLayer->params[0], 5.f);
        QVERIFY(d.layer(0).pixels.tile(0, 0) == source);
        QString error;
        QStringList warnings;
        const auto ora = orafile::encode(d, error, &warnings);
        QVERIFY2(!ora.isEmpty(), qPrintable(error));
        QVERIFY(warnings.join(QLatin1Char(' ')).contains(QStringLiteral("Flou gaussien 1")));
        img::Document back;
        QVERIFY2(orafile::decode(ora, back, error), qPrintable(error));
        QCOMPARE(back.layerCount(), 1);
        s->deleteMask();
        QVERIFY(!d.layer(1).mask && d.layer(1).filterLayer && red(20) > 0);
        s->undo();
        QVERIFY(d.layer(1).mask && red(20) == 0);
    }

    void filterLayerMenu()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 10, true)->session();
        const auto& d = s->doc();
        const QStringList commands{
            QStringLiteral("blur.blur"), QStringLiteral("blur.blurMore"), QStringLiteral("blur.gaussianBlur"), QStringLiteral("blur.boxBlur"),
            QStringLiteral("blur.motionBlur"), QStringLiteral("blur.surfaceBlur"), QStringLiteral("sharpen.sharpen"), QStringLiteral("sharpen.sharpenMore"),
            QStringLiteral("sharpen.sharpenEdges"), QStringLiteral("sharpen.unsharpMask"), QStringLiteral("sharpen.smartSharpen"), QStringLiteral("noise.addNoise"),
            QStringLiteral("noise.despeckle"), QStringLiteral("noise.median"), QStringLiteral("noise.dustAndScratches"), QStringLiteral("pixelate.mosaic"),
            QStringLiteral("stylize.emboss"), QStringLiteral("stylize.findEdges"), QStringLiteral("stylize.solarize"), QStringLiteral("other.highPass"),
            QStringLiteral("other.minimum"), QStringLiteral("other.maximum"), QStringLiteral("distort.displace"),
            QStringLiteral("pixelate.facet"), QStringLiteral("pixelate.fragment"), QStringLiteral("pixelate.crystallize"), QStringLiteral("pixelate.mezzotint"),
            QStringLiteral("stylize.diffuse"), QStringLiteral("stylize.traceContour"), QStringLiteral("stylize.wind"), QStringLiteral("other.hsbHsl"),
            QStringLiteral("video.ntscColors"),
            QStringLiteral("blur.smartBlur"), QStringLiteral("other.custom"), QStringLiteral("pixelate.colorHalftone"), QStringLiteral("pixelate.pointillize"),
            QStringLiteral("noise.reduceNoise"), QStringLiteral("stylize.oilPaint"), QStringLiteral("blur.lensBlur")
        };
        QCOMPARE(commands.size(), int(img::FilterLayer::Kind::Count));
        for (int i = 0; i < commands.size(); ++i) {
            const QString suffix = commands[i];
            auto* command = w.command(QStringLiteral("layer.newFilterLayer.") + suffix);
            QVERIFY2(command && command->isEnabled(), qPrintable(suffix));
            QVERIFY(command->text() != w.command(QStringLiteral("filter.") + suffix)->text());
            const bool dialog = img::FilterLayer{static_cast<img::FilterLayer::Kind>(i)}.configurable();
            int dialogs = 0;
            const auto accept = [&] {
                QTimer::singleShot(0, &w, [&] {
                    if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                        ++dialogs;
                        dlg->accept();
                    }
                });
            };
            if (dialog) accept();
            const auto steps = s->history().index();
            command->trigger();
            QCOMPARE(d.layerCount(), 2);
            const auto f = d.layer(1).filterLayer;
            QVERIFY2(f && f->valid() && int(f->kind) == i, qPrintable(suffix));
            QCOMPARE(dialogs, dialog ? 1 : 0);
            QVERIFY(d.layer(1).mask && d.layer(1).mask->value(1, 1) == 255);
            QCOMPARE(s->history().index(), steps + 1);
            auto* edit = w.command(QStringLiteral("layer.layerContentOptions"));
            QCOMPARE(edit->isEnabled(), dialog);
            if (dialog) {
                accept();
                edit->trigger();
                QCOMPARE(dialogs, 2);
                QVERIFY(*d.layer(1).filterLayer == *f);
                QCOMPARE(s->history().index(), steps + 1);
            }
            s->undo();
            QCOMPARE(d.layerCount(), 1);
        }

        // Un choix à boutons se relit et se modifie ; le motif tiré au hasard reste le même
        const auto choose = [&](const QString& group, int rank) {
            QTimer::singleShot(0, &w, [group, rank] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                for (QGroupBox* box : dlg->findChildren<QGroupBox*>())
                    if (box->title() == group) box->findChildren<QRadioButton*>().at(rank)->setChecked(true);
                dlg->accept();
            });
        };
        choose(QStringLiteral("Méthode"), 2);
        w.command(QStringLiteral("layer.newFilterLayer.stylize.wind"))->trigger();
        const auto wind = d.layer(1).filterLayer;
        QVERIFY(wind && wind->params[0] == 2 && wind->seed);
        choose(QStringLiteral("Direction"), 1);
        w.command(QStringLiteral("layer.layerContentOptions"))->trigger();
        const auto changed = d.layer(1).filterLayer;
        QVERIFY(changed && changed->params[0] == 2 && changed->params[1] == 1 && changed->seed == wind->seed);
        s->undo();
        s->undo();

        QString suffix;
        // Plus de trois réglages : chacun se relit dans sa commande et se modifie seul. La boîte est d'abord lue, puis réglée.
        const auto revise = [&](const std::function<void(QDialog*)>& set) {
            bool opened = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                opened = true;
                set(dlg);
                dlg->accept();
            });
            w.command(d.layerCount() == 1 ? QStringLiteral("layer.newFilterLayer.") + suffix : QStringLiteral("layer.layerContentOptions"))->trigger();
            return opened;
        };
        const auto filter = [&] { return *d.layer(1).filterLayer; };
        suffix = QStringLiteral("other.custom");
        QVERIFY(revise([](QDialog* dlg) {
            for (int i = 0; i < 25; ++i) dlg->findChild<QSpinBox*>(QStringLiteral("kernel%1").arg(i))->setValue(i - 12);
            dlg->findChild<QSpinBox*>(QStringLiteral("kernel25"))->setValue(7);
            dlg->findChild<QSpinBox*>(QStringLiteral("kernel26"))->setValue(128);
        }));
        QVERIFY(filter().params == (std::array<float, 3>{7, 128, -12}) && filter().more.front() == -11 && filter().more.back() == 12);
        QVERIFY(revise([](QDialog* dlg) { dlg->findChild<QSpinBox*>(QStringLiteral("kernel24"))->setValue(99); }));
        QVERIFY(filter().params == (std::array<float, 3>{7, 128, -12}) && filter().more.front() == -11 && filter().more.back() == 99);
        s->undo();
        s->undo();
        suffix = QStringLiteral("pixelate.pointillize");
        w.tools().background = QColor(0, 51, 255);
        QVERIFY(revise([](QDialog*) {}));
        QVERIFY(filter().params[1] == 0 && std::abs(filter().params[2] - 0.2f) < 1e-4f && filter().more[0] == 1);
        w.tools().background = Qt::white; // le calque garde la sienne
        const uint32_t dots = filter().seed;
        QVERIFY(revise([](QDialog* dlg) { static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("pointillizeGround")))->setColor(QColor(255, 51, 255)); }));
        QVERIFY(filter().params[1] == 1 && std::abs(filter().params[2] - 0.2f) < 1e-4f && filter().seed == dots && dots);
        s->undo();
        s->undo();
        suffix = QStringLiteral("noise.reduceNoise");
        QVERIFY(revise([](QDialog* dlg) {
            dlg->findChild<QRadioButton*>(QStringLiteral("denoiseAdvanced"))->setChecked(true);
            dlg->findChild<QSpinBox*>(QStringLiteral("denoiseAmount2"))->setValue(8);
        }));
        QVERIFY(filter().more[2] == 1 && filter().more[7] == 8 && filter().more[8] == 60);
        QVERIFY(revise([](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>(QStringLiteral("denoiseSharpen"))->setValue(80); }));
        QVERIFY(filter().more[0] == 80 && filter().more[2] == 1 && filter().more[7] == 8);
        s->undo();
        s->undo();
        suffix = QStringLiteral("blur.lensBlur");
        QVERIFY(revise([](QDialog* dlg) {
            auto* source = dlg->findChild<QComboBox*>(QStringLiteral("lensDepth"));
            QCOMPARE(source->count(), 3); // le masque du calque même ; ni couche alpha, ni autre masque
            source->setCurrentIndex(1);
            dlg->findChild<QComboBox*>(QStringLiteral("lensShape"))->setCurrentIndex(0);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lensFocal"))->setValue(77);
        }));
        QVERIFY(filter().params[1] == 0 && filter().more[1] == 1 && filter().more[2] == 77 && filter().seed);
    }

    // Le Flou de l'objectif d'un calque de filtre prend sa carte de profondeur dans une couche alpha ou un masque, et la suit
    void filterLayerDepth()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 40, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        for (int x = 0; x < 300; x += 6) d.layer(0).pixels.fillRect({x, 0, 3, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Rayures"));
        img::AlphaChannel alpha;
        alpha.name = "Profondeur";
        alpha.plane.pixels.fillRect({150, 0, 150, 40}, {255, 255, 255, 255});
        d.channels.push_back(alpha);
        s->commit(QStringLiteral("Couche"));
        s->addLayer();
        d.activeLayer()->mask.emplace(0);
        d.activeLayer()->mask->pixels.fillRect({200, 0, 100, 40}, {255, 255, 255, 255});
        d.activeLayer()->name = "Porteur";
        s->commit(QStringLiteral("Masque"));
        const auto blurred = [&](int x) {
            uint8_t px[4 * 4] = {};
            d.composite({x / 6 * 6 + 1, 20, 4, 1}, px, 16);
            return std::abs(px[1] - px[13]) < 200; // d'une rayure au blanc
        };
        QStringList names;
        const auto edit = [&](const char* command, const QString& source, bool ok = true) {
            bool opened = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                opened = true;
                auto* list = dlg->findChild<QComboBox*>(QStringLiteral("lensDepth"));
                names.clear();
                for (int i = 0; i < list->count(); ++i) names << list->itemText(i);
                names << list->currentText();
                if (!source.isEmpty()) list->setCurrentIndex(list->findText(source));
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lensFocal"))->setValue(0);
                if (ok) dlg->accept();
                else dlg->reject();
            });
            w.command(QLatin1String(command))->trigger();
            return opened;
        };
        QVERIFY(edit("layer.newFilterLayer.blur.lensBlur", QStringLiteral("Profondeur")));
        QCOMPARE(names, (QStringList{QStringLiteral("Aucun(e)"), QStringLiteral("Transparence"), QStringLiteral("Masque de fusion"), QStringLiteral("Profondeur"),
                                     QStringLiteral("Masque du calque « Porteur »"), QStringLiteral("Aucun(e)")}));
        const int at = d.active();
        const auto link = [&] { return d.layer(at).filterLayer->depth; };
        QVERIFY(link() && link()->source == img::DepthLink::Source::Alpha && d.layer(at).filterLayer->more[1] == 2);
        QVERIFY(!blurred(60) && blurred(240));
        // Rouverte, la boîte montre la source ; OK sans rien changer ne change rien
        int state = s->history().index();
        QVERIFY(edit("layer.layerContentOptions", {}));
        QCOMPARE(names.last(), QStringLiteral("Profondeur"));
        QCOMPARE(s->history().index(), state);
        // La couche peinte : l'image suit, l'annulation aussi
        d.channels[0].plane.pixels.fillRect({0, 0, 300, 40}, {0, 0, 0, 255});
        QSignalSpy drawn(s, &Session::pixelsChanged);
        s->commit(QStringLiteral("Pinceau"));
        QVERIFY(!blurred(60) && !blurred(240) && !drawn.isEmpty());
        s->undo();
        QVERIFY(!blurred(60) && blurred(240));
        QVERIFY(edit("layer.layerContentOptions", QStringLiteral("Masque du calque « Porteur »")));
        QVERIFY(link()->source == img::DepthLink::Source::Mask && !blurred(170) && blurred(240));
        s->undo();
        QVERIFY(link()->source == img::DepthLink::Source::Alpha && blurred(170));
        // Son propre masque
        QVERIFY(edit("layer.layerContentOptions", QStringLiteral("Masque de fusion")));
        QVERIFY(link()->source == img::DepthLink::Source::Mask && link()->layer == d.layer(at).uid && blurred(60) && blurred(240));
        s->undo();
        // Couche supprimée : la carte reste, et la boîte la propose
        d.channels.clear();
        s->commit(QStringLiteral("Supprimer la couche"));
        QVERIFY(!blurred(60) && blurred(240));
        state = s->history().index();
        QVERIFY(edit("layer.layerContentOptions", {}));
        QCOMPARE(names.last(), QStringLiteral("Dernière carte lue"));
        QCOMPARE(s->history().index(), state);
        QVERIFY(!blurred(60) && blurred(240));
        s->setUnsaved(false);
    }
    // Pendant le trait qui peint la carte de profondeur, les vues la suivent déjà ; le document et l'historique attendent le relâchement
    void lensDepthDuringStroke()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.command(QStringLiteral("view.snap"))->trigger();
        for (const bool channel : {true, false}) {
            CanvasWidget* canvas = w.newDocument(900, 400, false);
            Session* s = canvas->session();
            int blur = -1, bearer = -1;
            s->editLayers([&](img::Document& d) {
                for (int x = 0; x < 900; x += 12) d.layer(0).pixels.fillRect({x, 0, 6, 400}, {200, 0, 0, 255});
                img::AlphaChannel alpha;
                alpha.name = "Profondeur";
                alpha.plane.pixels.fillRect({0, 0, 900, 400}, {0, 0, 0, 255});
                d.channels.push_back(alpha);
                bearer = d.addLayer("Porteur");
                d.layer(bearer).mask.emplace(0);
                img::FilterLayer f{.kind = img::FilterLayer::Kind::LensBlur, .params = {9, 3, 0}};
                f.more = {0, 2, 0, 0, 0, 255, 0, 0, 0};
                f.depth = img::depthLink(d, channel ? img::DepthLink::Source::Alpha : img::DepthLink::Source::Mask, "Profondeur", d.layer(bearer).uid, 0, 0);
                blur = d.addLayer("Flou", std::make_shared<const img::FilterLayer>(std::move(f)));
                return true;
            }, QStringLiteral("Scène"));
            canvas->zoomTo(1, QPointF());
            if (channel) s->selectChannel(img::alphaBase(s->doc()), false);
            else {
                s->setActiveLayer(bearer);
                s->setEditingMask(true);
            }
            QCOMPARE(s->alphaTarget(), channel ? 0 : -1);
            const auto pixels = [](const img::Document& d) {
                std::vector<uint8_t> px(static_cast<size_t>(d.width()) * static_cast<size_t>(d.height()) * 4);
                d.composite(d.bounds(), px.data(), static_cast<std::ptrdiff_t>(d.width()) * 4);
                return px;
            };
            const std::vector<uint8_t> idle = pixels(s->doc());
            const std::shared_ptr<const img::FilterLayer> rest = s->doc().layer(blur).filterLayer;
            const int start = s->history().index();
            w.setTool(Tool::Brush);
            w.tools().brush = startBrush(60, 1);
            w.tools().foreground = Qt::white;
            const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(200, 200));
            QTest::mouseMove(canvas, at(300, 200));
            for (const int to : {400, 600}) {
                QTest::mouseMove(canvas, at(to, 200));
                QTRY_VERIFY_WITH_TIMEOUT(s->showsLive() && !s->computesLive() && [&] {
                    img::Document exact = s->doc();
                    img::refreshDepthLinks(exact);
                    return pixels(s->shownDocument()) == pixels(exact);
                }(), 60000);
                QVERIFY(pixels(s->shownDocument()) != idle);
                QVERIFY(s->doc().layer(blur).filterLayer == rest);
                QCOMPARE(s->history().index(), start);
            }
            const std::vector<uint8_t> during = pixels(s->shownDocument());
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(600, 200));
            QCOMPARE(s->history().index(), start + 1);
            QTRY_VERIFY(!s->showsLive() && !s->computesLive());
            QVERIFY(s->doc().layer(blur).filterLayer != rest && !img::staleDepthLinks(s->doc()));
            QVERIFY(pixels(s->doc()) == during);
            s->undo();
            QTRY_VERIFY(!s->showsLive() && !s->computesLive());
            QVERIFY(pixels(s->doc()) == idle);
            s->setUnsaved(false);
        }
    }

    // Image › Réglages : Négatif (Ctrl+I), Désaturation, et les boîtes avec aperçu (Annuler rend les pixels, OK
    // garde un état d'historique).
    // Calques de réglage : menu Calque (boîte « Nouveau calque », puis celle du réglage), bouton du panneau,
    // modification par double-clic, annulation
    void adjustmentLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {200, 100, 0, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&](int back = 0) { return QString::fromStdString(s->history().label(s->history().index() - back)); };
        const auto shown = [&](int x, int y) {
            std::vector<uint8_t> px(4);
            d.composite({x, y, 1, 1}, px.data(), 4);
            return img::Rgba8{px[0], px[1], px[2], px[3]};
        };
        // Attend la boîte modale de ce titre, puis agit dessus
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };

        // Menu Calque › Nouveau calque de réglage › Isohélie… : « Nouveau calque » (nom proposé), puis, comme dans
        // Photoshop, les réglages dans le panneau Propriétés (pas de boîte modale)
        QString proposed;
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            proposed = dlg->findChild<QLineEdit*>()->text();
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newAdjustmentLayer.posterize"))->trigger();
        QCOMPARE(proposed, QStringLiteral("Isohélie 1"));
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).adjustment && d.layer(1).adjustment->kind == img::Adjustment::Kind::Posterize && d.layer(1).adjustment->levels == 4);
        QCOMPARE(label(), QStringLiteral("Nouveau calque Isohélie"));
        QVERIFY(s->editingMask()); // la cible des outils est le masque du calque de réglage
        PropertiesPanel* props = w.propertiesPanel();
        QCOMPARE(props->kind(), QStringLiteral("Réglage"));
        AdjustDialog* editor = props->adjustmentEditor();
        QVERIFY(editor);
        QVERIFY(editor->embedded());
        QVERIFY(props->isVisible());
        QTRY_VERIFY(editor->isVisible());
        // Pas d'OK ni d'Annuler dans le panneau ; Entrée ne ferme rien
        for (QPushButton* b : editor->findChildren<QPushButton*>()) QVERIFY(!b->isVisible() || (b->text() != QStringLiteral("OK") && b->text() != QStringLiteral("Annuler")));
        QTest::keyClick(editor, Qt::Key_Escape);
        QTRY_VERIFY(editor->isVisible());
        // Le champ change le calque en direct ; une pause l'inscrit dans l'historique (un seul état)
        auto* levels = editor->findChild<QDoubleSpinBox*>();
        QVERIFY(levels);
        levels->setValue(3);
        levels->setValue(2);
        QTRY_COMPARE(d.layer(1).adjustment->levels, 2);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255})); // les pixels du dessous ne changent pas
        QCOMPARE(shown(5, 5), (img::Rgba8{255, 0, 0, 255}));
        QTRY_COMPARE(label(), QStringLiteral("Modifier le calque Isohélie"));
        QCOMPARE(label(1), QStringLiteral("Nouveau calque Isohélie"));
        QCOMPARE(props->adjustmentEditor(), editor); // les commandes restent après leur propre état d'historique
        // La retouche suivante du même calque s'ajoute à cet état, même après une pause (PhotoCraft #25854, #25613)
        const int retouched = s->history().index();
        levels->setValue(3);
        QTRY_COMPARE(d.layer(1).adjustment->levels, 3);
        editor->flush();
        levels->setValue(2);
        QTRY_COMPARE(d.layer(1).adjustment->levels, 2);
        editor->flush();
        QCOMPARE(s->history().index(), retouched);
        QCOMPARE(props->adjustmentEditor(), editor);
        // Annuler : le réglage d'avant, et les commandes le montrent
        s->undo();
        QCOMPARE(d.layer(1).adjustment->levels, 4);
        QTRY_VERIFY(props->adjustmentEditor() && props->adjustmentEditor() != editor);
        QCOMPARE(props->adjustmentEditor()->findChild<QDoubleSpinBox*>()->value(), 4.0);
        s->redo();
        QCOMPARE(d.layer(1).adjustment->levels, 2);
        QTRY_COMPARE(props->adjustmentEditor()->findChild<QDoubleSpinBox*>()->value(), 2.0);

        // Rangée du bas : état précédent (maintenu), écrêter, visibilité, valeurs par défaut
        auto* previous = props->findChild<QToolButton*>(QStringLiteral("adjustPrevious"));
        QVERIFY(previous && previous->isEnabled()); // 2 niveaux depuis que le panneau montre le calque (4)
        QTest::mousePress(previous, Qt::LeftButton);
        QCOMPARE(d.layer(1).adjustment->levels, 4);
        QTest::mouseRelease(previous, Qt::LeftButton);
        QCOMPARE(d.layer(1).adjustment->levels, 2);
        auto* clip = props->findChild<QToolButton*>(QStringLiteral("adjustClip"));
        QVERIFY(clip && !clip->isChecked());
        // Textes de PhotoCraft ; flèche coudée orientée comme celle du panneau Calques (de gauche, vers le bas)
        QCOMPARE(clip->toolTip(), QStringLiteral("Modifie tous les calques du dessous. Cliquer pour ne modifier que le calque du dessous."));
        {
            const QImage arrow = clip->icon().pixmap(24).toImage();
            QVERIFY(!arrow.isNull());
            // Encre de la moitié gauche et de la moitié droite, en haut puis en bas de l'icône
            int top[2] = {0, 0}, bottom[2] = {0, 0};
            for (int y = 0; y < arrow.height(); ++y)
                for (int x = 0; x < arrow.width(); ++x)
                    if (arrow.pixelColor(x, y).alpha() > 0) ++(y < arrow.height() / 3 ? top : bottom)[x >= arrow.width() / 2];
            QVERIFY(top[0] > 0 && bottom[1] > 2 * bottom[0]); // le trait du haut part de la gauche, la descente est à droite
        }
        clip->click();
        QVERIFY(d.layer(1).clipped);
        QTRY_VERIFY(props->findChild<QToolButton*>(QStringLiteral("adjustClip"))->isChecked());
        QCOMPARE(props->findChild<QToolButton*>(QStringLiteral("adjustClip"))->toolTip(),
                 QStringLiteral("Modifie seulement le calque du dessous. Cliquer pour modifier tous les calques du dessous."));
        s->undo();
        QVERIFY(!d.layer(1).clipped);
        props->findChild<QToolButton*>(QStringLiteral("adjustVisible"))->click();
        QVERIFY(!d.layer(1).visible);
        s->undo();
        QVERIFY(d.layer(1).visible);
        props->findChild<QToolButton*>(QStringLiteral("adjustReset"))->click();
        QCOMPARE(d.layer(1).adjustment->levels, 4);
        QCOMPARE(label(), QStringLiteral("Modifier le calque Isohélie"));
        QTRY_COMPARE(props->adjustmentEditor()->findChild<QDoubleSpinBox*>()->value(), 4.0);
        s->undo();
        QCOMPARE(d.layer(1).adjustment->levels, 2);

        // Double-clic sur la vignette : le panneau Propriétés, sans boîte
        auto* list = w.findChild<QListWidget*>();
        const QRect row = list->visualItemRect(list->item(0));
        {
            const QPointF at(row.left() + 50, row.center().y());
            const QPointF global = list->viewport()->mapToGlobal(at);
            for (QEvent::Type t : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease}) {
                QMouseEvent e(t, at, global, Qt::LeftButton, t == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(list->viewport(), &e);
            }
        }
        QTest::qWait(20);
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY(props->adjustmentEditor());
        // Toutes les sortes ont leurs commandes dans le panneau
        for (const char* id : {"brightnessContrast", "levels", "curves", "exposure", "vibrance", "hueSaturation", "colorBalance", "blackWhite", "photoFilter",
                               "channelMixer", "colorLookup", "posterize", "threshold", "gradientMap", "selectiveColor"}) {
            const int before = d.layerCount();
            whenDialog(QStringLiteral("Nouveau calque"), [](QDialog* dlg) { dlg->accept(); });
            w.command(QStringLiteral("layer.newAdjustmentLayer.") + QLatin1String(id))->trigger();
            QCOMPARE(d.layerCount(), before + 1);
            QTRY_VERIFY2(props->adjustmentEditor() && props->adjustmentEditor()->isVisible(), id);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty() && QLatin1String(id) == QLatin1String("levels")) {
                QTest::qWait(50);
                props->parentWidget()->resize(300, 520);
                QTest::qWait(50);
                props->grab().save(shots + QStringLiteral("/proprietes-niveaux.png"));
            }
            s->undo();
            QTest::qWait(1);
        }
        QCOMPARE(d.layerCount(), 2);
        s->setActiveLayer(1);
        // Correspondance de couleurs : le panneau montre le nom du fichier de la table, même hors de la liste
        {
            img::Adjustment lookup{.kind = img::Adjustment::Kind::ColorLookup};
            lookup.lut = std::make_shared<const std::vector<float>>(std::vector<float>{0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 1, 1, 0, 1, 0, 1, 1, 1, 1, 1});
            lookup.lutSize = 2;
            lookup.lutName = "Film.cube";
            s->newAdjustmentLayer(lookup, QStringLiteral("Correspondance de couleurs 1"), QStringLiteral("Correspondance de couleurs"));
            QTRY_VERIFY(props->adjustmentEditor());
            auto* luts = props->adjustmentEditor()->findChild<QComboBox*>(QStringLiteral("luts"));
            QVERIFY(luts);
            QCOMPARE(luts->currentText(), QStringLiteral("Film.cube (2³)")); // la ligne de la table chargée (PhotoCraft)
            s->undo();
            // Niveaux : un préréglage a son propre état, une retouche rejoint le sien (PhotoCraft)
            s->newAdjustmentLayer({.kind = img::Adjustment::Kind::Levels}, QStringLiteral("Niveaux 1"), QStringLiteral("Niveaux"));
            QTRY_VERIFY(props->adjustmentEditor() && props->adjustmentEditor()->findChild<QComboBox*>(QStringLiteral("levelsPreset")));
            AdjustDialog* tones = props->adjustmentEditor();
            auto* names = tones->findChild<QComboBox*>(QStringLiteral("levelsPreset"));
            const int made = s->history().index();
            const auto pick = [&](int row) {
                const auto before = tones->applied();
                names->setCurrentIndex(row);
                emit names->activated(row);
                QTRY_VERIFY(tones->applied() != before);
                tones->flush();
            };
            pick(1);
            QCOMPARE(s->history().index(), made + 1);
            pick(2);
            QCOMPARE(s->history().index(), made + 2);
            s->jumpTo(made - 1);
            s->setActiveLayer(1);
        }
        // Une icône par réglage (panneau Réglages, vignette, en-tête de Propriétés), toutes dans le jeu d'icônes
        QSet<QString> seen;
        using AK = img::Adjustment::Kind;
        for (AK k : {AK::BrightnessContrast, AK::Levels, AK::Curves, AK::Exposure, AK::Vibrance, AK::HueSaturation, AK::ColorBalance, AK::BlackWhite,
                     AK::PhotoFilter, AK::ChannelMixer, AK::ColorLookup, AK::Invert, AK::Posterize, AK::Threshold, AK::GradientMap, AK::SelectiveColor, AK::ClarityDehaze, AK::Grain}) {
            const QString name = adjustmentIcon(k);
            QVERIFY2(QFile::exists(QStringLiteral(":/icons/%1.svg").arg(name)), qPrintable(name));
            seen.insert(name);
        }
        QCOMPARE(seen.size(), qsizetype(18));
        // Annuler deux fois : plus de calque de réglage
        s->undo();
        s->undo();
        QCOMPARE(d.layerCount(), 1);
        QCOMPARE(shown(5, 5), (img::Rgba8{200, 100, 0, 255}));

        // « Utiliser le calque précédent pour créer un masque d'écrêtage » dans la boîte « Nouveau calque »
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            auto* clip = dlg->findChild<QCheckBox*>(QStringLiteral("clipPrevious"));
            QVERIFY(clip && clip->isVisible());
            const auto* neutral = dlg->findChild<QCheckBox*>(QStringLiteral("fillNeutral"));
            QVERIFY(!neutral || !neutral->isVisible()); // pas de couleur neutre pour un calque de réglage
            clip->setChecked(true);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newAdjustmentLayer.invert"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).clipped);
        s->undo();
        QCOMPARE(d.layerCount(), 1);

        // Bouton du panneau : sans boîte « Nouveau calque » ; Négatif n'a pas de réglage
        QToolButton* button = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Créer un calque de remplissage ou de réglage")) button = b;
        QVERIFY(button && button->isEnabled() && button->menu());
        QAction* invert = nullptr;
        for (QAction* a : button->menu()->actions())
            if (a->text() == QStringLiteral("Négatif…")) invert = a;
        QVERIFY(invert);
        invert->trigger();
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Négatif 1"));
        QCOMPARE(shown(5, 5), (img::Rgba8{55, 155, 255, 255}));
        QCOMPARE(label(), QStringLiteral("Nouveau calque Négatif"));
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(50);
            list->parentWidget()->grab().save(shots + QStringLiteral("/calque-reglage.png"));
        }
        // Le calque de réglage se transforme par son masque ; tout blanc, la boîte prend la zone de travail (PhotoCraft #22382)
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        QVERIFY(s->beginTransform());
        QCOMPARE(s->floatingBox(), s->docRect());
        s->endTransform(nullptr, img::Resample::Bicubic);
        // Fusionner avec le calque inférieur : le réglage entre dans les pixels
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(d.layerCount(), 1);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{55, 155, 255, 255}));
    }

    // Calques de remplissage : Couleur unie (sélecteur de couleurs en direct ; Annuler : pas de calque), Dégradé
    // Remplir derrière (PhotoCraft #19674) : Couleur unie sous le calque, sous la base d'un écrêtage, au-dessus de l'arrière-plan
    void fillEyedropper()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(600, 400, true);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({35, 155, 40, 40}, {32, 127, 215, 255});
        s->notifyPixels(QRect(35, 155, 40, 40));
        s->commit(QStringLiteral("Pinceau"));
        c->setViewAngle(15);
        auto* hint = w.findChild<QLabel*>(QStringLiteral("infoColorHint"));
        QVERIFY(hint && hint->isHidden());
        const QColor blue(32, 127, 215);
        for (Tool tool : {Tool::Brush, Tool::Eyedropper}) {
            w.setTool(tool);
            w.tools().foreground = Qt::red;
            const int history = s->history().index();
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                QVERIFY(!hint->isHidden());
                auto* pick = dlg->findChild<QWidget*>(QStringLiteral("canvasPick"));
                QVERIFY(pick);
                QTRY_VERIFY(pick->isVisible());
                const auto click = [&](QPointF p) {
                    const QPoint global = c->mapToGlobal(c->viewRotation().map(c->fromDoc(p)).toPoint());
                    QTest::mouseClick(pick, Qt::LeftButton, {}, pick->mapFromGlobal(global));
                };
                click({-4, 175});
                QCOMPARE(w.tools().foreground, QColor(Qt::red));
                click({55, 175});
                QCOMPARE(w.tools().foreground, blue);
                QCOMPARE(w.tools().tool, tool);
                QCOMPARE(s->history().index(), history);
                if (tool == Tool::Eyedropper) dlg->accept();
            });
            w.command(QStringLiteral("edit.fill"))->trigger();
            QVERIFY(hint->isHidden());
            QCOMPARE(w.tools().foreground, blue);
            QCOMPARE(s->render().pixelColor(500, 300), tool == Tool::Brush ? QColor(Qt::white) : blue);
        }
    }

    // Remplir : Entrée sur une liste fermée ou sur la case valide la boîte (PhotoCraft #27857). Courbes de niveau : un niveau hors
    // plage donne le plus proche, et une alerte au nom du filtre le dit (#32272)
    void fillEnterAndContourRange()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, true)->session();
        s->addLayer(); // l'Arrière-plan grise Conserver les zones transparentes
        for (int k = 0; k < 3; ++k) {
            const int before = s->history().index();
            bool focused = false;
            QTimer::singleShot(0, &w, [&, k] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                QWidget* field = k == 0 ? static_cast<QWidget*>(dlg->findChildren<QComboBox*>().first())
                                 : k == 1 ? static_cast<QWidget*>(dlg->findChild<QComboBox*>(QStringLiteral("fillMode")))
                                          : static_cast<QWidget*>(dlg->findChild<QCheckBox*>(QStringLiteral("fillPreserve")));
                field->setFocus();
                focused = field->isEnabled();
                QTest::keyClick(field, Qt::Key_Return);
            });
            w.command(QStringLiteral("edit.fill"))->trigger();
            QVERIFY(focused);
            QCOMPARE(s->history().index(), before + 1);
        }
        QString title, text;
        double held = -1;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            QDoubleSpinBox* level = nullptr;
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->accessibleName() == QStringLiteral("Niveau :")) level = f;
            if (!level) return;
            dlg->activateWindow();
            level->setFocus();
            QTRY_VERIFY(level->hasFocus());
            level->selectAll();
            QTest::keyClicks(level, QStringLiteral("300"));
            QCOMPARE(level->text(), QStringLiteral("300"));
            QTest::keyClick(level, Qt::Key_Tab);
            QTRY_VERIFY(dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert")));
            auto* box = dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert"));
            title = box->windowTitle();
            text = box->text();
            held = level->value();
            box->accept();
        });
        w.command(QStringLiteral("filter.stylize.traceContour"))->trigger();
        QCOMPARE(title, QStringLiteral("Courbes de niveau"));
        QCOMPARE(text, QStringLiteral("Un entier compris entre 0 et 255 est requis. La valeur la plus proche a été insérée."));
        QCOMPARE(held, 255.0);
        s->setUnsaved(false);
    }

    // Remplir sur un masque, une couche alpha ou une seule couche de couleur : ni modes de couleur, ni Derrière, ni Effacer,
    // ni transparence conservée ; le mode retenu sert encore sur un calque (PhotoCraft #27910)
    void fillOnMaskAndChannels()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        using Mode = img::BlendMode;
        Session* s = w.newDocument(50, 30, true)->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({0, 0, 50, 30}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        Mode shown = Mode::Normal;
        const auto open = [&](bool single, std::optional<Mode> pick) {
            QTimer::singleShot(0, &w, [&, single, pick] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("fillMode"));
                auto* preserve = dlg->findChild<QCheckBox*>(QStringLiteral("fillPreserve"));
                shown = static_cast<Mode>(mode->currentData().toInt());
                for (Mode m : {Mode::Hue, Mode::Saturation, Mode::Color, Mode::Luminosity, Mode::DarkerColor, Mode::LighterColor, Mode::Behind, Mode::Clear})
                    QCOMPARE(mode->model()->index(mode->findData(static_cast<int>(m)), 0).flags().testFlag(Qt::ItemIsEnabled), !single);
                QVERIFY(mode->model()->index(mode->findData(static_cast<int>(Mode::Multiply)), 0).flags().testFlag(Qt::ItemIsEnabled));
                QCOMPARE(preserve->isEnabled(), !single);
                if (single) QVERIFY(!preserve->isChecked());
                if (pick) mode->setCurrentIndex(mode->findData(static_cast<int>(*pick)));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.fill"))->trigger();
        };
        open(false, Mode::Hue);
        s->selectChannel(0, false); // le rouge seul
        open(true, {});
        QCOMPARE(shown, Mode::Normal);
        s->selectChannel(-1, false);
        open(false, {});
        QCOMPARE(shown, Mode::Hue); // le mode grisé sur la couche est gardé
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setEditingMask(true);
        QVERIFY(s->grayTarget());
        open(true, {});
        QCOMPARE(shown, Mode::Normal);
        open(true, Mode::Multiply);
        // Une étape d'action qui demande un mode refusé ou la transparence conservée échoue sans rien changer
        auto* panel = w.findChild<ActionsPanel*>();
        panel->askContinue = [](const QString&) { return false; };
        using Op = img::atn::Op;
        const auto play = [&](Mode m, bool preserve) {
            img::ActionStep step;
            step.command = "edit.fill";
            step.values = {img::atn::value(Op{.kind = Op::Kind::Fill, .v = {double('w'), 100, double(m), double(preserve)}})};
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A", .steps = {step}}}}});
            const int before = s->history().index();
            panel->playAction(0, 0);
            return s->history().index() != before;
        };
        QVERIFY(!play(Mode::Hue, false));
        QVERIFY(!play(Mode::Normal, true));
        QVERIFY(play(Mode::Normal, false));
        // Derrière et Effacer : refusés si l'étape conserve la transparence ou si le calque la verrouille (PhotoCraft #16707)
        s->setEditingMask(false);
        s->addLayer();
        for (const Mode m : {Mode::Behind, Mode::Clear}) {
            QVERIFY(!play(m, true));
            s->doc().activeLayer()->locks = img::LockTransparency;
            QVERIFY(!play(m, false));
            s->doc().activeLayer()->locks = 0;
            QVERIFY(play(m, false));
        }
        panel->askContinue = nullptr;
        panel->setSets(ActionsPanel::defaultSets());
        s->setUnsaved(false);
    }

    // Extras décoché cache la grille ; affichée pendant ce temps, elle se voit et attire, jusqu'au prochain Extras décoché
    // (PhotoCraft #18532, #28098)
    void gridWithoutExtras()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QAction* extras = w.command(QStringLiteral("view.extras"));
        QAction* grid = w.command(QStringLiteral("view.show.grid"));
        if (!extras->isChecked()) extras->trigger();
        if (!grid->isChecked()) grid->trigger();
        QVERIFY(c->extras().grid);
        extras->trigger();
        QVERIFY(!c->extras().grid);
        grid->trigger();
        QVERIFY(!c->extras().grid);
        grid->trigger(); // affichée sans les extras
        QVERIFY(c->extras().grid && !c->extras().guides && !extras->isChecked());
        CanvasWidget* other = w.newDocument(100, 100, true);
        QVERIFY(other->extras().grid && !other->extras().pixelGrid && !other->extras().selectionEdges);
        extras->trigger();
        QVERIFY(c->extras().grid);
        extras->trigger();
        QVERIFY(!c->extras().grid && !other->extras().grid);
        extras->trigger();
        grid->trigger();
    }

    // Extras décoché cache le contour d'une sélection ; celui d'une sélection faite ensuite se voit, dans son document
    // seulement, jusqu'au prochain Extras décoché (PhotoCraft #21684)
    void selectionWithoutExtras()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* other = w.newDocument(100, 100, true);
        CanvasWidget* c = w.newDocument(100, 100, true);
        QAction* extras = w.command(QStringLiteral("view.extras"));
        if (!extras->isChecked()) extras->trigger();
        const auto select = [&](int at) { c->session()->combineSelection(img::Mask::rect(100, 100, {at, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection")); };
        select(10);
        extras->trigger();
        QVERIFY(!c->extras().selectionEdges);
        select(20);
        QVERIFY(c->extras().selectionEdges && !c->extras().guides && !extras->isChecked());
        QVERIFY(!other->extras().selectionEdges);
        extras->trigger();
        extras->trigger();
        QVERIFY(!c->extras().selectionEdges);
        // Une commande du menu Sélection ne montre rien
        c->session()->selectAll();
        QVERIFY(!c->extras().selectionEdges);
        extras->trigger();
        QVERIFY(c->extras().selectionEdges);
    }

    // Tout sélectionner : le nom de l'étape, et le plan de travail actif seul (PhotoCraft #31841, #10258)
    void selectAllCanvasOrArtboard()
    {
        Session s(img::Document(400, 300), QStringLiteral("Sélection"));
        s.doc().addLayer("Calque");
        const auto label = [&] { return QString::fromStdString(s.history().label(s.history().index())); };
        s.selectAll();
        QCOMPARE(label(), QStringLiteral("Sélectionner la zone de travail"));
        QCOMPARE(s.doc().selection().bounds(), (img::Rect{0, 0, 400, 300}));
        s.deselect();
        const int board = s.makeArtboard(QRect(50, 40, 100, 80), QStringLiteral("Plan 1"));
        QVERIFY(board >= 0);
        s.setActiveLayer(board);
        s.selectAll();
        QCOMPARE(label(), QStringLiteral("Tout sélectionner"));
        const img::Rect r = s.doc().layer(board).artboard->rect;
        QCOMPARE(r.w, 100);
        QCOMPARE(s.doc().selection().bounds(), r);
    }

    // Le dossier de départ d'une boîte de fichiers : un partage qui tarde compte comme absent
    void startFolderWaits()
    {
        using namespace std::chrono_literals;
        QVERIFY(answersWithin(30s, [] { return true; }));
        QVERIFY(!answersWithin(30s, [] { return false; }));
        const auto gate = std::make_shared<std::atomic<bool>>(false);
        QElapsedTimer clock;
        clock.start();
        QVERIFY(!answersWithin(50ms, [gate] {
            while (!*gate) std::this_thread::sleep_for(5ms);
            return true;
        }));
        QVERIFY(clock.elapsed() < 20000);
        *gate = true;
        QTemporaryDir dir;
        const QString gone = dir.filePath(QStringLiteral("parti"));
        QCOMPARE(startFolder(dir.path()), dir.path());
        QCOMPARE(startFolder(gone), QString());
        QCOMPARE(startFile(dir.path(), QStringLiteral("a.png")), dir.filePath(QStringLiteral("a.png")));
        QCOMPARE(startFile(gone, QStringLiteral("a.png")), QStringLiteral("a.png"));
    }

    // Gomme : l'angle de la forme entre le lissage et « Effacer de l'historique », vide et grisé en Carré (PhotoCraft #25423)
    void eraserAngle()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 60, true);
        w.tools().brush.angle = 60;
        w.tools().eraser.angle = 0;
        w.tools().eraserMode = EraserMode::Brush;
        w.setTool(Tool::Eraser);
        QSpinBox* angle = nullptr;
        for (auto* a : w.findChildren<QSpinBox*>(QStringLiteral("brushAngle")))
            if (a->isVisible()) angle = a;
        QVERIFY(angle);
        QCheckBox* history = nullptr;
        for (auto* b : angle->parentWidget()->findChildren<QCheckBox*>())
            if (b->text() == QStringLiteral("Effacer de l'historique")) history = b;
        QVERIFY(history && angle->geometry().right() < history->geometry().left());
        angle->setValue(25);
        QCOMPARE(w.tools().eraser.angle, 25.f);
        QCOMPARE(w.tools().brush.angle, 60.f);
        QComboBox* mode = nullptr;
        for (auto* b : angle->parentWidget()->findChildren<QComboBox*>())
            if (b->findText(QStringLiteral("Carré")) >= 0) mode = b;
        QVERIFY(mode);
        auto* text = angle->findChild<QLineEdit*>();
        mode->setCurrentIndex(static_cast<int>(EraserMode::Block));
        QTRY_VERIFY(!angle->isEnabled() && !text->isVisible());
        mode->setCurrentIndex(static_cast<int>(EraserMode::Pencil));
        QTRY_VERIFY(angle->isEnabled() && text->isVisible());
        QCOMPARE(angle->value(), 25);
        mode->setCurrentIndex(static_cast<int>(EraserMode::Brush));
    }

    void fillTransparency()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(50, 30, true)->session();
        using Mode = img::BlendMode;
        const auto open = [&](bool forced, bool checked, Mode apply) {
            QTimer::singleShot(0, &w, [&, forced, checked, apply] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("fillMode"));
                auto* preserve = dlg->findChild<QCheckBox*>(QStringLiteral("fillPreserve"));
                QVERIFY(mode && preserve);
                QCOMPARE(preserve->isChecked(), checked);
                const auto index = [&](Mode m) { return mode->findData(static_cast<int>(m)); };
                if (forced) QCOMPARE(mode->currentIndex(), index(Mode::Normal));
                mode->setCurrentIndex(index(Mode::Normal));
                QCOMPARE(preserve->isEnabled(), !forced);
                if (!forced) preserve->setChecked(true);
                for (Mode m : {Mode::Behind, Mode::Clear}) {
                    QVERIFY(index(m) >= 0);
                    QCOMPARE(mode->model()->index(index(m), 0).flags().testFlag(Qt::ItemIsEnabled), !forced);
                    if (forced) continue;
                    mode->setCurrentIndex(index(m));
                    QVERIFY(!preserve->isEnabled() && preserve->isChecked());
                    mode->setCurrentIndex(index(Mode::Normal));
                    QVERIFY(preserve->isEnabled() && preserve->isChecked());
                }
                mode->setCurrentIndex(index(apply));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.fill"))->trigger();
        };
        s->addLayer();
        auto pixel = [&] { return s->doc().layer(1).pixels.pixel(12, 12); };
        open(false, false, Mode::Behind);
        QCOMPARE(pixel().a, 255);
        open(false, false, Mode::Normal);
        open(false, true, Mode::Clear);
        QCOMPARE(pixel().a, 0);
        s->doc().layer(1).locks = img::LockTransparency;
        open(true, true, Mode::Normal);
        QCOMPARE(pixel().a, 0);
        s->setActiveLayer(0);
        open(true, false, Mode::Normal);
        s->setActiveLayer(1);
        s->doc().layer(1).locks = 0;
        open(false, true, Mode::Normal);
        QCOMPARE(pixel().a, 0);
    }

    // Opacité de Remplir et de Contour : une valeur hors de la plage est bornée, avec l'alerte des nombres entiers, sans
    // signe % (PhotoCraft #16899)
    void blendOpacityWarning()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(50, 30, true)->session();
        const auto check = [&](const char* command) {
            bool ran = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* field = dlg->findChild<QSpinBox*>(QStringLiteral("blendOpacity"));
                QVERIFY(field);
                const auto type = [&](const char* keys, int kept, bool warned) {
                    field->setFocus();
                    field->selectAll();
                    QTest::keyClicks(field, QLatin1String(keys));
                    QTest::keyClick(field, Qt::Key_Return);
                    QVERIFY(dlg->isVisible() || !warned);
                    QTest::qWait(20);
                    auto* box = dlg->findChild<QMessageBox*>(QStringLiteral("opacityWarning"));
                    QCOMPARE(box != nullptr, warned);
                    if (box) {
                        // La fenêtre de prise posée sur l'image s'efface sous l'alerte, puis revient
                        auto* pick = dlg->findChild<QWidget*>(QStringLiteral("canvasPick"), Qt::FindDirectChildrenOnly);
                        QVERIFY(pick || QLatin1String(command) != QLatin1String("edit.fill"));
                        QVERIFY(!pick || !pick->isVisible());
                        const auto back = qScopeGuard([&] { if (pick) QTRY_VERIFY(pick->isVisible()); });
                        QCOMPARE(box->windowTitle(), dlg->windowTitle());
                        QCOMPARE(box->text(), QStringLiteral("Un entier compris entre 1 et 100 est requis. La valeur la plus proche a été insérée."));
                        box->accept();
                        QTest::qWait(20);
                    }
                    QCOMPARE(field->value(), kept);
                    QCOMPARE(field->text(), QStringLiteral("%1 %").arg(kept));
                };
                type("0", 1, true);
                type("150", 100, true);
                type("a-7", 7, false);
                ran = true;
            });
            w.command(QLatin1String(command))->trigger();
            QVERIFY(ran);
        };
        check("edit.fill");
        s->addLayer();
        s->selectMask(img::Mask::rect(50, 30, {10, 10, 20, 10}), QStringLiteral("Sélection"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.stroke"))->isEnabled());
        check("edit.stroke");
    }

    void fillBehind()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QVERIFY(d.layerCount() == 1 && d.layer(0).background);
        d.addLayer("A");
        const int b = d.addLayer("B");
        QVERIFY(d.setClipped(b, true));
        w.tools().foreground = QColor(0, 255, 0);
        w.command(QStringLiteral("layer.fillBehind"))->trigger();
        QCOMPARE(d.layerCount(), 4);
        QCOMPARE(d.active(), 1); // sous A, la base du masque d'écrêtage
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Arrière-plan 1"));
        QVERIFY(d.layer(1).fill && d.layer(1).fill->kind == img::FillContent::Kind::Solid && d.layer(1).fill->color[1] == 1.0f && !d.layer(1).mask);
        QCOMPARE(QString::fromStdString(d.layer(2).name), QStringLiteral("A"));
        QVERIFY(d.layer(3).clipped);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Remplissage uni d'arrière-plan"));
        // Sur l'arrière-plan : au-dessus de lui
        s->setActiveLayer(0);
        w.command(QStringLiteral("layer.fillBehind"))->trigger();
        QCOMPARE(d.active(), 1);
        QVERIFY(d.layer(0).background && d.layer(1).fill);
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Arrière-plan 2"));
        s->undo();
        QCOMPARE(d.layerCount(), 4);
    }

    // Vignettes du panneau Calques moyennées : des traits de 2 pixels tous les 10 pixels restent visibles à 1/10 (PhotoCraft #12055)
    void layerThumbnailsAverage()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const int at = d.addLayer("Traits");
        for (int x = 0; x < 300; x += 10) d.layer(at).pixels.fillRect({x, 0, 2, 200}, {0, 0, 0, 255});
        emit s->layersChanged();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QVERIFY(list);
        QListWidgetItem* item = nullptr;
        const auto find = [&] {
            for (int r = 0; r < list->count(); ++r)
                if (list->item(r)->text() == QStringLiteral("Traits")) return item = list->item(r);
            return item = nullptr;
        };
        QTRY_VERIFY(find());
        QVERIFY(!item->data(Qt::DecorationRole).value<QPixmap>().isNull());
        const QImage thumb = item->data(Qt::DecorationRole).value<QPixmap>().toImage();
        QCOMPARE(thumb.size(), QSize(30, 20));
        // Sur le damier, chaque point prend un quart de noir : ni le damier pur, ni le noir
        for (int x = 0; x < 30; x += 7) {
            const QColor c = thumb.pixelColor(x, 10);
            QVERIFY2(c.lightness() < 196 && c.lightness() > 100, qPrintable(QString::number(c.lightness())));
        }
    }

    void transformMaskedFolder()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(240, 160, true);
        auto* s = c->session();
        auto& d = s->doc();
        w.setTool(Tool::Move);
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false);
        c->zoomTo(1, c->rect().center());
        d.addGroup("Grand");
        const int child = d.addLayer("Rouge");
        QVERIFY(d.groupSelected("Petit") >= 0);
        const int inner = d.parentOf(child), outer = d.parentOf(inner);
        QVERIFY(inner >= 0 && outer >= 0);
        d.layer(child).pixels.fillRect({20, 20, 80, 80}, {255, 0, 0, 255});
        d.layer(outer).mask.emplace(255);
        d.layer(outer).mask->pixels.fillRect({20, 20, 30, 80}, {0, 0, 0, 255});
        d.layer(inner).vmask.emplace();
        d.layer(inner).vmask->path = img::rectShape(20, 20, 60, 80);
        d.setActive(outer);
        const auto sel = img::Mask::rect(240, 160, {43, 45, 10, 10});
        d.setSelection(sel);
        s->commit(QStringLiteral("Dossiers masqués"));
        emit s->layersChanged();
        emit s->pixelsChanged(s->docRect());
        const auto seen = [&](int x) {
            const QImage view = canvasView(c);
            return view.pixelColor(c->fromDoc(QPointF(x, 68)).toPoint() * view.devicePixelRatio());
        };
        const auto pixel = [&](int x) { return s->render().pixelColor(x, 68); };
        const QColor white(Qt::white), red(Qt::red);
        QCOMPARE(pixel(35), white);
        QCOMPARE(pixel(66), red);
        QCOMPARE(pixel(90), white);
        const int first = s->history().index();
        QVERIFY(c->beginTransform());
        QCOMPARE(w.tools().transform.box, QRectF(20, 20, 80, 80));
        w.tools().transform.x += 80;
        c->update();
        QCOMPARE(seen(115), white);
        QCOMPARE(seen(146), red);
        QCOMPARE(seen(170), white);
        c->commitTransform();
        QCOMPARE(pixel(115), white);
        QCOMPARE(pixel(146), red);
        QCOMPARE(pixel(170), white);
        QCOMPARE(d.layer(outer).mask->value(115, 68), 0);
        QCOMPARE(d.layer(inner).vmask->path.controlBounds()->at(0), 100.);
        QCOMPARE(d.selection().bounds(), sel.bounds());
        QCOMPARE(s->history().index(), first + 1);
        s->undo();
        QCOMPARE(pixel(66), red);
        s->turnLayer(img::Turn::FlipHorizontal);
        QCOMPARE(pixel(55), red);
        QCOMPARE(pixel(75), white);
        QCOMPARE(pixel(30), white);
        QCOMPARE(d.layer(outer).mask->value(75, 68), 0);
        QCOMPARE(d.layer(inner).vmask->path.controlBounds()->at(0), 40.);
        QCOMPARE(d.selection().bounds(), sel.bounds());
        s->undo();
        // Une sélection limite la transformation au masque ciblé (PhotoCraft #22382) ; sans elle, lié, il emporte le groupe
        s->setEditingMask(true);
        QVERIFY(s->maskTransformTarget() && s->beginTransform());
        s->endTransformProjective(img::homographyOf({1, 0, 0, 1, 80, 0}), img::Resample::Nearest);
        QCOMPARE(pixel(66), red);
        QCOMPARE(d.selection().bounds(), (img::Rect{123, 45, 10, 10}));
        s->undo();
        s->deselect();
        for (bool warp : {false, true}) {
            s->setEditingMask(true);
            QVERIFY(s->beginTransform());
            if (warp) {
                img::Warp mesh;
                mesh.bounds = {20, 20, 100, 100};
                mesh.mesh = img::BezierMesh::identity(mesh.bounds, 1, 1);
                for (auto& p : mesh.mesh->points) p[0] += 80;
                s->endTransformWarp(mesh, img::Resample::Nearest);
            } else {
                s->endTransformProjective(img::homographyOf({1, 0, 0, 1, 80, 0}), img::Resample::Nearest);
            }
            QCOMPARE(pixel(115), white);
            QCOMPARE(pixel(146), red);
            QCOMPARE(pixel(170), white);
            s->undo();
            s->setEditingMask(false);
        }
        d.setSelection(sel);
        d.layer(outer).mask->linked = false;
        QVERIFY(c->beginTransform());
        w.tools().transform.x += 80;
        c->update();
        QCOMPARE(seen(115), red);
        QCOMPARE(seen(170), white);
        c->commitTransform();
        QCOMPARE(pixel(115), red);
        QCOMPARE(pixel(170), white);
        QCOMPARE(d.layer(outer).mask->value(35, 68), 0);
        s->undo();
        // Déplacer seulement l’enfant laisse les deux masques à leur place dès l’aperçu.
        s->setActiveLayer(child);
        s->deselect();
        QVERIFY(c->beginTransform());
        w.tools().transform.x += 20;
        c->update();
        QCOMPARE(seen(54), red);
        QCOMPARE(seen(90), white);
        c->commitTransform();
        QCOMPARE(pixel(54), red);
        QCOMPARE(pixel(90), white);
    }

    void transformMaskedShape()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(240, 160, true);
        auto* s = c->session();
        auto& d = s->doc();
        w.setTool(Tool::Move);
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false);
        c->zoomTo(1, c->rect().center());
        const int shape = s->newShapeLayer(img::rectShape(20, 20, 80, 80), {255, 0, 0, 255}, QStringLiteral("Rouge"));
        d.layer(shape).mask.emplace(255);
        d.layer(shape).mask->pixels.fillRect({20, 20, 30, 80}, {0, 0, 0, 255});
        d.setSelection(img::Mask::rect(240, 160, {43, 45, 10, 10}));
        s->commit(QStringLiteral("Masque de fusion"));
        emit s->layersChanged();
        emit s->pixelsChanged(s->docRect());
        const auto seen = [&](int x) {
            const QImage view = canvasView(c);
            return view.pixelColor(c->fromDoc(QPointF(x, 68)).toPoint() * view.devicePixelRatio());
        };
        QVERIFY(c->beginTransform());
        w.tools().transform.x += 80;
        c->update();
        QCOMPARE(seen(115), QColor(Qt::white));
        QCOMPARE(seen(146), QColor(Qt::red));
        c->commitTransform();
        QCOMPARE(d.layer(shape).mask->value(115, 68), 0);
        QCOMPARE(d.layer(shape).vmask->path.controlBounds()->at(0), 100.);
        QCOMPARE(d.selection().bounds(), (img::Rect{43, 45, 10, 10}));
        s->undo();
        QCOMPARE(d.layer(shape).mask->value(35, 68), 0);
        QCOMPARE(d.layer(shape).vmask->path.controlBounds()->at(0), 20.);
    }

    void layerGroupDisclosure()
    {
        img::Document doc(120, 80);
        doc.addLayer("Fond");
        doc.addGroup("Grand");
        doc.addLayer("Enfant");
        QCOMPARE(doc.groupSelected("Petit"), 2);
        doc.deselectLayers();
        doc.addGroup("Voisin");
        doc.deselectLayers();
        const int frame = doc.addGroup("Cadre");
        doc.layer(frame).frame = true;
        doc.layer(frame).expanded = false;
        doc.layer(frame).vmask.emplace();
        Session s(std::move(doc), QStringLiteral("Ouvrir"));
        s.markSaved(QStringLiteral("dossiers.imagine"));
        const auto& d = s.doc();
        LayersPanel panel;
        panel.setSession(&s);
        panel.resize(420, 520);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        const int steps = s.history().index();
        const auto arrow = [&] {
            auto* item = list->findItems(QStringLiteral("Grand"), Qt::MatchExactly).value(0);
            const QRect box = list->visualItemRect(item);
            return QPoint(40, box.center().y());
        };
        s.setLayerSelection({0, 1}, 1);
        QTRY_COMPARE(list->count(), 6);
        QApplication::processEvents();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, arrow());
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{0, 3}));
        QCOMPARE(d.activeOrNone(), 3);
        QVERIFY(!s.isModified());
        s.addLayer();
        s.undo();
        QCOMPARE(d.selectedLayers(), (std::vector<int>{0, 3}));
        QCOMPARE(d.activeOrNone(), 3);
        QVERIFY(!d.layer(3).expanded);
        s.markSaved(QStringLiteral("dossiers.imagine"));
        QApplication::processEvents();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, arrow());
        QTRY_COMPARE(list->count(), 6);
        QVERIFY(d.layer(2).expanded && d.layer(3).expanded && d.layer(4).expanded);
        QVERIFY(!d.layer(frame).expanded);
        QVERIFY(s.history().canRedo());
        s.setLayerSelection({0, 1}, 0);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, arrow());
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{0, 3}));
        QCOMPARE(d.activeOrNone(), 0);
        s.setGroupExpanded(3, true);
        QTRY_COMPARE(list->count(), 6);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, arrow());
        QTRY_VERIFY(!d.layer(2).expanded && !d.layer(3).expanded && !d.layer(4).expanded);
        QTRY_COMPARE(list->count(), 4);
        s.setLayerSelection({}, 0);
        const auto choose = [&](int row, const QString& first, const QString& second) {
            QStringList labels;
            QTimer::singleShot(0, &panel, [&] {
                auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                if (!menu) return;
                for (auto* a : menu->actions()) labels << a->text();
                menu->setActiveAction(menu->actions().value(row));
                QTest::keyClick(menu, Qt::Key_Return);
            });
            emit list->customContextMenuRequested(arrow());
            QCOMPARE(labels, (QStringList{first, second}));
            QApplication::processEvents();
        };
        const auto open = QStringLiteral("Ouvrir ce groupe"), close = QStringLiteral("Fermer ce groupe");
        const auto openOthers = QStringLiteral("Ouvrir les autres groupes"), closeOthers = QStringLiteral("Fermer tous les autres groupes");
        choose(1, open, openOthers);
        QCOMPARE(d.activeOrNone(), 3);
        QVERIFY(d.layer(2).expanded && !d.layer(3).expanded && d.layer(4).expanded);
        QVERIFY(!d.layer(frame).expanded);
        choose(0, open, closeOthers);
        QCOMPARE(list->count(), 6);
        choose(1, close, closeOthers);
        QVERIFY(!d.layer(2).expanded && d.layer(3).expanded && !d.layer(4).expanded);
        QCOMPARE(list->count(), 5);
        QCOMPARE(s.history().index(), steps);
        QVERIFY(!s.isModified());
        panel.collapseAllGroups();
        QCOMPARE(s.history().index(), steps + 1);
        QCOMPARE(s.history().label(steps + 1), std::string("Réduire tous les groupes"));
        QTRY_COMPARE(list->count(), 4);
        panel.collapseAllGroups();
        QCOMPARE(s.history().index(), steps + 1);
        s.undo();
        QVERIFY(!d.layer(2).expanded && d.layer(3).expanded && !d.layer(4).expanded);
        QTRY_COMPARE(list->count(), 5);
        s.redo();
        QTRY_COMPARE(list->count(), 4);
    }

    void loadCompositeSelection()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(72, 48, true)->session();
        auto& d = s->doc();
        auto* load = w.command(QStringLiteral("select.loadSelection"));
        QTRY_VERIFY(!load->isEnabled()); // arrière-plan seul, sans couche enregistrée
        s->addLayer();
        d.layer(1).pixels.fillRect({0, 0, 36, 48}, {255, 0, 0, 255});
        d.layer(1).pixels.fillRect({36, 0, 36, 48}, {0, 255, 0, 255});
        s->commit(QStringLiteral("Rouge et vert"));
        s->deselectLayers();
        QTRY_VERIFY(load->isEnabled());
        const auto choose = [&](const QString& name, bool invert, int op) {
            QStringList labels;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("loadChannel"));
                QVERIFY(channel);
                for (int i = 0; i < channel->count(); ++i) labels << channel->itemText(i);
                QVERIFY(labels.contains(name));
                channel->setCurrentText(name);
                dlg->findChild<QCheckBox*>(QStringLiteral("invert"))->setChecked(invert);
                auto* group = dlg->findChild<QButtonGroup*>();
                QVERIFY(group && group->button(op) && group->button(op)->isEnabled());
                group->button(op)->click();
                dlg->accept();
            });
            load->trigger();
            QCOMPARE(labels, (QStringList{QStringLiteral("RVB"), QStringLiteral("Rouge"), QStringLiteral("Vert"), QStringLiteral("Bleu")}));
            QVERIFY(!d.hasActive());
        };
        const int steps = s->history().index();
        choose(QStringLiteral("RVB"), false, 0);
        QCOMPARE(d.selection().at(8, 8), 77);
        QCOMPARE(d.selection().at(58, 8), 150);
        choose(QStringLiteral("Rouge"), false, 0);
        QCOMPARE(d.selection().at(8, 8), 255);
        QCOMPARE(d.selection().at(58, 8), 0);
        choose(QStringLiteral("Rouge"), true, 1);
        QCOMPARE(d.selection().at(8, 8), 255);
        QCOMPARE(d.selection().at(58, 8), 255);
        choose(QStringLiteral("Vert"), false, 2);
        QCOMPARE(d.selection().at(8, 8), 255);
        QCOMPARE(d.selection().at(58, 8), 0);
        QCOMPARE(s->history().index(), steps + 4);
        s->undo();
        QVERIFY(!d.hasActive());
        QCOMPARE(d.selection().at(58, 8), 255);
        s->redo();
        QCOMPARE(d.selection().at(58, 8), 0);
        choose(QStringLiteral("Bleu"), true, 0);
        QCOMPARE(d.selection().at(8, 8), 255);
        QCOMPARE(d.selection().at(58, 8), 255);
    }

    void loadCompositeByMode()
    {
        MainWindow w;
        auto* s = w.newDocument(60, 40, false)->session();
        const auto check = [&](img::ColorMode mode, const QStringList& expected) {
            img::Document d(60, 40);
            d.color.format = {mode, img::SampleType::U16};
            d.addLayer("Dessin");
            d.layer(0).pixels.fillRect(d.bounds(), {54, 94, 139, 255});
            d.deselectLayers();
            s->replaceColors(std::move(d), QStringLiteral("Mode"));
            auto* action = w.command(QStringLiteral("select.loadSelection"));
            QTRY_VERIFY(action->isEnabled());
            QStringList labels;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("loadChannel"));
                for (int i = 0; i < channel->count(); ++i) labels << channel->itemText(i);
                channel->setCurrentIndex(channel->count() - 1);
                dlg->accept();
            });
            action->trigger();
            QCOMPARE(labels, expected);
            const auto v = s->doc().selection().at(25, 16);
            s->deselect();
            QVERIFY(s->selectionFromColorChannel(int(expected.size()) - 2, img::Mask::Op::Replace));
            QCOMPARE(v, s->doc().selection().at(25, 16));
            QVERIFY(!s->doc().hasActive());
        };
        check(img::ColorMode::Cmyk, {QStringLiteral("CMJN"), QStringLiteral("Cyan"), QStringLiteral("Magenta"), QStringLiteral("Jaune"), QStringLiteral("Noir")});
        check(img::ColorMode::Lab, {QStringLiteral("Lab"), QStringLiteral("Clarté"), QStringLiteral("a"), QStringLiteral("b")});
        check(img::ColorMode::Grayscale, {QStringLiteral("Gris")});
    }

    void savedLayerSelection()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 80, true);
        auto* s = canvas->session();
        s->addLayer();
        s->addLayer();
        s->addLayer();
        s->setLayerSelection({1, 3}, 1);
        const auto path = dir.filePath(QStringLiteral("calques.imagine"));
        QVERIFY(w.writeFile(canvas, path));
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(path));
        auto* loaded = w.currentSession();
        QVERIFY(loaded != s);
        auto& d = loaded->doc();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 4);
        QTRY_COMPARE(list->currentRow(), 2);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{1, 3}));
        QCOMPARE(d.activeOrNone(), 1);
        QVERIFY(loaded->duplicateLayer());
        QCOMPARE(d.layerCount(), 6);
        loaded->undo();
        QCOMPARE(d.layerCount(), 4);
        loaded->deselectLayers();
        const auto empty = dir.filePath(QStringLiteral("aucun.imagine"));
        QVERIFY(w.writeFile(w.currentCanvas(), empty));
        QVERIFY(w.openFile(empty));
        QTRY_COMPARE(list->currentRow(), -1);
        QVERIFY(w.currentSession()->doc().selectedLayers().empty());
        QVERIFY(!w.currentSession()->doc().hasActive());
    }

    void layerPanelOptions()
    {
        QSettings settings;
        settings.beginGroup(QStringLiteral("layers"));
        const auto initial = settings.allKeys();
        QMap<QString, QVariant> before;
        for (const QString& name : initial) before.insert(name, settings.value(name));
        const auto restore = qScopeGuard([&] {
            settings.remove(QString());
            for (const auto& name : initial) settings.setValue(name, before[name]);
        });
        settings.remove(QString());
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(120, 120, true)->session();
        auto& d = s->doc();
        const int base = d.addLayer("Source");
        d.layer(base).mask.emplace(255);
        d.layer(base).vmask.emplace();
        s->commit(QStringLiteral("Masques"));
        emit s->layersChanged();
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 2);
        auto* dock = w.findChild<ads::CDockWidget*>(QStringLiteral("layers"));
        QVERIFY(dock);
        auto* menu = dock->dockAreaWidget()->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"))->menu();
        emit menu->aboutToShow();
        QAction* action = nullptr;
        for (auto* a : menu->actions())
            if (a->text() == QStringLiteral("Options de panneau…")) action = a;
        QVERIFY(action && action->isEnabled());
        using Size = LayersPanel::ThumbnailSize;
        const int steps = s->history().index();
        for (bool accept : {false, true}) {
            QTimer::singleShot(0, &w, [accept] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* small = dlg->findChild<QRadioButton*>(QStringLiteral("thumbnailSize1"));
                auto* medium = dlg->findChild<QRadioButton*>(QStringLiteral("thumbnailSize2"));
                auto* clip = dlg->findChild<QRadioButton*>(QStringLiteral("clipThumbnails"));
                QVERIFY(small && small->isChecked() && medium && clip && !clip->isChecked());
                QCOMPARE(medium->iconSize(), QSize(54, 54));
                if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                    dlg->grab().save(shots + QStringLiteral("/options-calques.png"));
                medium->click();
                clip->click();
                const auto boxes = dlg->findChildren<QCheckBox*>();
                QCOMPARE(boxes.size(), 5);
                for (auto* box : boxes) {
                    QCOMPARE(box->isChecked(), box->objectName() != QStringLiteral("showMaskBadges"));
                    box->click();
                }
                if (accept) dlg->accept();
                else QTest::keyClick(dlg, Qt::Key_Escape);
            });
            action->trigger();
            QCOMPARE(panel->thumbnailSize(), accept ? Size::Medium : Size::Small);
            QCOMPARE(panel->clipThumbnails(), accept);
            QCOMPARE(Session::copySuffix().empty(), accept);
            QCOMPARE(s->history().index(), steps);
        }
        LayersPanel reopened;
        QCOMPARE(reopened.thumbnailSize(), Size::Medium);
        QVERIFY(reopened.clipThumbnails());
        const auto row = [&](int i) { return list->visualItemRect(list->item(i)); };
        QVERIFY(!panel->previewDrop(0, row(1).bottomLeft() + QPoint(100, -2), false).isEmpty());
        QVERIFY(!s->layerDropPreview());
        // La même taille sans les insignes. Seuls les deux masques doivent changer d’aspect.
        const auto picture = [&] { return list->viewport()->grab(row(0)).toImage(); };
        const auto badges = picture();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QCheckBox*>(QStringLiteral("showMaskBadges"))->click();
            dlg->findChild<QCheckBox*>(QStringLiteral("previewReorder"))->click();
            dlg->accept();
        });
        panel->editOptions();
        const auto plain = picture();
        const auto part = [](const QImage& image, int x) {
            const auto scale = image.devicePixelRatio();
            return image.copy(qRound(x * scale), 0, qRound(54 * scale), image.height());
        };
        QCOMPARE(part(plain, 36), part(badges, 36));
        QVERIFY(part(plain, 103) != part(badges, 103));
        QVERIFY(part(plain, 171) != part(badges, 171));
        const QPoint pos = row(0).topLeft() + QPoint(100, 2);
        panel->previewDrop(0, pos, true);
        QVERIFY(s->layerDropPreview());
        QCOMPARE(s->layerDropPreview()->activeLayer()->name, std::string("Source"));
        QVERIFY(panel->dropLayers(0, pos, true));
        QCOMPARE(d.activeLayer()->name, std::string("Source"));
        s->undo();
        const int group = d.addGroup("Dossier");
        QVERIFY(s->duplicateLayer());
        QCOMPARE(d.activeLayer()->name, d.layer(group).name);
        const int fill = s->newFillLayer(img::FillContent{}, QStringLiteral("Couleur"), QStringLiteral("Couleur"));
        QVERIFY(fill >= 0 && !d.layer(fill).mask);
        s->combineSelection(img::Mask::rect(120, 120, {0, 0, 32, 32}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        const int masked = s->newFillLayer(img::FillContent{}, QStringLiteral("Couleur"), QStringLiteral("Couleur"));
        QVERIFY(d.layer(masked).mask && !d.hasSelection());
        QCOMPARE(d.layer(masked).mask->value(10, 10), 255);
        QCOMPARE(d.layer(masked).mask->value(52, 52), 0);
        const int adj = s->newAdjustmentLayer(img::Adjustment{}, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
        QVERIFY(d.layer(adj).mask);
        s->addLayer();
        const int empty = d.active();
        img::FillContent gradient;
        gradient.kind = img::FillContent::Kind::Gradient;
        QCOMPARE(s->liveGradientLayer(gradient, QStringLiteral("Dégradé")), empty);
        QVERIFY(!d.layer(empty).mask);
    }

    // Dupliquer le calque : les calques écrêtés au-dessus de la copie ne s'écrêtent plus à elle (PhotoCraft #32898)
    void duplicateReleasesClipped()
    {
        // Un nom par calque, de bas en haut ; * : écrêté
        const auto stack = [](const char* names) {
            img::Document doc(20, 20);
            for (const QString& n : QString::fromLatin1(names).split(QLatin1Char(' '))) {
                const int k = doc.addLayer(QString(n).remove(QLatin1Char('*')).toStdString());
                doc.layer(k).clipped = n.endsWith(QLatin1Char('*'));
            }
            return doc;
        };
        const auto shown = [](const img::Document& d) {
            QStringList out;
            for (int i = 0; i < d.layerCount(); ++i) out << QString::fromStdString(d.layer(i).name) + (d.layer(i).clipped ? QStringLiteral("*") : QString());
            return out.join(QLatin1Char(' '));
        };
        const auto duplicated = [&](const std::vector<int>& chosen) {
            Session s(stack("B C1* C2*"), QStringLiteral("Écrêtage"));
            s.setLayerSelection(chosen, chosen.back());
            const int before = s.history().index();
            if (!s.duplicateLayer() || s.history().index() != before + 1) return QStringLiteral("refusé");
            const QString out = shown(s.doc());
            s.undo();
            return shown(s.doc()) == QStringLiteral("B C1* C2*") ? out : QStringLiteral("annulé en ") + shown(s.doc());
        };
        QCOMPARE(duplicated({0}), QStringLiteral("B B copie C1 C2"));
        QCOMPARE(duplicated({1}), QStringLiteral("B C1* C1 copie* C2"));
        QCOMPARE(duplicated({2}), QStringLiteral("B C1* C2* C2 copie*"));
        QCOMPARE(duplicated({0, 1}), QStringLiteral("B C1* B copie C1 copie* C2"));
        QCOMPARE(duplicated({0, 1, 2}), QStringLiteral("B C1* C2* B copie C1 copie* C2 copie*"));
        // Vers un autre document : la boîte Dupliquer le calque libère de même, un glisser non
        const img::Document from = stack("T U*");
        for (const bool dialog : {true, false}) {
            Session to(stack("B C1* C2*"), QStringLiteral("Cible"));
            to.setLayerSelection({0}, 0);
            img::Document source = from;
            for (int i = 0; i < 2; ++i) source.setLayerSelected(i, true);
            QVERIFY(to.receiveLayers(source, QString(), dialog ? std::optional<uint64_t>(0) : std::nullopt));
            QCOMPARE(shown(to.doc()), dialog ? QStringLiteral("B T U* C1 C2") : QStringLiteral("B T U* C1* C2*"));
        }
    }

    void expandNewEffects()
    {
        const auto name = QStringLiteral("layers/expandNewEffects");
        const auto restore = qScopeGuard([&] { QSettings().remove(name); });
        img::Document doc(64, 64);
        doc.addLayer("A");
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        LayersPanel panel;
        panel.setSession(&s);
        panel.resize(420, 480);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        QSettings().setValue(name, false);
        img::LayerStyle style;
        style.items.emplace_back();
        QVERIFY(s.setLayerStyle(0, style, QStringLiteral("Ombre portée")));
        QApplication::processEvents();
        QCOMPARE(list->count(), 1);
        const auto expand = [&] {
            const auto box = list->visualItemRect(list->item(0));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(box.right() - 34, box.center().y()));
        };
        expand();
        QTRY_COMPARE(list->count(), 3);
        style.items.emplace_back().kind = img::FxKind::Stroke;
        QVERIFY(s.setLayerStyle(0, style, QStringLiteral("Contour")));
        QTRY_COMPARE(list->count(), 4); // le choix manuel reste prioritaire pour les effets suivants
        expand();
        QTRY_COMPARE(list->count(), 1);
        QVERIFY(s.setLayerStyle(0, std::nullopt, QStringLiteral("Effacer")));
        QSettings().setValue(name, true);
        QVERIFY(s.setLayerStyle(0, style, QStringLiteral("Style")));
        QTRY_COMPARE(list->count(), 4);
    }

    void layerThumbnailOptions()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(800, 500, true)->session();
        auto& d = s->doc();
        const int base = d.addLayer("Base");
        d.layer(base).pixels.fillRect({300, 100, 200, 300}, {0, 255, 0, 255});
        const int top = d.addLayer("Carré");
        d.layer(top).pixels.fillRect({50, 50, 200, 200}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peinture"));
        emit s->layersChanged();
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        using Size = LayersPanel::ThumbnailSize;
        using Part = LayersPanel::MenuPart;
        const auto initial = panel->thumbnailSize();
        const bool clip = panel->clipThumbnails();
        const auto restore = qScopeGuard([&] { panel->setThumbnails(initial, clip); });
        QCOMPARE(initial, Size::Small);
        QVERIFY(!clip);
        const auto number = s->history().count();
        const auto choose = [&](QString label, Part part = Part::Empty) {
            w.contextChoice_ = label;
            emit panel->contextMenuRequested(part == Part::Empty ? -1 : top, part, {});
            QVERIFY(w.contextChoice_.isNull());
            const auto items = w.layerContextItems(-1, int(Part::Empty));
            const auto found = std::find_if(items.begin(), items.end(), [&](const auto& entry) { return entry.label == label; });
            QVERIFY(found != items.end() && found->enabled && found->checked == 1);
        };
        const auto pix = [&](int row = 0) { return list->item(row)->data(Qt::DecorationRole).value<QPixmap>(); };
        const auto rect = [&](int row = 0) { return list->visualItemRect(list->item(row)); };
        for (const auto& [size, label, side, high] : {
                 std::tuple{Size::Small, QStringLiteral("Petites vignettes"), 30, 19},
                 std::tuple{Size::Medium, QStringLiteral("Vignettes moyennes"), 54, 34},
                 std::tuple{Size::Large, QStringLiteral("Grandes vignettes"), 78, 49}}) {
            choose(label, Part::Thumbnail);
            QCOMPARE(panel->thumbnailSize(), size);
            QCOMPARE(pix().size(), QSize(side, high));
            QCOMPARE(rect().height(), high + 11);
            choose(QStringLiteral("Découper les vignettes aux limites du calque"));
            QCOMPARE(pix().size(), QSize(side, side));
            QCOMPARE(pix().toImage().pixelColor(1, 1), QColor(Qt::red));
            QCOMPARE(pix(1).size(), QSize(qRound(side * 2.0 / 3), side));
            QCOMPARE(rect(1).height(), side + 11);
            QCOMPARE(rect().height(), side + 11);
            LayersPanel another;
            QCOMPARE(another.thumbnailSize(), size);
            QVERIFY(another.clipThumbnails());
            choose(QStringLiteral("Découper les vignettes aux limites du document"), Part::Thumbnail);
            QCOMPARE(pix().size(), QSize(side, high));
        }
        choose(QStringLiteral("Pas de vignettes"));
        QCOMPARE(panel->thumbnailSize(), Size::None);
        QCOMPARE(rect().height(), 26);
        QCOMPARE(pix().size(), QSize(16, 16)); // symbole du pinceau
        QCOMPARE(s->history().count(), number);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        // Le masque reste ciblable même sans aperçu. En grande taille, le clic suit la vignette déplacée.
        for (const auto& [size, maskX] : {std::pair{Size::None, 74}, std::pair{Size::Large, 168}}) {
            panel->setThumbnails(size, false);
            const auto click = [&](int x) { QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(x, rect().center().y())); };
            QCOMPARE(d.activeOrNone(), top);
            QTRY_VERIFY(!list->item(0)->data(Qt::UserRole + 2).value<QPixmap>().isNull());
            click(45);
            QTRY_VERIFY(!s->editingMask());
            click(maskX);
            QTRY_VERIFY(s->editingMask());
        }
    }

    void gradientFillAlignment()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(100, 80, false);
        auto* s = canvas->session();
        s->doc().setSelection(img::Mask::rect(100, 80, {30, 30, 40, 20}));
        img::FillContent f;
        img::setFillGradient(f, w.tools().gradient.preset, {0, 0, 0}, {1, 1, 1});
        f.style = img::GradientType::Radial;
        f.offsetX = .125f;
        const int layer = s->newFillLayer(f, QStringLiteral("Dégradé"), QStringLiteral("Dégradé"));
        const auto current = [&] { return s->doc().layer(layer).fill; };
        const int before = s->history().index();
        canvas->zoomTo(2, canvas->rect().center());
        canvas->setViewAngle(90);
        canvas->setViewFlipped(true);
        const auto global = [&](QPointF p) { return canvas->mapToGlobal(canvas->viewRotation().map(canvas->fromDoc(p)).toPoint()); };
        const auto edit = [&](bool confirm) {
            bool opened = false;
            QTimer::singleShot(40, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* reset = dlg->findChild<QPushButton*>("resetGradientAlignment");
                auto* align = dlg->findChild<QCheckBox*>("alignGradient");
                QVERIFY(reset && reset->isEnabled() && align && align->isChecked());
                const auto drag = [&] { imagepick::dragAt(dlg, global({50, 40}), global({60, 35})); };
                drag();
                QCOMPARE(current()->offsetX, .375f);
                QCOMPARE(current()->offsetY, -.25f);
                reset->click();
                QVERIFY(!reset->isEnabled());
                QCOMPARE(current()->offsetX, 0.f);
                QCOMPARE(current()->offsetY, 0.f);
                align->click(); // tout le document au lieu du cadre du masque
                drag();
                QVERIFY(reset->isEnabled());
                QCOMPARE(current()->offsetX, .1f);
                QCOMPARE(current()->offsetY, -.0625f);
                QCOMPARE(s->history().index(), before);
                opened = true;
                if (confirm) dlg->accept();
            });
            QCOMPARE(runGradientFill(&w, s, layer, QStringLiteral("Déplacer le dégradé")), confirm);
            QVERIFY(opened);
        };
        edit(false);
        QCOMPARE(s->history().index(), before);
        QVERIFY(current()->align && current()->offsetX == .125f && current()->offsetY == 0.f);
        edit(true);
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(!current()->align && current()->offsetX == .1f && current()->offsetY == -.0625f);
        s->undo();
        QVERIFY(current()->align && current()->offsetX == .125f && current()->offsetY == 0.f);
        s->redo();
        QVERIFY(!current()->align && current()->offsetX == .1f && current()->offsetY == -.0625f);
    }

    void fillLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto shown = [&](int x, int y) {
            std::vector<uint8_t> px(4);
            d.composite({x, y, 1, 1}, px.data(), 4);
            return img::Rgba8{px[0], px[1], px[2], px[3]};
        };
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        const int states = s->history().count();

        // Couleur unie annulée : pas de calque, pas d'état
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            whenDialog(QStringLiteral("Sélecteur de couleurs (couleur unie)"), [&](QDialog* box) { box->reject(); });
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newFillLayer.solidColor"))->trigger();
        QCOMPARE(d.layerCount(), 1);
        QCOMPARE(s->history().count(), states);

        // Couleur unie validée : le calque suit la couleur
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            whenDialog(QStringLiteral("Sélecteur de couleurs (couleur unie)"), [&](QDialog* box) {
                static_cast<ColorPickerDialog*>(box)->setColor(QColor(0, 0, 255));
                box->accept();
            });
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newFillLayer.solidColor"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Couleur unie 1"));
        QCOMPARE(shown(5, 5), (img::Rgba8{0, 0, 255, 255}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Nouveau calque Couleur unie"));
        QCOMPARE(s->history().count(), states + 1);

        QVERIFY(s->editingMask() && d.layer(1).mask && d.layer(1).mask->outside() == 255);
        QCOMPARE(w.tools().foreground, QColor(Qt::white)); // la cible est le masque du calque
        w.tools().foreground = Qt::black;

        // Dégradé par le bouton du panneau (pas de boîte « Nouveau calque ») : radial, du premier plan (noir) à la
        // transparence (PhotoCraft ef3ee0b022) ; le centre est noir, le coin montre le calque bleu
        QToolButton* button = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Créer un calque de remplissage ou de réglage")) button = b;
        QAction* gradient = nullptr;
        for (QAction* a : button->menu()->actions())
            if (a->text() == QStringLiteral("Dégradé…")) gradient = a;
        QVERIFY(gradient);
        whenDialog(QStringLiteral("Remplissage en dégradé"), [&](QDialog* box) {
            box->findChild<QComboBox*>(QStringLiteral("style"))->setCurrentIndex(1);
            // Méthode : Perceptive, puis retour à Classique
            auto* method = box->findChild<QComboBox*>(QStringLiteral("gradientMethod"));
            QVERIFY(method && method->isEnabled());
            method->setCurrentIndex(0);
            QCOMPARE(d.layer(2).fill->method, img::GradientMethod::Perceptual);
            method->setCurrentIndex(2);
            box->accept();
        });
        gradient->trigger();
        QCOMPARE(d.layerCount(), 3);
        QVERIFY(d.layer(2).fill && d.layer(2).fill->style == img::GradientType::Radial);
        QCOMPARE(d.layer(2).fill->method, img::GradientMethod::Classic);
        QVERIFY(shown(20, 15).b < 20 && shown(0, 0).b > 200);
        QVERIFY(!w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        // Le masque du nouveau calque est la cible des outils (PhotoCraft #3369) ; un clic sur le nom le reprend
        QVERIFY(d.layer(2).mask && s->editingMask());
        s->setEditingMask(false);
        QVERIFY(!s->editingMask());
        w.findChild<LayersPanel*>()->fillNameClicked(2);
        QVERIFY(s->editingMask());
        // Calque › Pixellisation › Calque : des pixels, même image ; annulé ensuite
        QVERIFY(w.command(QStringLiteral("layer.rasterize.layer"))->isEnabled());
        w.command(QStringLiteral("layer.rasterize.layer"))->trigger();
        QVERIFY(d.layer(2).hasPixels() && shown(20, 15).b < 20);
        QVERIFY(!w.command(QStringLiteral("layer.rasterize.layer"))->isEnabled());
        s->undo();
        // Fusion vers le bas
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).hasPixels()); // les deux remplissages deviennent des pixels
        QVERIFY(shown(20, 15).b < 20 && shown(0, 0).b > 200);
        // Motif : la boîte « Remplissage de motif » prend le motif choisi (Grille), à 200 % ; enregistré et relu
        // La boîte part du premier motif de la bibliothèque, quel que soit celui des outils (PhotoCraft #25813)
        w.tools().pattern = img::builtinPatterns()[0].items[3];
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            whenDialog(QStringLiteral("Remplissage de motif"), [&](QDialog* box) {
                QCOMPARE(d.layer(2).fill->patternName, PatternLibrary::instance().groups().front().items.front().name);
                emit box->findChild<PatternPicker*>(QStringLiteral("patternPicker"))->chosen(img::builtinPatterns()[0].items[3]);
                box->findChild<QSpinBox*>(QStringLiteral("scale"))->setValue(200);
                // Angle et « Lier au calque » : le calque suit en direct
                auto* angle = box->findChild<QDoubleSpinBox*>(QStringLiteral("angle"));
                auto* link = box->findChild<QCheckBox*>(QStringLiteral("link"));
                QVERIFY(angle->isEnabled() && link->isEnabled() && link->isChecked());
                angle->setValue(30);
                link->setChecked(false);
                QVERIFY(d.layer(2).fill->patternAngle == 30 && !d.layer(2).fill->align);
                angle->setValue(0);
                // Non lié : un glisser sur l'image ne bouge pas le motif ; lié, il le déplace du trajet (PhotoCraft #12834)
                const auto global = [&](QPointF doc) { return canvas->mapToGlobal(canvas->fromDoc(doc).toPoint()); };
                const float x0 = d.layer(2).fill->patternX, y0 = d.layer(2).fill->patternY;
                imagepick::dragAt(box, global({10, 10}), global({15, 13}));
                QVERIFY(d.layer(2).fill->patternX == x0 && d.layer(2).fill->patternY == y0);
                link->setChecked(true);
                const float x1 = d.layer(2).fill->patternX, y1 = d.layer(2).fill->patternY;
                imagepick::dragAt(box, global({10, 10}), global({15, 13}));
                QVERIFY2(std::abs(d.layer(2).fill->patternX - x1 - 5) < 0.6f && std::abs(d.layer(2).fill->patternY - y1 - 3) < 0.6f,
                         qPrintable(QStringLiteral("%1 %2").arg(d.layer(2).fill->patternX - x1).arg(d.layer(2).fill->patternY - y1)));
                imagepick::dragAt(box, global({15, 13}), global({10, 10}));
                QVERIFY(std::abs(d.layer(2).fill->patternX - x1) < 0.6f && std::abs(d.layer(2).fill->patternY - y1) < 0.6f);
                box->accept();
            });
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newFillLayer.pattern"))->trigger();
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(QString::fromStdString(d.layer(2).name), QStringLiteral("Motif 1"));
        QVERIFY(d.layer(2).fill && d.layer(2).fill->kind == img::FillContent::Kind::Pattern);
        // Grille 16 px à 200 % : lignes de 2 px tous les 32 px, blanc ailleurs ; lecture bilinéaire (PhotoCraft) : trois
        // quarts de gris 140, un quart de blanc
        QCOMPARE(int(shown(1, 10).r), 169);
        QCOMPARE(int(shown(10, 10).r), 255);
        QCOMPARE(int(shown(33, 10).r), 169);
        const std::vector<uint8_t> bytes = img::encodeFill(*d.layer(2).fill);
        const auto back = img::decodeFill(bytes.data(), bytes.size());
        QVERIFY(back && back->kind == img::FillContent::Kind::Pattern && back->patternWidth == 16 && back->patternPixels == d.layer(2).fill->patternPixels);
    }

    // Masque d'écrêtage : Ctrl+Alt+G sur le calque actif, libellé qui change, Alt + clic dans le panneau
    // Menu Filtre : filtres sans réglage (un état d'historique, sélection respectée), boîtes avec aperçu
    // (Annuler rend les pixels), Dernier filtre
    void retouchStrength()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 100, true);
        auto& tools = w.tools();
        const auto field = [&]() -> QSpinBox* {
            for (auto* s : w.findChildren<QSpinBox*>("retouchStrength"))
                if (s->isVisible()) return s;
            return nullptr;
        };
        w.setTool(Tool::Blur);
        QVERIFY(field());
        QCOMPARE(field()->minimum(), 1);
        QCOMPARE(field()->maximum(), 100);
        field()->setValue(73);
        tools.retouchSettings(Tool::Blur).brush.size = 43;
        w.setTool(Tool::Sharpen);
        QVERIFY(field());
        QCOMPARE(field()->value(), 50); // chacun la sienne (PhotoCraft #33405)
        QVERIFY(tools.retouchSettings(Tool::Sharpen).brush.size != 43);
        field()->setValue(62);
        const auto options = captureToolOptions(tools, Tool::Sharpen);
        field()->setValue(31);
        w.setTool(Tool::Smudge);
        QVERIFY(field());
        QCOMPARE(field()->value(), 50);
        field()->setValue(81);
        w.setTool(Tool::Blur);
        QCOMPARE(field()->value(), 73);
        const auto all = [](ToolState& t) { return std::array{t.retouchSettings(Tool::Blur).retouch.strength, t.retouchSettings(Tool::Sharpen).retouch.strength, t.retouchSettings(Tool::Smudge).retouch.strength}; };
        QCOMPARE(all(tools), (std::array{.73f, .31f, .81f}));
        resetTool(tools, Tool::Smudge);
        applyToolOptions(tools, Tool::Sharpen, options);
        QCOMPARE(all(tools), (std::array{.73f, .62f, .5f}));
        QCOMPARE(tools.retouchSettings(Tool::Blur).brush.size, 43.f);
        QTemporaryDir directory;
        QSettings prefs(directory.filePath(QStringLiteral("tools.ini")), QSettings::IniFormat);
        saveToolSettings(prefs, tools);
        ToolState back;
        loadToolSettings(prefs, back);
        QCOMPARE(all(back), (std::array{.73f, .62f, .5f}));
        // L'Intensité commune d'une version antérieure : chacun la reprend, puis elle s'en va
        prefs.setValue(QStringLiteral("tools/retouchStrength"), .12);
        loadToolSettings(prefs, back);
        QCOMPARE(all(back), (std::array{.12f, .12f, .12f}));
        saveToolSettings(prefs, back);
        QVERIFY(!prefs.contains(QStringLiteral("tools/retouchStrength")));
    }

    // Les encres et les valeurs Lab choisies reviennent à la session suivante, chacune à sa couleur
    void pickedInksComeBack()
    {
        using Pair = ToolState::ColorPair;
        QTemporaryDir directory;
        QSettings prefs(directory.filePath(QStringLiteral("tools.ini")), QSettings::IniFormat);
        ToolState t;
        t.foreground = QColor::fromRgbF(0.2003f, 0.4001f, 0.6004f); // plus fin que ce que garde son nom
        t.background = QColor(90, 80, 70);
        t.picks[0] = ToolState::PickedValues{t.foreground, img::ColorMode::Cmyk, {0.8f, 0.3f, 0.1f, 0.2f}};
        t.picks[1] = ToolState::PickedValues{QColor(1, 2, 3), img::ColorMode::Lab, {0.5f, 0.5f, 0.5f}}; // la couleur a changé depuis
        t.setPairColors(Pair::Mask, {QColor(10, 10, 10), QColor(200, 200, 200)});
        t.pairPicks(Pair::Mask)[1] = ToolState::PickedValues{QColor(200, 200, 200), img::ColorMode::Lab, {0.75f, 0.5f, 0.25f}};
        saveToolSettings(prefs, t);
        ToolState back;
        loadToolSettings(prefs, back);
        const auto inks = back.pickedValues(false, img::ColorMode::Cmyk);
        QVERIFY(inks);
        QCOMPARE(*inks, (std::array<float, 4>{0.8f, 0.3f, 0.1f, 0.2f}));
        QVERIFY(!back.pickedValues(false, img::ColorMode::Lab) && !back.picks[1]);
        QVERIFY(back.showColorPair(Pair::Mask));
        QVERIFY(!back.pickedValues(false, img::ColorMode::Lab));
        QCOMPARE(back.pickedValues(true, img::ColorMode::Lab).value_or(std::array<float, 4>{}), (std::array<float, 4>{0.75f, 0.5f, 0.25f, 0}));
        // Une valeur abîmée ne compte pas ; une couleur sans valeurs efface celles d'avant
        prefs.setValue(QStringLiteral("tools/foregroundPick"), QVariantList{QStringLiteral("cmyk"), 0.1, 7.0, 0.1, 0.1});
        loadToolSettings(prefs, back);
        QVERIFY(!back.pairPicks(Pair::Pixels)[0]);
        t.picks = {};
        saveToolSettings(prefs, t);
        QVERIFY(!prefs.contains(QStringLiteral("tools/foregroundPick")));
    }

    void brushNewLayer()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.setTool(Tool::Brush);
        w.tools().brush = img::BrushSettings{};
        w.tools().brush.size = 10;
        w.tools().foreground = Qt::red;
        for (const bool smart : {false, true}) {
            auto* canvas = w.newDocument(120, 80, false);
            auto* s = canvas->session();
            auto& doc = s->doc();
            if (smart) {
                img::Document source(120, 80);
                source.addLayer("Source");
                source.layer(0).pixels.fillRect(source.bounds(), {0, 0, 255, 255});
                doc.layer(0) = img::smartLayerFromDocument(source, "Objet", "source.imagine");
            } else {
                img::TextContent text;
                text.text = "Titre";
                doc.layer(0).text = std::make_shared<const img::TextContent>(text);
            }
            doc.addLayer("Dessus");
            doc.setActive(0);
            s->commit(QStringLiteral("Préparation"));
            QTRY_VERIFY(canvas->width() > 100);
            const auto click = [&](int x) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({double(x), 30.}).toPoint()); };
            const int before = s->history().index();
            const auto uid = doc.layer(0).uid;
            w.tools().createNewLayerWhenBrushing = false;
            bool asked = false;
            QTimer::singleShot(0, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    asked = box->text().contains(QStringLiteral("ixelliser"));
                    box->reject();
                }
            });
            click(30);
            QVERIFY(asked);
            QCOMPARE(s->history().index(), before);
            w.tools().createNewLayerWhenBrushing = true;
            click(30);
            QCOMPARE(doc.layerCount(), 3);
            QCOMPARE(doc.active(), 1);
            QCOMPARE(doc.layer(0).uid, uid);
            QVERIFY(smart ? bool(doc.layer(0).smart) : bool(doc.layer(0).text));
            QVERIFY(doc.layer(1).pixels.pixel(30, 30).r > 0);
            QCOMPARE(s->history().index(), before + 1);
            click(80);
            QCOMPARE(s->history().index(), before + 2);
            s->undo();
            QCOMPARE(doc.layerCount(), 3);
            QCOMPARE(doc.layer(1).pixels.pixel(80, 30).a, uint8_t(0));
            s->undo();
            QCOMPARE(doc.layerCount(), 2);
            QCOMPARE(doc.active(), 0);
            QCOMPARE(doc.layer(0).uid, uid);
            s->redo();
            QCOMPARE(doc.layerCount(), 3);
            QVERIFY(doc.layer(1).pixels.pixel(30, 30).r > 0);
        }
    }

    void retouchTools()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Arrière-plan : moitié gauche noire, moitié droite grise
        s->addLayer();
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {0, 0, 0, 255});
        d.layer(1).pixels.fillRect({100, 0, 100, 100}, {128, 128, 128, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](Qt::KeyboardModifiers mods, QPointF from, QPointF to) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(from.x(), from.y()));
            QTest::mouseMove(canvas, at((from.x() + to.x()) / 2, (from.y() + to.y()) / 2));
            QTest::mouseMove(canvas, at(to.x(), to.y()));
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(to.x(), to.y()));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const struct {
            Tool tool;
            const char* name;
        } tools[] = {{Tool::Blur, "Flou"}, {Tool::Sharpen, "Netteté"}, {Tool::Smudge, "Doigt"},
                     {Tool::Dodge, "Éclaircir"},   {Tool::Burn, "Assombrir"}, {Tool::Sponge, "Éponge"}};
        for (const auto& t : tools) {
            w.setTool(t.tool);
            QCOMPARE(w.tools().tool, t.tool);
            w.tools().retouchSettings(t.tool).brush.size = 20;
            const img::TileBuffer before = d.layer(1).pixels;
            stroke({}, {90, 50}, {110, 50});
            QCOMPARE(label(), QString::fromUtf8(t.name));
            if (t.tool != Tool::Sponge) { // l'Eponge ne change pas un gris
                bool changed = false;
                for (int x = 85; x < 115 && !changed; ++x) changed = before.pixel(x, 50) != d.layer(1).pixels.pixel(x, 50);
                QVERIFY2(changed, t.name);
            }
            s->undo();
            QVERIFY(before.pixel(100, 50) == d.layer(1).pixels.pixel(100, 50));
        }
        // Remplacement de couleur : le gris prend la teinte rouge du premier plan, le noir (hors tolérance) reste
        w.setTool(Tool::ColorReplacement);
        w.tools().foreground = QColor(255, 0, 0);
        w.tools().retouchSettings(Tool::ColorReplacement).brush.size = 20;
        stroke({}, {150, 40}, {150, 60});
        QCOMPARE(label(), QStringLiteral("Remplacement de couleur"));
        QVERIFY(d.layer(1).pixels.pixel(150, 50).r > d.layer(1).pixels.pixel(150, 50).g + 20);
        s->undo();
        // Echantillonnage « Une fois » depuis le noir : le gris voisin est hors tolérance
        w.tools().retouchSettings(Tool::ColorReplacement).retouch.sampling = img::ReplaceSampling::Once;
        stroke({}, {95, 50}, {104, 50});
        QVERIFY(d.layer(1).pixels.pixel(102, 50).r == 128);
        s->undo();
        // Gomme d'arrière-plan : efface le gris sous le pinceau, pas le noir voisin
        w.setTool(Tool::BackgroundEraser);
        w.tools().retouchSettings(Tool::BackgroundEraser).brush.size = 20;
        stroke({}, {150, 40}, {150, 60});
        QCOMPARE(label(), QStringLiteral("Gomme d'arrière-plan"));
        QCOMPARE(d.layer(1).pixels.pixel(150, 50).a, 0);
        s->undo();
        // Éclaircir : le gris s'éclaircit ; avec Alt, c'est Assombrir
        w.setTool(Tool::Dodge);
        stroke({}, {150, 30}, {150, 70});
        QVERIFY(d.layer(1).pixels.pixel(150, 50).r > 128);
        s->undo();
        stroke(Qt::AltModifier, {150, 30}, {150, 70});
        QCOMPARE(label(), QStringLiteral("Assombrir"));
        QVERIFY(d.layer(1).pixels.pixel(150, 50).r < 128);
        // Un appui maintenu sur Densité + assombrit encore le gris. Une seule annulation.
        s->undo();
        w.setTool(Tool::Burn);
        auto& burn = w.tools().retouchSettings(Tool::Burn);
        burn.retouch.exposure = .25f;
        burn.brush.hardness = 1;
        burn.brush.buildUpRate = 20;
        QToolButton* air = nullptr;
        for (auto* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("airbrush")))
            if (b->isVisible()) air = b;
        QVERIFY(air);
        air->setChecked(true);
        QVERIFY(burn.brush.buildUp);
        const int beforeBurn = s->history().index();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(150, 50));
        const int initial = d.layer(1).pixels.pixel(150, 50).r;
        QTRY_VERIFY(d.layer(1).pixels.pixel(150, 50).r < initial);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(150, 50));
        QCOMPARE(s->history().index(), beforeBurn + 1);
        s->undo();
        QCOMPARE(d.layer(1).pixels.pixel(150, 50).r, uint8_t(128));
        air->setChecked(false);
        // Eponge sur une couleur : désature
        d.layer(1).pixels.fillRect({0, 0, 50, 100}, {200, 40, 40, 255});
        s->notifyPixels(QRect(0, 0, 50, 100));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Sponge);
        stroke({}, {25, 30}, {25, 70});
        QVERIFY(d.layer(1).pixels.pixel(25, 50).r < 200);
    }

    void magicEraser()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true); // arrière-plan blanc
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({50, 0, 50, 60}, {200, 40, 40, 255});
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        QVERIFY(d.layer(0).background);
        w.setTool(Tool::MagicEraser);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Un clic dans le blanc : l'arrière-plan devient « Calque 0 » et le blanc s'efface, le rouge reste
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Gomme magique"));
        QVERIFY(!d.layer(0).background);
        QCOMPARE(QString::fromStdString(d.layer(0).name), QStringLiteral("Calque 0"));
        QCOMPARE(d.layer(0).pixels.pixel(20, 30).a, uint8_t(0));
        QCOMPARE(d.layer(0).pixels.pixel(70, 30).a, uint8_t(255));
        s->undo();
        QVERIFY(d.layer(0).background);
        // Alt + clic : la Pipette pour cet appui (PhotoCraft #11998) ; rien n'est effacé
        int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(70, 30));
        QCOMPARE(w.tools().foreground, QColor(200, 40, 40));
        QCOMPARE(s->history().count(), states);
        QVERIFY(d.layer(0).background && w.tools().tool == Tool::MagicEraser);
        // Une région hors de la sélection, mais dans son rectangle : rien, pas d'état d'historique (PhotoCraft #11997)
        d.layer(0).pixels.fillRect({30, 20, 10, 10}, {0, 0, 255, 255});
        s->notifyPixels(QRect(30, 20, 10, 10));
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(100, 60, {0, 0, 10, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        s->combineSelection(img::Mask::rect(100, 60, {90, 0, 10, 60}), img::Mask::Op::Add, QStringLiteral("Rectangle"));
        states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(35, 25));
        QCOMPARE(s->history().count(), states);
        QVERIFY(d.layer(0).background && d.layer(0).pixels.pixel(35, 25).a == 255);
        s->undo();
        s->undo();
        s->undo();
        // Opacité 50 % : l'alpha passe à 127 (255 pas : 50 % donne 128 de retrait)
        w.tools().magicEraser.opacity = 50;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70, 30));
        QCOMPARE(d.layer(0).pixels.pixel(70, 30).a, uint8_t(127));
        QCOMPARE(d.layer(0).pixels.pixel(20, 30).a, uint8_t(255));
        s->undo();
        // Pixels transparents verrouillés : la couleur d'arrière-plan remplace la zone
        w.tools().magicEraser.opacity = 100;
        s->addLayer();
        d.layer(1).pixels.fillRect({0, 0, 30, 60}, {0, 0, 255, 255});
        d.layer(1).locks = img::LockTransparency;
        w.tools().background = QColor(0, 255, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 30));
        QVERIFY(d.layer(1).pixels.pixel(10, 30) == (img::Rgba8{0, 255, 0, 255}));
    }

    void healingBrush()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Une tache sombre à droite, une zone claire à gauche
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {180, 180, 180, 255});
        d.layer(0).pixels.fillRect({70, 25, 6, 6}, {20, 20, 20, 255});
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Healing);
        w.tools().heal.brush.size = 16;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Sans point source : refusé
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(73, 28));
        QCOMPARE(s->history().count(), states);
        // Alt + clic dans le clair, puis un clic sur la tache : elle disparaît
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 28));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(73, 28));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Correcteur"));
        QVERIFY(std::abs(d.layer(0).pixels.pixel(73, 28).r - 180) <= 8);
        // Source « Motif » : pas de point source à poser ; le motif (Lignes diagonales) est corrigé d'après le fond,
        // dont il garde la teinte : ses lignes sombres restent visibles
        w.tools().heal.usePattern = true;
        w.tools().pattern = img::builtinPatterns()[0].items[1];
        w.tools().clone.slot().source.reset();
        const int before = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(30, 30));
        QCOMPARE(s->history().count(), before + 1);
        int darker = 0;
        for (int x = 25; x < 35; ++x) darker += d.layer(0).pixels.pixel(x, 30).r < 150;
        QVERIFY(darker > 0);
    }

    void healingPreview()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(144, 64, true);
        QTRY_VERIFY(c->width() > 100);
        auto* s = c->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 144, 64}, {180, 180, 180, 255});
        d.layer(0).pixels.fillRect({0, 0, 64, 64}, {45, 45, 45, 255});
        for (int x : {82, 110}) d.layer(0).pixels.fillRect({x - 2, 30, 5, 5}, {20, 20, 20, 255});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Pinceau"));
        const int steps = s->history().index();
        w.setTool(Tool::Healing);
        w.tools().heal.brush.size = 18;
        w.tools().heal.brush.hardness = 1;
        const auto at = [&](int x) { return c->fromDoc({double(x), 32}).toPoint(); };
        const auto gray = [&](int x) { return d.layer(0).pixels.pixel(x, 32).r; };
        QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, at(17));
        QTest::mousePress(c, Qt::LeftButton, {}, at(82));
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(gray(82) - 180) <= 4, 1500);
        QCOMPARE(gray(110), 20);
        QTest::mouseMove(c, at(110));
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(gray(110) - 180) <= 4, 1500);
        QCOMPARE(s->history().index(), steps);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(110));
        QCOMPARE(s->history().index(), steps + 1);
        const auto result = d.layer(0).pixels;
        s->undo();
        QCOMPARE(gray(82), 20);
        QCOMPARE(gray(110), 20);
        // Le même geste sans attendre l’aperçu donne les mêmes pixels après le relâchement.
        QTest::mousePress(c, Qt::LeftButton, {}, at(82));
        QTest::mouseMove(c, at(110));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(110));
        QTest::qWait(40);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 144; ++x)
                QCOMPARE(d.layer(0).pixels.pixel(x, y), result.pixel(x, y));
        s->undo();
        w.tools().heal.replace = true;
        QTest::mousePress(c, Qt::LeftButton, {}, at(82));
        QTRY_COMPARE_WITH_TIMEOUT(gray(82), 45, 1500);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(82));
        QCOMPARE(gray(82), 45);
    }

    void spotHealing()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 120, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 160, 120}, {120, 160, 200, 255});
        d.layer(0).pixels.fillRect({78, 58, 5, 5}, {0, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 160, 120));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::SpotHealing);
        w.tools().spotHeal.brush.size = 14;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({80, 60}).toPoint());
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Correcteur localisé"));
        const img::Rgba8 p = d.layer(0).pixels.pixel(80, 60);
        QVERIFY(std::abs(p.r - 120) <= 6 && std::abs(p.b - 200) <= 6);
        s->undo();
        QCOMPARE(d.layer(0).pixels.pixel(80, 60).r, 0);
    }

    // Un clic du Correcteur localisé continue les cases sans décaler leur alternance (PhotoCraft #12583).
    void spotHealingTexture()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(320, 240, true);
        auto* session = canvas->session();
        auto& d = session->doc();
        auto& pixels = d.layer(0).pixels;
        pixels.fillRect({0, 0, 320, 240}, {40, 160, 60, 255});
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < 16; ++x) {
                const uint8_t c = (x + y) % 2 ? 200 : 60;
                pixels.fillRect({80 + 10 * x, 60 + 10 * y, 10, 10}, {c, c, c, 255});
            }
        // Les deux périodes et les trois composantes diffèrent. Aucune case voisine ne suffit à reconstituer la tache.
        for (int y = 76; y < 164; ++y)
            for (int x = 116; x < 204; ++x) {
                const int u = x % 17, v = y % 19;
                pixels.fillRect({x, y, 1, 1}, {uint8_t(u * 15), uint8_t(v * 14), uint8_t((37 * u + 91 * v) % 256), 255});
            }
        const auto clean = pixels;
        pixels.fillRect({150, 110, 20, 20}, {220, 30, 30, 255});
        session->notifyPixels(QRect(0, 0, 320, 240));
        session->commit(QStringLiteral("Tache"));
        w.setTool(Tool::SpotHealing);
        w.tools().spotHeal.brush.size = 40;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({160, 120}).toPoint());
        int differences = 0;
        for (int y = 90; y <= 150; ++y)
            for (int x = 130; x <= 190; ++x) differences += d.layer(0).pixels.pixel(x, y) != clean.pixel(x, y);
        QCOMPARE(differences, 0);
        session->undo();
        QCOMPARE(d.layer(0).pixels.pixel(160, 120).r, 220);
    }

    void saveAllDocuments()
    {
        QTemporaryDir dir;
        MainWindow w;
        auto* all = w.command(QStringLiteral("file.saveAll"));
        QVERIFY(all && !all->isEnabled());
        auto* first = w.newDocument(16, 16, true);
        auto* a = first->session();
        a->markSaved(dir.filePath(QStringLiteral("premier.imagine")));
        QVERIFY(!all->isEnabled());
        a->addLayer();
        QVERIFY(all->isEnabled());
        w.command(QStringLiteral("window.arrange.newWindowForDocument"))->trigger();
        QCOMPARE(w.currentSession(), a);
        // Un nom qui ressemble à un paramètre reste tel quel dans les titres (PhotoCraft #30093)
        a->markSaved(dir.filePath(QStringLiteral("lot %2.imagine")));
        QTRY_VERIFY2(w.windowTitle().startsWith(QStringLiteral("lot %2.imagine:")), qPrintable(w.windowTitle()));
        a->markSaved(dir.filePath(QStringLiteral("premier.imagine")));
        a->setUnsaved(true);
        auto* b = w.newDocument(16, 16, true)->session();
        b->markSaved(dir.filePath(QStringLiteral("absent/test.imagine")));
        b->addLayer();
        auto* flat = w.newDocument(16, 16, true)->session();
        flat->markSaved(dir.filePath(QStringLiteral("aplati.png")));
        flat->addLayer();
        auto* last = w.newDocument(16, 16, false)->session();
        last->markSaved(dir.filePath(QStringLiteral("dernier.imagine")));
        last->addLayer();
        auto* clean = w.newDocument(16, 16, false)->session();
        clean->markSaved(dir.filePath(QStringLiteral("inchangé.imagine")));
        w.documentArea()->tabs()->setCurrentIndex(0);
        QString report;
        QTimer::singleShot(0, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            report = box->text();
            box->accept();
            QVERIFY(!all->isEnabled());
        });
        all->trigger();
        QCOMPARE(w.currentCanvas(), first);
        QVERIFY(report.contains(QStringLiteral("test.imagine")) && report.contains(QStringLiteral("aplati.png")));
        QVERIFY(!report.contains(QStringLiteral("dernier.imagine")));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("enregistrés : 2")));
        QVERIFY(!a->isModified() && !last->isModified() && b->isModified() && flat->isModified());
        QVERIFY(all->isEnabled() && !QFileInfo::exists(clean->path()));
        QVERIFY(QFileInfo::exists(flat->path()) && QFileInfo::exists(last->path()));
        img::Document back;
        QString error;
        QVERIFY(Session::readNative(a->path(), back, error));
        QCOMPARE(back.layerCount(), 2);
        b->markSaved(dir.filePath(QStringLiteral("deuxième.imagine")));
        b->addLayer();
        flat->setUnsaved(false);
        all->trigger();
        QVERIFY(!all->isEnabled() && !b->isModified() && QFileInfo::exists(b->path()));
        QCOMPARE(w.currentCanvas(), first);
        // Deux documents sur le même fichier : seul le dernier écrit correspond encore au disque.
        auto* twin = w.newDocument(8, 8, false)->session();
        twin->markSaved(a->path());
        twin->addLayer();
        a->addLayer();
        auto* ora = w.newDocument(8, 8, false)->session();
        ora->markSaved(dir.filePath(QStringLiteral("pertes.ora")));
        ora->doc().color.format.mode = img::ColorMode::Grayscale;
        ora->addLayer();
        // Le premier vient d'écrire le fichier du second, qui demande donc avant de le remplacer (PhotoCraft #6596)
        int asked = 0;
        QTimer answers;
        connect(&answers, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            if (box->objectName() == QStringLiteral("changedOnDisk")) {
                ++asked;
                return box->defaultButton()->click();
            }
            report = box->text();
            box->accept();
        });
        answers.start(5);
        all->trigger();
        answers.stop();
        QCOMPARE(asked, 1);
        QVERIFY(a->isModified() && !twin->isModified() && ora->isModified());
        QVERIFY(report.contains(QStringLiteral("premier.imagine")) && report.contains(QStringLiteral("pertes.ora")));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("enregistrés : 1.")));
        QVERIFY(Session::readNative(a->path(), back, error));
        QCOMPARE(back.width(), 8);
    }

    // PhotoCraft #22746 : un PSD ne garde pas les objets dynamiques emboîtés sur plus de 8 niveaux (l'enregistrement
    // n'est qu'une copie, et Enregistrer demande où écrire), et un document dont le fichier a été remplacé par
    // l'enregistrement d'un autre, copie ou non, n'est plus ce fichier
    void savesThatCannotKeepEverything()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QTemporaryDir dir;
        MainWindow w;
        w.resize(1150, 740);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(24, 16, false);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({2, 2, 10, 8}, {200, 0, 0, 255});
        for (int k = 0; k < 8; ++k) QVERIFY(img::convertToSmartObject(s->doc()));
        s->commit(QStringLiteral("Convertir en objet dynamique"));
        const QString psd = dir.filePath(QStringLiteral("emboîtés.psd"));
        QVERIFY(w.writeFile(canvas, psd));
        QCOMPARE(s->path(), psd);
        QVERIFY(!s->isModified());
        const auto bytes = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const QByteArray kept = bytes(psd);
        // Un niveau de plus : le PSD écrirait le plus profond comme des pixels
        QVERIFY(img::convertToSmartObject(s->doc()));
        s->commit(QStringLiteral("Convertir en objet dynamique"));
        QVERIFY(w.writeFile(canvas, dir.filePath(QStringLiteral("copie.psd"))));
        QCOMPARE(s->path(), psd);
        QVERIFY(s->isModified());
        QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("comme des pixels")), qPrintable(w.statusBar()->currentMessage()));
        // Enregistrer ne remplace pas son fichier par moins que le document : il dit ce qui s'y perdrait et propose le
        // format d'Imagine ; annuler laisse le fichier tel quel
        QString proposed;
        QTimer::singleShot(0, &w, [&] {
            auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            QVERIFY(picker);
            if (auto* edit = picker->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))) proposed = edit->text();
            picker->reject();
        });
        w.command(QStringLiteral("file.save"))->trigger();
        QVERIFY2(proposed.endsWith(QStringLiteral("emboîtés.imagine")), qPrintable(proposed));
        QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("8 niveaux")), qPrintable(w.statusBar()->currentMessage()));
        QCOMPARE(bytes(psd), kept);
        QVERIFY(s->isModified());
        const QString native = dir.filePath(QStringLiteral("emboîtés.imagine"));
        QVERIFY(w.writeFile(canvas, native));
        QCOMPARE(s->path(), native);
        QVERIFY(!s->isModified());

        // L'accueil revient au document déjà ouvert pour son fichier…
        QImage photo(9, 9, QImage::Format_RGB32);
        photo.fill(Qt::blue);
        const QString png = dir.filePath(QStringLiteral("photo.png"));
        QVERIFY(photo.save(png));
        QVERIFY(w.openFile(png));
        Session* first = w.currentSession();
        auto* home = w.findChild<HomeScreen*>();
        auto* area = w.findChild<DocumentArea*>();
        QVERIFY(home && area && first->doc().width() == 9 && !first->fileReplaced());
        CanvasWidget* other = w.newDocument(5, 5, false);
        const int count = area->count();
        w.command(QStringLiteral("window.home"))->trigger();
        QVERIFY(home->isVisible());
        emit home->openRecent(png);
        QCOMPARE(area->count(), count);
        QCOMPARE(w.currentSession(), first);
        // … sauf si un autre document vient d'être enregistré par-dessus, même en copie : le fichier est relu
        QVERIFY(w.writeFile(other, png, true));
        QVERIFY(first->fileReplaced() && first->isModified() && first->path() == png);
        w.command(QStringLiteral("window.home"))->trigger();
        QVERIFY(home->isVisible());
        emit home->openRecent(png);
        QCOMPARE(area->count(), count + 1);
        QVERIFY(w.currentSession() != first && w.currentSession() != other->session());
        QCOMPARE(w.currentSession()->doc().width(), 5);
        // Enregistré de nouveau, le premier document est ce fichier
        first->markSaved(png);
        QVERIFY(!first->fileReplaced());
    }

    void fileAndHistoryCommands()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const QString dir = QDir::tempPath() + QStringLiteral("/imagine-revert-test");
        QDir().mkpath(dir);
        const QString path = dir + QStringLiteral("/a.png");
        QImage red(40, 30, QImage::Format_RGBA8888);
        red.fill(Qt::red);
        QVERIFY(red.save(path));
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        QVERIFY(!w.command(QStringLiteral("file.revert"))->isEnabled()); // rien à reprendre
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 30}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::blue));
        // Basculer vers le dernier état : aller, retour
        w.command(QStringLiteral("edit.toggleLastState"))->trigger();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::red));
        w.command(QStringLiteral("edit.toggleLastState"))->trigger();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::blue));
        {
            // Grisé après Annuler et Rétablir du menu Édition, jusqu'à du nouveau ; les pas du panneau Historique le laissent
            // proposé (PhotoCraft #29663)
            QAction* toggle = w.command(QStringLiteral("edit.toggleLastState"));
            QVERIFY(toggle->isEnabled());
            w.command(QStringLiteral("edit.undo"))->trigger();
            QTRY_VERIFY(!toggle->isEnabled());
            w.command(QStringLiteral("edit.redo"))->trigger();
            QTRY_VERIFY(!toggle->isEnabled());
            s->toggleLastState();
            QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::blue));
            s->stepBack();
            QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::red));
            QTRY_VERIFY(toggle->isEnabled());
            toggle->trigger();
            QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::blue));
            QTRY_VERIFY(toggle->isEnabled());
            s->undo();
            QTRY_VERIFY(!toggle->isEnabled());
            s->jumpTo(s->history().index() + 1); // un état choisi dans le panneau
            QTRY_VERIFY(toggle->isEnabled());
        }
        // Version précédente : le fichier est relu, en un état d'historique qu'on peut annuler
        QVERIFY(w.command(QStringLiteral("file.revert"))->isEnabled());
        w.command(QStringLiteral("file.revert"))->trigger();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::red));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Version précédente"));
        QVERIFY(!s->isModified());
        s->undo();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::blue));
        // Enregistrer une copie : le document garde son fichier et reste modifié
        QVERIFY(w.writeFile(w.currentCanvas(), dir + QStringLiteral("/copie.png"), true));
        QVERIFY(QFile::exists(dir + QStringLiteral("/copie.png")));
        QCOMPARE(s->path(), path);
        QVERIFY(s->isModified());
        // Exportation rapide au format PNG : le document garde son fichier
        QVERIFY(w.quickExportPng(w.currentCanvas(), dir + QStringLiteral("/export.png")));
        QCOMPARE(QImage(dir + QStringLiteral("/export.png")).pixelColor(5, 5), QColor(Qt::blue));
        QCOMPARE(s->path(), path);
        // Calque › Exportation rapide au format PNG : le calque seul, rogné à ses pixels ; un calque vide refusé
        {
            s->addLayer();
            s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {2, 3, 4, 5}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
            s->deselect();
            QVERIFY(w.quickExportPng(w.currentCanvas(), dir + QStringLiteral("/calque.png"), true));
            const QImage layer(dir + QStringLiteral("/calque.png"));
            QCOMPARE(layer.size(), QSize(4, 5));
            QCOMPARE(layer.pixelColor(0, 0), QColor(Qt::red));
            s->removeLayer();
        }
        // Fichier › Exportation › Calques vers fichiers : un fichier par calque, du haut vers le bas, les groupes
        // numérotés à part (« _0000s_ ») ; les calques masqués sautés en gardant leur numéro
        {
            const int before = s->doc().layerCount();
            s->addLayer();
            s->renameLayer(s->doc().active(), QStringLiteral("Haut/1"));
            const QString out = dir + QStringLiteral("/calques");
            QDir().mkpath(out);
            const auto names = s->layerFileNames(QStringLiteral("doc"), true);
            QVERIFY(!names.empty());
            QCOMPARE(names.front().name, QStringLiteral("doc_0000_Haut_1"));
            QCOMPARE(w.exportLayers(s, out, QStringLiteral("doc"), QStringLiteral("png"), true, false), int(names.size())); // sans rognage, même un calque vide
            s->doc().layer(s->doc().active()).visible = false;
            const auto shown = s->layerFileNames(QStringLiteral("doc"), true);
            QCOMPARE(shown.size(), names.size() - 1);
            QVERIFY(shown.front().name.startsWith(QStringLiteral("doc_0001_")));
            QVERIFY(QFile::exists(out + QLatin1Char('/') + shown.front().name + QStringLiteral(".png")));
            QCOMPARE(QImage(out + QLatin1Char('/') + shown.front().name + QStringLiteral(".png")).size(), s->docRect().size());
            s->removeLayer();
            QCOMPARE(s->doc().layerCount(), before);
        }
        // Fichier › Scripts : Supprimer tous les calques vides
        s->addLayer();
        const int layers = s->doc().layerCount();
        w.command(QStringLiteral("file.scripts.deleteAllEmptyLayers"))->trigger();
        QCOMPARE(s->doc().layerCount(), layers - 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Supprimer tous les calques vides"));
        // Calque par Copier, par Couper : les pixels sélectionnés sur un nouveau calque, la sélection désactivée
        s->combineSelection(img::Mask::rect(40, 30, {0, 0, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const int base = s->doc().active();
        w.command(QStringLiteral("layer.new.layerViaCut"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Calque par Couper"));
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->doc().active(), base + 1);
        QCOMPARE(s->doc().layer(base + 1).pixels.pixel(5, 5).a, 255);
        QCOMPARE(s->doc().layer(base + 1).pixels.pixel(15, 5).a, 0);
        QVERIFY(s->doc().layer(base).pixels.pixel(5, 5) != s->doc().layer(base + 1).pixels.pixel(5, 5)); // coupé
        w.command(QStringLiteral("layer.new.layerViaCopy"))->trigger(); // sans sélection : le calque est dupliqué
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Calque par Copier"));
        QCOMPARE(s->doc().active(), base + 2);
        // Calque par Couper : grisé avec plusieurs calques, même s'il y a des pixels sélectionnés (PhotoCraft #30560)
        {
            QAction* cut = w.command(QStringLiteral("layer.new.layerViaCut"));
            s->combineSelection(img::Mask::rect(40, 30, {0, 0, 8, 8}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            QVERIFY(cut->isEnabled());
            s->toggleLayerSelected(base + 1);
            QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
            QVERIFY(!cut->isEnabled() && w.command(QStringLiteral("layer.new.layerViaCopy"))->isEnabled());
            const int count = s->doc().layerCount(), index = s->history().index();
            QVERIFY(!s->layerVia(true, {}));
            QVERIFY(s->doc().layerCount() == count && s->history().index() == index && s->doc().hasSelection());
            s->setActiveLayer(base + 2);
            QVERIFY(cut->isEnabled());
            s->deselect();
        }
        // Image › Analyse › Outil Règle
        w.command(QStringLiteral("image.analysis.rulerTool"))->trigger();
        QCOMPARE(w.tools().tool, Tool::Ruler);
        // Fermer les autres : seul le document actif reste
        auto* tabs = w.findChild<QTabWidget*>();
        QVERIFY(w.newDocument(20, 20, true));
        QCOMPARE(tabs->count(), 2);
        tabs->setCurrentIndex(0);
        QVERIFY(w.command(QStringLiteral("file.closeOthers"))->isEnabled());
        w.command(QStringLiteral("file.closeOthers"))->trigger();
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(w.currentSession(), s);
        QDir(dir).removeRecursively();
    }

    // L'anneau d'échantillonnage, Alt pris à l'appui, et la couleur d'une autre vue (PhotoCraft #27098, #28260,
    // #27171, #27174)
    void eyedropperRing()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto filled = [&](int width, img::Rgba8 c) {
            CanvasWidget* v = w.newDocument(width, 300, true);
            v->session()->fill(c, {}, QStringLiteral("Remplir"));
            return v;
        };
        CanvasWidget *green = filled(400, {0, 200, 0, 255}), *red = filled(410, {200, 0, 0, 255});
        w.setTool(Tool::Eyedropper);
        auto* box = w.findChild<QCheckBox*>(QStringLiteral("samplingRing"));
        QVERIFY(box && box->isEnabled() && box->isChecked());
        w.tools().foreground = QColor(1, 2, 3);
        w.tools().background = QColor(4, 5, 6);
        red->zoomTo(1, QPointF(red->rect().center()));
        const QPoint c = red->rect().center();
        const auto move = [&](QWidget* on, QPoint global, Qt::KeyboardModifiers mods) {
            QMouseEvent e(QEvent::MouseMove, on->mapFromGlobal(global), global, Qt::NoButton, Qt::LeftButton, mods);
            QCoreApplication::sendEvent(on, &e);
        };
        QVERIFY(!red->samplingRing());
        QTest::mousePress(red, Qt::LeftButton, {}, c);
        QCOMPARE(w.tools().foreground, QColor(200, 0, 0));
        auto ring = red->samplingRing();
        QVERIFY(ring && ring->color == QColor(200, 0, 0) && ring->before == QColor(1, 2, 3));
        const QImage shown = canvasView(red); // lire aussi la trame OpenGL qui vient de recevoir l'anneau
        const auto at = [&](double dx, double dy) { return shown.pixelColor(((QPointF(c) + QPointF(dx, dy)) * shown.devicePixelRatio()).toPoint()); };
        QCOMPARE(at(0, -80), QColor(200, 0, 0));
        QCOMPARE(at(0, 80), QColor(1, 2, 3));
        QCOMPARE(at(97, 0), QColor(127, 127, 127));
        // Alt compte à l'appui, pour tout le glisser : pris ou lâché ensuite, il ne change rien (PhotoCraft #32940)
        move(red, red->mapToGlobal(c + QPoint(5, 0)), Qt::AltModifier);
        QCOMPARE(w.tools().background, QColor(4, 5, 6));
        QCOMPARE(red->samplingRing()->before, QColor(1, 2, 3));
        QTest::mouseRelease(red, Qt::LeftButton, Qt::AltModifier, c + QPoint(5, 0));
        QVERIFY(!red->samplingRing());
        w.tools().foreground = QColor(1, 2, 3);
        QTest::mousePress(red, Qt::LeftButton, Qt::AltModifier, c);
        QCOMPARE(w.tools().background, QColor(200, 0, 0));
        w.tools().background = QColor(4, 5, 6);
        move(red, red->mapToGlobal(c + QPoint(5, 0)), {});
        QCOMPARE(w.tools().background, QColor(200, 0, 0));
        QCOMPARE(w.tools().foreground, QColor(1, 2, 3));
        QCOMPARE(red->samplingRing()->before, QColor(4, 5, 6));
        QTest::mouseRelease(red, Qt::LeftButton, {}, c + QPoint(5, 0));
        QTest::keyRelease(red, Qt::Key_Alt);
        // Sans la case : plus d'anneau
        box->setChecked(false);
        QTest::mousePress(red, Qt::LeftButton, {}, c);
        QVERIFY(!red->samplingRing());
        QTest::mouseRelease(red, Qt::LeftButton, {}, c);
        box->setChecked(true);
        // Glissée au-dessus d'une fenêtre flottante, qui couvre la vue : sa couleur, sans défiler
        w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(green));
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        w.documentArea()->setPlace(w.documentArea()->floatingFrame(green), {20, 60, 300, 300});
        w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(red));
        green->zoomTo(4, QPointF(green->rect().center()));
        const QPoint over = green->mapToGlobal(green->rect().center()), from = red->mapToGlobal(c);
        QTest::mousePress(red, Qt::LeftButton, {}, c);
        const QPointF corner = red->fromDoc({0, 0});
        move(red, from + QPoint(3, 0), {});
        move(red, over, {});
        QCOMPARE(w.tools().foreground, QColor(0, 200, 0));
        QVERIFY(red->hoverOutside());
        QCOMPARE(red->fromDoc({0, 0}), corner);
        QCOMPARE(w.currentCanvas(), red);
        QTest::mouseRelease(red, Qt::LeftButton, {}, red->mapFromGlobal(over));
        QVERIFY(!red->hoverOutside());
        // Alt à l'appui : la couleur de l'autre fenêtre va à l'arrière-plan (PhotoCraft #28261)
        w.tools().foreground = QColor(1, 2, 3);
        QTest::mousePress(red, Qt::LeftButton, Qt::AltModifier, c);
        move(red, from + QPoint(3, 0), Qt::AltModifier);
        move(red, over, Qt::AltModifier);
        QCOMPARE(w.tools().background, QColor(0, 200, 0));
        QCOMPARE(w.tools().foreground, QColor(1, 2, 3));
        QTest::mouseRelease(red, Qt::LeftButton, Qt::AltModifier, red->mapFromGlobal(over));
        QTest::keyRelease(red, Qt::Key_Alt);
        w.tools() = ToolState();
    }

    // Le masque visé se prélève dans tous les modes d'Échantillon, avec Alt aussi pour un outil de peinture (PhotoCraft #32942)
    void eyedropperReadsMask()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(60, 40, false);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        img::Layer& l = s->doc().layer(0);
        l.pixels.fillRect({0, 0, 60, 40}, {200, 20, 20, 255});
        l.mask = img::LayerMask(255);
        l.mask->pixels.fillRect({20, 0, 20, 40}, {128, 128, 128, 255});
        l.mask->pixels.fillRect({40, 0, 20, 40}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Masque"));
        for (const bool aimed : {true, false}) {
            s->setEditingMask(aimed);
            for (const auto& [tool, mods] : {std::pair{Tool::Eyedropper, Qt::KeyboardModifiers()}, {Tool::Brush, Qt::KeyboardModifiers(Qt::AltModifier)}})
                for (const auto from : {img::SampleLayers::All, img::SampleLayers::Current, img::SampleLayers::CurrentAndBelow}) {
                    w.setTool(tool);
                    w.tools().eyedropperLayers = from;
                    for (const auto& [x, level] : {std::pair{10, 255}, {30, 128}, {50, 0}}) {
                        w.tools().foreground = QColor(1, 2, 3);
                        QTest::mouseClick(c, Qt::LeftButton, mods, c->fromDoc({x + .5, 20.5}).toPoint());
                        QTest::keyRelease(c, Qt::Key_Alt);
                        QCOMPARE(w.tools().foreground == QColor(level, level, level), aimed);
                    }
                }
        }
        w.tools() = ToolState();
    }

    // Forme d'historique artistique : chaque appui a ses propres traits, au hasard (PhotoCraft #31194)
    void artHistoryRandomStrokes()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 200, true);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 400, 200}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Noir"));
        w.setTool(Tool::ArtHistoryBrush);
        w.tools().artHistoryBrush = {.size = 10, .hardness = 1};
        // Les pixels peints autour du clic
        const auto figure = [&](int cx) {
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({double(cx), 100}).toPoint());
            std::vector<bool> out;
            for (int y = 0; y < 200; ++y)
                for (int x = cx - 100; x < cx + 100; ++x) out.push_back(s->doc().layer(0).pixelAt(x, y).r > 0);
            s->undo();
            return out;
        };
        const auto left = figure(100), right = figure(300), again = figure(100);
        QVERIFY(std::ranges::count(left, true) > 0 && std::ranges::count(right, true) > 0);
        QVERIFY(left != right && left != again);
    }

    // Pipette hors de l'image : la couleur que la fenêtre montre ; un outil de peinture, avec Alt, ne sort pas de la vue
    // (PhotoCraft #28261, #32951)
    void eyedropperOutside()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        QTRY_VERIFY(c->width() > 300);
        c->zoomTo(1, QPointF(c->rect().center()));
        const QPoint out = c->fromDoc({-60, 40}).toPoint();
        QVERIFY(c->openArea().contains(out));
        const auto seen = [&](QPoint global) {
            const QImage shot = w.grab().toImage();
            return shot.pixelColor((QPointF(w.mapFromGlobal(global)) * shot.devicePixelRatio()).toPoint());
        };
        w.setTool(Tool::Eyedropper);
        QApplication::processEvents();
        const QColor around = seen(c->mapToGlobal(out));
        const auto reset = [&] {
            w.tools().foreground = QColor(1, 2, 3);
            w.tools().background = QColor(4, 5, 6);
        };
        reset();
        QTest::mouseClick(c, Qt::LeftButton, {}, out);
        QCOMPARE(w.tools().foreground, around);
        QCOMPARE(w.tools().background, QColor(4, 5, 6));
        reset();
        QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, out);
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(w.tools().foreground, QColor(1, 2, 3));
        QCOMPARE(w.tools().background, around);
        // Glissée jusque sur le nuancier des outils : un autre endroit de la fenêtre
        w.tools().foreground = QColor(250, 40, 10);
        w.toolBox()->colorWell()->update();
        const QPoint well = w.toolBox()->colorWell()->mapToGlobal(QPoint(8, 8));
        const auto slide = [&](Qt::KeyboardModifiers mods) {
            QTest::mousePress(c, Qt::LeftButton, mods, c->fromDoc({50, 40}).toPoint());
            const QColor inside = w.tools().foreground;
            QMouseEvent move(QEvent::MouseMove, QPointF(c->mapFromGlobal(well)), QPointF(well), Qt::NoButton, Qt::LeftButton, mods);
            QCoreApplication::sendEvent(c, &move);
            QTest::mouseRelease(c, Qt::LeftButton, mods, c->mapFromGlobal(well));
            QTest::keyRelease(c, Qt::Key_Alt);
            return std::pair(inside, w.tools().foreground);
        };
        w.tools().background = QColor(4, 5, 6);
        const auto first = slide({});
        QCOMPARE(first.first, QColor(255, 255, 255));
        QCOMPARE(first.second, seen(well)); // le nuancier montre alors le blanc prélevé
        // Pinceau avec Alt : la zone de travail, mais pas le reste de la fenêtre
        w.setTool(Tool::Brush);
        reset();
        QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, out);
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(w.tools().foreground, around);
        const QPoint bar = w.findChild<OptionsBar*>()->mapToGlobal(QPoint(3, 3));
        QTest::mousePress(c, Qt::LeftButton, Qt::AltModifier, c->fromDoc({50, 40}).toPoint());
        QMouseEvent move(QEvent::MouseMove, QPointF(c->mapFromGlobal(bar)), QPointF(bar), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
        QCoreApplication::sendEvent(c, &move);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::AltModifier, c->mapFromGlobal(bar));
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(w.tools().foreground, QColor(255, 255, 255));
        w.tools() = ToolState();
    }

    // Pipette sur une couche visée : la valeur du masque ou de la couche alpha (PhotoCraft #32957), le ton d'une seule couche de
    // couleur (#32967) ; un ton direct et l'image composite gardent la couleur
    void eyedropperChannels()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        s->fill({10, 200, 90, 255}, {}, QStringLiteral("Remplir"));
        w.setTool(Tool::Eyedropper);
        const auto click = [&] {
            w.tools().foreground = QColor(1, 2, 3);
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({50, 40}).toPoint());
            return w.tools().foreground;
        };
        const auto gray = [](int v) { return QColor(v, v, v); };
        QCOMPARE(click(), QColor(10, 200, 90));
        const int tones[] = {10, 200, 90};
        for (int k = 0; k < 3; ++k) {
            s->selectChannel(k, false);
            QCOMPARE(click(), gray(tones[k]));
        }
        s->selectChannel(0, true); // deux couches : la couleur
        QCOMPARE(click(), QColor(10, 200, 90));
        s->selectChannel(-1, false);
        s->toggleQuickMask();
        QCOMPARE(click(), gray(255));
        s->toggleQuickMask();
        QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
        s->doc().channels.back().plane = img::LayerMask(77);
        QCOMPARE(click(), gray(77));
        s->doc().channels.back().spot = true;
        QCOMPARE(click(), QColor(10, 200, 90));
        s->doc().channels.back().spot = false;
        s->selectChannel(-1, false);
        QCOMPARE(click(), QColor(10, 200, 90));
        s->setUnsaved(false);
        // CMJN : le ton de l'encre, clair là où elle manque ; Lab : L, puis a et b autour du gris moyen
        for (const img::ColorMode mode : {img::ColorMode::Cmyk, img::ColorMode::Lab}) {
            img::Document doc(20, 20);
            doc.addLayer("Fond");
            doc.layer(0).pixels.fillRect({0, 0, 20, 20}, {10, 200, 90, 255});
            QVERIFY(img::convertMode(doc, mode, false, "Fond"));
            Session own(std::move(doc), QStringLiteral("Couches"));
            const auto values = own.sampleValues({5, 5}, 1);
            QVERIFY(values);
            for (int k = 0; k < (mode == img::ColorMode::Cmyk ? 4 : 3); ++k) {
                own.selectChannel(k, false);
                bool aimed = false;
                const auto got = own.pickChannel({5, 5}, 1, img::SampleLayers::All, aimed);
                const size_t n = static_cast<size_t>(k);
                const double tone = mode == img::ColorMode::Cmyk ? 1 - values->cmyk[n] : k == 0 ? values->lab[0] / 100 : (values->lab[n] + 128) / 255;
                QVERIFY(aimed && got && got->red() == got->blue() && std::abs(got->red() - tone * 255) <= 1);
            }
        }
    }

    void samplerToolsAndPerspective()
    {
        MainWindow w;
        auto& tools = w.tools();
        auto* eye = w.findChild<QComboBox*>("eyedropperSize");
        auto* sampler = w.findChild<QComboBox*>("samplerSize");
        auto* wand = w.findChild<QComboBox*>("wandSampleSize");
        QVERIFY(eye && sampler && wand);
        w.setTool(Tool::MagicWand);
        wand->setCurrentIndex(wand->findData(31));
        w.setTool(Tool::Eyedropper);
        eye->setCurrentIndex(eye->findData(5));
        QCOMPARE(tools.eyedropperSize, 5);
        QCOMPARE(sampler->currentData().toInt(), 5);
        w.setTool(Tool::ColorSampler);
        sampler->setCurrentIndex(sampler->findData(11));
        QCOMPARE(eye->currentData().toInt(), 11);
        QCOMPARE(tools.wand.sampleSize, 31);
        QCOMPARE(wand->currentData().toInt(), 31);
        const auto preset = captureToolOptions(tools, Tool::ColorSampler);
        resetTool(tools, Tool::Eyedropper);
        QCOMPARE(tools.eyedropperSize, 1);
        QCOMPARE(tools.wand.sampleSize, 31);
        applyToolOptions(tools, Tool::ColorSampler, preset);
        QCOMPARE(tools.eyedropperSize, 11);
        tools.samplingRing = false;
        QTemporaryDir dir;
        QSettings prefs(dir.filePath("tools.ini"), QSettings::IniFormat);
        saveToolSettings(prefs, tools);
        ToolState back;
        loadToolSettings(prefs, back);
        QCOMPARE(back.eyedropperSize, 11);
        QVERIFY(!back.samplingRing);
        QCOMPARE(back.wand.sampleSize, 31);
        prefs.remove("tools/eyedropperSize");
        loadToolSettings(prefs, back);
        QCOMPARE(back.eyedropperSize, 31);
        prefs.setValue("tools/wandSampleSize", 2);
        loadToolSettings(prefs, back);
        QCOMPARE(back.wand.sampleSize, 1);

        img::Document doc(200, 200);
        doc.addLayer("Photo");
        Session s(std::move(doc), QStringLiteral("Ouvrir"));
        const std::vector<QPoint> before{{1, 1}, {100, 100}};
        s.setSamplers(before);
        QCOMPARE(s.history().count(), 2); // une étape par changement des points (PhotoCraft #11728)
        s.setSamplerMode(1, InfoPanel::Web);
        s.setSamplers(before);
        QCOMPARE(s.history().count(), 2); // ni pour le mode, ni sans changement
        const img::Quad trap{{{60, 20}, {140, 20}, {190, 180}, {10, 180}}};
        QVERIFY(s.perspectiveCrop(trap, 100, 100, {}));
        const std::vector<QPoint> after{{50, 69}};
        QCOMPARE(s.samplers(), after);
        QCOMPARE(s.samplerModes(), std::vector<int>{InfoPanel::Web});
        const auto saved = img::encodeDocument(s.doc());
        img::Document restored(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(saved.data(), saved.size(), restored, error));
        QCOMPARE(restored.samplers, s.doc().samplers);
        s.undo();
        QCOMPARE(s.samplers(), before);
        QCOMPARE(s.samplerModes().at(1), int(InfoPanel::Web));
        s.redo();
        QCOMPARE(s.samplers(), after);
        s.addLayer();
        s.setSamplers({QPoint(10, 30)});
        s.undo(); // les points d'abord, puis le calque
        QCOMPARE(s.samplers(), after);
        QCOMPARE(s.doc().layerCount(), 2);
        s.undo();
        QCOMPARE(s.doc().layerCount(), 1);
        QCOMPARE(s.samplers(), after);
        s.undo();
        QCOMPARE(s.samplers(), before);
        s.undo();
        QVERIFY(s.samplers().empty());
    }

    // Supprimer l'état courant rend les points et la symétrie de peinture de l'état d'avant (PhotoCraft #14734)
    void deletedStateLinks()
    {
        img::Document doc(100, 100);
        doc.addLayer("Fond");
        Session s(std::move(doc), QStringLiteral("Ouvrir"));
        s.setSamplers({QPoint(10, 10)});
        s.newPath(QStringLiteral("Axe"));
        s.pathAt(s.activePath())->subpaths = {img::Subpath{.knots = {img::Knot::corner(50, 0), img::Knot::corner(50, 100)}}};
        s.pathEdited(QStringLiteral("Tracé"));
        QVERIFY(s.makeSymmetryPath(s.activePath()));
        QVERIFY(s.symmetry());
        QVERIFY(s.disableSymmetry());
        QVERIFY(!s.symmetry());
        const int off = s.history().index();
        QVERIFY(s.deleteHistoryFrom(off));
        QVERIFY(s.symmetry() && s.symmetry()->source == "Axe");
        s.setSamplers({QPoint(20, 20)});
        s.markSaved(QStringLiteral("/tmp/essai.png")); // le nom et l'état enregistré ne sont pas dans l'historique
        QVERIFY(s.deleteHistoryFrom(s.history().index()));
        QCOMPARE(s.samplers(), std::vector<QPoint>{QPoint(10, 10)});
        QVERIFY(s.symmetry());
        QCOMPARE(s.path(), QStringLiteral("/tmp/essai.png"));
    }

    // Pipette › Échantillon : les calques lus ; « Calque actif » donne la couleur sous le masque (PhotoCraft #32943, #32953)
    void eyedropperSampleLayers()
    {
        using From = img::SampleLayers;
        img::Document doc(20, 10);
        const auto fill = [&](const char* name, img::Rgba8 c) {
            const int k = doc.addLayer(name);
            doc.layer(k).pixels.fillRect({0, 0, 20, 10}, c);
            return k;
        };
        fill("Bas", {10, 20, 30, 255});
        const int middle = fill("Milieu", {200, 100, 0, 255});
        fill("Haut", {0, 0, 250, 255});
        img::Layer& l = doc.layer(middle);
        l.mask = img::LayerMask(0);
        l.mask->feather = 3;
        l.opacity = 128;
        l.fillOpacity = 60;
        l.blend = img::BlendMode::Multiply;
        l.visible = false;
        doc.setActive(middle);
        Session s(std::move(doc), QStringLiteral("Échantillon"));
        const auto pick = [&](From from) { return s.pickColor({5, 5}, 3, from).value_or(QColor()); };
        QCOMPARE(pick(From::Current), QColor(200, 100, 0));
        QCOMPARE(pick(From::All), QColor(0, 0, 250));
        QCOMPARE(pick(From::CurrentAndBelow), QColor(10, 20, 30));
        // Sous un réglage : lu avec lui, ou sans
        s.doc().layer(2).visible = false;
        s.doc().setActive(2);
        img::Adjustment invert;
        invert.kind = img::Adjustment::Kind::Invert;
        s.newAdjustmentLayer(invert, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
        QCOMPARE(pick(From::All), QColor(245, 235, 225));
        QCOMPARE(pick(From::AllNoAdjustments), QColor(10, 20, 30));
        QCOMPARE(pick(From::CurrentAndBelowNoAdjustments), QColor(10, 20, 30));
        QVERIFY(!pick(From::Current).isValid());
        s.deselectLayers();
        QVERIFY(!pick(From::Current).isValid() && !pick(From::CurrentAndBelow).isValid() && pick(From::All).isValid());

        // Dans la fenêtre : la liste de la barre d'options, ses réglages gardés, et le masque visé
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* own = c->session();
        own->addLayer();
        own->fill({0, 200, 0, 255}, {}, QStringLiteral("Remplir"));
        own->addMask(Session::MaskKind::HideAll);
        own->setEditingMask(false);
        w.setTool(Tool::Eyedropper);
        auto* list = w.findChild<QComboBox*>(QStringLiteral("eyedropperLayers"));
        QVERIFY(list && list->isEnabled() && list->count() == 5);
        const auto click = [&](From from) {
            list->setCurrentIndex(list->findData(static_cast<int>(from)));
            w.tools().foreground = QColor(1, 2, 3);
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({50, 40}).toPoint());
            return w.tools().foreground;
        };
        QCOMPARE(click(From::Current), QColor(0, 200, 0));
        QCOMPARE(click(From::All), QColor(255, 255, 255));
        own->setEditingMask(true);
        QCOMPARE(click(From::Current), QColor(0, 0, 0));
        QTemporaryDir dir;
        QSettings prefs(dir.filePath("tools.ini"), QSettings::IniFormat);
        saveToolSettings(prefs, w.tools());
        ToolState back;
        loadToolSettings(prefs, back);
        QVERIFY(back.eyedropperLayers == From::Current);
        const auto preset = captureToolOptions(back, Tool::Eyedropper);
        resetTool(back, Tool::Eyedropper);
        QVERIFY(back.eyedropperLayers == From::All);
        applyToolOptions(back, Tool::Eyedropper, preset);
        QVERIFY(back.eyedropperLayers == From::Current);
        w.setTool(Tool::Move);
    }

    void samplerMeanLevels()
    {
        img::Document doc(2, 1);
        doc.addLayer("Paire");
        doc.layer(0).pixels.fillRect({0, 0, 1, 1}, {1, 128, 129, 255});
        doc.layer(0).pixels.fillRect({1, 0, 1, 1}, {2, 129, 130, 255});
        Session session(std::move(doc), QStringLiteral("Nouveau"));
        const auto info = session.sampleValues({0, 0}, 3);
        QVERIFY(info);
        QCOMPARE(info->rgb[1], 128.f / 255);
        QCOMPARE(*session.sampleColor({0, 0}, 3), QColor(2, 128, 130));
        QCOMPARE(*session.sampleColor({0, 0}, 3, false), QColor(2, 128, 130));
        session.addLayer();
        QVERIFY(!session.sampleColor({0, 0}, 3, false));
        QCOMPARE(*session.sampleColor({0, 0}, 3), QColor(2, 128, 130));
    }

    void paintToolColorSampler()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(100, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* s = canvas->session();
        const int steps = s->history().count();
        const auto click = [&](QPointF p) {
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier | Qt::AltModifier, canvas->fromDoc(p).toPoint());
        };
        for (const Tool t : {Tool::Brush, Tool::Pencil, Tool::ColorReplacement, Tool::Gradient, Tool::PaintBucket, Tool::BackgroundEraser, Tool::MagicEraser}) {
            w.setTool(t);
            w.tools().foreground = Qt::green;
            w.tools().hideColorSamplers = true;
            click({40.25, 30.25});
            QCOMPARE(s->samplers(), (std::vector<QPoint>{QPoint(40, 30)}));
            QVERIFY(!w.tools().hideColorSamplers);
            w.tools().hideColorSamplers = true;
            click({40.25, 30.25});
            QVERIFY(s->samplers().empty());
            QVERIFY(w.tools().hideColorSamplers);
            QCOMPARE(w.tools().foreground, QColor(Qt::green));
        }
        w.setTool(Tool::Brush);
        click({-10, 30});
        QVERIFY(s->samplers().empty());
        QVERIFY(w.tools().hideColorSamplers);
        std::vector<QPoint> full;
        for (int i = 0; i < Session::kMaxSamplers; ++i) full.emplace_back(5 + i * 8, 5);
        s->setSamplers(full);
        click({40.25, 30.25});
        QCOMPARE(s->samplers(), full);
        QVERIFY(w.tools().hideColorSamplers);
        QCOMPARE(s->history().count(), steps + 2 * 7 + 1); // poser, supprimer avec chaque outil, et les dix points
    }

    void infoDisplayOptions()
    {
        QSettings().remove(QStringLiteral("info"));
        const int saved = Preferences::load().rulerUnit;
        const auto restore = qScopeGuard([&] {
            QSettings().remove(QStringLiteral("info"));
            auto prefs = Preferences::load();
            prefs.rulerUnit = saved;
            prefs.save();
        });
        {
            MainWindow w;
            w.resize(1400, 900);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* s = w.newDocument(400, 200, true)->session();
            w.setRulerUnit(0);
            w.setTool(Tool::Brush);
            w.setStatusInfo(MainWindow::StatusInfo::DocumentSizes);
            auto* panel = w.findChild<InfoPanel*>();
            QVERIFY(panel);
            QMenu menu;
            w.panelMenuRows(QStringLiteral("info"), menu);
            auto* options = menu.actions().last();
            QCOMPARE(options->text(), QStringLiteral("Options de panneau…"));
            const auto edit = [&](bool accept) {
                QTimer::singleShot(0, &w, [&] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                    QCOMPARE(dlg->objectName(), QStringLiteral("infoOptions"));
                    const auto row = [&](MainWindow::StatusInfo id) {
                        return dlg->findChild<QCheckBox*>(QStringLiteral("infoRow%1").arg(static_cast<int>(id)));
                    };
                    using Row = MainWindow::StatusInfo;
                    QVERIFY(row(Row::DocumentSizes)->isChecked() && row(Row::DocumentProfile)->isChecked());
                    QVERIFY(!row(Row::Exposure32)->isEnabled());
                    auto* hints = dlg->findChild<QCheckBox*>(QStringLiteral("infoToolHints"));
                    QVERIFY(hints->isChecked());
                    hints->setChecked(false);
                    row(Row::DocumentSizes)->setChecked(false);
                    row(Row::DocumentProfile)->setChecked(false);
                    row(Row::DocumentDimensions)->setChecked(true);
                    row(Row::LayerCount)->setChecked(true);
                    row(Row::CurrentTool)->setChecked(true);
                    dlg->findChild<QComboBox*>(QStringLiteral("infoReadout1"))->setCurrentIndex(InfoPanel::Lab);
                    dlg->findChild<QComboBox*>(QStringLiteral("infoReadout2"))->setCurrentIndex(InfoPanel::Opacity);
                    dlg->findChild<QComboBox*>(QStringLiteral("infoDepth"))->setCurrentIndex(InfoPanel::Bits16);
                    dlg->findChild<QComboBox*>(QStringLiteral("infoUnit"))->setCurrentIndex(6);
                    if (accept) dlg->accept();
                    else dlg->reject();
                });
                options->trigger();
            };
            edit(false);
            QCOMPARE(panel->readoutMode(0), int(InfoPanel::Actual));
            QCOMPARE(panel->depth(), int(InfoPanel::Bits8));
            QCOMPARE(Preferences::load().rulerUnit, 0);
            QVERIFY(panel->text().contains("Doc :") && panel->text().contains("peindre"));
            edit(true);
            QCOMPARE(panel->readoutMode(0), int(InfoPanel::Lab));
            QCOMPARE(panel->readoutMode(1), int(InfoPanel::Opacity));
            QCOMPARE(panel->depth(), int(InfoPanel::Bits16));
            QVERIFY(!panel->text().contains("Doc :") && !panel->text().contains("peindre"));
            QVERIFY(panel->findChild<QLabel*>(QStringLiteral("infoColor"))->isHidden());
            QVERIFY(panel->text().contains("400 px x 200 px") && panel->text().contains("Calques : 1"));
            QCOMPARE(Preferences::load().rulerUnit, 6);
            s->selectMask(img::Mask::rect(400, 200, {20, 10, 200, 50}), QStringLiteral("Sélection"));
            QVERIFY(panel->text().contains("L : 50.0% H : 25.0%"));
            s->addLayer();
            w.setTool(Tool::Gradient);
            QVERIFY(panel->text().contains("Calques : 2") && panel->text().contains(toolName(Tool::Gradient)));
            QVERIFY(w.statusInfoText().startsWith("Doc :")); // la barre d'état garde son propre réglage
            QTimer::singleShot(0, &w, [&] {
                auto* units = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                QVERIFY(units);
                units->close();
                QVERIFY(units->actions().at(6)->isChecked());
                units->actions().first()->trigger();
            });
            panel->findChild<QToolButton*>(QStringLiteral("infoRulerUnits"))->click();
            QVERIFY(panel->text().contains("L : 200 H : 50"));
        }
        MainWindow again;
        again.newDocument(80, 60, true);
        again.setTool(Tool::Brush);
        auto* panel = again.findChild<InfoPanel*>();
        QCOMPARE(panel->depth(), int(InfoPanel::Bits16));
        QCOMPARE(panel->readoutMode(1), int(InfoPanel::Opacity));
        QVERIFY(panel->text().contains("80 px x 60 px") && !panel->text().contains("peindre"));
    }

    void infoToolHints()
    {
        QSettings().remove(QStringLiteral("info"));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* hint = w.findChild<QLabel*>(QStringLiteral("infoToolHint"));
        QVERIFY(hint && hint->isHidden());
        auto* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        auto* s = c->session();
        const auto at = [&](int x, int y) { return c->fromDoc({x + 0.25, y + 0.25}).toPoint(); };
        const auto check = [&](const QString& part) {
            QVERIFY2(!hint->isHidden() && hint->text().contains(part), qPrintable(part + QStringLiteral(" / ") + hint->text()));
        };
        w.setTool(Tool::Brush);
        c->setFocus();
        // Hors écran, le déplacement de QCursor peut reprendre Maj+Alt d’un clic du test précédent.
        const auto start = at(50, 50);
        QMouseEvent move(QEvent::MouseMove, start, c->mapToGlobal(start), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(c, &move);
        check("peindre");
        QTest::keyPress(c, Qt::Key_Alt);
        check("choisir une nouvelle couleur de premier plan");
        QTest::keyRelease(c, Qt::Key_Alt);
        check("peindre");
        w.setTool(Tool::Gradient);
        check("dégradé");
        QTest::keyPress(c, Qt::Key_Control);
        check("déplacement");
        QTest::keyRelease(c, Qt::Key_Control);
        w.setTool(Tool::PolygonLasso);
        check("points de la sélection");
        w.setTool(Tool::MagneticLasso);
        check("point d’ancrage");
        QTest::keyPress(c, Qt::Key_Shift);
        check("ajoute à la sélection");
        QTest::keyRelease(c, Qt::Key_Shift);
        w.setTool(Tool::Eyedropper);
        QTest::keyPress(c, Qt::Key_Alt);
        check("arrière-plan");
        QTest::keyRelease(c, Qt::Key_Alt);
        s->setSamplers({QPoint(100, 100)});
        QTest::mouseMove(c, at(100, 100));
        QTest::keyPress(c, Qt::Key_Shift);
        check("déplacer");
        QTest::keyRelease(c, Qt::Key_Shift);
        QTest::keyPress(c, Qt::Key_Control);
        check("déplacer l’échantillon");
        QTest::mousePress(c, Qt::LeftButton, Qt::ControlModifier, at(100, 100));
        QTest::mouseMove(c, at(120, 110));
        check("déplacer l’échantillon");
        QTest::mouseRelease(c, Qt::LeftButton, Qt::ControlModifier, at(120, 110));
        QTest::keyRelease(c, Qt::Key_Control);
        QCOMPARE(s->samplers().front(), QPoint(120, 110));
        w.setTool(Tool::RotateView);
        check("pivoter");
        QTest::keyPress(c, Qt::Key_Space);
        QVERIFY(hint->isHidden());
        QTest::keyRelease(c, Qt::Key_Space);
        w.setTool(Tool::Zoom);
        check("agrandir");
        QTest::keyPress(c, Qt::Key_Alt);
        check("Zoom arrière");
        QTest::mousePress(c, Qt::LeftButton, Qt::AltModifier, at(80, 90));
        QTest::keyRelease(c, Qt::Key_Alt);
        check("Zoom arrière"); // le choix du début du geste reste affiché
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(80, 90));
        check("agrandir");
        w.setTool(Tool::Type);
        check("barre d’espace");
        w.tools().textPrefs.escCommits = true;
        QTest::mouseClick(c, Qt::LeftButton, {}, at(60, 120));
        QVERIFY(c->isEditingText());
        check("Échap pour valider");
        QTest::keyClick(c, Qt::Key_Period, Qt::ControlModifier);
        check("barre d’espace");
        w.setTool(Tool::Move);
        check("déplacement"); // au repos aussi (PhotoCraft #25469)

        // Le choix d'une couleur dans le sélecteur reste provisoire jusqu'à OK.
        w.setTool(Tool::Brush);
        w.tools().foreground = Qt::red;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            QVERIFY(hint->isHidden() && !w.findChild<QLabel*>(QStringLiteral("infoColorHint"))->isHidden());
            auto* pick = dlg->findChild<QWidget*>(QStringLiteral("canvasPick"));
            QVERIFY(pick);
            QTRY_VERIFY(pick->isVisible());
            QTest::mouseClick(pick, Qt::LeftButton, {}, pick->mapFromGlobal(c->mapToGlobal(at(20, 80))));
            QCOMPARE(dlg->color(), QColor(Qt::white));
        });
        QTest::mouseClick(w.toolBox()->colorWell(), Qt::LeftButton, {}, QPoint(7, 7));
        QCOMPARE(w.tools().foreground, QColor(Qt::red));
        check("peindre");
    }

    // Aide du panneau Informations pendant la Transformation manuelle (PhotoCraft #25382)
    void infoTransformHints()
    {
        QSettings().remove(QStringLiteral("info"));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* hint = w.findChild<QLabel*>(QStringLiteral("infoToolHint"));
        auto* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        Session* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({100, 100, 100, 100}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        w.setTool(Tool::Move);
        QVERIFY(!hint->isHidden()); // au repos (PhotoCraft #25469), pas pendant la transformation
        const auto send = [&](QEvent::Type type, QPointF docPos, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = c->fromDoc(docPos);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        const QString apply = QStringLiteral("Entrée valide la transformation ; Échap l’annule."),
                      bar = QStringLiteral("La barre d’espace donne accès aux outils de navigation.");
        const QString idle = apply + QLatin1Char('\n') + bar;
        const auto shown = [&] { return hint->isHidden() ? QString() : hint->text(); };
        // L'aide pendant un glisser de from, puis celle du repos au relâchement
        const auto during = [&](QPointF from, QPointF by, Qt::KeyboardModifiers mods = {}) {
            send(QEvent::MouseButtonPress, from, mods);
            const QString pressed = shown();
            send(QEvent::MouseMove, from + by, mods);
            const QString text = shown();
            send(QEvent::MouseButtonRelease, from + by, mods);
            return pressed == idle ? text : QStringLiteral("appui : ") + pressed;
        };
        const auto open = [&](const char* id) {
            if (c->isTransforming()) c->cancelTransform();
            QApplication::processEvents();
            w.command(QLatin1String(id))->trigger();
        };
        const auto line = [&](const char* start) { return QString::fromUtf8(start) + QLatin1Char(' ') + apply; };
        const QString rotate = line("Faites glisser pour faire pivoter la boîte.") + QLatin1Char('\n') + bar,
                      skew = line("Faites glisser pour incliner la boîte.") + QLatin1Char('\n') + bar,
                      scale = line("Faites glisser pour mettre la boîte à l’échelle depuis son coin."); // sans la barre d'espace
        open("edit.freeTransform");
        QVERIFY(c->isTransforming());
        QCOMPARE(shown(), idle);
        QCOMPARE(during({200, 200}, {20, 20}), scale);
        QCOMPARE(shown(), idle);
        open("edit.freeTransform");
        QCOMPARE(during({230, 150}, {0, 30}), rotate);
        open("edit.freeTransform");
        QCOMPARE(during({170, 170}, {10, 0}), QString()); // déplacement : l'outil Déplacement n'a pas d'aide
        open("edit.freeTransform");
        QCOMPARE(during({200, 150}, {10, 0}), QString()); // un côté
        open("edit.freeTransform");
        QCOMPARE(during({200, 200}, {10, 0}, Qt::ControlModifier), QString()); // un coin tordu
        for (const char* id : {"edit.transform.skew", "edit.transform.distort", "edit.transform.perspective"}) {
            open(id);
            QCOMPARE(during({200, 200}, {20, 0}), skew);
            open(id);
            QCOMPARE(during({200, 150}, {0, 20}), skew);
        }
        open("edit.transform.rotate");
        QCOMPARE(during({200, 200}, {0, 20}), rotate);
        open("edit.transform.scale");
        QCOMPARE(during({200, 200}, {20, 20}), scale);
        // La Déformation n'a pas d'aide ; la fermeture de la boîte rend celle de l'outil
        open("edit.transform.warp");
        QCOMPARE(shown(), QString());
        open("edit.freeTransform");
        QCOMPARE(shown(), idle);
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!c->isTransforming());
        QVERIFY(shown().contains(QStringLiteral("déplacement"))); // l'aide du Déplacement revient (PhotoCraft #25469)
        // Un texte ne se tord pas : Ctrl sur un coin incline la boîte (PhotoCraft #25351)
        img::TextContent t;
        t.text = "Texte";
        t.size = 40;
        t.m = {1, 0, 0, 1, 100, 200};
        const int text = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const img::Rect b = img::contentBounds(s->doc().layer(text));
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Free));
        const QRectF box = w.tools().transform.box;
        QVERIFY(!b.empty() && box.isValid());
        QCOMPARE(during(box.bottomRight(), {20, 20}, Qt::ControlModifier), QString());
        const TransformState& state = w.tools().transform;
        const auto went = [&](QPointF corner, QPointF by) { return QLineF(state.map(corner), corner + by).length() < 1.5; };
        QVERIFY(!state.quad);
        QVERIFY(went(box.bottomRight(), {20, 20}) && went(box.bottomLeft(), {20, 20}) && went(box.topLeft(), {}) && went(box.topRight(), {}));
        c->cancelTransform();
        // Avec un carré dans la même boîte : même inclinaison, le texte reste un texte
        s->addLayer();
        const int square = s->doc().active();
        s->doc().layer(square).pixels.fillRect({20, 20, 40, 40}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(20, 20, 40, 40));
        s->commit(QStringLiteral("Carré"));
        s->setActiveLayer(square);
        s->toggleLayerSelected(text);
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Free));
        const QRectF both = w.tools().transform.box;
        during(both.topLeft(), {30, 10}, Qt::ControlModifier);
        QVERIFY(!state.quad);
        QVERIFY(went(both.topLeft(), {30, 10}) && went(both.topRight(), {30, 10}) && went(both.bottomLeft(), {}) && went(both.bottomRight(), {}));
        c->commitTransform();
        QVERIFY(s->doc().layer(text).text);
    }

    // Transformer à nouveau avec l'arrière-plan, choisi ou lié à un autre calque : tous bougent, la sélection disparaît
    // (PhotoCraft #28318) ; la boîte, les rotations et les symétries le refusent (#28315)
    void transformAgainWithBackground()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 100, true);
        Session* s = c->session();
        s->addLayer();
        const int square = s->doc().active();
        s->doc().layer(square).pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 100, 100));
        s->commit(QStringLiteral("Carré"));
        QVERIFY(s->doc().hasBackground());
        // Une transformation à répéter : 30 pixels vers la droite
        QVERIFY(c->beginTransform());
        w.tools().transform.x += 30;
        c->commitTransform();
        QCOMPARE(int(s->doc().layer(square).pixelAt(45, 15).a), 255);
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        QString said;
        const auto warned = [&](const std::function<void()>& act) {
            said.clear();
            QTimer::singleShot(0, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    said = box->text();
                    box->accept();
                }
            });
            act();
            QApplication::processEvents();
            return said;
        };
        for (const bool linked : {false, true}) {
            if (linked) {
                s->setActiveLayer(square);
                s->toggleLayerSelected(0);
                s->toggleLinkLayers();
                s->setActiveLayer(square);
            } else {
                s->setActiveLayer(square);
                s->toggleLayerSelected(0);
                const int steps = s->history().index();
                QCOMPARE(warned([&] { w.turnLayerOrBox(img::Turn::FlipHorizontal); }), QStringLiteral("Symétrie impossible : le calque est verrouillé."));
                QCOMPARE(warned([&] { w.turnLayerOrBox(img::Turn::Rotate90Cw); }), QStringLiteral("Rotation impossible : le calque est verrouillé."));
                QVERIFY(warned([&] { run("edit.freeTransform"); }).contains(QStringLiteral("verrouillé")));
                QVERIFY(!c->isTransforming());
                QCOMPARE(s->history().index(), steps);
            }
            s->combineSelection(img::Mask::rect(100, 100, {0, 0, 50, 50}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            const int steps = s->history().index();
            run("edit.transform.again");
            QCOMPARE(s->history().index(), steps + 1);
            QVERIFY(!s->doc().hasBackground() && !s->doc().hasSelection());
            QCOMPARE(QString::fromStdString(s->doc().layer(0).name), QStringLiteral("Calque 0"));
            QCOMPARE(int(s->doc().layer(0).pixelAt(10, 80).a), 0);
            QCOMPARE(int(s->doc().layer(0).pixelAt(60, 80).a), 255);
            QCOMPARE(int(s->doc().layer(square).pixelAt(75, 15).a), 255);
            s->undo();
            QVERIFY(s->doc().hasBackground() && s->doc().hasSelection());
            s->undo();
        }
    }

    void infoPanelAndColorSampler()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 50, 80}, {255, 0, 0, 255});
        d.layer(0).pixels.fillRect({50, 0, 50, 80}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 100, 80));
        s->commit(QStringLiteral("Pinceau"));
        // Moyenne de la taille d'échantillonnage : à cheval sur la frontière, moitié rouge, moitié bleu
        QCOMPARE(*s->sampleColor({10, 10}, 1), QColor(255, 0, 0));
        const QColor mixed = *s->sampleColor({50, 10}, 2); // carré 3 × 3 : un tiers rouge
        QCOMPARE(mixed.red(), 85);
        QCOMPARE(mixed.blue(), 170);
        QVERIFY(!s->sampleColor({200, 10}, 1));
        // CMJN du panneau : le rouge pur, par le profil couché intégré (PhotoCraft)
        QCOMPARE(InfoPanel::cmyk(QColor(255, 0, 0)), (std::array<int, 4>{0, 95, 100, 0}));
        // Le pointeur sur l'image remplit le panneau
        auto* info = w.findChild<InfoPanel*>();
        QVERIFY(info);
        QTest::mouseMove(canvas, canvas->fromDoc({20.25, 30.25}).toPoint());
        QVERIFY(info->text().contains(QStringLiteral("255")));
        QVERIFY(info->text().contains(QStringLiteral("X : 20")) && info->text().contains(QStringLiteral("Y : 30")));
        // Mode de la seconde lecture (sa pipette) : Couleurs Lab ; gardé dans les réglages
        QCOMPARE(info->readoutMode(1), int(InfoPanel::Cmyk));
        info->setReadoutMode(1, InfoPanel::Lab);
        QVERIFY(info->text().contains(QStringLiteral("a :")));
        QCOMPARE(QSettings().value(QStringLiteral("info/readout2")).toInt(), int(InfoPanel::Lab));
        info->setReadoutMode(1, InfoPanel::Cmyk);
        QSettings().remove(QStringLiteral("info"));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            s->setSamplers({QPoint(5, 5), QPoint(20, 20)});
            QApplication::processEvents();
            info->resize(260, 330);
            info->grab().save(dir + QStringLiteral("/informations.png"));
            s->setSamplers({});
        }
        // Échantillonnage de couleur : deux points, l'un déplacé hors de l'image disparaît, Alt + clic en supprime un
        w.setTool(Tool::ColorSampler);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({10.25, 10.25}).toPoint());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({70.25, 10.25}).toPoint());
        QCOMPARE(s->samplers().size(), size_t(2));
        QCOMPARE(s->samplers()[1], QPoint(70, 10));
        QVERIFY(info->text().contains(QStringLiteral("#2")));
        // Poser, déplacer et supprimer sont chacun une étape, faite au relâchement (PhotoCraft #11728)
        const auto step = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        QCOMPARE(step(), QStringLiteral("Nouvel échantillonnage de couleur"));
        s->undo();
        QCOMPARE(s->samplers().size(), size_t(1));
        s->redo();
        QCOMPARE(s->samplers().size(), size_t(2));
        const int before = s->history().count();
        {
            // Menu du panneau Informations › Échantillonnages de couleur : décoché, les points se cachent dans le panneau
            // et la vue ; un nouveau point les remontre
            QMenu menu;
            w.panelMenuRows(QStringLiteral("info"), menu);
            QAction* samplers = menu.actions().value(0);
            QVERIFY(samplers && samplers->isEnabled() && samplers->isChecked());
            QCOMPARE(samplers->text(), QStringLiteral("Échantillonnages de couleur"));
            samplers->trigger();
            QVERIFY(!info->text().contains(QStringLiteral("#2")));
            QMenu again;
            w.panelMenuRows(QStringLiteral("info"), again);
            QVERIFY(!again.actions().value(0)->isChecked());
            again.actions().value(0)->trigger();
            QVERIFY(info->text().contains(QStringLiteral("#2")));
        }
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES")) {
            info->resize(260, 360);
            info->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/infos.png"));
        }
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({70.25, 10.25}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({80.25, 40.25}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({80.25, 40.25}).toPoint());
        QCOMPARE(s->samplers()[1], QPoint(80, 40));
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(step(), QStringLiteral("Faire glisser l'échantillonnage de couleur"));
        s->undo();
        QCOMPARE(s->samplers()[1], QPoint(70, 10));
        s->redo();
        QCOMPARE(s->samplers()[1], QPoint(80, 40));
        // Maj : le point garde sa rangée (ou sa colonne), selon le plus grand écart
        const auto shiftDrag = [&](QPointF from, QPointF to) {
            QTest::mousePress(canvas, Qt::LeftButton, Qt::ShiftModifier, canvas->fromDoc(from).toPoint());
            const QPointF at = canvas->fromDoc(to).toPoint();
            QMouseEvent move(QEvent::MouseMove, at, canvas->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, Qt::LeftButton, Qt::ShiftModifier, canvas->fromDoc(to).toPoint());
        };
        shiftDrag({80.25, 40.25}, {60.25, 50.25});
        QCOMPARE(s->samplers()[1], QPoint(60, 40));
        shiftDrag({60.25, 40.25}, {65.25, 60.25});
        QCOMPARE(s->samplers()[1], QPoint(60, 60));
        // Le pointeur sort, mais la contrainte horizontale maintient le point dans le document.
        shiftDrag({60.25, 60.25}, {20.25, 82.25});
        QCOMPARE(s->samplers().size(), size_t(2));
        QCOMPARE(s->samplers()[1], QPoint(20, 60));
        shiftDrag({20.25, 60.25}, {-9.75, 62.25});
        QCOMPARE(s->samplers().size(), size_t(1));
        s->setSamplers({QPoint(10, 10), QPoint(80, 40)});
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({80.25, 40.25}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({150.25, 40.25}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({150.25, 40.25}).toPoint());
        QCOMPARE(s->samplers().size(), size_t(1));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->fromDoc({10.25, 10.25}).toPoint());
        QVERIFY(s->samplers().empty());
        QCOMPARE(step(), QStringLiteral("Supprimer l'échantillonnage de couleur"));
        s->undo();
        QCOMPARE(s->samplers(), std::vector<QPoint>{QPoint(10, 10)});
        s->redo();
        // Pipette : Alt prélève l'arrière-plan ; Maj pose un point, que le glisser emmène sans quitter l'image, ou saisit
        // celui qui est sous le pointeur ; la couleur de premier plan ne change pas
        w.setTool(Tool::Eyedropper);
        w.tools().foreground = Qt::green;
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->fromDoc({10.25, 10.25}).toPoint());
        QCOMPARE(w.tools().background, QColor(255, 0, 0));
        QTest::mousePress(canvas, Qt::LeftButton, Qt::ShiftModifier, canvas->fromDoc({30.25, 10.25}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({60.25, 40.25}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({150.25, 40.25}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({150.25, 40.25}).toPoint());
        QCOMPARE(s->samplers().size(), size_t(1));
        QCOMPARE(s->samplers()[0], QPoint(60, 40));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, canvas->fromDoc({60.25, 40.25}).toPoint());
        QCOMPARE(s->samplers().size(), size_t(1));
        QCOMPARE(w.tools().foreground, QColor(Qt::green));
        s->setSamplers({});
        w.setTool(Tool::ColorSampler);
        // Gardés dans le fichier (comme dans les PSD) ; ils suivent le recadrage et les rotations
        s->setSamplers({QPoint(10, 20), QPoint(90, 70)});
        {
            const std::vector<uint8_t> bytes = img::encodeDocument(s->doc());
            img::Document back(1, 1);
            std::string error;
            QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
            QCOMPARE(back.samplers.size(), size_t(2));
            Session reopened(std::move(back), QStringLiteral("Ouvrir"));
            QCOMPARE(reopened.samplers()[1], QPoint(90, 70));
        }
        s->crop(QRect(5, 5, 60, 60), true, QStringLiteral("Recadrage"));
        QCOMPARE(s->samplers().size(), size_t(1)); // (90, 70) sort du cadre
        QCOMPARE(s->samplers()[0], QPoint(5, 15));
        s->turn(img::Turn::Rotate90Cw);
        QCOMPARE(s->samplers()[0], QPoint(60 - 1 - 15, 5));
        // La rotation et la symétrie de l'image retirent la sélection, dans le même état d'historique (PhotoCraft #30408)
        for (int k = 0; k < 6; ++k) {
            const img::Mask chosen = img::Mask::rect(60, 60, {10, 12, 20, 15});
            s->selectMask(chosen, QStringLiteral("Sélection"));
            const int before = s->history().index();
            if (k == 5) s->rotateImage(30, {}, img::Resample::Bicubic);
            else s->turn(std::array{img::Turn::Rotate180, img::Turn::Rotate90Cw, img::Turn::Rotate90Ccw, img::Turn::FlipHorizontal, img::Turn::FlipVertical}[size_t(k)]);
            QVERIFY2(!s->doc().hasSelection(), qPrintable(QString::number(k)));
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(s->canReselect());
            if (k == 5) { // la sélection revient dans la zone de travail agrandie
                s->reselect();
                QCOMPARE(s->doc().selection().bounds(), chosen.bounds());
                s->undo();
            }
            s->undo();
            QCOMPARE(s->doc().selection().bounds(), chosen.bounds());
            s->undo();
        }
        // Clic droit sur « #1 » du panneau Informations : son mode (Couleurs Web : hexadécimal), gardé dans le fichier
        QApplication::processEvents();
        auto* head = info->findChild<QLabel*>(QStringLiteral("sampler1"));
        QVERIFY(head);
        info->samplerChoice_ = InfoPanel::Web;
        emit head->customContextMenuRequested(QPoint(1, 1));
        QCOMPARE(s->samplerModes()[0], int(InfoPanel::Web));
        QCOMPARE(s->doc().samplers[0][2], int(InfoPanel::Web));
        QApplication::processEvents();
        QCOMPARE(InfoPanel::readout(QColor(255, 128, 0), InfoPanel::Web)[1].second, QStringLiteral("80"));
        QCOMPARE(InfoPanel::readout(QColor(255, 255, 255), InfoPanel::Gray)[0].second, QStringLiteral("0%"));
        {
            const auto k = InfoPanel::cmyk(Qt::black);
            QCOMPARE(InfoPanel::readout(QColor(0, 0, 0), InfoPanel::TotalInk)[0].second, QStringLiteral("%1%").arg(k[0] + k[1] + k[2] + k[3]));
        }
        QCOMPARE(InfoPanel::readout(QColor(255, 255, 255), InfoPanel::Lab)[0].second, QStringLiteral("100"));
        // Un recadrage garde le mode ; Supprimer (dernière entrée du menu) retire le point
        s->crop(QRect(0, 0, 50, 50), true, QStringLiteral("Recadrage"));
        QCOMPARE(s->samplerModes()[0], int(InfoPanel::Web));
        head = info->findChild<QLabel*>(QStringLiteral("sampler1"));
        QVERIFY(head);
        // Clic droit sur le point dans la vue : Supprimer, puis les modes
        {
            const QPointF at = QPointF(s->samplers()[0]) + QPointF(0.5, 0.5);
            const auto items = w.canvasContextItems(at);
            QVERIFY(items.size() > 3);
            QCOMPARE(items[0].label, QStringLiteral("Supprimer"));
            for (const auto& it : items)
                if (it.label == InfoPanel::readoutName(InfoPanel::Lab)) it.run();
            QCOMPARE(s->samplerModes()[0], int(InfoPanel::Lab));
            QApplication::processEvents();
            head = info->findChild<QLabel*>(QStringLiteral("sampler1"));
        }
        info->samplerChoice_ = InfoPanel::SamplerReadoutCount + InfoPanel::DepthCount;
        emit head->customContextMenuRequested(QPoint(1, 1));
        QVERIFY(s->samplers().empty());
        s->setSamplers({});
        // Doc : taille aplatie (50 × 50 après les recadrages)
        QCOMPARE(s->documentSizes().first, qint64(50 * 50 * 3));
    }

    // Informations et Histogramme dans le mode et la profondeur du document
    void infoPanelByMode()
    {
        const auto values = [](const img::Readout& r, int mode, int depth) {
            QStringList out;
            for (const auto& [name, value] : InfoPanel::readout(r, mode, depth)) out << name + value;
            return out.join(QLatin1Char(' '));
        };
        img::DocumentColor c;
        c.format = {img::ColorMode::Cmyk, img::SampleType::U16};
        const float ink[] = {0.1f, 0.2f, 0.5f, 0, 1};
        const img::Readout cmyk = img::readoutOf(c, ink);
        // Couleurs réelles : celles du mode
        QCOMPARE(values(cmyk, InfoPanel::Actual, InfoPanel::Bits8), QStringLiteral("C :10% M :20% J :50% N :0%"));
        QCOMPARE(values(cmyk, InfoPanel::Cmyk, InfoPanel::Bits16), QStringLiteral("C :3277 M :6554 J :16384 N :0"));
        QCOMPARE(values(cmyk, InfoPanel::TotalInk, InfoPanel::Bits8), QStringLiteral("TE :80%"));
        c.format = {img::ColorMode::Rgb, img::SampleType::F32};
        const float light[] = {1.5f, 0.25f, 0, 1};
        const img::Readout hdr = img::readoutOf(c, light);
        QCOMPARE(values(hdr, InfoPanel::Actual, InfoPanel::Bits32), QStringLiteral("R :1.5000 V :0.2500 B :0.0000"));
        QCOMPARE(values(hdr, InfoPanel::Rgb, InfoPanel::Bits8), QStringLiteral("R :255 V :137 B :0"));
        QCOMPARE(values(img::readoutOfRgb({1, 1, 1}), InfoPanel::Rgb, InfoPanel::Bits16), QStringLiteral("R :32768 V :32768 B :32768"));
        // « ! » : le bleu pur ne s'imprime pas
        QVERIFY(values(img::readoutOfRgb({0, 0, 1}), InfoPanel::Cmyk, InfoPanel::Bits8).endsWith(QLatin1Char('!')));
        QVERIFY(!values(img::readoutOfRgb({0.5f, 0.5f, 0.5f}), InfoPanel::Cmyk, InfoPanel::Bits8).contains(QLatin1Char('!')));
        c.format = {img::ColorMode::Lab, img::SampleType::U16};
        const float lab[] = {0.5f, 138 / 255.f, 118 / 255.f, 1};
        QCOMPARE(values(img::readoutOf(c, lab), InfoPanel::Actual, InfoPanel::Bits8), QStringLiteral("L :50 a :10 b :-10"));

        // Un point d'échantillonnage : son mode et son échelle, valeurs mesurées dans Photoshop par PhotoCraft (#11735)
        const auto point = [](const img::Readout& r, int mode, int range) {
            QStringList out;
            for (const auto& [name, value] : InfoPanel::samplerReadout(r, mode + range * img::Document::kSamplerRange)) out << value;
            return out.join(QLatin1Char(' '));
        };
        const img::Readout red = img::readoutOfRgb({220 / 255.f, 30 / 255.f, 30 / 255.f});
        for (const auto& [mode, range, expected] : {std::tuple{int(InfoPanel::Hsl), InfoPanel::Bits8, "0° 76% 49%"}, {int(InfoPanel::Hsb), InfoPanel::Bits16, "0° 86% 86%"},
                                                    {int(InfoPanel::Web), InfoPanel::Bits32, "DC 1E 1E"}, {int(InfoPanel::Gray), InfoPanel::Bits8, "66%"},
                                                    {int(InfoPanel::Gray), InfoPanel::Bits16, "11180"}, {int(InfoPanel::Rgb), InfoPanel::Bits8, "220 30 30"},
                                                    {int(InfoPanel::Actual), InfoPanel::Bits16, "28270 3855 3855"}, {int(InfoPanel::Rgb), InfoPanel::Bits32, "0.863 0.118 0.118"}})
            QCOMPARE(point(red, mode, range), QString::fromUtf8(expected));
        QCOMPARE(point(red, InfoPanel::Proof, InfoPanel::Bits8), point(red, InfoPanel::Cmyk, InfoPanel::Bits8));
        QCOMPARE(point(cmyk, InfoPanel::Actual, InfoPanel::Bits8), QStringLiteral("10% 20% 50% 0%"));
        // 32 bits : la lumière linéaire d'un document RVB ; un gris au-delà du blanc
        c.format = {img::ColorMode::Rgb, img::SampleType::F32};
        const float deep[] = {img::srgbToLinear(220 / 255.f), img::srgbToLinear(30 / 255.f), img::srgbToLinear(30 / 255.f), 1};
        QCOMPARE(point(img::readoutOf(c, deep), InfoPanel::Rgb, InfoPanel::Bits8), QStringLiteral("182 3 3"));
        c.format = {img::ColorMode::Grayscale, img::SampleType::F32};
        const float bright[] = {img::srgbToLinear(2.f), 1};
        QCOMPARE(point(img::readoutOf(c, bright), InfoPanel::Actual, InfoPanel::Bits32), QStringLiteral("2.000"));
        QCOMPARE(point(img::readoutOf(c, bright), InfoPanel::Actual, InfoPanel::Bits8), QStringLiteral("0%"));

        // Dans la fenêtre : un TIFF CMJN 16 bits
        img::FlatImage f;
        QVERIFY(f.allocate(40, 30, {img::ColorMode::Cmyk, img::SampleType::U16}));
        for (size_t i = 0; i < f.pixels(); ++i)
            for (int k = 0; k < 5; ++k) img::writeSample(f.at(i), f.format.sample, k, ink[k]);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("encres.tif"));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            const auto bytes = img::encodeTiff(f);
            file.write(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        }
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.openFile(path);
        Session* s = w.currentSession();
        QVERIFY(s);
        const auto v = s->sampleValues({5, 5}, 3);
        QVERIFY(v && std::abs(v->cmyk[2] - 0.5f) < 1e-4f && v->printable);
        s->setSamplers({QPoint(5, 5)});
        QApplication::processEvents();
        auto* info = w.findChild<InfoPanel*>();
        QVERIFY(info->text().contains(QStringLiteral("50%")));
        // L'échelle du panneau change la lecture du pointeur ; un point garde la sienne (PhotoCraft #11735)
        info->setDepth(InfoPanel::Bits16);
        QApplication::processEvents();
        QVERIFY(info->text().contains(QStringLiteral("50%")) && !info->text().contains(QStringLiteral("16384")));
        {
            InfoPanel::Sample under;
            under.color = v;
            info->setPointer(under);
            QVERIFY(info->text().contains(QStringLiteral("16384")));
            info->setPointer({});
        }
        info->setDepth(InfoPanel::Bits8);
        // Le bouton du point ouvre le même menu que le clic droit ; mode et échelle se choisissent à part
        {
            const auto choose = [&](int row) {
                QApplication::processEvents();
                auto* button = info->findChild<QToolButton*>(QStringLiteral("samplerReadout1"));
                QVERIFY(button);
                info->samplerChoice_ = row;
                button->click();
            };
            choose(InfoPanel::SamplerReadoutCount + InfoPanel::Bits16);
            QCOMPARE(s->samplerModes()[0], int(InfoPanel::Actual) + InfoPanel::Bits16 * img::Document::kSamplerRange);
            choose(6); // TSI, après TSL
            QCOMPARE(s->samplerModes()[0], int(InfoPanel::Hsl) + InfoPanel::Bits16 * img::Document::kSamplerRange);
            QApplication::processEvents();
            QCOMPARE(info->findChild<QToolButton*>(QStringLiteral("samplerReadout1"))->accessibleDescription(), QStringLiteral("Couleurs TSI"));
            choose(InfoPanel::SamplerReadoutCount + InfoPanel::Bits8);
            choose(0);
            QCOMPARE(s->samplerModes()[0], int(InfoPanel::Actual));
        }
        const QString line = info->findChild<QLabel*>(QStringLiteral("infoColor"))->text();
        QVERIFY2(line.endsWith(QStringLiteral("(CMJN/16 bits)")), qPrintable(line));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            info->resize(260, 330);
            info->grab().save(out + QStringLiteral("/informations-cmjn.png"));
        }
        auto* hist = w.findChild<HistogramPanel*>();
        hist->refreshNow();
        auto* channels = hist->findChild<QComboBox*>();
        QCOMPARE(channels->count(), 7);
        QCOMPARE(channels->itemText(4), QStringLiteral("Noir"));
        QCOMPARE(hist->histogram().channel(img::HistChannel::Black)[255], uint32_t(1200));
        QCOMPARE(hist->histogram().bins[3][127], uint32_t(1200));
        hist->setChannel(6); // Couleurs
        hist->grab();
        QSettings().remove(QStringLiteral("info"));
    }

    // Un glisser au bord de la vue la fait défiler, sans dépasser l'image (PhotoCraft)
    void edgeScrolling()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(4000, 4000, true);
        QTRY_VERIFY(canvas->width() > 200);
        canvas->zoomTo(1, QRectF(canvas->rect()).center());
        const auto left = [&] { return canvas->toDoc(QPointF(0, 0)).x(); };
        const QPoint middle = canvas->rect().center();
        const auto move = [&](QPoint p, Qt::KeyboardModifiers mods = {}) {
            QMouseEvent e(QEvent::MouseMove, QPointF(p), canvas->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(canvas, &e);
        };
        const QPoint past(canvas->width() + 18, middle.y() + 60); // loin dans la bande et au-delà
        w.setTool(Tool::RectMarquee);
        QTest::mousePress(canvas, Qt::LeftButton, {}, middle);
        move(middle + QPoint(40, 40));
        QVERIFY(!canvas->edgeScroll(0.1)); // loin du bord : rien
        move(past);
        double before = left();
        QVERIFY(canvas->edgeScroll(0.01));
        const double pace = left() - before;
        QVERIFY(pace > 1.2 && pace <= 24);
        move(past, Qt::ShiftModifier); // Maj : deux fois plus vite
        before = left();
        QVERIFY(canvas->edgeScroll(0.01));
        QVERIFY(std::abs(left() - before - 2 * pace) < 0.01);
        // La minuterie continue pointeur immobile, jusqu'au bord de l'image
        before = left();
        QTRY_VERIFY(left() > before + 50);
        for (int i = 0; i < 200; ++i) canvas->edgeScroll(0.1);
        QVERIFY(!canvas->edgeScroll(0.1));
        QVERIFY(canvas->toDoc(QPointF(canvas->width(), 0)).x() <= 4030);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, past);
        QVERIFY(canvas->session()->doc().hasSelection());
        // Le rectangle de zoom défile, pas le zoom dynamique (PhotoCraft #28540)
        canvas->zoomTo(1, QRectF(canvas->rect()).center());
        canvas->centerOn(QPointF(2000, 2000));
        w.setTool(Tool::Zoom);
        w.tools().zoomScrubby = false;
        QTest::mousePress(canvas, Qt::LeftButton, {}, middle);
        QVERIFY(!canvas->edgeScroll(0.1));
        move(past);
        before = left();
        QVERIFY(canvas->edgeScroll(0.01));
        QVERIFY(left() > before);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, past);
        w.tools().zoomScrubby = true;
        canvas->zoomTo(1, QRectF(canvas->rect()).center());
        canvas->centerOn(QPointF(2000, 2000));
        QTest::mousePress(canvas, Qt::LeftButton, {}, middle);
        move(QPoint(2, middle.y()));
        QVERIFY(!canvas->edgeScroll(0.1));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, QPoint(2, middle.y()));
        canvas->zoomTo(1, QRectF(canvas->rect()).center());
        canvas->centerOn(QPointF(2000, 2000));
        // La Main ne défile pas d'elle-même
        w.setTool(Tool::Hand);
        QTest::mousePress(canvas, Qt::LeftButton, {}, middle);
        move(QPoint(2, middle.y()));
        QVERIFY(!canvas->edgeScroll(0.1));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, QPoint(2, middle.y()));
    }

    void zoomTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* other = w.newDocument(300, 200, true);
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        const QPoint c = canvas->rect().center();

        // Paliers de Photoshop
        QCOMPARE(CanvasWidget::nextZoomStop(1, true), 2.0);
        QCOMPARE(CanvasWidget::nextZoomStop(1, false), 2.0 / 3);
        QCOMPARE(CanvasWidget::nextZoomStop(0.9, true), 1.0);
        QCOMPARE(CanvasWidget::nextZoomStop(8, true), 12.0);
        QCOMPARE(CanvasWidget::nextZoomStop(0.25, false), 1.0 / 6);
        QCOMPARE(CanvasWidget::nextZoomStop(16, true), 32.0);
        QCOMPARE(CanvasWidget::nextZoomStop(64, true), 128.0);
        QCOMPARE(CanvasWidget::nextZoomStop(0.01, false), 0.007);
        // Le petit côté garde deux pixels à l'écran, sans jamais empêcher la moitié
        canvas->zoomTo(1e-6, QPointF(c));
        QCOMPARE(canvas->zoom(), 2.0 / 300);
        QVERIFY(!canvas->grab().isNull());
        canvas->zoomTo(1e6, QPointF(c));
        QCOMPARE(canvas->zoom(), 128.0);
        QVERIFY(!canvas->grab().isNull());
        canvas->zoomTo(0.9, QPointF(c));
        w.command(QStringLiteral("view.zoomIn"))->trigger();
        QCOMPARE(canvas->zoom(), 1.0);
        w.command(QStringLiteral("view.zoomOut"))->trigger();
        QCOMPARE(canvas->zoom(), 2.0 / 3);
        // Zoom avant : grisé au plus grand zoom, actif dès qu'on s'en écarte ; le menu du clic droit le garde (PhotoCraft #32393)
        {
            QAction* in = w.command(QStringLiteral("view.zoomIn"));
            canvas->zoomTo(120, QPointF(c));
            QVERIFY(in->isEnabled());
            in->trigger();
            QCOMPARE(canvas->zoom(), 128.0);
            QVERIFY(!in->isEnabled());
            const Tool kept = w.tools().tool;
            w.setTool(Tool::Zoom);
            const auto rows = w.canvasContextItems({1, 1});
            const auto row = std::ranges::find_if(rows, [](const MainWindow::ContextItem& r) { return r.id == QLatin1String("view.zoomIn"); });
            QVERIFY(row != rows.end() && row->run && row->enabled);
            row->run();
            QCOMPARE(canvas->zoom(), 128.0);
            canvas->zoomTo(32, QPointF(c));
            QVERIFY(in->isEnabled());
            w.setTool(kept);
        }

        // Zoom dynamique (par défaut) : glisser vers la droite zoome, vers la gauche dézoome, autour du point appuyé
        w.setTool(Tool::Zoom);
        QVERIFY(w.tools().zoomScrubby);
        canvas->zoomActual();
        QTest::mousePress(canvas, Qt::LeftButton, {}, c);
        QTest::mouseMove(canvas, c + QPoint(20, 0));
        QTest::mouseMove(canvas, c + QPoint(170, 0));
        QVERIFY(canvas->zoom() > 1.9 && canvas->zoom() < 2.1);
        QTest::mouseMove(canvas, c + QPoint(-130, 0));
        QVERIFY(canvas->zoom() > 0.45 && canvas->zoom() < 0.55);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, c + QPoint(-130, 0));
        // Le point appuyé reste sous le pointeur (image plus grande que la vue)
        canvas->zoomTo(4, QPointF(c));
        const QPoint p = c + QPoint(100, 50);
        const QPointF pressed = canvas->toDoc(QPointF(p));
        QTest::mousePress(canvas, Qt::LeftButton, {}, p);
        QTest::mouseMove(canvas, p + QPoint(20, 0));
        QTest::mouseMove(canvas, p + QPoint(170, 0));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, p + QPoint(170, 0));
        QVERIFY(canvas->zoom() > 7.5);
        QVERIFY(QLineF(canvas->toDoc(QPointF(p)), pressed).length() < 0.5);

        // Bouton maintenu sans bouger (« Zoom animé ») : zoom continu, et pas de palier au relâcher
        canvas->zoomActual();
        QTest::mousePress(canvas, Qt::LeftButton, {}, c);
        QTest::qWait(700);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, c);
        QVERIFY(canvas->zoom() > 1.05);
        QVERIFY(canvas->zoom() != 2.0);

        // Sans zoom dynamique : le rectangle tracé remplit la vue ; avec le zoom dynamique, Maj la remplit
        for (bool shift : {false, true}) {
            w.tools().zoomScrubby = shift;
            canvas->zoomActual();
            const QPoint a = canvas->fromDoc({100, 100}).toPoint(), b = canvas->fromDoc({200, 150}).toPoint();
            const Qt::KeyboardModifiers mods = shift ? Qt::ShiftModifier : Qt::NoModifier;
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            QTest::mouseMove(canvas, (a + b) / 2);
            QTest::mouseMove(canvas, b);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, b);
            QVERIFY(std::abs(canvas->zoom() - (shift ? std::max(canvas->width() / 100.0, canvas->height() / 50.0) : std::min(canvas->width() / 100.0, canvas->height() / 50.0))) < 0.05);
            QVERIFY(QLineF(canvas->toDoc(QRectF(canvas->rect()).center()), QPointF(150, 125)).length() < 1);
        }
        w.tools().zoomScrubby = true;

        // « Zoomer sur le point cliqué » : le point cliqué vient au centre
        w.tools().zoomClickedToCenter = true;
        canvas->zoomTo(4, QPointF(c));
        const QPoint aside = canvas->fromDoc({170, 130}).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, aside);
        QCOMPARE(canvas->zoom(), 5.0);
        QVERIFY(QLineF(canvas->toDoc(QRectF(canvas->rect()).center()), QPointF(170, 130)).length() < 1);
        w.tools().zoomClickedToCenter = false;

        // « Zoom toutes fenêtres » : l'autre document est multiplié par le même facteur
        w.tools().zoomAllWindows = true;
        canvas->zoomActual();
        other->zoomTo(0.5, QPointF(other->rect().center()));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, c);
        QCOMPARE(other->zoom(), other->awaitsFit() ? 0.5 : 1.0);
        const double kept = other->zoom();
        w.tools().zoomAllWindows = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, c);
        QCOMPARE(canvas->zoom(), 3.0);
        QCOMPARE(other->zoom(), kept);

        // Outil Zoom momentané : Ctrl + Espace zoome, Alt + Espace dézoome, sans changer d'outil
        w.setTool(Tool::Brush);
        canvas->zoomActual();
        QTest::keyPress(canvas, Qt::Key_Space);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, c);
        QCOMPARE(canvas->zoom(), 2.0);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, c);
        QCOMPARE(canvas->zoom(), 1.0);
        QTest::keyRelease(canvas, Qt::Key_Space);
        QCOMPARE(w.tools().tool, Tool::Brush);

        // Plein écran : l'image couvre toute la vue
        w.setTool(Tool::Zoom);
        auto* fill = [&] {
            for (auto* b : w.findChildren<QPushButton*>())
                if (b->text() == QStringLiteral("Remplir l'écran") && b->isVisible()) return b;
            return static_cast<QPushButton*>(nullptr);
        }();
        QVERIFY(fill && fill->isEnabled());
        fill->click();
        QCOMPARE(canvas->zoom(), std::max(canvas->openArea().width() / 400.0, canvas->openArea().height() / 300.0));
        const QRectF area(canvas->toDoc(canvas->openArea().topLeft()), canvas->toDoc(canvas->openArea().bottomRight()));
        QVERIFY(area.width() <= 400.5 && area.height() <= 300.5);

        // Main avec « Défilement de toutes les fenêtres » (ou Maj) : l'autre document, s'il est montré, défile d'autant de pixels
        // de son image, quel que soit son zoom (PhotoCraft #9144)
        w.command(QStringLiteral("window.arrange.twoUpVertical"))->trigger();
        QTest::qWait(300);
        QVERIFY(other->isVisible());
        canvas->zoomTo(4, QRectF(canvas->rect()).center());
        auto* scrollAll = w.findChild<QCheckBox*>(QStringLiteral("handScrollAll"));
        QVERIFY(scrollAll);
        w.setTool(Tool::Hand);
        other->zoomTo(8, QRectF(other->rect()).center()); // plus grande que sa vue : elle peut défiler
        for (bool shift : {false, true}) {
            w.tools().handScrollAll = !shift;
            const QPointF before = other->toDoc(QPointF(other->rect().center()));
            const Qt::KeyboardModifiers mods = shift ? Qt::ShiftModifier : Qt::NoModifier;
            QTest::mousePress(canvas, Qt::LeftButton, mods, c);
            QMouseEvent move(QEvent::MouseMove, QPointF(c + QPoint(40, 0)), canvas->mapToGlobal(QPointF(c + QPoint(40, 0))), Qt::NoButton,
                             Qt::LeftButton, mods); // QTest::mouseMove n'a pas de touches de modification
            QCoreApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, Qt::LeftButton, shift ? Qt::ShiftModifier : Qt::NoModifier, c + QPoint(40, 0));
            const QPointF after = other->toDoc(QPointF(other->rect().center()));
            QVERIFY(std::abs((before.x() - after.x()) * canvas->zoom() - 40) < 1);
        }
        w.tools().handScrollAll = false;
        const QPointF still = other->toDoc(QPointF(other->rect().center()));
        QTest::mousePress(canvas, Qt::LeftButton, {}, c);
        QTest::mouseMove(canvas, c + QPoint(40, 0));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, c + QPoint(40, 0));
        QCOMPARE(other->toDoc(QPointF(other->rect().center())), still);
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();

        // Les cases de la barre d'options suivent les réglages et les règlent
        auto* scrubby = w.findChild<QCheckBox*>(QStringLiteral("zoomScrubby"));
        QVERIFY(scrubby && scrubby->isEnabled() && scrubby->isChecked());
        scrubby->setChecked(false);
        QVERIFY(!w.tools().zoomScrubby);
        scrubby->setChecked(true);

        // Double-clic sur l'outil Zoom : 100 % ; sur la Main : taille écran
        canvas->zoomTo(3, QPointF(c));
        emit w.toolBox()->toolDoubleClicked(Tool::Zoom);
        QCOMPARE(canvas->zoom(), 1.0);
        emit w.toolBox()->toolDoubleClicked(Tool::Hand);
        QVERIFY(canvas->zoom() * 400 <= canvas->openArea().width() && canvas->zoom() * 300 <= canvas->openArea().height());
    }

    void navigatorZoomBox()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        auto* c = w.newDocument(800, 600, true);
        QTRY_VERIFY(c->width() > 500);
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        auto* nav = w.findChild<NavigatorPanel*>();
        QVERIFY(nav && nav->isVisible());
        auto* proxy = nav->findChild<QWidget*>(QStringLiteral("navigatorPreview"));
        QVERIFY(proxy);
        const QRectF t = nav->thumbnailRect();
        QVERIFY(t.width() > 100 && t.height() > 80);
        const double s = t.width() / 800;
        const auto doc = [&](QPointF p) { return (p - t.topLeft()) / s; };
        const auto center = [&] {
            const auto view = c->visibleDocArea();
            return (view[0] + view[2]) / 2;
        };
        const int steps = c->session()->history().index();
        const QPoint a = t.center().toPoint() + QPoint(36, 20), b = t.center().toPoint() - QPoint(44, 35);
        const auto draw = [&] {
            QTest::mousePress(proxy, Qt::LeftButton, Qt::ControlModifier, a);
            QMouseEvent move(QEvent::MouseMove, QPointF(b), proxy->mapToGlobal(QPointF(b)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(proxy, &move);
        };
        // Le rectangle provisoire ne déplace pas la vue. Échap l'annule sans fermer le volet.
        const auto before = c->visibleDocArea();
        const auto image = proxy->grab().toImage();
        draw();
        QCOMPARE(c->visibleDocArea(), before);
        QVERIFY(proxy->grab().toImage() != image);
        QTest::keyClick(proxy, Qt::Key_Escape);
        QTest::mouseRelease(proxy, Qt::LeftButton, {}, b);
        QVERIFY(nav->isVisible());
        QCOMPARE(c->visibleDocArea(), before);
        QCOMPARE(proxy->grab().toImage(), image);

        // Même si Ctrl reste enfoncée et que l'outil Recadrage garde le clavier.
        w.setTool(Tool::Crop);
        c->setFocus();
        draw();
        QTest::keyClick(c, Qt::Key_Escape, Qt::ControlModifier);
        QTest::mouseRelease(proxy, Qt::LeftButton, {}, b);
        QVERIFY(nav->isVisible());
        QCOMPARE(c->visibleDocArea(), before);
        w.setTool(Tool::Move);

        // Tracé à rebours, Ctrl relâchée avant la souris.
        draw();
        QTest::mouseRelease(proxy, Qt::LeftButton, {}, b);
        const QRectF box(doc(b), doc(a));
        QCOMPARE(c->zoom(), std::min(c->width() / box.width(), c->height() / box.height()));
        QVERIFY(QLineF(center(), box.center()).length() < 1e-6);
        c->zoomTo(8, QRectF(c->viewRect()).center()); // un cadre assez petit pour cliquer à côté
        const double zoom = c->zoom();
        QTest::mouseClick(proxy, Qt::LeftButton, {}, a);
        QCOMPARE(c->zoom(), zoom);
        QVERIFY(QLineF(center(), doc(a)).length() < 1e-6);
        QTest::mouseClick(proxy, Qt::LeftButton, Qt::ControlModifier, b);
        QCOMPARE(c->zoom(), CanvasWidget::nextZoomStop(zoom, true));
        QVERIFY(QLineF(center(), doc(b)).length() < 1e-6);

        // La marge seule ne fait rien. Un tracé qui la traverse s'arrête au bord du document.
        const auto after = c->visibleDocArea();
        QTest::mouseClick(proxy, Qt::LeftButton, Qt::ControlModifier, QPoint(1, 1));
        QCOMPARE(c->visibleDocArea(), after);
        c->setPixelAspect(1.5, true);
        c->setViewAngle(90);
        c->setViewFlipped(true);
        QTest::mousePress(proxy, Qt::LeftButton, Qt::ControlModifier, a);
        QTest::mouseRelease(proxy, Qt::LeftButton, {}, QPoint(1, 1));
        QCOMPARE(c->zoom(), std::min(c->width() / doc(a).y(), c->height() / (1.5 * doc(a).x())));
        QVERIFY(QLineF(center(), doc(a) / 2).length() < 1e-6);
        QCOMPARE(c->session()->history().index(), steps);
        // Un geste commencé sur l'ancien document ne doit pas se terminer sur le nouveau.
        draw();
        auto* other = w.newDocument(500, 300, true);
        const auto otherView = other->visibleDocArea();
        QTest::mouseRelease(proxy, Qt::LeftButton, {}, b);
        QCOMPARE(other->visibleDocArea(), otherView);
    }

    void navigatorColors()
    {
        QSettings().remove(QStringLiteral("navigator"));
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("navigator")); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(640, 480, true);
        QTRY_VERIFY(c->width() > 500);
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        auto* nav = w.findChild<NavigatorPanel*>();
        QVERIFY(nav && nav->isVisible());
        c->zoomToRect(QRectF(200, 150, 200, 120));
        const auto hasFrame = [](NavigatorPanel* panel, QColor color) {
            const QImage view = panel->findChild<QWidget*>(QStringLiteral("navigatorPreview"))->grab().toImage();
            for (int y = 0; y < view.height(); ++y)
                for (int x = 0; x < view.width(); ++x)
                    if (view.pixelColor(x, y) == color) return true;
            return false;
        };
        const QColor red(255, 84, 84), blue(84, 160, 255), custom(15, 200, 157);
        QVERIFY(hasFrame(nav, red));
        QMenu menu;
        w.panelMenuRows(QStringLiteral("navigator"), menu);
        QCOMPARE(menu.actions().size(), 1);
        auto* options = menu.actions().first();
        QCOMPARE(options->text(), QStringLiteral("Options de panneau…"));
        // Depuis la colonne d'icônes, le même menu est accessible sur la vignette elle-même.
        auto* proxy = nav->findChild<QWidget*>(QStringLiteral("navigatorPreview"));
        QVERIFY(proxy);
        const auto view = c->visibleDocArea();
        QTimer::singleShot(0, &w, [&] {
            auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            QVERIFY(popup);
            popup->close();
            QCOMPARE(popup->actions().size(), 1);
            QCOMPARE(popup->actions().first()->text(), options->text());
        });
        const QPoint pos = nav->thumbnailRect().topLeft().toPoint() + QPoint(8, 8);
        QTest::mouseClick(proxy, Qt::RightButton, {}, pos);
        QContextMenuEvent context(QContextMenuEvent::Mouse, pos, proxy->mapToGlobal(pos));
        QApplication::sendEvent(proxy, &context);
        QCOMPARE(c->visibleDocArea(), view);
        const auto edit = [&](bool accept) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* combo = dlg->findChild<QComboBox*>();
                QVERIFY(combo && combo->count() == 9);
                QCOMPARE(combo->currentIndex(), 0);
                QCOMPARE(combo->itemText(5), QStringLiteral("Bleu"));
                combo->setCurrentIndex(5);
                QVERIFY(hasFrame(nav, blue));
                if (!accept) {
                    QTest::keyClick(dlg, Qt::Key_Escape);
                    QVERIFY(!dlg->isVisible());
                    return;
                }
                auto* cancel = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel);
                QTest::mouseClick(cancel, Qt::LeftButton, Qt::AltModifier);
                QTest::keyRelease(dlg, Qt::Key_Alt);
                QVERIFY(dlg->isVisible() && hasFrame(nav, red));
                QCOMPARE(combo->currentIndex(), 0);
                combo->setCurrentIndex(5);
                const auto pick = [&](bool ok) {
                    QTimer::singleShot(0, dlg, [&] {
                        auto* picker = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                        QVERIFY(picker);
                        if (ok) {
                            picker->setColor(custom);
                            picker->accept();
                        } else picker->reject();
                    });
                    combo->setCurrentIndex(8);
                    emit combo->activated(8);
                };
                pick(false);
                QCOMPARE(combo->currentIndex(), 5);
                QVERIFY(hasFrame(nav, blue));
                pick(true);
                pick(false); // rouvrir le sélecteur sur « Personnalisée… » puis l'annuler
                QCOMPARE(combo->currentIndex(), 8);
                QVERIFY(hasFrame(nav, custom));
                dlg->accept();
            });
            options->trigger();
        };
        edit(false);
        QVERIFY(nav->isVisible() && hasFrame(nav, red));
        edit(true);
        QVERIFY(hasFrame(nav, custom));
        NavigatorPanel reopened;
        reopened.resize(260, 260);
        reopened.setCanvas(c);
        reopened.show();
        QVERIFY(hasFrame(&reopened, custom));
    }

    void navigatorTransform()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 240, true);
        QTRY_VERIFY(canvas->width() > 400);
        w.setTool(Tool::Move);
        auto* s = canvas->session();
        auto& doc = s->doc();
        s->addLayer();
        const int moving = doc.active();
        doc.layer(moving).pixels.fillRect({20, 50, 100, 140}, {255, 0, 0, 255});
        s->addLayer();
        doc.activeLayer()->pixels.fillRect({190, 0, 40, 240}, {0, 0, 255, 255});
        doc.activeLayer()->pixels.fillRect({150, 0, 30, 240}, {0, 0, 128, 128});
        s->setActiveLayer(moving);
        s->commit(QStringLiteral("Deux bandes"));
        const int history = s->history().index();
        const auto snapshot = s->render();
        auto* command = w.command(QStringLiteral("window.panel.navigator"));
        command->trigger();
        auto* nav = w.findChild<NavigatorPanel*>();
        QTRY_VERIFY(nav && nav->isVisible());
        auto* proxy = nav->findChild<QWidget*>(QStringLiteral("navigatorPreview"));
        QVERIFY(proxy);
        const auto seen = [&](int x) {
            const auto view = proxy->grab().toImage();
            const QRectF rect = nav->thumbnailRect();
            return view.pixelColor((QPointF(rect.left() + rect.width() * x / 400., rect.center().y()) * view.devicePixelRatio()).toPoint());
        };
        const QColor red(Qt::red), white(Qt::white), blue(Qt::blue);
        QTRY_COMPARE(seen(70), red);
        const QColor translucent = seen(165);
        QCOMPARE(translucent, snapshot.pixelColor(165, 120));
        QVERIFY(canvas->beginTransform());
        const auto at = [&](int x) { return canvas->fromDoc({double(x), 100}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, at(55));
        QTest::mouseMove(canvas, at(175));
        QTRY_COMPARE(seen(145), red); // avant même de relâcher la souris
        QCOMPARE(seen(70), white);
        QCOMPARE(seen(210), blue);
        QCOMPARE(seen(165), QColor(127, 0, 128));
        QTest::mouseMove(canvas, at(295));
        QTRY_COMPARE(seen(320), red);
        QCOMPARE(seen(165), translucent); // le calque supérieur n’est composé qu’une fois
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, at(295));
        auto* width = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformWidth"));
        QVERIFY(width);
        QCOMPARE(seen(275), red);
        width->setValue(40);
        QTRY_COMPARE(seen(275), white); // saisie dans la barre d'options
        QCOMPARE(seen(310), red);
        QCOMPARE(s->history().index(), history);
        canvas->cancelTransform();
        QTRY_COMPARE(seen(70), red);
        QCOMPARE(seen(320), white);
        QCOMPARE(s->render(), snapshot);
        QCOMPARE(s->history().index(), history);

        // Réouverture pendant le geste, puis validation et annulation par l'historique.
        command->trigger();
        QTRY_VERIFY(!nav->isVisible());
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Distort));
        for (auto& corner : *w.tools().transform.quad) corner.rx() += 240;
        canvas->warpChanged();
        command->trigger();
        QTRY_VERIFY(nav->isVisible());
        QTRY_COMPARE(seen(320), red);
        QCOMPARE(seen(70), white);
        canvas->commitTransform();
        QCOMPARE(s->history().index(), history + 1);
        QCOMPARE(s->render().pixelColor(320, 120), red);
        s->undo();
        QTRY_COMPARE(seen(70), red);
        QCOMPARE(seen(320), white);

        // La grille se déplace avec les pixels, sans ses poignées dans la vignette.
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Warp));
        auto& warp = w.tools().transform.warp;
        QVERIFY(warp && warp->mesh);
        for (auto& point : warp->mesh->points) point[0] += 240;
        canvas->warpChanged();
        QTRY_COMPARE(seen(320), red);
        QCOMPARE(seen(70), white);
        canvas->cancelTransform();
        QTRY_COMPARE(seen(70), red);
    }

    void navigatorPanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* nav = w.findChild<NavigatorPanel*>();
        QVERIFY(nav);
        nav->resize(260, 260);
        // Le curseur suit le zoom de la vue, et le règle
        canvas->zoomTo(4, QRectF(canvas->rect()).center());
        QVERIFY(std::abs(nav->sliderZoom() - 4) < 0.05);
        QCOMPARE(NavigatorPanel::sliderFromZoom(NavigatorPanel::zoomFromSlider(500)), 500);
        // Un clic dans la vignette centre la vue sur ce point du document
        const QRectF t = nav->thumbnailRect();
        QVERIFY(!t.isEmpty());
        nav->clickThumbnail(t.topLeft() + QPointF(t.width() * 0.25, t.height() * 0.5));
        const QPolygonF area = canvas->visibleDocArea();
        const QPointF centre = (area[0] + area[2]) / 2;
        QVERIFY(std::abs(centre.x() - 100) < 2 && std::abs(centre.y() - 150) < 2);
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES")) {
            canvas->session()->doc().layer(0).pixels.fillRect({0, 0, 200, 300}, {200, 60, 60, 255});
            canvas->session()->notifyPixels(QRect(0, 0, 400, 300));
            QTest::qWait(300);
            nav->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/navigation.png"));
        }
        // La vignette suit l'image
        canvas->session()->doc().layer(0).pixels.fillRect({0, 0, 400, 300}, {0, 0, 255, 255});
        canvas->session()->notifyPixels(QRect(0, 0, 400, 300));
        QTRY_COMPARE(canvas->session()->thumbnail(64).pixelColor(10, 10), QColor(0, 0, 255));
    }

    void swatchMove()
    {
        auto& store = SwatchStore::instance();
        const auto initial = store.groups();
        const auto restore = qScopeGuard([&] { store.setGroups(initial); });
        auto ink = img::SwatchEntry::make("Encre", img::SwatchColor::cmyk(0.1f, 0.3f, 0.5f, 0.2f));
        ink.kind = img::SwatchKind::Spot;
        const auto sky = img::SwatchEntry::make("Ciel", img::SwatchColor::rgb(0, 0, 1));
        const auto sea = img::SwatchEntry::make("Mer", img::SwatchColor::rgb(0, 1, 1));
        const auto sun = img::SwatchEntry::make("Soleil", img::SwatchColor::rgb(1, 1, 0));
        store.setGroups({{"Studio", {ink, sky, sea}}, {"Dehors", {sun}}, {"Vide", {}}});
        QSignalSpy writes(&store, &SwatchStore::changed);
        QCOMPARE(store.moveSwatch(0, 0, 0, 1), 0);
        QCOMPARE(store.moveSwatch(-1, 0, 0, 0), -1);
        QCOMPARE(store.moveSwatch(0, 3, 0, 0), -1);
        QCOMPARE(store.moveSwatch(0, 1, 1, 2), -1);
        QCOMPARE(store.moveGroup(1, 4), -1);
        QCOMPARE(store.moveGroup(1, 2), 1);
        QCOMPARE(writes.count(), 0);
        ToolState tools;
        tools.foreground = Qt::red;
        SwatchesPanel panel(&tools);
        panel.resize(260, 260);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* grid = panel.findChild<QWidget*>(QStringLiteral("swatchGrid"));
        auto* search = panel.findChild<QLineEdit*>(QStringLiteral("swatchSearch"));
        QVERIFY(grid && search);
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(grid, Qt::LeftButton, {}, from);
            QMouseEvent move(QEvent::MouseMove, to, grid->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(grid, &move);
        };
        const auto release = [&](QPoint to) { QTest::mouseRelease(grid, Qt::LeftButton, {}, to); };
        drag({13, 35}, {55, 35});
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            panel.grab().save(dir + QStringLiteral("/deplacer-nuance.png"));
        release({55, 35});
        QCOMPARE(store.groups().front().entries, (std::vector<img::SwatchEntry>{sky, sea, ink}));
        QCOMPARE(panel.selected().index, 2);
        QCOMPARE(writes.count(), 1);
        panel.setCollapsed(1, true);
        drag({49, 35}, {60, 59});
        release({60, 59});
        QVERIFY(!panel.collapsed(1));
        QCOMPARE(store.groups()[1].entries, (std::vector<img::SwatchEntry>{sun, ink}));
        QCOMPARE(panel.selected().group, 1);
        QCOMPARE(panel.selected().index, 1);
        drag({31, 79}, {6, 35});
        release({6, 35});
        QCOMPARE(store.groups().front().entries.front(), ink);
        drag({13, 35}, {53, 102});
        release({53, 102});
        QCOMPARE(store.groups()[2].entries.front(), ink);
        QCOMPARE(writes.count(), 4);
        QCOMPARE(tools.foreground, QColor(Qt::red));
        drag({66, 14}, {55, 109});
        release({55, 109});
        QCOMPARE(store.groups()[2].name, std::string("Studio"));
        QCOMPARE(panel.selected().group, 2);
        QCOMPARE(panel.selected().index, -1);
        QVERIFY(!panel.collapsed(2));
        QCOMPARE(writes.count(), 5);
        const auto reordered = store.groups();
        drag({13, 35}, {13, 79});
        QTest::keyClick(grid, Qt::Key_Escape);
        release({13, 79});
        drag({13, 35}, {300, 30});
        release({300, 30});
        search->setText(QStringLiteral("Studio"));
        drag({13, 35}, {38, 35});
        release({38, 35});
        QCOMPARE(store.groups(), reordered);
        QCOMPARE(writes.count(), 5);
        search->clear();
        drag({13, 35}, {13, 79});
        store.setGroups({{"Autre", {ink, sea}}});
        release({13, 79});
        QCOMPARE(writes.count(), 6);
        QCOMPARE(store.groups().front().entries.front(), ink);
    }

    void swatchRename()
    {
        SwatchStore& store = SwatchStore::instance();
        const auto initial = store.groups();
        const auto restore = qScopeGuard([&] { store.setGroups(initial); });
        const auto sky = img::SwatchEntry::make("Ciel", img::SwatchColor::rgb(0, 0, 1));
        const auto sea = img::SwatchEntry::make("Mer", img::SwatchColor::rgb(0, 1, 1));
        store.setGroups({{"Bleus", {sky, sea}}, {"Verts", {}}});
        ToolState tools;
        SwatchesPanel panel(&tools);
        panel.resize(260, 200);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* grid = panel.findChild<QWidget*>(QStringLiteral("swatchGrid"));
        auto* search = panel.findChild<QLineEdit*>(QStringLiteral("swatchSearch"));
        auto* editor = panel.findChild<QLineEdit*>(QStringLiteral("swatchName"));
        QVERIFY(grid && search && editor);
        QTest::mouseDClick(grid, Qt::LeftButton, {}, QPoint(31, 35));
        QVERIFY(editor->isVisible());
        QCOMPARE(editor->selectedText(), QStringLiteral("Mer"));
        editor->setText(QStringLiteral("Océan"));
        QTest::keyClick(editor, Qt::Key_Escape);
        QVERIFY(!editor->isVisible());
        QCOMPARE(store.groups().front().entries[1].name, sea.name);
        QTest::keyClick(grid, Qt::Key_F2);
        QVERIFY(editor->hasFocus());
        editor->setText(QStringLiteral(" Ciel "));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(store.groups().front().entries[1].name, std::string("Ciel 2"));
        QCOMPARE(panel.selected().index, 1);
        QCOMPARE(panel.swatch(1), QColor(Qt::cyan));
        QTest::keyClick(grid, Qt::Key_F2);
        editor->setText(QStringLiteral("  "));
        search->setFocus();
        QVERIFY(!editor->isVisible());
        QCOMPARE(store.groups().front().entries[1].name, std::string("Ciel 2"));
        panel.setCollapsed(0, true);
        panel.select({0, -1});
        grid->setFocus();
        QTest::keyClick(grid, Qt::Key_F2);
        QCOMPARE(editor->selectedText(), QStringLiteral("Bleus"));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            panel.grab().save(dir + QStringLiteral("/nom-groupe.png"));
        editor->setText(QStringLiteral("Verts"));
        search->setFocus();
        QCOMPARE(store.groups().front().name, std::string("Verts 1"));
        QVERIFY(panel.collapsed(0));
        search->setText(QStringLiteral("Ciel 2"));
        QTest::mouseDClick(grid, Qt::LeftButton, {}, QPoint(13, 35));
        QCOMPARE(editor->selectedText(), QStringLiteral("Ciel 2"));
        editor->setText(QStringLiteral("Lagon"));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(store.groups().front().entries[1].name, std::string("Lagon"));
        QCOMPARE(panel.selected().group, -1);
        search->clear();
        QVERIFY(panel.collapsed(0));
        // Une autre fenêtre remplace la bibliothèque pendant la saisie.
        QTest::mouseDClick(grid, Qt::LeftButton, {}, QPoint(55, 14));
        QVERIFY(editor->isVisible());
        editor->setText(QStringLiteral("Ancien"));
        store.setGroups({{"Neuf", {sea}}});
        QVERIFY(!editor->isVisible());
        QCOMPARE(store.groups().front().name, std::string("Neuf"));
    }

    void swatchSearch()
    {
        SwatchStore& store = SwatchStore::instance();
        const auto initial = store.groups();
        const auto restore = qScopeGuard([&] { store.setGroups(initial); });
        const auto red = img::SwatchEntry::make("Carmine", img::SwatchColor::rgb(1, 0, 0));
        const auto blue = img::SwatchEntry::make("Bleu nuit", img::SwatchColor::rgb(0, 0, 1));
        const auto green = img::SwatchEntry::make("Forêt", img::SwatchColor::rgb(0, 1, 0));
        store.setGroups({{"Chauds", {red}}, {"Paysage", {blue, green}}});
        ToolState tools;
        SwatchesPanel panel(&tools);
        panel.resize(260, 200);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* grid = panel.findChild<QWidget*>(QStringLiteral("swatchGrid"));
        auto* search = panel.findChild<QLineEdit*>(QStringLiteral("swatchSearch"));
        auto* remove = panel.findChild<QToolButton*>(QStringLiteral("swatchDelete"));
        QVERIFY(grid && search && remove);
        const QPoint first(13, 35);
        panel.setCollapsed(1, true);
        search->setText(QStringLiteral("  FORÊT "));
        QVERIFY(!panel.collapsed(1));
        QTest::mouseClick(grid, Qt::LeftButton, {}, first);
        QCOMPARE(tools.foreground, QColor(Qt::green));
        QCOMPARE(panel.selected().group, 1);
        QCOMPARE(panel.selected().index, 1);
        QVERIFY(remove->isEnabled());
        search->setText(QStringLiteral("inconnu"));
        QCOMPARE(panel.selected().group, -1);
        QVERIFY(!remove->isEnabled());
        QTest::mouseClick(grid, Qt::LeftButton, {}, first);
        QTest::keyClick(grid, Qt::Key_Delete);
        QCOMPARE(store.count(), 3);
        search->setText(QStringLiteral("pays"));
        QTest::mouseClick(grid, Qt::LeftButton, Qt::AltModifier, first);
        QCOMPARE(tools.background, QColor(Qt::blue));
        QCOMPARE(tools.foreground, QColor(Qt::green));
        QTest::mouseClick(grid, Qt::LeftButton, {}, first + QPoint(18, 0));
        QCOMPARE(panel.selected().index, 1);
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            panel.grab().save(dir + QStringLiteral("/recherche-nuancier.png"));
        QTest::mouseClick(grid, Qt::LeftButton, {}, QPoint(12, 14));
        QVERIFY(panel.collapsed(1));
        QVERIFY(!remove->isEnabled());
        QTest::keyClick(grid, Qt::Key_Delete);
        QCOMPARE(store.count(), 3);
        search->setText(QStringLiteral("#00ff00"));
        QTest::mouseClick(grid, Qt::LeftButton, {}, first);
        QCOMPARE(panel.selected().index, 1);
        search->setText(QStringLiteral("0000FF"));
        QTest::mouseClick(grid, Qt::LeftButton, {}, first);
        QCOMPARE(tools.foreground, QColor(Qt::blue));
        search->setFocus();
        QTest::keyClick(search, Qt::Key_Escape);
        QVERIFY(search->text().isEmpty());
        QVERIFY(panel.collapsed(1));
        QCOMPARE(panel.selected().group, -1);
        search->setText(QStringLiteral("nuit"));
        QTest::mouseClick(grid, Qt::LeftButton, {}, first);
        QTest::keyClick(grid, Qt::Key_Delete);
        QCOMPARE(store.count(), 2);
        QCOMPARE(store.groups().back().entries.front().name, green.name);
        panel.newSwatch();
        QVERIFY(search->text().isEmpty());
        QCOMPARE(store.count(), 3);
    }

    void swatchesPanel()
    {
        SwatchStore& store = SwatchStore::instance();
        store.reset();
        ToolState tools;
        SwatchesPanel panel(&tools);
        panel.resize(260, 300);
        // Nuances par défaut de PhotoCraft, en groupes
        QVERIFY(store.groups().size() > 1);
        const int count = panel.swatchCount();
        QCOMPARE(count, store.count());
        // Menu du panneau, dans l'ordre de PhotoCraft
        QMenu menu;
        panel.fillMenu(menu);
        QStringList labels;
        for (QAction* a : menu.actions()) labels << (a->isSeparator() ? QString() : a->text());
        QCOMPARE(labels, (QStringList{QStringLiteral("Nouvelle nuance…"), QStringLiteral("Nouveau groupe de nuances…"), QString(),
                                      QStringLiteral("Importer des nuances…"), QStringLiteral("Remplacer les nuances…"),
                                      QStringLiteral("Exporter les nuances…"), QStringLiteral("Exporter les nuances au format ACT…"),
                                      QStringLiteral("Exporter les nuances pour l'échange…"), QString(), QStringLiteral("Réinitialiser les nuances")}));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            panel.show();
            QApplication::processEvents();
            panel.grab().save(dir + QStringLiteral("/nuancier.png"));
        }
        // Nouveau groupe : « Groupe » à la fin, choisi ; une nouvelle nuance y va, avec la couleur de premier plan
        menu.actions()[1]->trigger();
        const int g = static_cast<int>(store.groups().size()) - 1;
        QCOMPARE(QString::fromStdString(store.groups().back().name), QStringLiteral("Groupe"));
        QCOMPARE(panel.selected().group, g);
        tools.foreground = QColor(10, 200, 30);
        menu.actions()[0]->trigger();
        QCOMPARE(store.groups().back().entries.size(), size_t(1));
        QCOMPARE(SwatchStore::display(store.groups().back().entries[0]), QColor(10, 200, 30));
        QCOMPARE(panel.selected().index, 0);
        // Alt + clic : couleur d'arrière-plan
        auto* grid = panel.findChild<QWidget*>(QStringLiteral("swatchGrid"));
        QVERIFY(grid);
        tools.foreground = Qt::black;
        tools.background = Qt::white;
        QTest::mouseClick(grid, Qt::LeftButton, Qt::AltModifier, QPoint(4 + 9, 4 + 22 + 9)); // première nuance du premier groupe
        QCOMPARE(tools.background, SwatchStore::display(store.groups().front().entries.front()));
        QCOMPARE(tools.foreground, QColor(Qt::black));
        // Replier le premier groupe : ses nuances quittent la grille
        panel.setCollapsed(0, true);
        QTest::mouseClick(grid, Qt::LeftButton, {}, QPoint(4 + 9, 4 + 22 + 9));
        QCOMPARE(tools.foreground, QColor(Qt::black));
        panel.setCollapsed(0, false);
        // Export puis import : les groupes reviennent, renommés pour rester uniques
        QTemporaryDir dir;
        const QString ase = dir.filePath(QStringLiteral("n.ase"));
        QVERIFY(store.exportFile(ase, img::SwatchFormat::Ase).isEmpty());
        const size_t groups = store.groups().size();
        QVERIFY(store.importFile(ase, false).isEmpty());
        QCOMPARE(store.groups().size(), groups * 2);
        QCOMPARE(QString::fromStdString(store.groups()[groups].name), QString::fromStdString(store.groups()[0].name) + QStringLiteral(" 1"));
        QCOMPARE(store.count(), (count + 1) * 2);
        // .act : sans groupes ni noms ; remplacer donne un seul groupe
        const QString act = dir.filePath(QStringLiteral("n.act"));
        QStringList notes;
        QVERIFY(store.exportFile(act, img::SwatchFormat::Act, &notes).isEmpty());
        QVERIFY(store.importFile(act, true).isEmpty());
        QCOMPARE(store.groups().size(), size_t(1));
        // Supprimer un groupe ; Réinitialiser rend les nuances par défaut
        panel.select({0, -1});
        panel.deleteSelected();
        QVERIFY(store.groups().empty());
        menu.actions().last()->trigger();
        QCOMPARE(store.count(), count);
    }

    void histogramCache()
    {
        QSettings().remove(QStringLiteral("histogram"));
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("histogram")); });
        img::Document doc(6000, 3000);
        doc.addLayer("Blanc");
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 255, 255, 255});
        Session session(std::move(doc), QStringLiteral("Nouveau"));
        HistogramPanel panel;
        panel.setView(HistogramPanel::View::Expanded);
        panel.setCacheLevels(4);
        panel.resize(350, 300);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* graph = panel.findChild<QWidget*>(QStringLiteral("histogramGraph"));
        auto* warning = panel.findChild<QToolButton*>(QStringLiteral("histogramWarning"));
        auto* refresh = panel.findChild<QToolButton*>(QStringLiteral("histogramRefresh"));
        QVERIFY(graph && warning && refresh && refresh->isVisible());
        panel.setSession(&session);
        QTRY_COMPARE(panel.histogram().pixels, uint64_t(858 * 429));
        QCOMPARE(panel.histogram().cacheLevel, 4);
        QVERIFY(warning->isVisible() && graph->rect().contains(warning->geometry()));
        QTest::mouseClick(warning, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(panel.histogram().pixels, uint64_t(18000000), 15000);
        QCOMPARE(panel.histogram().cacheLevel, 1);
        QVERIFY(!warning->isVisible());
        // Le choix de couche conserve le compte exact. Une retouche réactive le niveau automatique.
        panel.setChannel(1);
        QCOMPARE(panel.histogram().cacheLevel, 1);
        session.doc().layer(0).pixels.fillRect(session.doc().bounds(), {0, 0, 0, 255});
        session.notifyPixels(session.docRect());
        QTRY_COMPARE(panel.histogram().bins[1][0], uint32_t(858 * 429));
        panel.setCacheLevels(3);
        QTRY_COMPARE(panel.histogram().pixels, uint64_t(1500 * 750));
        QCOMPARE(panel.histogram().cacheLevel, 3);
        QTest::mouseDClick(graph, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(panel.histogram().bins[1][0], 18000000u, 15000);
        // Une sélection arrivée pendant un décompte ne doit jamais être remplacée par son résultat.
        refresh->click();
        session.combineSelection(img::Mask::rect(6000, 3000, {10, 10, 12, 9}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        QTRY_COMPARE_WITH_TIMEOUT(panel.histogram().pixels, uint64_t(108), 15000);
        QCOMPARE(panel.histogram().cacheLevel, 1);
        QVERIFY(!warning->isVisible());
        QMenu menu;
        panel.fillMenu(menu);
        menu.actions().first()->trigger();
        img::Document small(12, 5);
        small.addLayer("Rouge");
        small.layer(0).pixels.fillRect(small.bounds(), {255, 0, 0, 255});
        Session other(std::move(small), QStringLiteral("Nouveau"));
        panel.setSession(&other);
        QCOMPARE(panel.histogram().bins[1][255], 60u);
        QTest::qWait(350);
        QCOMPARE(panel.histogram().pixels, uint64_t(60));
        QVERIFY(!warning->isVisible());
    }

    void histogramReadouts()
    {
        QSettings().remove(QStringLiteral("histogram"));
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("histogram")); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        auto* c = w.newDocument(64, 32, true);
        QTRY_VERIFY(c->width() > 500);
        auto* s = c->session();
        w.command(QStringLiteral("window.panel.histogram"))->trigger();
        auto* panel = w.findChild<HistogramPanel*>();
        QVERIFY(panel);
        panel->setView(HistogramPanel::View::Expanded);
        auto* graph = panel->findChild<QWidget*>(QStringLiteral("histogramGraph"));
        QVERIFY(graph);
        QTRY_VERIFY(panel->height() >= panel->minimumSizeHint().height());
        panel->setChannel(2);
        HistogramPanel reopened;
        QCOMPARE(reopened.findChild<QComboBox*>(QStringLiteral("histogramChannel"))->currentText(), QStringLiteral("Vert"));
        const auto picture = [&] { return graph->grab().toImage(); };
        const auto plain = picture();
        s->setSamplers({QPoint(5, 6)});
        QTRY_VERIFY(picture() != plain);
        s->setSamplers({});
        QTRY_COMPARE(picture(), plain);
        s->previewAdjustment(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
        panel->refreshNow();
        QVERIFY(panel->hasOriginal());
        QCOMPARE(panel->histogram().bins[2][0], 2048u);
        s->endPreview(false, {});
        panel->refreshNow();
        QVERIFY(!panel->hasOriginal());
        QCOMPARE(panel->histogram().bins[2][255], 2048u);
        const int adjust = s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
        s->setLayerAdjustment(adjust, img::Adjustment{.kind = img::Adjustment::Kind::Threshold});
        panel->refreshNow();
        QVERIFY(panel->hasOriginal());
        QCOMPARE(panel->histogram().bins[2][255], 2048u);
        s->commit(QStringLiteral("Seuil"));
        panel->refreshNow();
        QVERIFY(!panel->hasOriginal());
        // La plage tracée subsiste en quittant le graphique. Flèches et Maj règlent chaque borne.
        graph->setFocus();
        QTest::mousePress(graph, Qt::LeftButton, {}, QPoint(100, 25));
        QTest::mouseRelease(graph, Qt::LeftButton, {}, QPoint(40, 25));
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(graph, &leave);
        QVERIFY(panel->statsText().contains(QStringLiteral("..")));
        const auto interval = panel->statsText();
        QTest::keyClick(graph, Qt::Key_Right);
        QVERIFY(panel->statsText() != interval);
        QTest::keyClick(graph, Qt::Key_Escape);
        QVERIFY(panel->isVisible() && !panel->statsText().contains(QStringLiteral("..")));
        QTest::keyClick(graph, Qt::Key_Left, Qt::ShiftModifier);
        QVERIFY(panel->statsText().contains(QStringLiteral("127..128")));
        QTest::mouseClick(graph, Qt::LeftButton, {}, QPoint(60, 25));
        QVERIFY(!panel->statsText().contains(QStringLiteral("..")));
    }

    void histogramSources()
    {
        QSettings().remove(QStringLiteral("histogram"));
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("histogram")); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(32, 32, true);
        QTRY_VERIFY(c->width() > 500);
        Session* s = c->session();
        w.command(QStringLiteral("window.panel.histogram"))->trigger();
        auto* panel = w.findChild<HistogramPanel*>();
        QVERIFY(panel && panel->isVisible());
        auto* source = panel->findChild<QComboBox*>(QStringLiteral("histogramSource"));
        auto* graph = panel->findChild<QWidget*>(QStringLiteral("histogramGraph"));
        QVERIFY(source && graph);
        // Depuis la vue compacte du volet, le clic droit donne accès à la vue étendue.
        QCOMPARE(panel->view(), HistogramPanel::View::Compact);
        QTimer::singleShot(0, &w, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            QVERIFY(menu);
            menu->close();
            QVERIFY(menu->actions().size() > 3);
            QCOMPARE(menu->actions()[3]->text(), QStringLiteral("Vue étendue"));
            menu->actions()[3]->trigger();
        });
        const QPoint pos = graph->rect().center();
        QContextMenuEvent context(QContextMenuEvent::Mouse, pos, graph->mapToGlobal(pos));
        QApplication::sendEvent(graph, &context);
        QCOMPARE(panel->view(), HistogramPanel::View::Expanded);
        QVERIFY(!source->isVisible()); // un seul calque

        // Comme dans PhotoCraft : blanc inversé, puis un calque gris sur la moitié gauche.
        const int adjust = s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        QCOMPARE(adjust, 1);
        QVERIFY(source->isVisible());
        QCOMPARE(source->itemText(2), QStringLiteral("Composite de réglage"));
        s->addLayer();
        s->doc().layer(2).pixels.fillRect({0, 0, 16, 32}, {128, 128, 128, 255});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Gris"));
        QCOMPARE(source->count(), 2);
        const auto count = [&](int level) { return panel->histogram().bins[0][level]; };
        panel->refreshNow();
        QCOMPARE(count(0), 512u);
        QCOMPARE(count(128), 512u);
        panel->setSource(1);
        QCOMPARE(count(0), 0u);
        QCOMPARE(count(128), 512u);
        QCOMPARE(panel->histogram().pixels, uint64_t(1024)); // moitié transparente comprise
        s->setActiveLayer(adjust);
        const int step = s->history().index();
        const auto image = s->render();
        QCOMPARE(source->count(), 3);
        QVERIFY(source->model()->flags(source->model()->index(2, 0)).testFlag(Qt::ItemIsEnabled));
        // Les niveaux relevés s'en vont avec une autre source et l'actualisation sans cache ; une autre couche les garde (#30367)
        {
            const QString none = panel->statsText();
            panel->inspect(100, 200);
            const QString some = panel->statsText();
            QVERIFY(some != none && some.contains(QStringLiteral("100..200")));
            panel->setChannel(1);
            QVERIFY(panel->statsText().contains(QStringLiteral("100..200")));
            panel->setChannel(0);
            panel->findChild<QToolButton*>(QStringLiteral("histogramRefresh"))->click();
            QVERIFY(!panel->statsText().contains(QStringLiteral("100..200")));
            panel->inspect(100, 200);
        }
        panel->setSource(2);
        QVERIFY(!panel->statsText().contains(QStringLiteral("100..200")));
        QCOMPARE(count(0), 1024u);
        QCOMPARE(count(128), 0u);
        QTRY_VERIFY(graph->geometry().bottom() < source->mapTo(panel, QPoint()).y());
        QCOMPARE(s->history().index(), step);
        QCOMPARE(s->render(), image);
        QVERIFY(s->doc().layer(2).visible);

        // La vue compacte garde la source ; un autre calque sans réglage la ramène à l'image entière pour de bon.
        panel->setView(HistogramPanel::View::Compact);
        QVERIFY(!source->isVisible());
        QCOMPARE(count(128), 0u);
        panel->setView(HistogramPanel::View::AllChannels);
        QTRY_VERIFY(panel->height() >= panel->minimumSizeHint().height());
        QCOMPARE(source->currentIndex(), 2);
        QCOMPARE(count(0), 1024u);
        s->deselectLayers();
        QCOMPARE(source->count(), 2);
        QCOMPARE(source->currentIndex(), 0);
        QTRY_COMPARE(count(128), 512u);
        s->setActiveLayer(adjust);
        QCOMPARE(source->count(), 3);
        QCOMPARE(source->currentIndex(), 0);
        panel->setSource(2);
        QTRY_COMPARE(count(0), 1024u);
        s->setLayerVisible(adjust, false);
        QTRY_COMPARE(count(255), 1024u);
        s->setLayerVisible(adjust, true);
        s->combineSelection(img::Mask::rect(32, 32, {0, 0, 12, 12}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QTRY_COMPARE(count(0), 144u);
        QCOMPARE(panel->histogram().pixels, uint64_t(144));

        HistogramPanel reopened;
        reopened.setSession(s);
        QCOMPARE(reopened.histogram().bins, panel->histogram().bins);
        auto* other = w.newDocument(10, 10, true);
        QVERIFY(!source->isVisible());
        QCOMPARE(count(255), 100u);
        QVERIFY(w.closeDocumentView(other));
        QCOMPARE(source->currentIndex(), 2);
        QCOMPARE(count(0), 144u);
    }

    void histogramPanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 50, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 25, 50}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 100, 50));
        s->commit(QStringLiteral("Pinceau"));
        auto* panel = w.findChild<HistogramPanel*>();
        QVERIFY(panel);
        panel->refreshNow();
        QCOMPARE(panel->histogram().pixels, uint64_t(5000));
        QCOMPARE(panel->histogram().channel(img::HistChannel::Red)[255], uint32_t(5000));
        QCOMPARE(panel->histogram().channel(img::HistChannel::Green)[0], uint32_t(1250));
        // Rouge, niveau 255 survolé : tous les pixels, 100 %
        panel->setChannel(1);
        panel->inspect(255, 255);
        QVERIFY(panel->statsText().contains(QLocale().toString(5000)));
        QVERIFY(panel->statsText().contains(QLocale().toString(100.0, 'f', 2)));
        {
            // Menu du panneau : Actualisation sans cache, les trois vues, puis les deux cases (ordre de PhotoCraft)
            QMenu menu;
            panel->fillMenu(menu);
            QStringList labels;
            for (QAction* a : menu.actions()) labels << (a->isSeparator() ? QString() : a->text());
            QCOMPARE(labels, (QStringList{QStringLiteral("Actualisation sans cache"), QString(), QStringLiteral("Vue compacte"), QStringLiteral("Vue étendue"),
                                          QStringLiteral("Vue de toutes les couches"), QString(), QStringLiteral("Afficher les statistiques"),
                                          QStringLiteral("Afficher les couches en couleur")}));
            auto* channelBox = panel->findChildren<QComboBox*>().first();
            menu.actions()[2]->trigger(); // vue compacte : le graphique seul
            QCOMPARE(panel->view(), HistogramPanel::View::Compact);
            QVERIFY(!channelBox->isVisibleTo(panel));
            menu.actions()[4]->trigger(); // toutes les couches : un graphique de plus par couche de couleur
            QVERIFY(channelBox->isVisibleTo(panel));
            const auto shownLabels = [panel] {
                QStringList out;
                for (QLabel* l : panel->findChildren<QLabel*>())
                    if (l->isVisibleTo(panel)) out << l->text();
                return out;
            };
            QVERIFY(shownLabels().contains(QStringLiteral("Vert")));
            menu.actions()[3]->trigger(); // vue étendue
            QVERIFY(!shownLabels().contains(QStringLiteral("Vert")));
            QVERIFY(shownLabels().contains(QStringLiteral("Moyenne :")));
            panel->setShowStatistics(false);
            QVERIFY(!shownLabels().contains(QStringLiteral("Moyenne :")));
            panel->setShowStatistics(true);
        }
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES")) {
            panel->setChannel(5);
            panel->resize(280, 320);
            panel->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/histogramme.png"));
            panel->setChannel(1);
        }
        // La sélection limite les pixels comptés
        s->combineSelection(img::Mask::rect(100, 50, {0, 0, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        panel->refreshNow();
        QCOMPARE(panel->histogram().pixels, uint64_t(100));
        QCOMPARE(panel->histogram().channel(img::HistChannel::Green)[0], uint32_t(100));
    }

    void spatialAdjustmentLayers()
    {
        MainWindow w;
        w.resize(1350, 840);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(320, 100, true)->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect(d.bounds(), {110, 125, 140, 255});
        d.layer(0).pixels.fillRect({160, 0, 160, 100}, {170, 170, 190, 255});
        s->notifyPixels(QRect(0, 0, 320, 100));
        s->commit("Photo");
        const QImage original = s->render();
        auto* clarity = w.command("layer.newAdjustmentLayer.clarityDehaze");
        QVERIFY(clarity && clarity->isEnabled());
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        clarity->trigger();
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).mask && d.layer(1).adjustment && s->editingMask());
        auto* panel = w.propertiesPanel();
        QTRY_VERIFY(panel->adjustmentEditor());
        auto* a = panel->adjustmentEditor()->findChild<QDoubleSpinBox*>("adjustClarity");
        auto* b = panel->adjustmentEditor()->findChild<QDoubleSpinBox*>("adjustDehaze");
        QVERIFY(a && b);
        a->setValue(65);
        b->setValue(20);
        QTRY_COMPARE(d.layer(1).adjustment->dehaze, 20.f);
        QCOMPARE(d.layer(1).adjustment->clarity, 65.f);
        panel->adjustmentEditor()->flush();
        const QImage contrast = s->render();
        QVERIFY(contrast != original);
        s->undo();
        QCOMPARE(s->render(), original);
        s->redo();
        QCOMPARE(s->render(), contrast);
        auto* grain = w.command("layer.newAdjustmentLayer.grain");
        QVERIFY(grain && grain->isEnabled());
        auto* button = w.panel("adjustments")->findChild<QToolButton*>(QStringLiteral("adjust-%1").arg(int(img::Adjustment::Kind::Grain)));
        QVERIFY(button && button->isEnabled());
        button->click();
        QCOMPARE(d.layerCount(), 3);
        QVERIFY(d.layer(2).mask && d.layer(2).adjustment && d.layer(2).adjustment->kind == img::Adjustment::Kind::Grain);
        QTRY_VERIFY(panel->adjustmentEditor() && panel->adjustmentEditor()->findChild<QDoubleSpinBox*>("adjustGrainAmount"));
        auto* editor = panel->adjustmentEditor();
        QVERIFY(!editor->findChild<QDoubleSpinBox*>("adjustGrainSize")->isEnabled());
        editor->findChild<QDoubleSpinBox*>("adjustGrainAmount")->setValue(80);
        QVERIFY(editor->findChild<QDoubleSpinBox*>("adjustGrainSize")->isEnabled());
        editor->findChild<QDoubleSpinBox*>("adjustGrainSize")->setValue(48);
        editor->findChild<QDoubleSpinBox*>("adjustGrainRoughness")->setValue(64);
        QTRY_COMPARE(d.layer(2).adjustment->grainRoughness, 64.f);
        editor->flush();
        const auto texture = s->render();
        QVERIFY(texture != contrast);
        s->setLayerOpacity(2, 0);
        QCOMPARE(s->render(), contrast);
        s->setLayerOpacity(2, 100);
        QCOMPARE(s->render(), texture);
        QCOMPARE(d.layer(0).pixels.pixel(16, 20), (img::Rgba8{110, 125, 140, 255}));
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            w.grab().save(dir + "/calques-photo.png");
    }

    // Calque Clarté et correction du voile (PhotoCraft #22746) : le bouton du panneau Réglages, les deux curseurs du
    // panneau Propriétés et les niveaux mesurés sur Photoshop (clarity_dehaze_layer.rs)
    void clarityDehazeLayer()
    {
        MainWindow w;
        w.resize(1350, 840);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(320, 40, true)->session();
        auto& d = s->doc();
        // Une bande blanche, la couleur du voile, à côté d'un aplat de 128
        d.layer(0).pixels.fillRect(d.bounds(), {128, 128, 128, 255});
        d.layer(0).pixels.fillRect({0, 0, 64, 40}, {255, 255, 255, 255});
        s->notifyPixels(QRect(0, 0, 320, 40));
        s->commit("Photo");
        const QImage original = s->render();
        QAction* command = w.command("layer.newAdjustmentLayer.clarityDehaze");
        QVERIFY(command && command->isEnabled() && command->text().remove(QLatin1Char('&')).startsWith(QStringLiteral("Clarté et correction du voile")));
        auto* button = w.panel("adjustments")->findChild<QToolButton*>(QStringLiteral("adjust-%1").arg(int(img::Adjustment::Kind::ClarityDehaze)));
        QVERIFY(button && button->isEnabled());
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        button->click();
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Clarté et correction du voile 1"));
        QVERIFY(d.layer(1).adjustment && d.layer(1).adjustment->kind == img::Adjustment::Kind::ClarityDehaze);
        QCOMPARE(d.layer(1).adjustment->clarity, 0.f);
        QCOMPARE(d.layer(1).adjustment->dehaze, 0.f);
        QCOMPARE(s->render(), original); // un calque neuf ne change rien
        auto* panel = w.propertiesPanel();
        QTRY_VERIFY(panel->adjustmentEditor());
        auto* clarity = panel->adjustmentEditor()->findChild<QDoubleSpinBox*>("adjustClarity");
        auto* dehaze = panel->adjustmentEditor()->findChild<QDoubleSpinBox*>("adjustDehaze");
        QVERIFY(clarity && dehaze);
        for (QDoubleSpinBox* box : {clarity, dehaze}) {
            QCOMPARE(box->minimum(), -100.);
            QCOMPARE(box->maximum(), 100.);
            QCOMPARE(box->value(), 0.);
        }
        QStringList labels;
        for (QLabel* l : panel->adjustmentEditor()->findChildren<QLabel*>()) labels << l->text();
        QVERIFY2(labels.contains(QStringLiteral("Clarté")) && labels.contains(QStringLiteral("Correction du voile")), qPrintable(labels.join('|')));
        // Correction du voile : le gris à 36 px de la bande blanche, qui reste à 255
        for (const auto& [amount, want] : {std::pair{100., 43}, {50., 93}, {-50., 184}, {-100., 228}}) {
            dehaze->setValue(amount);
            QTRY_COMPARE(d.layer(1).adjustment->dehaze, float(amount));
            panel->adjustmentEditor()->flush();
            const QImage out = s->render();
            QCOMPARE(out.pixelColor(10, 20), QColor(255, 255, 255));
            const QColor grey = out.pixelColor(100, 20);
            QVERIFY2(std::abs(grey.red() - want) <= 2 && grey.green() == grey.red() && grey.blue() == grey.red(), qPrintable(QStringLiteral("%1 : %2").arg(amount).arg(grey.red())));
        }
        QCOMPARE(d.layer(1).adjustment->clarity, 0.f);
        // Chaque curseur garde la valeur de l'autre ; la Clarté creuse le côté sombre du bord et éclaircit l'autre
        dehaze->setValue(0);
        clarity->setValue(100);
        QTRY_COMPARE(d.layer(1).adjustment->clarity, 100.f);
        QTRY_COMPARE(d.layer(1).adjustment->dehaze, 0.f);
        panel->adjustmentEditor()->flush();
        const QImage crisp = s->render();
        QVERIFY(crisp.pixelColor(64, 20).red() < 128 - 20 && crisp.pixelColor(200, 20).red() == 128);
        dehaze->setValue(-30);
        QTRY_COMPARE(d.layer(1).adjustment->dehaze, -30.f);
        QCOMPARE(d.layer(1).adjustment->clarity, 100.f);
        panel->adjustmentEditor()->flush();
        const QImage both = s->render();
        QVERIFY(both != crisp && both.pixelColor(200, 20).red() > 128);
        s->undo(); // toutes les retouches ensemble (PhotoCraft #25854)
        QCOMPARE(s->render(), original);
        s->redo();
        QCOMPARE(s->render(), both);
        // Le format d'Imagine garde le calque et ses deux réglages
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("voile.imagine"));
        QString error;
        QVERIFY2(s->writeNative(file, error), qPrintable(error));
        img::Document back;
        QVERIFY2(Session::readNative(file, back, error), qPrintable(error));
        QVERIFY(back.layerCount() == 2 && back.layer(1).adjustment && back.layer(1).adjustment->kind == img::Adjustment::Kind::ClarityDehaze);
        QCOMPARE(back.layer(1).adjustment->clarity, 100.f);
        QCOMPARE(back.layer(1).adjustment->dehaze, -30.f);
        QImage reread(320, 40, QImage::Format_RGBA8888_Premultiplied);
        back.composite(back.bounds(), reread.bits(), reread.bytesPerLine());
        QCOMPARE(reread.pixelColor(64, 20), both.pixelColor(64, 20));
        QCOMPARE(reread.pixelColor(200, 20), both.pixelColor(200, 20));
        if (const auto captures = qEnvironmentVariable("IMAGINE_CAPTURES"); !captures.isEmpty()) {
            w.grab().save(captures + "/clarte-voile.png");
            panel->grab().save(captures + "/clarte-voile-proprietes.png");
            w.panel("adjustments")->grab().save(captures + "/clarte-voile-reglages.png");
        }
    }

    void adjustmentsPanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        // Dix-huit boutons, un par calque de réglage ; Niveaux crée « Niveaux 1 » au-dessus du calque actif
        int buttons = 0;
        QToolButton* levels = nullptr;
        const QString levelsName = QStringLiteral("adjust-%1").arg(static_cast<int>(img::Adjustment::Kind::Levels));
        for (QToolButton* b : w.panel(QStringLiteral("adjustments"))->findChildren<QToolButton*>()) {
            if (!b->objectName().startsWith(QStringLiteral("adjust-"))) continue;
            ++buttons;
            if (b->objectName() == levelsName) levels = b;
        }
        QCOMPARE(buttons, 18);
        QVERIFY(levels);
        // La boîte du réglage s'ouvre (à la place du panneau Propriétés) : validée telle quelle
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        levels->click();
        QCOMPARE(s->doc().layerCount(), 2);
        QVERIFY(s->doc().layer(1).isAdjustment());
        QCOMPARE(QString::fromStdString(s->doc().layer(1).name), QStringLiteral("Niveaux 1"));
    }

    void presetPanelViews()
    {
        auto* patterns = new PatternPicker;
        patterns->enableLibraryActions();
        PresetPanel panel(patterns);
        panel.resize(310, 340);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* grid = panel.findChild<QAbstractItemView*>(QStringLiteral("presetGrid"));
        auto* rows = panel.findChild<QToolButton*>(QStringLiteral("presetListMode"));
        auto* tiles = panel.findChild<QToolButton*>(QStringLiteral("presetGridMode"));
        auto* size = panel.findChild<QSlider*>(QStringLiteral("presetSize"));
        QVERIFY(grid && rows && tiles && size);
        QVERIFY(grid->isVisible() && tiles->isChecked() && !patterns->isVisible());
        QCOMPARE(size->minimum(), 20);
        QCOMPARE(size->maximum(), 96);
        QCOMPARE(size->value(), 40);
        QCOMPARE(size->singleStep(), 6);
        QCOMPARE(grid->selectionModel(), patterns->selectionModel());
        // Sous les motifs, un clic droit n'ouvre aucun menu (PhotoCraft #31575)
        {
            const auto opens = [&](QAbstractItemView* view, QPoint p) {
                bool menu = false;
                QTimer::singleShot(0, &panel, [&] {
                    if (QWidget* m = QApplication::activePopupWidget()) menu = true, m->close();
                });
                emit view->customContextMenuRequested(p);
                QApplication::processEvents();
                return menu;
            };
            patterns->collapseAll();
            QApplication::processEvents();
            QVERIFY(!grid->indexAt({5, grid->viewport()->height() - 2}).isValid());
            QVERIFY(!opens(grid, {5, grid->viewport()->height() - 2}));
            QVERIFY(!opens(patterns, {5, patterns->viewport()->height() - 2}));
            QVERIFY(opens(grid, grid->visualRect(grid->model()->index(0, 0)).center()));
            patterns->expandAll();
            QApplication::processEvents();
        }
        const auto group = grid->model()->index(0, 0);
        const auto first = grid->model()->index(0, 0, group);
        const auto second = grid->model()->index(1, 0, group);
        const auto fourth = grid->model()->index(3, 0, group);
        auto at = [&](const QModelIndex& idx) { return grid->visualRect(idx).center(); };
        QVERIFY(first.isValid() && fourth.isValid() && at(first).x() < at(second).x() && at(first).y() == at(second).y());
        int choices = 0;
        QString name;
        connect(patterns, &PatternPicker::chosen, this, [&](const img::Pattern& p) {
            name = QString::fromStdString(p.name);
            ++choices;
        });
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, at(fourth));
        QCOMPARE(name, patterns->topLevelItem(0)->child(3)->text(0));
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::ControlModifier, at(second));
        QCOMPARE(patterns->selectedItems().size(), 2);
        QMenu menu;
        patterns->fillMenu(menu);
        QVERIFY(menu.findChild<QAction*>(QStringLiteral("patternsExport"))->isEnabled());
        QVERIFY(!menu.findChild<QAction*>(QStringLiteral("patternsRename"))->isEnabled());
        rows->click();
        QVERIFY(patterns->isVisible() && !grid->isVisible());
        QCOMPARE(patterns->selectedItems().size(), 2);
        QVERIFY(patterns->isExpanded(group));
        size->setValue(96);
        QCOMPARE(patterns->iconSize(), QSize(96, 96));
        QCOMPARE(patterns->topLevelItem(0)->child(1)->icon(0).actualSize({96, 96}), QSize(96, 96));
        tiles->click();
        QTRY_VERIFY(grid->isVisible() && at(fourth).y() > at(first).y());
        QCOMPARE(patterns->selectedItems().size(), 2);
        QCOMPARE(choices, 2);
        size->setValue(40);
        grid->scrollTo(group, QAbstractItemView::PositionAtTop);
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, at(group));
        QVERIFY(!patterns->isExpanded(group) && grid->visualRect(first).isEmpty());
        rows->click();
        QVERIFY(!patterns->isExpanded(group));
        patterns->expand(group);
        tiles->click();
        QTRY_VERIFY(!grid->visualRect(first).isEmpty());
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, at(first));
        QTest::keyClick(grid, Qt::Key_Right);
        QCOMPARE(grid->currentIndex(), second);
        panel.resize(120, 200);
        QTRY_VERIFY(at(fourth).y() > at(second).y());
        QCOMPARE(grid->indexAt(at(fourth)), fourth);
    }

    void gradientGrid()
    {
        auto& store = GradientStore::instance();
        store.reset();
        const auto restore = qScopeGuard([&] { store.reset(); });
        auto* gradients = new GradientPicker;
        gradients->enablePanelActions();
        PresetPanel panel(gradients);
        panel.resize(310, 360);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* grid = panel.findChild<QAbstractItemView*>(QStringLiteral("presetGrid"));
        auto* rows = panel.findChild<QToolButton*>(QStringLiteral("presetListMode"));
        auto* tiles = panel.findChild<QToolButton*>(QStringLiteral("presetGridMode"));
        QVERIFY(grid && grid->isVisible() && rows && tiles);
        const auto blackWhite = [&] { return gradients->topLevelItem(0)->child(2); };
        const auto index = gradients->indexFromItem(blackWhite());
        const QImage image = blackWhite()->icon(0).pixmap(40, 40).toImage();
        QCOMPARE(image.size(), QSize(40, 40));
        QVERIFY(qRed(image.pixel(2, 2)) < qRed(image.pixel(2, 32)));
        QCOMPARE(image.pixel(2, 32), image.pixel(32, 2));
        QVERIFY(qRed(image.pixel(32, 2)) < qRed(image.pixel(32, 32)));
        int chosen = 0;
        connect(gradients, &GradientPicker::chosen, this, [&](const img::GradientPreset&) { ++chosen; });
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, grid->visualRect(index).center());
        QCOMPARE(chosen, 1);
        QVERIFY(gradients->selectedPreset());
        QVERIFY(grid->dragEnabled());
        std::unique_ptr<QMimeData> mime(grid->model()->mimeData(grid->selectionModel()->selectedIndexes()));
        QVERIFY(mime && GradientPicker::presetFromMime(mime.get()));
        rows->click();
        QCOMPARE(gradients->currentItem(), blackWhite());
        QCOMPARE(gradients->iconSize(), QSize(40, 23));
        const auto strip = blackWhite()->icon(0).pixmap(40, 23).toImage();
        QCOMPARE(strip.pixel(4, 3), strip.pixel(4, 19));
        tiles->click();
        QCOMPARE(chosen, 1);
        QTest::keyClick(grid, Qt::Key_F2);
        QTRY_VERIFY(grid->findChild<QLineEdit*>());
        auto* edit = grid->findChild<QLineEdit*>();
        edit->setText(QStringLiteral("Du clair au sombre"));
        QTest::keyClick(edit, Qt::Key_Return);
        QTRY_COMPARE(blackWhite()->text(0), QStringLiteral("Du clair au sombre"));
        QTRY_COMPARE(QString::fromStdString(store.groups()[0].items[2].name), QStringLiteral("Du clair au sombre"));
        QTRY_VERIFY(!grid->visualRect(gradients->indexFromItem(blackWhite())).isEmpty());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QMenu menu;
        panel.fillMenu(menu);
        auto* rename = menu.findChild<QAction*>(QStringLiteral("gradientsRename"));
        QVERIFY(rename && rename->isEnabled());
        rename->trigger();
        QTRY_VERIFY(grid->findChild<QLineEdit*>() && grid->findChild<QLineEdit*>()->isVisible());
        QTest::keyClick(grid->findChild<QLineEdit*>(), Qt::Key_Escape);
        QCOMPARE(chosen, 1);
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES"))
            panel.grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/grille-degrades.png"));
    }

    // Bibliothèque des dégradés : Nouveau, import d'un .grd en groupe et sous-groupes, menu du panneau, réglages
    void gradientPanelManagement()
    {
        auto& store = GradientStore::instance();
        store.reset();
        const auto restore = qScopeGuard([&] { store.reset(); });
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(60, 40, true)->session();
        const int history = s->history().index();
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel);
        auto* color = w.findChild<ads::CDockWidget*>(QStringLiteral("color"));
        QVERIFY(color);
        for (auto* dock : color->dockAreaWidget()->dockWidgets())
            if (dock->objectName() == QLatin1String("gradients")) dock->setAsCurrentTab();
        w.panel(QStringLiteral("gradients"))->findChild<QToolButton*>(QStringLiteral("presetListMode"))->click();
        QTRY_VERIFY(panel->isVisible());
        const auto rename = [&](QTreeWidgetItem* item, const QString& name) {
            panel->setCurrentItem(item);
            QTest::keyClick(panel, Qt::Key_F2);
            QTRY_VERIFY(panel->findChild<QLineEdit*>());
            auto* edit = panel->findChild<QLineEdit*>();
            edit->setText(name);
            QTest::keyClick(edit, Qt::Key_Return);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        };
        auto* basic = panel->topLevelItem(0);
        const auto old = basic->child(0)->text(0);
        rename(basic->child(0), basic->child(1)->text(0));
        QCOMPARE(panel->topLevelItem(0)->child(0)->text(0), old);
        rename(panel->topLevelItem(0)->child(0), QStringLiteral("  Terre et ciel  "));
        QVERIFY(panel->selectedPreset());
        QCOMPARE(panel->selectedPreset()->first.name, std::string("Terre et ciel"));
        store.reload();
        QCOMPARE(panel->topLevelItem(0)->child(0)->text(0), QStringLiteral("Terre et ciel"));
        const auto sample = store.groups().front().items.front();
        store.setGroups({{"Chauds", {sample}, {{"Or", {sample}}, {"Rose", {sample}}}}, {"Froids", {sample}}});
        auto* top = panel->topLevelItem(0);
        top->setExpanded(true);
        rename(top->child(0), QStringLiteral("Rose"));
        QCOMPARE(panel->topLevelItem(0)->child(0)->text(0), QStringLiteral("Or"));
        rename(panel->topLevelItem(0)->child(0), QStringLiteral("Ambre"));
        rename(panel->topLevelItem(0), QStringLiteral("Soleil"));
        store.reload();
        QCOMPARE(store.groups().front().name, std::string("Soleil"));
        QCOMPARE(store.groups().front().subgroups[0].name, std::string("Ambre"));
        const auto remove = [&](QTreeWidgetItem* item, QMessageBox::StandardButton answer) {
            panel->setCurrentItem(item);
            QTimer::singleShot(0, &w, [answer] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                box->button(answer)->click();
            });
            QTest::keyClick(panel, Qt::Key_Delete);
        };
        remove(panel->topLevelItem(0), QMessageBox::No);
        QCOMPARE(store.groups().size(), size_t(2));
        remove(panel->topLevelItem(0)->child(0)->child(0), QMessageBox::Yes);
        store.reload();
        QCOMPARE(panel->topLevelItem(0)->child(0)->text(0), QStringLiteral("Ambre"));
        QCOMPARE(panel->topLevelItem(0)->child(0)->childCount(), 0);
        QCOMPARE(panel->topLevelItem(0)->child(1)->childCount(), 1);
        remove(panel->topLevelItem(0)->child(1), QMessageBox::Yes);
        QCOMPARE(store.groups()[0].subgroups.size(), size_t(1));
        remove(panel->topLevelItem(0), QMessageBox::Yes);
        QCOMPARE(store.groups().size(), size_t(1));
        QCOMPARE(store.groups().front().name, std::string("Froids"));
        remove(panel->topLevelItem(0), QMessageBox::Yes);
        store.reload();
        QVERIFY(store.groups().empty());
        QCOMPARE(panel->topLevelItemCount(), 0);
        QCOMPARE(s->doc().layerCount(), 1);
        QCOMPARE(s->history().index(), history);
        QCOMPARE(store.add(sample, QStringLiteral("Nouveau")), QStringLiteral("Nouveau"));
        QCOMPARE(panel->topLevelItemCount(), 1);
    }

    void exportGradientGroup()
    {
        auto& store = GradientStore::instance();
        store.reset();
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] {
            store.reset();
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        const auto samples = store.groups()[0].items;
        store.setGroups({{"Nuances", {samples[0]}, {{"Brouillard", {samples[1], samples[2]}}}}, {"Autres", {samples[1]}}});
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel);
        panel->setCurrentItem(panel->topLevelItem(0));
        QMenu menu;
        w.panelMenuRows(QStringLiteral("gradients"), menu);
        auto* save = menu.findChild<QAction*>(QStringLiteral("gradientsExport"));
        QVERIFY(save && save->isEnabled());
        const auto path = dir.filePath(QStringLiteral("Choix.grd"));
        const auto choose = [&] {
            QTimer::singleShot(0, &w, [path] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                auto* edit = dlg->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
                QVERIFY(edit);
                edit->setText(path);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            });
        };
        choose();
        save->trigger();
        QFile out(path);
        QVERIFY(out.open(QIODevice::ReadOnly));
        const auto data = out.readAll();
        const auto file = img::grd::parseWithFolders({reinterpret_cast<const uint8_t*>(data.data()), static_cast<size_t>(data.size())});
        QVERIFY(file && file->gradients.size() == 3 && file->folders.size() == 3);
        QCOMPARE(file->folders[0], (std::vector<std::string>{"Nuances", "Brouillard"}));
        QCOMPARE(file->folders[2], (std::vector<std::string>{"Nuances"}));
        // Les dossiers de troisième niveau sont conservés à l’export et signalés à l’import.
        QTimer notice;
        connect(&notice, &QTimer::timeout, &w, [] {
            if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                message->accept();
                QCOMPARE(message->icon(), QMessageBox::Information);
            }
        });
        notice.start(40);
        choose();
        menu.findChild<QAction*>(QStringLiteral("gradientsImport"))->trigger();
        QCOMPARE(store.groups().size(), size_t(3));
        QCOMPARE(store.groups().back().name, std::string("Choix"));
    }

    void gradientLibrary()
    {
        GradientStore& store = GradientStore::instance();
        store.reset();
        MainWindow w;
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel);
        // Sans dégradé choisi, la ligne d'export est grisée
        {
            QMenu menu;
            w.panelMenuRows(QStringLiteral("gradients"), menu);
            auto* exportRow = menu.findChild<QAction*>(QStringLiteral("gradientsExport"));
            QVERIFY(exportRow && !exportRow->isEnabled());
        }
        // Nouveau : dans le premier groupe, nom unique
        img::GradientPreset g = store.groups()[0].items[2];
        QCOMPARE(store.add(g, QStringLiteral("Noir, Blanc")), QStringLiteral("Noir, Blanc 2"));
        QCOMPARE(store.groups()[0].items.back().name, std::string("Noir, Blanc 2"));
        QCOMPARE(panel->topLevelItem(0)->childCount(), int(store.groups()[0].items.size()));
        // Un .grd à dossiers devient un groupe au nom du fichier ; un second import du même nom, « Feu (2) »
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Feu.grd"));
        {
            img::GradientPreset red = g;
            red.name = "Braise";
            std::vector<img::grd::ExportItem> items{{&red, {"Chauds"}}, {&g, {}}};
            const auto bytes = img::grd::exportGradients(items);
            QVERIFY(bytes);
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(bytes->data()), static_cast<qint64>(bytes->size()));
        }
        QCOMPARE(store.importFile(path).count, 2);
        const img::GradientGroup& feu = store.groups().back();
        QCOMPARE(feu.name, std::string("Feu"));
        QCOMPARE(feu.subgroups.size(), size_t(1));
        QCOMPARE(feu.subgroups[0].items[0].name, std::string("Braise"));
        QCOMPARE(feu.items[0].name, std::string("Noir, Blanc 3"));
        QCOMPARE(store.importFile(path).count, 2);
        QCOMPARE(store.groups().back().name, std::string("Feu (2)"));
        QVERIFY(!store.importFile(dir.filePath(QStringLiteral("absent.grd"))).error.isEmpty());
        // Le panneau montre le sous-groupe avant les dégradés du groupe ; un dégradé choisi active l'export
        QTreeWidgetItem* top = panel->topLevelItem(panel->topLevelItemCount() - 2);
        QCOMPARE(top->text(0), QStringLiteral("Feu"));
        QCOMPARE(top->child(0)->text(0), QStringLiteral("Chauds"));
        panel->setCurrentItem(top->child(0)->child(0));
        const auto sel = panel->selectedPreset();
        QVERIFY(sel && sel->first.name == "Braise" && sel->second == (std::vector<std::string>{"Feu", "Chauds"}));
        {
            QMenu menu;
            w.panelMenuRows(QStringLiteral("gradients"), menu);
            QVERIFY(menu.findChild<QAction*>(QStringLiteral("gradientsExport"))->isEnabled());
        }
        QVERIFY(GradientStore::exportFile(dir.filePath(QStringLiteral("braise.grd")), {*sel}).isEmpty());
        QFile out(dir.filePath(QStringLiteral("braise.grd")));
        QVERIFY(out.open(QIODevice::ReadOnly));
        const QByteArray data = out.readAll();
        const auto file = img::grd::parseWithFolders(img::grd::View(reinterpret_cast<const uint8_t*>(data.data()), static_cast<size_t>(data.size())));
        QVERIFY(file && file->gradients.size() == 1 && file->folders[0] == (std::vector<std::string>{"Feu", "Chauds"}));
        // La bibliothèque est gardée dans les réglages, les dégradés par défaut n'y sont pas écrits
        QVERIFY(QSettings().contains(QStringLiteral("gradientLibrary")));
        store.reset();
        QVERIFY(!QSettings().contains(QStringLiteral("gradientLibrary")));
        QCOMPARE(panel->topLevelItemCount(), 12);
    }

    // Menu du panneau Styles : vues, Nouveau groupe…, Charger… et Enregistrer… (.asl), groupes gardés
    void stylesPanelGrid()
    {
        auto& library = StyleLibrary::instance();
        library.resetForTests();
        const auto key = QStringLiteral("styles/gridView");
        QSettings settings;
        const auto saved = settings.value(key);
        settings.remove(key);
        const auto restore = qScopeGuard([&] {
            library.resetForTests();
            if (saved.isValid()) settings.setValue(key, saved);
            else settings.remove(key);
        });
        auto preset = library.groups().front().items.front();
        preset.name = "Ciel de nuit";
        library.add(preset);
        StylePicker picker;
        picker.resize(340, 450);
        picker.show();
        QVERIFY(QTest::qWaitForWindowExposed(&picker));
        QMenu menu;
        picker.fillMenu(menu);
        auto* gridAction = menu.findChild<QAction*>("stylesGridView");
        auto* listAction = menu.findChild<QAction*>("stylesListView");
        auto* grid = picker.findChild<QListWidget*>("styleGrid");
        auto* filter = picker.findChild<QComboBox*>("styleGridGroup");
        auto* tree = picker.findChild<QTreeWidget*>();
        auto* remove = picker.findChild<QToolButton*>("deleteStyle");
        QVERIFY(gridAction && listAction && grid && filter && tree && remove);
        QVERIFY(gridAction->isEnabled() && listAction->isChecked() && grid->isHidden());
        gridAction->trigger();
        QTRY_VERIFY(grid->isVisible() && filter->isVisible() && tree->isHidden());
        QVERIFY(gridAction->isChecked() && !listAction->isChecked());
        QCOMPARE(filter->count(), int(library.namedGroups()) + 1); // un nouveau style est hors des groupes (PhotoCraft #32118)
        QCOMPARE(filter->currentIndex(), 0);
        QVERIFY(grid->count() > 2);
        QTRY_VERIFY(grid->visualItemRect(grid->item(1)).x() > grid->visualItemRect(grid->item(0)).x());
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            picker.grab().save(dir + QStringLiteral("/styles-grille.png"));
        int clicks = 0;
        QString name;
        bool additive = false;
        connect(&picker, &StylePicker::chosen, &picker, [&](const img::StylePreset& style, bool add) {
            ++clicks;
            additive = add;
            name = QString::fromStdString(style.name);
        });
        filter->setCurrentIndex(1);
        QCOMPARE(grid->count(), int(library.groups()[0].items.size()));
        filter->setCurrentIndex(0); // le nouveau style, le dernier de tous
        auto* fresh = grid->item(grid->count() - 1);
        QCOMPARE(fresh->data(Qt::AccessibleTextRole).toString(), QStringLiteral("Ciel de nuit"));
        QVERIFY(!fresh->icon().isNull());
        grid->scrollToItem(fresh);
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, grid->visualItemRect(fresh).center());
        QCOMPARE(clicks, 1);
        QVERIFY(!additive);
        QCOMPARE(name, QStringLiteral("Ciel de nuit"));
        QVERIFY(remove->isEnabled() && picker.selectedStyle());
        listAction->trigger();
        QVERIFY(tree->isVisible() && !grid->isVisible());
        QCOMPARE(tree->currentItem()->text(0), name);
        gridAction->trigger();
        QVERIFY(grid->currentItem() && grid->currentItem()->toolTip().endsWith(name));
        QCOMPARE(clicks, 1);
        {
            StylePicker again;
            QVERIFY(!again.findChild<QListWidget*>("styleGrid")->isHidden());
            StylePicker dialog(nullptr, false);
            QVERIFY(dialog.findChild<QListWidget*>("styleGrid")->isHidden());
        }
        grid->setFocus();
        QTRY_VERIFY(grid->hasFocus());
        QTimer::singleShot(0, &picker, [] {
            if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                dialog->setTextValue(QStringLiteral("Clair de lune"));
                dialog->accept();
            }
        });
        QTest::keyClick(grid, Qt::Key_F2);
        QVERIFY(grid->currentItem());
        QCOMPARE(grid->currentItem()->data(Qt::AccessibleTextRole).toString(), QStringLiteral("Clair de lune"));
        QVERIFY(picker.selectedStyle());
        QCOMPARE(picker.selectedStyle()->name, std::string("Clair de lune"));
        remove->click();
        QVERIFY(!picker.selectedStyle());
        QVERIFY(!remove->isEnabled());
        QCOMPARE(filter->currentIndex(), 0);
        QVERIFY(grid->count() > 1);
        QCOMPARE(clicks, 1);
    }

    void stylesPanelRename()
    {
        auto& library = StyleLibrary::instance();
        library.resetForTests();
        const auto restore = qScopeGuard([&] { library.resetForTests(); });
        const int group = library.newGroup();
        QVERIFY(!library.rename(0, -1, QStringLiteral("Groupe système")));
        QVERIFY(!library.rename(0, 0, QStringLiteral("Style système")));
        QVERIFY(!library.rename(group, 0, QStringLiteral("Absent")));
        QVERIFY(!library.rename(group, -1, QStringLiteral("   ")));
        auto style = library.groups().front().items.front();
        style.name = "Essai";
        const auto original = img::encodeStyle(style.style);
        library.add(style);
        StylePicker picker;
        picker.resize(420, 540);
        picker.show();
        QVERIFY(QTest::qWaitForWindowExposed(&picker));
        auto* tree = picker.findChild<QTreeWidget*>();
        auto* rename = picker.findChild<QAction*>("styleRename");
        QVERIFY(tree && rename);
        tree->setCurrentItem(tree->topLevelItem(0)->child(0));
        QVERIFY(!rename->isEnabled());
        int applied = 0;
        connect(&picker, &StylePicker::chosen, &picker, [&] { ++applied; });
        const auto prompt = [&](const QString& name, bool accept) {
            bool shown = false;
            QTimer::singleShot(0, &picker, [&] {
                auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                shown = true;
                dialog->setTextValue(name);
                accept ? dialog->accept() : dialog->reject();
            });
            rename->trigger();
            QVERIFY(shown);
        };
        tree->setCurrentItem(tree->topLevelItem(group));
        QVERIFY(rename->isEnabled());
        prompt(QStringLiteral("  Été  "), true);
        QCOMPARE(tree->currentItem()->text(0), QStringLiteral("Été"));
        const int mine = tree->topLevelItemCount() - 1;
        tree->setCurrentItem(tree->topLevelItem(mine)); // un style hors des groupes (PhotoCraft #32118)
        QVERIFY(rename->isEnabled());
        prompt(QStringLiteral("Lumière"), false);
        QCOMPARE(tree->currentItem()->text(0), QStringLiteral("Essai"));
        prompt(QStringLiteral("Lumière"), true);
        QCOMPARE(tree->currentItem()->text(0), QStringLiteral("Lumière"));
        QCOMPARE(picker.selectedStyle()->name, std::string("Lumière"));
        QVERIFY(img::encodeStyle(picker.selectedStyle()->style) == original);
        const auto groups = QSettings().value(QStringLiteral("styles/groups")).toList();
        QVERIFY(groups.size() >= 2);
        QCOMPARE(groups.front().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Été"));
        const auto bytes = QByteArray::fromBase64(groups.back().toMap().value(QStringLiteral("items")).toStringList().front().toLatin1());
        const auto saved = img::decodeStylePreset(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()));
        QVERIFY(saved && saved->name == "Lumière");
        const auto taken = library.groups().front().items.front().name;
        QVERIFY(library.rename(mine, 0, QString::fromStdString(taken)));
        QCOMPARE(library.groups().back().items.front().name, taken + " 2");
        QCOMPARE(applied, 0);
    }

    void stylesPanelMenu()
    {
        StyleLibrary& lib = StyleLibrary::instance();
        lib.resetForTests();
        const size_t builtin = lib.groups().size();
        MainWindow w;
        {
            QMenu menu;
            w.panelMenuRows(QStringLiteral("styles"), menu);
            QStringList labels;
            for (QAction* a : menu.actions()) labels << (a->isSeparator() ? QStringLiteral("-") : a->text());
            QCOMPARE(labels, (QStringList{QStringLiteral("Vue en grille"), QStringLiteral("Vue en liste"), QStringLiteral("-"), QStringLiteral("Nouveau groupe…"),
                                          QStringLiteral("Charger…"), QStringLiteral("Enregistrer…")}));
            QVERIFY(menu.findChild<QAction*>(QStringLiteral("stylesListView"))->isChecked());
            QVERIFY(menu.findChild<QAction*>(QStringLiteral("stylesSave"))->isEnabled());
            menu.findChild<QAction*>(QStringLiteral("stylesNewGroup"))->trigger();
        }
        QCOMPARE(lib.groups().size(), builtin + 1);
        QCOMPARE(lib.groups().back().name, std::string("Groupe"));
        QCOMPARE(lib.newGroup(), int(builtin + 1));
        QCOMPARE(lib.groups().back().name, std::string("Groupe 1"));
        QVERIFY(lib.isUser(int(builtin)) && !lib.isUser(0));
        // Enregistrer puis charger : un groupe au nom du fichier, noms rendus uniques dans la bibliothèque
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Mes effets.asl"));
        const std::vector<img::StylePreset> two{lib.groups()[0].items[0], lib.groups()[0].items[1]};
        QVERIFY(StyleLibrary::exportFile(path, two).isEmpty());
        QVERIFY(lib.importFile(path).isEmpty());
        QCOMPARE(lib.groups().back().name, std::string("Mes effets"));
        QCOMPARE(lib.groups().back().items.size(), size_t(2));
        QCOMPARE(lib.groups().back().items[0].name, two[0].name + " 2");
        // Un second chargement garde le groupe du même nom et numérote le nouveau (PhotoCraft #30935)
        const size_t count = lib.groups().size();
        QVERIFY(lib.importFile(path).isEmpty());
        QCOMPARE(lib.groups().size(), count + 1);
        QCOMPARE(lib.groups().back().name, std::string("Mes effets 2"));
        QVERIFY(!lib.importFile(dir.filePath(QStringLiteral("absent.asl"))).isEmpty());
        // Les groupes de l'utilisateur sont gardés dans les réglages
        QCOMPARE(QSettings().value(QStringLiteral("styles/groups")).toList().size(), 4);
        lib.resetForTests();
        QCOMPARE(lib.groups().size(), builtin);
    }

    void gradient32BitPixels()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 100, false);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 100);
        w.setTool(Tool::Gradient);
        auto& g = w.tools().gradient;
        g.classic = true;
        g.preset = img::builtinGradients()[0].items[0];
        g.dither = false;
        const auto drag = [&] {
            const auto at = [canvas](double x) { return canvas->fromDoc({x, 50}).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(50));
            QTest::mouseMove(canvas, at(200));
            QTest::mouseMove(canvas, at(350));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(350));
        };
        for (auto mode : {img::ColorMode::Rgb, img::ColorMode::Grayscale}) {
            img::Document doc(400, 100);
            doc.color.format = {mode, img::SampleType::F32};
            doc.addLayer("Pixels");
            s->replaceColors(std::move(doc), QStringLiteral("32 bits"));
            const auto row = [&] {
                const auto& d = s->doc();
                std::vector<float> out(400 * d.color.format.channels());
                img::readNative(d.layer(0).pixels, d.color, {0, 50, 400, 1}, out.data());
                return out;
            };
            const int channels = s->doc().color.format.channels();
            for (auto method : {img::GradientMethod::Smooth, img::GradientMethod::Classic, img::GradientMethod::Linear, img::GradientMethod::Perceptual}) {
                g.method = method;
                w.tools().foreground = Qt::white;
                w.tools().background = Qt::black;
                g.reverse = false;
                drag();
                const auto whiteFirst = row();
                const float mid = method == img::GradientMethod::Classic || method == img::GradientMethod::Linear ? 0.5f : 0.125f;
                QVERIFY(std::abs(whiteFirst[200 * channels] - mid) < 0.01f);
                QVERIFY(whiteFirst[10 * channels] == 1 && whiteFirst[390 * channels] == 0);
                s->undo();
                w.tools().foreground = Qt::black;
                w.tools().background = Qt::white;
                g.reverse = true;
                drag();
                QVERIFY(row() == whiteFirst);
                QCOMPARE(s->doc().layerCount(), 1);
            }
            // Bandes conserve la première couleur jusqu'au deuxième arrêt, quel que soit leur ordre.
            g.method = img::GradientMethod::Stripes;
            g.reverse = false;
            w.tools().foreground = Qt::white;
            w.tools().background = Qt::black;
            drag();
            const auto stripes = row();
            QVERIFY(stripes[200 * channels] == 1 && stripes[390 * channels] == 0);
        }
    }

    void gradientPresets()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 20, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        // Le panneau Dégradés choisit le dégradé de l'outil : « Noir, Blanc » (Basiques, 3e)
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel);
        QCOMPARE(panel->groups().size(), size_t(12));
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES")) {
            auto* presets = new GradientPicker;
            presets->enablePanelActions();
            presets->topLevelItem(1)->setExpanded(true);
            PresetPanel shot(presets);
            shot.resize(300, 420);
            shot.show();
            QCoreApplication::processEvents();
            shot.grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/degrades.png"));
        }
        panel->choose(0, 2);
        QCOMPARE(QString::fromStdString(w.tools().gradient.preset.name), QStringLiteral("Noir, Blanc"));
        // Le clic a posé un calque Dégradé sur le calque de pixels (PhotoCraft 959ac1a796) : retiré ici
        QCOMPARE(s->doc().layerCount(), 2);
        s->undo();
        QCOMPARE(s->doc().layerCount(), 1);
        // Le dégradé tracé suit ces arrêts, quelles que soient les couleurs de premier plan et d'arrière-plan
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::green;
        img::GradientOptions o;
        o.stops = w.tools().gradientStops();
        o.dither = false;
        QVERIFY(s->gradient(QPointF(0, 10), QPointF(100, 10), o));
        const img::Rgba8 left = s->doc().layer(0).pixelAt(0, 10), right = s->doc().layer(0).pixelAt(99, 10);
        QVERIFY(left.r < 5 && left.g < 5 && left.a == 255);
        QVERIFY(right.r > 245 && right.g > 245 && right.b > 245);
        // « Premier plan vers transparent » : Transparence décochée, le dégradé reste opaque
        panel->choose(0, 1);
        w.tools().gradient.transparency = false;
        const img::GradientStops opaque = w.tools().gradientStops();
        QVERIFY(std::all_of(opaque.begin(), opaque.end(), [](const auto& st) { return st.second[3] == 1.0f; }));
        w.tools().gradient.transparency = true;
        QCOMPARE(w.tools().gradientStops().back().second[3], 0.0f);
        // Méthode (#12004) : Lisse par défaut, après Transparence ; Bandes garde chaque couleur jusqu'à l'arrêt suivant
        auto* method = w.findChild<QComboBox*>(QStringLiteral("gradientMethod"));
        QVERIFY(method);
        QCOMPARE(method->currentText(), QStringLiteral("Lisse"));
        QCOMPARE(method->count(), 5);
        method->setCurrentIndex(method->findText(QStringLiteral("Bandes")));
        QCOMPARE(w.tools().gradient.method, img::GradientMethod::Stripes);
        panel->choose(0, 2);
        QCOMPARE(img::sampleGradient(w.tools().gradientStops(), 0.9f)[0], 0.0f);
        method->setCurrentIndex(method->findText(QStringLiteral("Lisse")));
        QCOMPARE(w.tools().gradient.method, img::GradientMethod::Smooth);
    }

    void patternLibrary()
    {
        auto& lib = PatternLibrary::instance();
        lib.reset();
        const auto restore = qScopeGuard([&] { lib.reset(); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("Tissus.pat"));
        const int base = static_cast<int>(lib.names().size());
        QSignalSpy errors(&lib, &PatternLibrary::storageError);
        lib.add({"Étoffe", 2, 1, {220, 40, 100, 255, 0, 0, 0, 0}});
        lib.add({"Étoffe", 1, 1, {50, 20, 10, 128}});
        const auto firstId = lib.groups().back().items.front().id;
        QVERIFY(!firstId.empty() && firstId != lib.groups().back().items.back().id);
        lib.rename(0, QStringLiteral("Cases"));
        lib.remove(1);
        lib.reload();
        QCOMPARE(errors.count(), 0);
        QCOMPARE(lib.names().size(), base + 1);
        QCOMPARE(lib.names().front(), QStringLiteral("Cases"));
        QCOMPARE(lib.groups().back().items.front().id, firstId);
        // 240 caractères au plus, sans en couper un en deux (PhotoCraft #31613)
        lib.rename(0, QString::fromUtf8("🎨").repeated(300));
        QCOMPARE(lib.names().front(), QString::fromUtf8("🎨").repeated(240));
        lib.rename(0, QStringLiteral("Cases"));
        QString error;
        QVERIFY2(lib.exportFile(path, {base, base - 1}, error), qPrintable(error));
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const auto raw = saved.readAll();
        saved.close();
        QVERIFY(raw.startsWith("8BPT"));
        QVERIFY(!lib.exportFile(path, {-1}, error) && !error.isEmpty());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), raw);
        saved.close();
        lib.reset();
        QVERIFY2(lib.importFile(path, error), qPrintable(error));
        QCOMPARE(lib.names().size(), base + 2);
        QCOMPARE(lib.groups().back().items.front().width, 1);
        QCOMPARE(lib.groups().back().items.front().at(0, 0), (img::Rgba8{50, 20, 10, 128}));
        QCOMPARE(lib.groups().back().items.back().at(1, 0).a, 0);
        QCOMPARE(lib.groups().back().items.back().id, firstId);
        lib.rename(base, QStringLiteral("Retouché"));
        QVERIFY2(lib.importFile(path, error), qPrintable(error));
        lib.reload();
        QCOMPARE(lib.names().size(), base + 2);
        QCOMPARE(lib.names().at(base), QStringLiteral("Étoffe"));
        QSignalSpy changed(&lib, &PatternLibrary::changed);
        QVERIFY(saved.open(QIODevice::WriteOnly | QIODevice::Truncate));
        saved.write(raw.chopped(1));
        saved.close();
        QVERIFY(!lib.importFile(path, error) && !error.isEmpty());
        QCOMPARE(changed.count(), 0);
        QCOMPARE(lib.names().size(), base + 2);
        lib.removeSelected({base, base + 1});
        QCOMPARE(changed.count(), 1);
        lib.reload();
        QCOMPARE(lib.names().size(), base);
        QCOMPARE(errors.count(), 0);
    }

    void presetGroupClash()
    {
        auto& brushes = BrushLibrary::instance();
        auto& gradients = GradientStore::instance();
        brushes.reset();
        gradients.reset();
        const auto restore = qScopeGuard([&] {
            brushes.reset();
            gradients.reset();
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto abr = dir.filePath(QStringLiteral("Encres.abr"));
        const auto grd = dir.filePath(QStringLiteral("Encres.grd"));
        QString msg;
        QVERIFY2(brushes.exportAbr(abr, {0, 1}, msg), qPrintable(msg));
        auto g = gradients.groups().front().items.at(2);
        g.name = "Pastel";
        QVERIFY(GradientStore::exportFile(grd, {{g, {"Subtils"}}}).isEmpty());
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        int prompts = 0;
        const auto answer = [&](QMessageBox::ButtonRole role) {
            QTimer::singleShot(0, &w, [&, role] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                QTimer::singleShot(3000, box, &QDialog::reject);
                ++prompts;
                QVERIFY(box->text().contains(QStringLiteral("Encres")));
                QCOMPARE(box->buttonRole(box->defaultButton()), QMessageBox::AcceptRole);
                QCOMPARE(box->escapeButton(), box->button(QMessageBox::Cancel));
                if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty() && prompts == 1)
                    box->grab().save(shots + QStringLiteral("/import-groupe.png"));
                for (auto* button : box->buttons())
                    if (box->buttonRole(button) == role) {
                        button->click();
                        return;
                    }
                QFAIL("Choix d'import absent");
            });
        };
        const int base = brushes.count();
        QVERIFY(w.openFile(abr));
        const auto first = brushes.at(base)->name;
        QVERIFY(brushes.rename(base, QStringLiteral("Modifiée")));
        QSignalSpy changed(&brushes, &BrushLibrary::changed);
        answer(QMessageBox::RejectRole);
        QVERIFY(!w.openFile(abr));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(brushes.count(), base + 2);
        QCOMPARE(brushes.at(base)->name, std::string("Modifiée"));
        answer(QMessageBox::AcceptRole);
        QVERIFY(w.openFile(abr));
        QCOMPARE(brushes.at(base + 2)->group, std::string("Encres 2"));
        QCOMPARE(brushes.at(base)->name, std::string("Modifiée"));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Encres 2")));
        w.tools().brushPresets[Tool::Eraser] = brushes.at(base + 1)->name;
        w.tools().brushPresets[Tool::Pencil] = brushes.at(base + 2)->name;
        answer(QMessageBox::DestructiveRole);
        QVERIFY(w.openFile(abr));
        QCOMPARE(brushes.count(), base + 4);
        QCOMPARE(brushes.at(base)->group, std::string("Encres 2"));
        QCOMPARE(brushes.at(base + 2)->group, std::string("Encres"));
        QCOMPARE(brushes.at(base)->name, first);
        QVERIFY(!w.tools().brushPresets.contains(Tool::Eraser));
        QCOMPARE(w.tools().brushPresets.at(Tool::Pencil), first);
        QCOMPARE(changed.count(), 2);
        brushes.reload();
        QCOMPARE(brushes.count(), base + 4);
        QCOMPARE(brushes.at(base + 2)->group, std::string("Encres"));

        const auto initial = gradients.groups().size();
        QVERIFY(w.openFile(grd));
        auto edited = gradients.groups();
        edited.back().subgroups.front().items.front().name = "Modifié";
        gradients.setGroups(edited);
        answer(QMessageBox::RejectRole);
        QVERIFY(!w.openFile(grd));
        QVERIFY(gradients.groups() == edited);
        answer(QMessageBox::AcceptRole);
        QVERIFY(w.openFile(grd));
        QCOMPARE(gradients.groups().back().name, std::string("Encres (2)"));
        QCOMPARE(gradients.groups().size(), initial + 2);
        answer(QMessageBox::DestructiveRole);
        QVERIFY(w.openFile(grd));
        QCOMPARE(gradients.groups().size(), initial + 2);
        QCOMPARE(gradients.groups()[initial].name, std::string("Encres (2)"));
        QCOMPARE(gradients.groups().back().name, std::string("Encres"));
        QCOMPARE(gradients.groups().back().subgroups.front().items.front().name, std::string("Pastel 2"));
        // Un échec après confirmation ne supprime pas le groupe à remplacer.
        QFile broken(grd);
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        broken.write("GRD");
        broken.close();
        const auto kept = gradients.groups();
        answer(QMessageBox::DestructiveRole);
        QVERIFY(!gradients.importFile(grd, &w).error.isEmpty());
        QVERIFY(kept == gradients.groups());
        QCOMPARE(prompts, 7);
        // Le suffixe d'un groupe de formes fait partie du budget UTF-8.
        const QString longName(128, QChar(0xe9));
        const auto numbered = choosePresetGroup(nullptr, PresetKind::Brushes, longName, {longName}, 0);
        QCOMPARE(numbered.name, longName.left(127) + QStringLiteral(" 2"));
        const QString ascii(260, QLatin1Char('A'));
        QCOMPARE(presetGroupName(PresetKind::Brushes, ascii, 3), ascii.left(253) + QStringLiteral(" 3"));
        QCOMPARE(presetGroupName(PresetKind::Brushes, ascii.left(254) + QStringLiteral("🦋")), ascii.left(254));
        QCOMPARE(presetGroupName(PresetKind::Gradients, ascii), ascii);
    }

    void openPresetFiles()
    {
        auto& brushes = BrushLibrary::instance();
        auto& gradients = GradientStore::instance();
        auto& styles = StyleLibrary::instance();
        auto& swatches = SwatchStore::instance();
        const auto reset = [&] {
            brushes.reset();
            gradients.reset();
            styles.resetForTests();
            swatches.reset();
        };
        reset();
        const auto restore = qScopeGuard(reset);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto abr = dir.filePath(QStringLiteral("Peinture.ABR"));
        const auto grd = dir.filePath(QStringLiteral("Soleil.grd"));
        const auto asl = dir.filePath(QStringLiteral("Effets.asl"));
        const auto acb = dir.filePath(QStringLiteral("Encres.ACB"));
        QFile book(acb);
        QVERIFY(book.open(QIODevice::WriteOnly));
        // Livre sans titre, une couleur RVB en ton direct.
        const QByteArray bytes = QByteArray::fromHex("38424342 0001 0001 00000000 00000000 00000000 00000000"
                                                    "0001 0001 0000 0000 00000002 00340032 343220202020 22aacc 7370666c73706f74");
        QCOMPARE(book.write(bytes), bytes.size());
        book.close();
        const auto aco = dir.filePath(QStringLiteral("Couleurs.aco"));
        const auto act = dir.filePath(QStringLiteral("Table.ACT"));
        const auto ase = dir.filePath(QStringLiteral("Nuances.ase"));
        QString msg;
        QVERIFY2(brushes.exportAbr(abr, {0, 1}, msg), qPrintable(msg));
        QVERIFY(GradientStore::exportFile(grd, {{gradients.groups().front().items.at(2), {}}}).isEmpty());
        QVERIFY(StyleLibrary::exportFile(asl, {styles.groups().front().items.front()}).isEmpty());
        QVERIFY(swatches.exportFile(aco, img::SwatchFormat::Aco).isEmpty());
        QVERIFY(swatches.exportFile(act, img::SwatchFormat::Act).isEmpty());
        QVERIFY(swatches.exportFile(ase, img::SwatchFormat::Ase).isEmpty());
        const int base = brushes.count();
        const int colors = swatches.count();
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        // Depuis l'accueil, ouvrir une bibliothèque montre le panneau sans ouvrir de document.
        QVERIFY(w.openFile(abr));
        QCOMPARE(w.documentArea()->count(), 0);
        QCOMPARE(brushes.count(), base + 2);
        QCOMPARE(brushes.at(base)->group, std::string("Peinture"));
        QCOMPARE(w.tools().brushPreset(), brushes.at(base)->name);
        QTRY_VERIFY(w.findChild<BrushesPanel*>()->isVisible());
        auto* view = w.newDocument(320, 240, false);
        auto* s = view->session();
        const int before = s->history().index();
        QVERIFY(w.openFile(grd));
        QCOMPARE(gradients.groups().back().name, std::string("Soleil"));
        QTRY_VERIFY(w.panel(QStringLiteral("gradients"))->isVisible());
        QVERIFY(w.openFile(asl));
        QCOMPARE(styles.groups().back().name, std::string("Effets"));
        QTRY_VERIFY(w.panel(QStringLiteral("styles"))->isVisible());
        QVERIFY(w.openFile(aco));
        QVERIFY(swatches.count() > colors);
        const int after = swatches.count();
        QTRY_VERIFY(w.panel(QStringLiteral("swatches"))->isVisible());
        dropFiles(w, view->mapTo(&w, view->rect().center()), {act, ase});
        QVERIFY(swatches.count() > after + colors);
        const int beforeBook = swatches.count();
        QVERIFY(w.openFile(acb));
        QCOMPARE(swatches.count(), beforeBook + 1);
        QCOMPARE(swatches.groups().back().name, std::string("Encres"));
        const auto& entry = swatches.groups().back().entries.front();
        QCOMPARE(entry.name, std::string("42"));
        QCOMPARE(entry.kind, img::SwatchKind::Spot);
        QCOMPARE(SwatchStore::display(entry), QColor(0x22, 0xaa, 0xcc));
        QCOMPARE(w.currentSession(), s);
        QCOMPARE(w.documentArea()->count(), 1);
        QCOMPARE(s->history().index(), before);
        QVERIFY(!view->isTransforming() && !s->hasPendingPlaces());
        // Un dépôt mixte importe le nuancier et place seulement l'image dans le cadre visé.
        const auto photo = dir.filePath(QStringLiteral("Photo.png"));
        QImage image(20, 20, QImage::Format_RGB32);
        image.fill(Qt::cyan);
        QVERIFY(image.save(photo));
        const int frame = s->makeFrame(img::rectShape(20, 20, 80, 60), std::nullopt, QStringLiteral("Cadre"), -1);
        const int previous = swatches.count();
        dropFiles(w, view->mapTo(&w, view->fromDoc({60, 50}).toPoint()), {ase, photo});
        QCOMPARE(swatches.count(), previous + colors);
        QCOMPARE(img::frameContent(s->doc(), frame + 1), frame);
        QCOMPARE(s->doc().activeLayer()->name, std::string("Photo"));
        QVERIFY(!view->isTransforming() && !s->hasPendingPlaces());
        QString message;
        QTimer::singleShot(0, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                message = box->text();
                box->accept();
            }
        });
        QVERIFY(!w.openFile(dir.filePath(QStringLiteral("absent.abr"))));
        QVERIFY(message.contains(QStringLiteral("absent.abr")));
        QCOMPARE(brushes.count(), base + 2);
        QCOMPARE(w.documentArea()->count(), 1);
    }

    // Incrustation de motif : la confirmation nomme et retire l'entrée de la bibliothèque, jamais la copie du calque.
    void overlayPatternDelete()
    {
        auto& lib = PatternLibrary::instance();
        lib.reset();
        const auto restore = qScopeGuard([&] { lib.reset(); });
        const int base = static_cast<int>(lib.names().size());
        lib.add({"Même nom", 1, 1, {12, 45, 99, 255}});
        lib.add({"Même nom", 1, 1, {43, 61, 93, 255}});
        const auto copy = lib.groups().back().items.front();
        const auto next = lib.groups().back().items.back();
        LayerStyleDialog::State state;
        auto& effect = state.style.items.emplace_back(img::defaultEffect(img::FxKind::PatternOverlay));
        effect.pattern = copy;
        effect.pattern.name = "Copie du calque";
        LayerStyleDialog dialog(nullptr, state, img::FxKind::PatternOverlay, {});
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* remove = dialog.findChild<QAction*>(QStringLiteral("overlayPatternDelete"));
        QComboBox* field = nullptr;
        for (auto* c : dialog.findChildren<QComboBox*>(QStringLiteral("effectPattern")))
            if (c->isVisible()) field = c;
        QVERIFY(remove && field);
        QCOMPARE(field->currentIndex(), base);
        int asked = 0;
        const auto answer = [&](QMessageBox::StandardButton button) {
            QTimer::singleShot(0, &dialog, [&, button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                QTimer::singleShot(3000, box, &QDialog::reject);
                ++asked;
                QCOMPARE(box->parentWidget(), &dialog);
                QVERIFY(box->text().contains(QStringLiteral("Même nom")));
                QVERIFY(box->button(QMessageBox::Ok) && box->button(QMessageBox::Cancel));
                box->button(button)->click();
            });
            remove->trigger();
        };
        answer(QMessageBox::Cancel);
        QCOMPARE(asked, 1);
        QCOMPARE(lib.names().size(), base + 2);
        QCOMPARE(field->currentIndex(), base);
        answer(QMessageBox::Ok);
        QCOMPARE(asked, 2);
        QCOMPARE(lib.names().size(), base + 1);
        QCOMPARE(lib.groups().back().items.front().id, next.id);
        QCOMPARE(dialog.current()->pattern.id, copy.id);
        QCOMPARE(field->currentText(), QStringLiteral("Copie du calque"));
        // Un choix encore absent du calque est remplacé par le premier motif disponible.
        field->setCurrentIndex(base);
        QCOMPARE(dialog.current()->pattern.id, next.id);
        answer(QMessageBox::Ok);
        QCOMPARE(asked, 3);
        QCOMPARE(lib.names().size(), base);
        QCOMPARE(dialog.current()->pattern.id, lib.groups().front().items.front().id);
        QCOMPARE(field->currentIndex(), 0);
        dialog.reject();
        QCOMPARE(lib.names().size(), base);
    }

    void patternPanelFiles()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        auto& lib = PatternLibrary::instance();
        lib.reset();
        const auto restore = qScopeGuard([&] {
            lib.reset();
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1360, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(60, 40, false)->session();
        const int history = s->history().index();
        const int base = static_cast<int>(lib.names().size());
        auto* panel = w.panel(QStringLiteral("patterns"))->findChild<PatternPicker*>();
        QVERIFY(panel);
        auto* color = w.findChild<ads::CDockWidget*>(QStringLiteral("color"));
        QVERIFY(color);
        for (auto* dock : color->dockAreaWidget()->dockWidgets())
            if (dock->objectName() == QLatin1String("patterns")) dock->setAsCurrentTab();
        auto* grid = w.panel(QStringLiteral("patterns"))->findChild<QAbstractItemView*>(QStringLiteral("presetGrid"));
        QTRY_VERIFY(grid && grid->isVisible());
        const auto choose = [&](const QString& name) {
            QTimer::singleShot(0, &w, [name] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                auto* edit = dlg->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
                QVERIFY(edit);
                edit->setText(name);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            });
        };
        QMenu empty;
        panel->fillMenu(empty);
        QVERIFY(empty.findChild<QAction*>(QStringLiteral("patternsImport"))->isEnabled());
        QVERIFY(!empty.findChild<QAction*>(QStringLiteral("patternsExport"))->isEnabled());
        lib.add({"Test A", 1, 1, {50, 30, 20, 255}});
        lib.add({"Test B", 1, 1, {77, 29, 66, 255}});
        auto* group = panel->topLevelItem(panel->topLevelItemCount() - 1);
        panel->setCurrentItem(group->child(0));
        group->child(1)->setSelected(true);
        QMenu multi;
        panel->fillMenu(multi);
        QVERIFY(!multi.findChild<QAction*>(QStringLiteral("patternsRename"))->isEnabled());
        const auto path = dir.filePath(QStringLiteral("Rouleau"));
        choose(path);
        multi.findChild<QAction*>(QStringLiteral("patternsExport"))->trigger();
        QVERIFY(QFileInfo::exists(path + QStringLiteral(".pat")));
        const auto confirm = [&] {
            QTimer::singleShot(0, &w, [] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                box->button(QMessageBox::Yes)->click();
            });
        };
        confirm();
        QTest::keyClick(grid, Qt::Key_Delete);
        QCOMPARE(lib.names().size(), base);
        QCOMPARE(s->doc().layerCount(), 1);
        QCOMPARE(s->history().index(), history);
        choose(path + QStringLiteral(".pat"));
        empty.findChild<QAction*>(QStringLiteral("patternsImport"))->trigger();
        QCOMPARE(lib.names().size(), base + 2);
        panel->setCurrentItem(panel->topLevelItem(panel->topLevelItemCount() - 1)->child(0));
        QTimer::singleShot(0, &w, [] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setTextValue(QStringLiteral("Soie"));
            dialog->accept();
        });
        QTest::keyClick(grid, Qt::Key_F2);
        QCOMPARE(lib.names().at(base), QStringLiteral("Soie"));
        QCOMPARE(panel->selectedItems().size(), 1);
        panel->choose(panel->topLevelItemCount() - 1, 0);
        QCOMPARE(w.tools().pattern.name, std::string("Soie"));
        PresetManagerDialog manager(&w);
        manager.setKind(PresetManagerDialog::Patterns);
        auto* button = manager.findChild<QPushButton*>(QStringLiteral("presetLoadPatterns"));
        QVERIFY(button && !button->isHidden());
        choose(path + QStringLiteral(".pat"));
        button->click();
        QCOMPARE(manager.list()->count(), base + 2);
        QCOMPARE(manager.list()->item(base)->text(), QStringLiteral("Test A"));
        lib.reset();
        QVERIFY(w.openFile(path + QStringLiteral(".pat")));
        QCOMPARE(lib.names().size(), base + 2);
        QCOMPARE(w.currentCanvas()->session(), s);
        QCOMPARE(s->history().index(), history);
    }

    void patterns()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 20, false);
        QTRY_VERIFY(canvas->width() > 30);
        Session* s = canvas->session();
        // Le panneau Motifs choisit le motif (Géométriques › Grille)
        auto* panel = w.panel(QStringLiteral("patterns"))->findChild<PatternPicker*>();
        QVERIFY(panel);
        panel->choose(0, 3);
        QCOMPARE(QString::fromStdString(w.tools().pattern.name), QStringLiteral("Grille"));
        // Remplir avec le motif : la grille (0,55 sur ses lignes x = 0 et y = 0, blanc ailleurs)
        QVERIFY(s->fill({}, {}, QStringLiteral("Remplir"), &w.tools().pattern));
        QCOMPARE(int(s->doc().layer(0).pixelAt(0, 5).r), 140);
        QCOMPARE(int(s->doc().layer(0).pixelAt(5, 5).r), 255);
        QCOMPARE(int(s->doc().layer(0).pixelAt(16, 5).r), 140);
        // Utiliser comme motif : la sélection rectangulaire devient un motif de « Mes motifs », choisi
        s->doc().layer(0).pixels.fillRect({0, 0, 4, 4}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 4, 4));
        s->combineSelection(img::Mask::rect(40, 20, {0, 0, 4, 4}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const size_t groups = PatternLibrary::instance().groups().size();
        w.definePatternName_ = QStringLiteral("Rouge");
        QVERIFY(w.command(QStringLiteral("edit.definePattern"))->isEnabled());
        w.command(QStringLiteral("edit.definePattern"))->trigger();
        QCOMPARE(QString::fromStdString(w.tools().pattern.name), QStringLiteral("Rouge"));
        QCOMPARE(w.tools().pattern.width, 4);
        QVERIFY(PatternLibrary::instance().groups().size() >= groups);
        QCOMPARE(QString::fromStdString(PatternLibrary::instance().groups().back().items.back().name), QStringLiteral("Rouge"));
        // Grisé avec une sélection elliptique ; une zone transparente est refusée (PhotoCraft)
        s->combineSelection(img::Mask::ellipse(40, 20, 2, 2, 20, 18, true), img::Mask::Op::Replace, QStringLiteral("Ellipse de sélection"));
        QTRY_VERIFY(!w.command(QStringLiteral("edit.definePattern"))->isEnabled());
        const int empty = s->doc().addLayer("Vide");
        for (int i = 0; i < s->doc().layerCount(); ++i) s->doc().layer(i).visible = i == empty;
        s->combineSelection(img::Mask::rect(40, 20, {20, 2, 6, 6}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.definePattern"))->isEnabled());
        bool refused = false;
        QTimer::singleShot(0, &w, [&refused] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box && box->text().contains(QStringLiteral("est vide")));
            refused = true;
            box->accept();
        });
        w.command(QStringLiteral("edit.definePattern"))->trigger();
        QVERIFY(refused && w.tools().pattern.name == "Rouge");
        s->doc().removeLayer(empty);
        for (int i = 0; i < s->doc().layerCount(); ++i) s->doc().layer(i).visible = true;
        // Pot de peinture en mode Motif, hors sélection
        s->deselect();
        w.tools().bucket.usePattern = true;
        QVERIFY(s->bucketFill(QPoint(30, 10), {}, 32, true, true, false, {}, &w.tools().pattern));
        QCOMPARE(int(s->doc().layer(0).pixelAt(24, 8).r), 255);
        QCOMPARE(int(s->doc().layer(0).pixelAt(24, 8).g), 0);
        // Pièce, « Utiliser le motif » : la sélection prend la texture du motif (Lignes diagonales), raccordée au fond
        w.setTool(Tool::Patch);
        w.tools().pattern = img::builtinPatterns()[0].items[1];
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 20}, {128, 128, 128, 255});
        s->combineSelection(img::Mask::rect(40, 20, {10, 4, 16, 12}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        auto* use = w.findChild<QPushButton*>(QStringLiteral("usePattern"));
        QVERIFY(use && use->isVisible()); // la page de la Pièce est affichée dans la barre d'options
        QVERIFY(use);
        use->click();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection de la pièce")); // PhotoCraft #12117
        int low = 255, high = 0;
        for (int x = 12; x < 24; ++x) {
            low = std::min(low, int(s->doc().layer(0).pixelAt(x, 10).r));
            high = std::max(high, int(s->doc().layer(0).pixelAt(x, 10).r));
        }
        QVERIFY(high - low > 40); // les lignes du motif sont visibles
        QCOMPARE(int(s->doc().layer(0).pixelAt(2, 2).r), 128); // hors sélection : rien ne change
        // Une sélection adoucie ne peut pas devenir un motif
        s->combineSelection(img::Mask::ellipse(40, 20, 2, 2, 22, 14, true), img::Mask::Op::Replace, QStringLiteral("Ellipse de sélection"));
        QVERIFY(!s->patternFromImage());
    }

    void patternStamp()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 40, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::PatternStamp);
        QCOMPARE(w.tools().tool, Tool::PatternStamp);
        w.tools().pattern = img::builtinPatterns()[0].items[0]; // Damier 16 px : 204 et 255
        w.tools().patternStamp.size = 30;
        w.tools().patternStamp.hardness = 1;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20.25, 20.25));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Tampon de motif"));
        // Aligné : le damier part de l'origine du document (cases de 8 px, 204 sur les cases paires)
        QCOMPARE(int(s->doc().layer(0).pixelAt(12, 12).r), 204);
        QCOMPARE(int(s->doc().layer(0).pixelAt(12, 20).r), 255);
        QCOMPARE(int(s->doc().layer(0).pixelAt(20, 20).r), 204);
        QCOMPARE(int(s->doc().layer(0).pixelAt(20, 20).a), 255);
        // Non aligné : le damier part du point cliqué
        w.tools().patternAligned = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60.25, 20.25));
        QCOMPARE(int(s->doc().layer(0).pixelAt(60, 20).r), 204);
        QCOMPARE(int(s->doc().layer(0).pixelAt(68, 20).r), 255);
        // Échelle et Angle du motif, Impressionniste, Angle de la forme (PhotoCraft, barre du Tampon de motif)
        auto* scale = w.findChild<QSpinBox*>(QStringLiteral("patternScale"));
        auto* angle = w.findChild<QSpinBox*>(QStringLiteral("patternAngle"));
        auto* dabs = w.findChild<QCheckBox*>(QStringLiteral("patternImpressionist"));
        QVERIFY(scale->isVisible() && scale->value() == 100 && scale->minimum() == 1 && scale->maximum() == 1000);
        QVERIFY(angle->value() == 0 && angle->minimum() == -180 && angle->maximum() == 180 && !dabs->isChecked());
        w.tools().patternAligned = true;
        scale->setValue(200); // cases de 16 px
        w.tools().patternStamp.size = 30;
        w.tools().patternStamp.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20.25, 20.25));
        QCOMPARE(int(s->doc().layer(0).pixelAt(12, 12).r), 204);
        QCOMPARE(int(s->doc().layer(0).pixelAt(20, 12).r), 255);
        QCOMPARE(int(s->doc().layer(0).pixelAt(24, 24).r), 204);
        scale->setValue(100);
        dabs->click();
        w.tools().patternStamp.size = 30; // les champs ont réécrit la forme de la barre
        w.tools().patternStamp.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20.25, 20.25)); // un disque d'une seule couleur
        for (int x : {10, 14, 20, 28}) QCOMPARE(int(s->doc().layer(0).pixelAt(x, 20).r), 204);
        int angles = 0;
        for (QSpinBox* field : w.findChildren<QSpinBox*>(QStringLiteral("brushAngle")))
            if (field->isVisible()) {
                ++angles;
                field->setValue(-30);
            }
        QVERIFY(angles == 1 && w.tools().patternStamp.angle == -30.0f);
        QVERIFY2(w.findChild<QSpinBox*>(QStringLiteral("patternScale"))->parentWidget()->sizeHint().width() < 1155,
                 qPrintable(QString::number(scale->parentWidget()->sizeHint().width()))); // tient dans une fenêtre de 1200 px
        // Dans une fenêtre étroite, Qt ne doit pas masquer toute la barre, y compris au retour au Pinceau.
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* next = page->findChild<QToolButton*>(QStringLiteral("optionsNext"));
        auto* previous = page->findChild<QToolButton*>(QStringLiteral("optionsPrevious"));
        QVERIFY(next && previous);
        w.resize(960, 800);
        QTRY_VERIFY(scale->isVisible() && next->isVisible() && next->isEnabled());
        next->click();
        QVERIFY(previous->isEnabled());
        QVERIFY(angle->mapTo(page, angle->rect().topRight()).x() < page->width());
        // Les réglages de la Forme d'historique artistique sont eux aussi accessibles à 960 px.
        w.setTool(Tool::ArtHistoryBrush);
        auto* art = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* pen = art->findChild<QToolButton*>(QStringLiteral("artPressureSize"));
        auto* more = art->findChild<QToolButton*>(QStringLiteral("optionsNext"));
        QVERIFY(pen && more);
        QTRY_VERIFY(pen->isVisible() && more->isVisible() && more->isEnabled());
        for (int i = 0; i < 5 && more->isEnabled(); ++i) more->click();
        QVERIFY(pen->mapTo(art, pen->rect().topRight()).x() < more->x());
        w.resize(1200, 800);
        for (const auto& [tool, shown] : std::initializer_list<std::pair<Tool, int>>{{Tool::Brush, 1}, {Tool::Pencil, 1}, {Tool::Eraser, 1}, {Tool::CloneStamp, 0},
                                                                                      {Tool::Healing, 1}, {Tool::HistoryBrush, 1}, {Tool::ArtHistoryBrush, 1}, {Tool::Blur, 0},
                                                                                      {Tool::Sharpen, 1}, {Tool::Smudge, 1}, {Tool::Dodge, 1}, {Tool::Burn, 1}, {Tool::Sponge, 1},
                                                                                      {Tool::ColorReplacement, 1}, {Tool::BackgroundEraser, 1}, {Tool::QuickSelection, 1}}) {
            w.setTool(tool);
            QCoreApplication::processEvents();
            int count = 0;
            for (QSpinBox* field : w.findChildren<QSpinBox*>(QStringLiteral("brushAngle"))) count += field->isVisible();
            QVERIFY2(count == shown, qPrintable(QStringLiteral("%1 %2").arg(toolName(tool)).arg(count)));
        }
    }

    void brushCursorBackdrop()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(320, 220, true);
        QTRY_VERIFY(canvas->width() > 200);
        canvas->zoomActual();
        w.setTool(Tool::Brush);
        w.tools().foreground = Qt::black;
        auto& b = w.tools().brush;
        b = img::BrushSettings{};
        b.size = 100;
        b.hardness = 1;
        b.pressureSize = false;
        Session* s = canvas->session();
        const auto fill = [&](img::Rgba8 color) {
            s->doc().layer(0).pixels.fillRect(s->doc().bounds(), color);
            s->notifyPixels(s->docRect());
            s->commit(QStringLiteral("Fond"));
        };
        fill({255, 0, 0, 255});
        const QPoint center = canvas->fromDoc({160, 110}).toPoint();
        QEnterEvent enter(center, center, canvas->mapToGlobal(QPointF(center)));
        QApplication::sendEvent(canvas, &enter);
        const auto tone = [&] {
            QImage overlay(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            overlay.fill(Qt::transparent);
            QPainter p(&overlay);
            canvas->paintOverlay(p, canvas->rect());
            paintPointer(p, canvas);
            p.end();
            // L'anneau tombe à 49 ou 50 points du centre selon l'arrondi
            QColor ring = overlay.pixelColor(center + QPoint(49, 0));
            if (const QColor next = overlay.pixelColor(center + QPoint(50, 0)); next.alpha() > ring.alpha()) ring = next;
            return ring.alpha() < 120 ? -1 : ring.red() > 127 ? 1 : 0;
        };
        QCOMPARE(tone(), 1); // rouge sur le composite, anneau blanc
        s->selectChannel(0, false);
        QCOMPARE(tone(), 0); // la couche Rouge seule montre du blanc
        s->selectChannel(1, false);
        QCOMPARE(tone(), 1);
        s->selectChannel(-1, false);
        fill({255, 255, 255, 255});
        QCOMPARE(tone(), 0);
        QTest::mousePress(canvas, Qt::LeftButton, {}, center);
        QVERIFY(s->doc().layer(0).pixelAt(160, 110).r < 10);
        QCOMPARE(tone(), 0); // couleur figée pendant le trait
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, center);
        QCOMPARE(tone(), 1);
        s->undo();
        QCOMPARE(tone(), 0);
    }

    // Les deux grilles de pointes suivent la hauteur du panneau et laissent les autres réglages en place (#28353).
    void brushTipGrids()
    {
        ToolState tools;
        tools.tool = Tool::Brush;
        tools.brush.opacity = 0.41f;
        tools.brush.flow = 0.73f;
        BrushSettingsPanel panel(&tools);
        panel.resize(620, 740);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* main = panel.findChild<QListWidget*>(QStringLiteral("brushTips"));
        auto* dual = panel.findChild<QListWidget*>(QStringLiteral("dualTips"));
        QVERIFY(main && dual && main->isVisible() && main->count() > 5);
        const auto checkGrid = [&](QListWidget* grid) {
            QCOMPARE(grid->iconSize(), QSize(32, 32));
            QVERIFY(grid->viewport()->height() >= 2 * grid->gridSize().height());
            const int height = grid->height();
            panel.resize(620, 940);
            QTRY_COMPARE(grid->height(), height + 200);
            panel.resize(620, 260);
            QTRY_VERIFY(grid->viewport()->height() >= 2 * grid->gridSize().height());
            panel.resize(620, 740);
            QTRY_COMPARE(grid->height(), height);
        };
        checkGrid(main);
        auto* item = main->item(5);
        const auto& preset = *BrushLibrary::instance().at(item->data(Qt::UserRole).toInt());
        QCOMPARE(item->text(), QString::number(std::lround(preset.brush.size)));
        QCOMPARE(item->toolTip(), QString::fromStdString(preset.name));
        QVERIFY(item->data(Qt::AccessibleTextRole).toString().contains(item->toolTip()));
        emit main->itemClicked(item);
        QCOMPARE(tools.brush.size, preset.brush.size);
        QCOMPARE(tools.brush.spacing, preset.brush.spacing);
        QCOMPARE(tools.brush.opacity, 0.41f);
        QCOMPARE(tools.brush.flow, 0.73f);
        QCOMPARE(main->currentItem(), item);
        panel.showSection(4);
        QTRY_VERIFY(dual->isVisible());
        QCOMPARE(dual->count(), main->count());
        checkGrid(dual);
        QCOMPARE(dual->item(5)->text(), item->text());
    }

    void brushCursorTip()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(320, 220, false);
        QTRY_VERIFY(canvas->width() > 200);
        canvas->zoomActual();
        w.setTool(Tool::Brush);
        auto& b = w.tools().brush;
        b = img::BrushSettings{};
        b.size = 80;
        b.pressureSize = false;
        b.roundness = .5f;
        img::BrushTip tip;
        tip.width = 40;
        tip.height = 20;
        tip.data.resize(800);
        for (int y = 0; y < 20; ++y) std::fill_n(tip.data.begin() + y * 40, 12, uint16_t(65535));
        b.tip = std::make_shared<const img::BrushTip>(tip);
        const QPoint center = canvas->fromDoc({160, 110}).toPoint();
        QEnterEvent enter(center, center, canvas->mapToGlobal(QPointF(center)));
        QApplication::sendEvent(canvas, &enter);
        const auto bounds = [&] {
            QImage overlay(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            overlay.fill(Qt::transparent);
            QPainter p(&overlay);
            canvas->paintOverlay(p, canvas->rect());
            paintPointer(p, canvas);
            p.end();
            QRect box;
            for (int y = -60; y <= 60; ++y)
                for (int x = -60; x <= 60; ++x)
                    if (qAlpha(overlay.pixel(center + QPoint(x, y))) >= 120) box |= QRect(x, y, 1, 1);
            return box;
        };
        const auto near = [](QRect box, QRect expected) {
            return box.adjusted(-2, -2, 2, 2).contains(expected) && expected.adjusted(-2, -2, 2, 2).contains(box);
        };
        QVERIFY(near(bounds(), {-40, -10, 24, 20}));
        b.flipX = true;
        QVERIFY(near(bounds(), {16, -10, 24, 20}));
        b.angle = 90;
        QVERIFY(near(bounds(), {-10, -40, 20, 24}));
        // Le prochain tampon se place bien à l'intérieur du contour retourné puis tourné.
        QTest::mouseClick(canvas, Qt::LeftButton, {}, center);
        const auto& layer = canvas->session()->doc().layer(0);
        QVERIFY(layer.pixelAt(160, 82).a > 240 && layer.pixelAt(160, 138).a == 0);
        canvas->session()->undo();
        b.size = 40;
        QVERIFY(near(bounds(), {-5, -20, 10, 12}));
        b.tip.reset();
        b.roundness = 1;
        b.angle = 0;
        b.hardness = 1;
        QVERIFY(near(bounds(), {-20, -20, 40, 40}));
        b.hardness = 0; // douce : en dedans du bord nominal (PhotoCraft #25362)
        QVERIFY(near(bounds(), {-14, -14, 28, 28}));
    }

    // Les pixels transparents du calque sortent de la sélection, sauf avec « Échantillonner tous les calques »
    void quickSelectionTransparent()
    {
        for (const bool all : {false, true}) {
            img::Document doc(120, 80);
            doc.addLayer("Calque 1");
            doc.layer(0).pixels.fillRect({20, 20, 40, 40}, {200, 30, 30, 255});
            Session s(std::move(doc), QStringLiteral("Ouvrir"));
            QVERIFY(s.quickSelection({{40, 40}}, 60, all, img::Mask::Op::Replace, false));
            const img::Mask& sel = s.doc().selection();
            QCOMPARE(sel.at(40, 40), uint8_t(255));
            QCOMPARE(sel.at(15, 40), uint8_t(all ? 255 : 0));
            if (all) continue;
            QCOMPARE(sel.bounds(), (img::Rect{20, 20, 40, 40}));
            // Ajouter retire aussi le vide déjà sélectionné
            s.doc().setSelection(img::Mask::rect(120, 80, {0, 0, 120, 80}));
            QVERIFY(s.quickSelection({{40, 40}}, 20, false, img::Mask::Op::Add, false));
            QCOMPARE(s.doc().selection().bounds(), (img::Rect{20, 20, 40, 40}));
        }
    }

    void quickSelection()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 300, 200}, {0, 0, 255, 255});
        d.layer(0).pixels.fillRect({100, 60, 80, 80}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 300, 200));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::QuickSelection);
        QCOMPARE(w.tools().tool, Tool::QuickSelection);
        QCOMPARE(int(w.tools().quick.brush.size), 30);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Un clic dans le carré le prend entier ; le mode passe ensuite à « Ajouter »
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(140.25, 100.25));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection rapide"));
        QCOMPARE(d.selection().bounds(), (img::Rect{100, 60, 80, 80}));
        QCOMPARE(w.tools().quick.op, img::Mask::Op::Add);
        // Alt marque le centre de la forme d'un signe moins, puis le clic retire le carré.
        const QPoint center = at(140, 100);
        QEnterEvent enter(center, center, canvas->mapToGlobal(QPointF(center)));
        QApplication::sendEvent(canvas, &enter);
        const auto cursorCenter = [&] {
            QImage image(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            canvas->paintOverlay(painter, canvas->rect());
            paintPointer(painter, canvas);
            painter.end();
            // La barre verticale distingue « + » de « − »
            return image.pixelColor(center + QPoint(0, 3)).alpha() ? 2 : image.pixelColor(center + QPoint(3, 0)).alpha() ? 1 : 0;
        };
        QCOMPARE(cursorCenter(), 2);
        QTest::keyPress(canvas, Qt::Key_Alt);
        QCOMPARE(cursorCenter(), 1);
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QCOMPARE(cursorCenter(), 2);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(140.25, 100.25));
        QVERIFY(!d.hasSelection() || d.selection().at(140, 100) == 0);
        s->deselect();
        auto* bar = w.findChild<OptionsBar*>();
        auto* enhance = w.findChild<QCheckBox*>(QStringLiteral("quickEnhanceEdge"));
        QVERIFY(bar && enhance && enhance->isEnabled() && !enhance->isChecked());
        bar->resetTools(false);
        enhance->click();
        QVERIFY(w.tools().quick.enhanceEdge);
        // Sans sélection, Alt choisit l'objet. La retouche suit le bord et ne change pas le mode.
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(140, 100));
        QVERIFY(d.hasSelection() && d.selection().at(140, 100) == 255);
        QVERIFY(d.selection().at(100, 100) > 0 && d.selection().at(100, 100) < 255);
        QCOMPARE(w.tools().quick.op, img::Mask::Op::Replace);
        // Nouvelle sélection sur le masque : déplacer le contour sans les pixels, puis désélectionner au clic.
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(135, 95));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(145, 105));
        QCOMPARE(d.selection().bounds().x, 110);
        QCOMPARE(d.layer(0).pixels.pixel(102, 80).r, uint8_t(255));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer la sélection"));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(140, 100));
        QVERIFY(!d.hasSelection());
        QCOMPARE(w.tools().quick.op, img::Mask::Op::Replace);
        bar->resetTools(false);
        QVERIFY(!enhance->isChecked());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(140, 100));
        QCOMPARE(d.selection().at(100, 100), uint8_t(255));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(-40, 100));
        QVERIFY(d.hasSelection());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(-40, 100));
        QVERIFY(!d.hasSelection());
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection rapide"));
        const int before = s->history().index();
        for (auto mode : {img::ColorMode::Indexed, img::ColorMode::Bitmap}) {
            d.color.format.mode = mode;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, center);
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box && box->text().contains(mode == img::ColorMode::Indexed ? QStringLiteral("indexées") : QStringLiteral("Bitmap")));
            box->accept();
            QCOMPARE(s->history().index(), before);
        }
        d.color.format.mode = img::ColorMode::Rgb;
    }

    // L'anneau de la Sélection rapide annonce ce que fera le trait ; sur la sélection qu'un appui déplacerait, le curseur de
    // déplacement (PhotoCraft #28278)
    void quickSelectionCursor()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::QuickSelection);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto send = [&](QEvent::Type type, QPoint p, Qt::MouseButton button, Qt::MouseButtons held, Qt::KeyboardModifiers mods) {
            QMouseEvent e(type, p, canvas->mapToGlobal(p), button, held, mods);
            QApplication::sendEvent(canvas, &e);
        };
        // 0 anneau simple, 1 « − », 2 « + », 3 curseur de déplacement (aucun anneau)
        const auto shown = [&](QPoint p) {
            QImage image(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            if (canvas->brushPointer().isNull()) return 3;
            QPainter painter(&image);
            paintPointer(painter, canvas);
            painter.end();
            return image.pixelColor(p + QPoint(0, 3)).alpha() ? 2 : image.pixelColor(p + QPoint(3, 0)).alpha() ? 1 : 0;
        };
        const auto hover = [&](QPoint p, Qt::KeyboardModifiers mods) {
            send(QEvent::MouseMove, p, Qt::NoButton, Qt::NoButton, mods);
            return shown(p);
        };
        const QPoint out = at(150, 150), in = at(60, 60);
        QEnterEvent enter(out, out, canvas->mapToGlobal(QPointF(out)));
        QApplication::sendEvent(canvas, &enter);
        const Qt::KeyboardModifiers none = Qt::NoModifier, shift = Qt::ShiftModifier, alt = Qt::AltModifier, both = shift | alt;
        using Op = img::Mask::Op;
        for (const bool selected : {false, true}) {
            if (selected) {
                s->doc().setSelection(img::Mask::rect(300, 200, {20, 20, 80, 80}));
                s->commit(QStringLiteral("Sélection"));
            }
            for (const auto& [op, sign] : {std::pair{Op::Replace, 0}, {Op::Add, 2}, {Op::Subtract, 1}}) {
                w.tools().quick.op = op;
                QCOMPARE(hover(out, none), sign);
                QCOMPARE(hover(out, shift), selected ? 2 : sign);
                QCOMPARE(hover(out, alt), selected ? 1 : sign);
                QCOMPARE(hover(out, both), selected ? 1 : sign);
            }
        }
        for (const Op op : {Op::Add, Op::Subtract}) {
            w.tools().quick.op = op;
            QCOMPARE(hover(in, none), op == Op::Add ? 2 : 1);
        }
        w.tools().quick.op = Op::Replace;
        QCOMPARE(hover(in, none), 3);
        QCOMPARE(hover(in, shift), 2);
        QCOMPARE(hover(in, alt), 1);
        // Pendant le geste : ce que fera le relâchement, avec les touches de l'appui
        struct Row { QPoint from; Qt::KeyboardModifiers press; QPoint to; Qt::KeyboardModifiers drag; int sign; };
        for (const Row& r : {Row{out, none, in, none, 0}, Row{out, shift, in, none, 2}, Row{out, none, in, alt, 0}, Row{in, none, at(80, 70), none, 3}, Row{in, none, out, none, 2}}) {
            hover(r.from, r.press);
            send(QEvent::MouseButtonPress, r.from, Qt::LeftButton, Qt::LeftButton, r.press);
            send(QEvent::MouseMove, r.to, Qt::NoButton, Qt::LeftButton, r.drag);
            QVERIFY2(shown(r.to) == r.sign, qPrintable(QStringLiteral("signe %1 au lieu de %2, de %3 à %4, touches %5 puis %6").arg(shown(r.to)).arg(r.sign).arg(r.from.x()).arg(r.to.x()).arg(int(r.press)).arg(int(r.drag))));
            // Échap abandonne le geste : la sélection et l'historique ne changent pas
            const int step = s->history().index();
            QTest::keyClick(canvas, Qt::Key_Escape);
            send(QEvent::MouseButtonRelease, r.to, Qt::LeftButton, Qt::NoButton, none);
            QCOMPARE(s->history().index(), step);
            QCOMPARE(s->doc().selection().bounds(), (img::Rect{20, 20, 80, 80}));
        }
    }

    // Ajuster à l'écran agrandit une petite image ; ouvrir et recadrer s'arrêtent à 100 % (PhotoCraft #27039)
    void fitOnScreenEnlarges()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const QSize size : {QSize(200, 200), QSize(10, 10), QSize(200, 20)}) {
            CanvasWidget* canvas = w.newDocument(size.width(), size.height(), true);
            QTRY_VERIFY(canvas->width() > 50);
            QTest::qWait(60); // la mise en page des documents se termine
            QCOMPARE(canvas->zoom(), 1.0);
            w.command(QStringLiteral("view.fitOnScreen"))->trigger();
            QVERIFY(canvas->zoom() > 1);
            const QRectF seen(canvas->fromDoc({0, 0}), canvas->fromDoc({double(size.width()), double(size.height())}));
            const QRectF open = canvas->openArea();
            QVERIFY2(open.adjusted(10, 10, -10, -10).contains(seen), qPrintable(QStringLiteral("%1 %2 %3 %4 dans %5 × %6").arg(seen.x()).arg(seen.y()).arg(seen.right()).arg(seen.bottom()).arg(canvas->width()).arg(canvas->height())));
            QVERIFY(std::abs(std::min(seen.left(), seen.top()) - 11) <= 1);
            QVERIFY(QLineF(seen.center(), open.center()).length() <= 1.5);
        }
        CanvasWidget* dot = w.newDocument(1, 1, true);
        w.command(QStringLiteral("view.fitOnScreen"))->trigger();
        QCOMPARE(dot->zoom(), 128.0); // le plus grand zoom
        dot->zoomTo(1e-6, QPointF(dot->rect().center()));
        QCOMPARE(dot->zoom(), 0.5); // et le plus petit
    }

    void selectionBrushPreview()
    {
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 200);
        auto* s = canvas->session();
        const auto& d = s->doc();
        w.setTool(Tool::SelectionBrush);
        auto* sub = w.findChild<QToolButton*>(QStringLiteral("selectionBrushSubtract"));
        auto* add = w.findChild<QToolButton*>(QStringLiteral("selectionBrushAdd"));
        auto* gear = w.findChild<QToolButton*>(QStringLiteral("selectionBrushOverlay"));
        auto* color = w.findChild<QComboBox*>(QStringLiteral("selectionBrushColor"));
        auto* opacity = w.findChild<QSpinBox*>(QStringLiteral("selectionBrushOpacity"));
        QVERIFY(sub && !sub->isEnabled() && add && add->isChecked());
        QVERIFY(gear && gear->isEnabled() && gear->menu() && color && opacity);
        QVERIFY(color->count() == 13 && color->currentIndex() == 6 && !color->itemIcon(6).isNull());
        const auto at = [canvas](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto overlay = [&](QPoint point) {
            QImage image(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter p(&image);
            canvas->paintOverlay(p, canvas->rect());
            paintPointer(p, canvas);
            p.end();
            return image.pixel(point);
        };
        const QPoint pos = at(200, 150), inside = at(220, 150);
        QEnterEvent enter(pos, pos, canvas->mapToGlobal(QPointF(pos)));
        QApplication::sendEvent(canvas, &enter);
        const QPoint vertical = pos + QPoint(0, 3);
        QVERIFY(qAlpha(overlay(vertical)) > 0);
        QTest::keyPress(canvas, Qt::Key_Alt);
        QVERIFY(qAlpha(overlay(pos)) > 0);
        QCOMPARE(qAlpha(overlay(vertical)), 0);
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QVERIFY(qAlpha(overlay(vertical)) > 0);
        const int before = s->history().index();
        QTest::mousePress(canvas, Qt::LeftButton, {}, pos);
        const QRgb preview = overlay(inside);
        QCOMPARE(qAlpha(preview), 140);
        QVERIFY(std::abs(qRed(preview) - 130) <= 1 && std::abs(qGreen(preview) - 49) <= 1 && std::abs(qBlue(preview) - 93) <= 1);
        QVERIFY(!d.hasSelection() && s->history().index() == before);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, pos);
        QCOMPARE(overlay(inside), preview);
        QVERIFY(d.hasSelection() && s->history().index() == before + 1 && sub->isEnabled());
        color->setCurrentIndex(0);
        const QRgb blue = overlay(inside);
        QVERIFY(qBlue(blue) > qRed(blue) && qAlpha(blue) == 140);
        QCOMPARE(s->history().index(), before + 1);
        ViewExtras extras = canvas->extras();
        extras.selectionEdges = false;
        canvas->setExtras(extras);
        QCOMPARE(qAlpha(overlay(inside)), 0);
        extras.selectionEdges = true;
        canvas->setExtras(extras);
        w.setTool(Tool::Move);
        QCOMPARE(qAlpha(overlay(inside)), 0);
        w.setTool(Tool::SelectionBrush);
        QCOMPARE(overlay(inside), blue);
        sub->click();
        QVERIFY(w.tools().selectionBrush.subtract);
        opacity->setValue(50);
        QTest::mousePress(canvas, Qt::LeftButton, {}, pos);
        QCOMPARE(qAlpha(overlay(inside)), 70);
        QCOMPARE(d.selection().at(220, 150), uint8_t(255));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, pos);
        QCOMPARE(qAlpha(overlay(inside)), 70);
        // Alt inverse aussi la soustraction du bouton.
        opacity->setValue(100);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, pos);
        QCOMPARE(d.selection().at(220, 150), uint8_t(255));
        s->deselect();
        QVERIFY(!sub->isEnabled() && add->isChecked() && !w.tools().selectionBrush.subtract);
        s->undo();
        QVERIFY(sub->isEnabled() && add->isChecked());
        QCOMPARE(overlay(inside), blue);
    }

    void selectionBrush()
    {
        MainWindow w;
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(800, 600, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(from.x(), from.y()));
            for (int k = 1; k <= 10; ++k) {
                const QPointF p = from + (to - from) * k / 10.0;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(to.x(), to.y()));
        };
        w.setTool(Tool::SelectionBrush);
        QCOMPARE(w.tools().tool, Tool::SelectionBrush);
        QCOMPARE(w.tools().selectionBrush.brush.size, 200.0f);
        auto* opacity = w.findChild<QSpinBox*>(QStringLiteral("selectionBrushOpacity"));
        QVERIFY(opacity && opacity->isVisible() && opacity->value() == 100);
        // Un trait : la sélection suit la forme, un seul état d'historique
        const int states = s->history().count();
        drag({200, 300}, {600, 300}, {});
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Pinceau de sélection"));
        QCOMPARE(d.selection().at(400, 300), uint8_t(255));
        QCOMPARE(d.selection().at(400, 450), uint8_t(0));
        // Alt à l'appui soustrait
        drag({200, 300}, {600, 300}, Qt::AltModifier);
        QCOMPARE(d.selection().at(400, 300), uint8_t(0));
        // ] agrandit la forme
        QTest::keyClick(&w, Qt::Key_BracketRight);
        QVERIFY(w.tools().selectionBrush.brush.size > 200);
        // Échap termine le trait à la position courante, Entrée ne l'interrompt pas.
        w.tools().selectionBrush.brush.size = 20;
        const int before = s->history().index();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(200, 100));
        QTest::mouseMove(canvas, at(300, 100));
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!opacity->hasFocus() && s->history().index() == before);
        QTest::mouseMove(canvas, at(400, 100));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseMove(canvas, at(500, 100));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(500, 100));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(d.selection().at(400, 100), uint8_t(255));
        QCOMPARE(d.selection().at(500, 100), uint8_t(0));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(d.selection().at(400, 100), uint8_t(255));
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(opacity->hasFocus());
        QTest::keyClicks(opacity, "50");
        QTest::keyClick(opacity, Qt::Key_Return);
        QCOMPARE(w.tools().selectionBrush.brush.opacity, 0.5f);
        QCOMPARE(s->history().index(), before + 1);
    }

    void freeformStraight()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 220, true);
        auto* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::FreeformPen);
        w.tools().penShape = false;
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto alt = [&](double x, double y) { QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, at(x, y)); };
        const int before = s->history().index();
        QTest::mousePress(c, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(c, at(90, 40));
        QTest::mouseMove(c, at(120, 50));
        QTest::keyPress(c, Qt::Key_Alt);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::AltModifier, at(120, 50));
        QCOMPARE(s->history().index(), before);
        alt(180, 100);
        QCOMPARE(s->history().index(), before);
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->paths().size(), size_t(1));
        const auto& mixed = s->paths().front().path.subpaths;
        QCOMPARE(mixed.size(), size_t(1));
        const auto& knots = mixed.front().knots;
        QVERIFY(!mixed.front().closed && knots.size() >= 3);
        QCOMPARE(knots.back().anchor, (img::PathPoint{180, 100}));
        QCOMPARE(knots.back().in, knots.back().anchor);
        QCOMPARE(knots[knots.size() - 2].out, (img::PathPoint{120, 50}));
        s->undo();
        QVERIFY(s->paths().empty());
        QTest::keyPress(c, Qt::Key_Alt);
        alt(40, 40);
        alt(140, 40);
        alt(160, 70);
        QTest::keyClick(c, Qt::Key_Backspace);
        alt(120, 120);
        alt(40, 40);
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(s->paths().size(), size_t(1));
        const auto& polygon = s->paths().front().path.subpaths.front();
        QVERIFY(polygon.closed && polygon.knots.size() == 3);
        QCOMPARE(polygon.knots[2].anchor, (img::PathPoint{120, 120}));
        for (const auto& k : polygon.knots) QVERIFY(!k.smooth && k.in == k.anchor && k.out == k.anchor);
        s->undo();
        QTest::keyPress(c, Qt::Key_Alt);
        alt(40, 40);
        alt(140, 40);
        QTest::keyClick(c, Qt::Key_Escape);
        QTest::keyRelease(c, Qt::Key_Alt);
        QVERIFY(s->paths().empty());
        QCOMPARE(s->history().index(), before);
        // Un changement de cible abandonne le geste. Il ne doit pas être ajouté au nouveau tracé.
        const int first = s->newPath(QStringLiteral("Premier"));
        const int second = s->newPath(QStringLiteral("Second"));
        s->setActivePath(first);
        const int history = s->history().index();
        QTest::keyPress(c, Qt::Key_Alt);
        alt(50, 50);
        alt(100, 50);
        s->setActivePath(second);
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(s->history().index(), history);
        QVERIFY(s->pathAt(first)->empty() && s->pathAt(second)->empty());
        QTest::keyPress(c, Qt::Key_Alt);
        alt(40, 100);
        alt(80, 120);
        alt(100, 130);
        QTest::mouseClick(c, Qt::RightButton, Qt::AltModifier, at(130, 120));
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(s->history().index(), history + 1);
        QVERIFY(s->pathAt(first)->empty());
        QCOMPARE(s->pathAt(second)->subpaths.size(), size_t(1));
        QCOMPARE(s->pathAt(second)->subpaths.front().knots.size(), size_t(2));
        QCOMPARE(s->pathAt(second)->subpaths.front().knots.back().anchor, (img::PathPoint{80, 120}));
    }
};

static const UiTestsIn<UiTest01> registered;

#include "test_01.moc"
