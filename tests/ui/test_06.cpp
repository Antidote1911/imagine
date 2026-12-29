#include "common.h"

class UiTest06 : public UiTests {
    Q_OBJECT
private slots:
    void openRaster()
    {
        // Calques, groupe, mode, opacité, visibilité, verrous et position : écrits puis relus (PhotoCraft ora.rs)
        img::Document doc(60, 40);
        std::vector<img::Layer> stack(4);
        stack[0].name = "Fond";
        stack[0].pixels.fillRect({0, 0, 60, 40}, {0, 0, 255, 255});
        stack[1].name = "Rouge";
        stack[1].depth = 1;
        stack[1].pixels.fillRect({10, 5, 8, 6}, {255, 0, 0, 255});
        stack[1].blend = img::BlendMode::Multiply;
        stack[1].opacity = 128;
        stack[1].locks = img::LockTransparency;
        stack[2].name = "Caché";
        stack[2].depth = 1;
        stack[2].visible = false;
        stack[2].blend = img::BlendMode::LinearLight;
        stack[2].pixels.fillRect({0, 0, 4, 4}, {0, 255, 0, 255});
        stack[3].name = "Groupe";
        stack[3].group = true;
        stack[3].blend = img::BlendMode::PassThrough;
        doc.restore(stack, 3);
        QVERIFY(doc.validTree());
        QString error;
        QStringList warnings;
        const QByteArray bytes = orafile::encode(doc, error, &warnings);
        QVERIFY2(!bytes.isEmpty(), qPrintable(error));
        QVERIFY(orafile::matches(bytes));
        img::Document back;
        QVERIFY2(orafile::decode(bytes, back, error, &warnings), qPrintable(error));
        QCOMPARE(back.width(), 60);
        QCOMPARE(back.layerCount(), 4);
        QCOMPARE(QString::fromStdString(back.layer(0).name), QStringLiteral("Fond"));
        QVERIFY(back.layer(3).group);
        QCOMPARE(back.layer(3).blend, img::BlendMode::PassThrough);
        QCOMPARE(back.layer(1).depth, 1);
        QCOMPARE(QString::fromStdString(back.layer(1).name), QStringLiteral("Rouge"));
        QCOMPARE(back.layer(1).blend, img::BlendMode::Multiply);
        QCOMPARE(back.layer(1).opacity, 128);
        QVERIFY(back.layer(1).locks & img::LockTransparency);
        QCOMPARE(img::contentBounds(back.layer(1)), (img::Rect{10, 5, 8, 6}));
        QCOMPARE(back.layer(1).pixels.pixel(12, 7).r, 255);
        QVERIFY(!back.layer(2).visible);
        QCOMPARE(back.layer(2).blend, img::BlendMode::LinearLight); // krita:linear light
        for (auto mode : {img::BlendMode::Reflect, img::BlendMode::Glow, img::BlendMode::Negation, img::BlendMode::Xor}) {
            doc.layer(2).blend = mode;
            warnings.clear();
            const auto saved = orafile::encode(doc, error, &warnings);
            const bool lost = mode == img::BlendMode::Xor;
            QCOMPARE(warnings.join(QLatin1Char(' ')).contains(QStringLiteral("équivalent OpenRaster")), lost);
            QVERIFY2(orafile::decode(saved, back, error), qPrintable(error));
            QCOMPARE(back.layer(2).blend, lost ? img::BlendMode::Normal : mode);
        }
        doc.layer(2).blend = img::BlendMode::LinearLight;
        // Ce que le format ne garde pas est signalé
        doc.layer(1).style = std::make_shared<img::LayerStyle>();
        orafile::encode(doc, error, &warnings);
        QVERIFY(warnings.join(QLatin1Char(' ')).contains(QStringLiteral("styles de calque")));
        // CMJN refusé ; un fichier qui n'est pas un ORA aussi
        img::Document cmyk(4, 4);
        cmyk.color.format = {img::ColorMode::Cmyk, img::SampleType::U8};
        QVERIFY(orafile::encode(cmyk, error).isEmpty());
        QVERIFY(!orafile::decode(QByteArray("pas une archive"), back, error));

        // Par la fenêtre : Enregistrer sous en .ora, puis Ouvrir
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("essai.ora"));
        QVERIFY(orafile::write(path, doc, error));
        MainWindow w;
        QVERIFY(w.openFile(path));
        QCOMPARE(w.currentCanvas()->session()->doc().layerCount(), 4);
    }

    void colorLookupProfiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("Croisé.icc"));
        const img::LutMetadata info{"Croisé", "Imagine"};
        const auto link = img::lutLinkProfile(9, [](int r, int g, int b) -> img::LutColor { return {b / 8.f, g / 8.f, r / 8.f}; }, &info);
        QVERIFY(!link.empty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(reinterpret_cast<const char*>(link.data()), qint64(link.size())), qint64(link.size()));
        file.close();
        QSettings prefs;
        const auto key = QStringLiteral("adjust/lookupDeviceLink"), dither = QStringLiteral("adjust/lookupDither");
        const auto saved = prefs.value(key), previous = prefs.value(dither);
        const auto cleanup = qScopeGuard([&] {
            if (saved.isValid()) prefs.setValue(key, saved);
            else prefs.remove(key);
            if (previous.isValid()) prefs.setValue(dither, previous);
            else prefs.remove(dither);
        });
        prefs.setValue(key, QStringList{path});
        prefs.setValue(dither, false);
        MainWindow w;
        w.show();
        auto* session = w.newDocument(8, 8, false)->session();
        auto& doc = session->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {220, 100, 40, 255});
        session->pixelsChanged(QRect(0, 0, 8, 8));
        session->commit(QStringLiteral("Couleur"));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto close = qScopeGuard([&] { dlg->reject(); });
            auto* types = dlg->findChild<QButtonGroup*>("lookupType");
            auto* device = dlg->findChild<QComboBox*>("lookupDeviceLink");
            auto* abstract = dlg->findChild<QComboBox*>("lookupAbstract");
            QVERIFY(types && device && abstract && abstract->isEnabled() && device->isEnabled());
            QCOMPARE(types->checkedId(), 0);
            const int item = device->findText(QStringLiteral("Croisé.icc"));
            QVERIFY(item > 0);
            emit device->activated(item);
            QCOMPARE(types->checkedId(), 2);
            QVERIFY(!dlg->findChild<QComboBox*>("lutDataOrder")->isEnabled());
            QVERIFY(QFile::remove(path));
            types->button(0)->click();
            QCOMPARE(types->checkedId(), 0);
            types->button(2)->click();
            QCOMPARE(device->currentText(), QStringLiteral("Croisé.icc"));
            if (const auto out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty())
                dlg->grab().save(out + QStringLiteral("/correspondance-icc.png"));
            close.dismiss();
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.colorLookup"))->trigger();
        const auto c = doc.layer(0).pixels.pixel(2, 2);
        QCOMPARE(c.r, 40);
        QCOMPARE(c.g, 100);
        QCOMPARE(c.b, 220);
        session->undo();
        QCOMPARE(doc.layer(0).pixels.pixel(2, 2).r, 220);
    }

    void colorLookupOrders()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("Axes.cube"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("LUT_3D_SIZE 2\n0 .25 .125\n1 .25 .125\n0 .75 .125\n1 .75 .125\n0 .25 .375\n1 .25 .375\n0 .75 .375\n1 .75 .375\n");
        file.close();
        QSettings prefs;
        const auto key = QStringLiteral("adjust/luts"), dither = QStringLiteral("adjust/lookupDither");
        const auto saved = prefs.value(key), previous = prefs.value(dither);
        const auto cleanup = qScopeGuard([&] {
            if (saved.isValid()) prefs.setValue(key, saved);
            else prefs.remove(key);
            if (previous.isValid()) prefs.setValue(dither, previous);
            else prefs.remove(dither);
        });
        prefs.setValue(key, QStringList{path});
        prefs.setValue(dither, false);
        MainWindow w;
        w.show();
        auto* session = w.newDocument(4, 4, false)->session();
        auto& doc = session->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 0, 0, 255});
        session->pixelsChanged(QRect(0, 0, 4, 4));
        session->commit(QStringLiteral("Rouge"));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto close = qScopeGuard([&] { dlg->reject(); });
            auto* luts = dlg->findChild<QComboBox*>("luts");
            auto* data = dlg->findChild<QComboBox*>("lutDataOrder");
            auto* table = dlg->findChild<QComboBox*>("lutTableOrder");
            QVERIFY(luts && data && table);
            QVERIFY(!data->isEnabled() && !table->isEnabled());
            const int item = luts->findText(QStringLiteral("Axes.cube"));
            QVERIFY(item > 0);
            emit luts->activated(item);
            QVERIFY(data->isEnabled() && table->isEnabled());
            QCOMPARE(data->currentIndex(), 0);
            QCOMPARE(table->currentIndex(), 1);
            QVERIFY(QFile::remove(path)); // le fichier chargé suffit, même hors ligne
            data->setCurrentIndex(1);
            table->setCurrentIndex(0);
            if (const auto out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty())
                dlg->grab().save(out + QStringLiteral("/cube-ordre.png"));
            close.dismiss();
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.colorLookup"))->trigger();
        const auto pixel = doc.layer(0).pixels.pixel(2, 2);
        QCOMPARE(pixel.r, 96);
        QCOMPARE(pixel.g, 64);
        QCOMPARE(pixel.b, 0);
        session->undo();
        QCOMPARE(doc.layer(0).pixels.pixel(2, 2).r, 255);
    }

    void colorLookupFormats()
    {
        // Correspondance de couleurs : .3dl et .look dans la liste et le sélecteur, les looks intégrés de PhotoCraft,
        // le dossier des tables 3D (Préférences › Gestion des fichiers)
        QTemporaryDir dir;
        const QString threedl = dir.filePath(QStringLiteral("negatif.3dl"));
        {
            QFile f(threedl);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QByteArray t = "3DMESH\nMesh 1 12\n";
            for (int r = 0; r < 3; ++r)
                for (int g = 0; g < 3; ++g)
                    for (int b = 0; b < 3; ++b) t += QByteArray::number(4095 - 4095 * r / 2) + ' ' + QByteArray::number(4095 - 4095 * g / 2) + ' ' + QByteArray::number(4095 - 4095 * b / 2) + '\n';
            f.write(t);
        }
        const QString folder = dir.filePath(QStringLiteral("tables"));
        QVERIFY(QDir().mkpath(folder));
        {
            // Un .look identité 2³ dans le dossier des tables 3D
            QFile f(folder + QStringLiteral("/neutre.look"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            QByteArray hex;
            for (int i = 0; i < 8; ++i)
                for (const float v : {float(i & 1), float(i >> 1 & 1), float(i >> 2)}) hex += QByteArray(reinterpret_cast<const char*>(&v), 4).toHex();
            f.write("<look><LUT><size>2</size><data>" + hex + "</data></LUT></look>");
        }
        QSettings().setValue(QStringLiteral("adjust/luts"), QStringList{threedl});
        QSettings().setValue(QStringLiteral("prefs/lutFolder"), folder);
        QSettings().setValue(QStringLiteral("adjust/lookupDither"), false);
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(20, 20, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 20}, {64, 128, 192, 255});
        s->pixelsChanged(QRect(0, 0, 20, 20));
        s->commit(QStringLiteral("Remplir"));
        const auto inDialog = [](std::function<void(QDialog*)> act) {
            QTimer::singleShot(0, [act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                act(dlg);
            });
        };
        // La liste : Charger 3D LUT…, séparateur, Aucun, les huit looks, le .look du dossier, le .3dl déjà chargé
        inDialog([&](QDialog* dlg) {
            auto* luts = dlg->findChild<QComboBox*>(QStringLiteral("luts"));
            QVERIFY(luts);
            QCOMPARE(luts->count(), 13);
            QCOMPARE(luts->itemText(0), QStringLiteral("Charger 3D LUT…"));
            QCOMPARE(luts->currentText(), QStringLiteral("Aucun"));
            QCOMPARE(luts->itemText(3), QStringLiteral("Filtre chaud"));
            QCOMPARE(luts->itemText(8), QStringLiteral("Nuit américaine"));
            QCOMPARE(luts->itemText(11), QStringLiteral("neutre.look"));
            QCOMPARE(luts->itemText(12), QStringLiteral("negatif.3dl"));
            emit luts->activated(12);
            QCOMPARE(luts->currentText(), QStringLiteral("negatif.3dl"));
            QVERIFY(!dlg->findChild<QComboBox*>("lutDataOrder")->isEnabled());
            QVERIFY(!dlg->findChild<QComboBox*>("lutTableOrder")->isEnabled());
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.colorLookup"))->trigger();
        // Photoshop 27.11 rend (64, 128, 192) en (191, 127, 63) par ce fichier
        const img::Rgba8 inverted = d.layer(0).pixels.pixel(5, 5);
        QVERIFY(std::abs(inverted.r - 191) <= 1 && std::abs(inverted.g - 127) <= 1 && std::abs(inverted.b - 63) <= 1);
        s->undo();
        // Un look intégré sur un calque de réglage (panneau Propriétés) : rangé sous le titre de PhotoCraft, la nuit est bleue
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, [timer] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || dlg->windowTitle() != QStringLiteral("Nouveau calque")) return;
            timer->stop();
            timer->deleteLater();
            dlg->accept();
        });
        timer->start(10);
        w.command(QStringLiteral("layer.newAdjustmentLayer.colorLookup"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        PropertiesPanel* props = w.propertiesPanel();
        QTRY_VERIFY(props->adjustmentEditor());
        auto* luts = props->adjustmentEditor()->findChild<QComboBox*>(QStringLiteral("luts"));
        QVERIFY(luts);
        const int night = luts->findText(QStringLiteral("Nuit américaine"));
        QVERIFY(night > 0);
        luts->setCurrentIndex(night);
        emit luts->activated(night);
        QTRY_VERIFY(d.layer(1).adjustment && d.layer(1).adjustment->lut);
        QCOMPARE(QString::fromStdString(d.layer(1).adjustment->lutName), QStringLiteral("Day for Night"));
        QVERIFY(!d.layer(1).adjustment->lutSource);
        const img::Rgba8 blue = img::adjustColor(*d.layer(1).adjustment, {200, 150, 100, 255});
        QVERIFY(blue.b > blue.r);
        QCOMPARE(luts->currentText(), QStringLiteral("Nuit américaine"));
        // En Lab, la table 3D et le Lien de périphérique sont grisés ; le profil abstrait reste offert (PhotoCraft #25617)
        {
            CanvasWidget* other = w.newDocument(20, 20, true);
            w.command(QStringLiteral("image.mode.lab"))->trigger();
            QTRY_COMPARE(other->session()->doc().color.format.mode, img::ColorMode::Lab);
            inDialog([](QDialog* dlg) {
                QVERIFY(!dlg->findChild<QComboBox*>(QStringLiteral("luts"))->isEnabled());
                QVERIFY(!dlg->findChild<QComboBox*>(QStringLiteral("lutDataOrder"))->isEnabled());
                QVERIFY(dlg->findChild<QComboBox*>(QStringLiteral("lookupAbstract"))->isEnabled());
                QVERIFY(!dlg->findChild<QComboBox*>(QStringLiteral("lookupDeviceLink"))->isEnabled());
                dlg->reject();
            });
            runColorLookup(&w, other->session());
        }
        // Les erreurs de lecture sont dites (un domaine autre que 0..1)
        img::Adjustment bad{.kind = img::Adjustment::Kind::ColorLookup};
        std::string why;
        QVERIFY(!img::loadColorLookup(bad, "log.cube", "DOMAIN_MIN 0.1 0.1 0.1\nDOMAIN_MAX 0.9 0.9 0.9\nLUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n", &why));
        QVERIFY(QString::fromStdString(why).contains(QStringLiteral("DOMAIN_MIN")));
        // Préférences : le champ du dossier des tables 3D
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* field = dlg->findChild<QLineEdit*>(QStringLiteral("prefsLutFolder"));
            QVERIFY(field);
            QCOMPARE(field->text(), folder);
            dlg->reject();
        });
        w.command(QStringLiteral("edit.preferences.fileHandling"))->trigger();
        QSettings().remove(QStringLiteral("adjust/luts"));
        QSettings().remove(QStringLiteral("prefs/lutFolder"));
        QSettings().remove(QStringLiteral("adjust/lookupDither"));
    }

    void historyCopy()
    {
        MainWindow w;
        auto* s = w.newDocument(20, 10, true)->session();
        s->addLayer();
        s->addLayer();
        s->undo();
        auto* panel = w.findChild<HistoryPanel*>();
        auto* button = panel->findChild<QToolButton*>(QStringLiteral("historyNewDocument"));
        const auto choose = [&](int row) {
            QTimer::singleShot(0, &w, [row] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* state = dlg->findChild<QComboBox*>(QStringLiteral("historyState"));
                QVERIFY(state);
                QCOMPARE(state->count(), 3);
                QCOMPARE(state->currentIndex(), 1);
                QVERIFY(state->currentText().contains(QStringLiteral("(actuel)")));
                if (row >= 0) {
                    state->setCurrentIndex(row);
                    dlg->accept();
                }
            });
        };
        choose(-1);
        button->click();
        QCOMPARE(w.documentArea()->count(), 1);
        choose(2);
        QMenu menu;
        panel->fillPanelMenu(menu);
        menu.actions().at(6)->trigger();
        auto* copy = w.currentSession();
        QVERIFY(copy != s && copy->path().isEmpty() && copy->isModified());
        QCOMPARE(copy->doc().layerCount(), 3);
        QCOMPARE(copy->title(), QString::fromStdString(s->history().label(2)));
        QCOMPARE(copy->history().count(), 1);
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().index(), 1);
        QVERIFY(s->history().canRedo());
        w.documentArea()->tabs()->setCurrentIndex(0);
        // Le clic droit sur un instantané ne remplace pas la branche rétablissable.
        auto* list = panel->findChild<QListWidget*>();
        panel->contextChoice_ = 3;
        emit list->customContextMenuRequested(list->visualItemRect(list->item(0)).center());
        QCOMPARE(w.currentSession()->doc().layerCount(), 1);
        QVERIFY(w.currentSession() != s && s->history().canRedo());
        QCOMPARE(s->history().index(), 1);
    }

    // Panneau Historique : instantanés, colonne de la source de la Forme d'historique, Remplir › Historique (règles de
    // PhotoCraft : history_cmds.rs, history_source_cmds.rs, fill_cmds.rs)
    void snapshotThumbnails()
    {
        const auto make = [](img::Rgba8 c) {
            img::Document doc(96, 48);
            doc.addLayer("Fond");
            doc.layer(0).pixels.fillRect({0, 0, 96, 48}, c);
            return doc;
        };
        Session first(make({180, 90, 30, 255}), QStringLiteral("Original"));
        Session second(make({80, 175, 90, 255}), QStringLiteral("Autre"));
        first.doc().addLayer("Détail");
        first.doc().layer(1).pixels.fillRect({0, 0, 48, 48}, {0, 80, 200, 255});
        first.commit(QStringLiteral("Peinture"));
        first.newSnapshot(QStringLiteral("Avant retouche"), img::History::SnapshotFrom::MergedLayers);
        first.newSnapshot(QStringLiteral("Détail"), img::History::SnapshotFrom::ActiveLayer);
        HistoryPanel panel;
        panel.resize(310, 260);
        auto* list = panel.findChild<QListWidget*>(QStringLiteral("historyList"));
        QVERIFY(list);
        const auto image = [&](int row) { return list->item(row)->data(Qt::UserRole + 3).value<QImage>(); };
        const auto color = [&](int row, bool right) {
            const auto view = image(row);
            return view.isNull() ? QColor() : view.pixelColor(view.width() * (right ? 3 : 1) / 4, view.height() / 2);
        };
        panel.setSession(&first);
        QCOMPARE(list->count(), 5);
        QVERIFY(image(0).isNull()); // le panneau caché n'a encore rien composé
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QTRY_COMPARE(color(0, false), QColor(180, 90, 30));
        QTRY_COMPARE(color(1, false), QColor(0, 80, 200));
        QCOMPARE(color(1, true), QColor(180, 90, 30));
        QTRY_COMPARE(color(2, false), QColor(0, 80, 200));
        QCOMPARE(color(2, true).alpha(), 0);
        QVERIFY(image(3).isNull());
        QVERIFY(list->visualItemRect(list->item(1)).height() >= 32);
        QCOMPARE(first.history().index(), 1);
        const auto cached = image(2).cacheKey();
        QVERIFY(first.renameSnapshot(2, QStringLiteral("Premier plan")));
        QTRY_COMPARE(list->item(2)->text(), QStringLiteral("Premier plan"));
        QCOMPARE(image(2).cacheKey(), cached);
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            QVERIFY(panel.grab().save(dir + QStringLiteral("/history-snapshots.png")));
        QVERIFY(first.deleteSnapshot(1));
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(image(1).cacheKey(), cached);
        // Une autre session reprend le numéro 0. Le calcul en attente ne doit pas lui servir.
        panel.setSession(&second);
        panel.repaint();
        panel.setSession(&first);
        panel.setSession(&second);
        QTRY_COMPARE(color(0, false), QColor(80, 175, 90));
        QCOMPARE(list->count(), 2);
        panel.setSession(nullptr);
        QCOMPARE(list->count(), 0);
    }

    // Historique enregistré avec le document : au choix dans le menu du panneau, relu à l'ouverture, avec ses branches
    void historyInFile()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("projet.imagine"));
        const auto bytes = [](const QString& file) {
            QFile f(file);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        // Répond à la prochaine boîte : le bouton de ce rôle
        const auto answer = [this](const QString& name, QMessageBox::ButtonRole role) {
            QTimer::singleShot(0, this, [name, role] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); });
                QCOMPARE(box->objectName(), name);
                for (auto* b : box->buttons())
                    if (box->buttonRole(b) == role) return b->click();
            });
        };
        const auto names = [](const QListWidget* list) {
            QStringList out;
            for (int i = 0; i < list->count(); ++i) out << list->item(i)->text();
            return out;
        };
        const auto action = [](QMenu& menu, const QString& text) {
            for (QAction* a : menu.actions())
                if (a->text() == text) return a;
            return static_cast<QAction*>(nullptr);
        };
        const QString storeText = QStringLiteral("Enregistrer l'historique avec le document"), purgeText = QStringLiteral("Purger l'historique du fichier…");
        {
            MainWindow w;
            auto* canvas = w.newDocument(600, 300, true);
            Session* s = canvas->session();
            auto* panel = w.findChild<HistoryPanel*>();
            auto* list = panel->findChild<QListWidget*>(QStringLiteral("historyList"));
            QMenu menu;
            panel->fillPanelMenu(menu);
            QVERIFY(!action(menu, storeText)->isChecked() && !action(menu, purgeText)->isEnabled());
            QVERIFY(w.writeFile(canvas, path, false));
            QVERIFY(bytes(path).at(8) < 9 && !bytes(path).contains("IMAGHIST"));
            // Annuler la mise en garde ne change rien
            answer(QStringLiteral("historyStoredNotice"), QMessageBox::RejectRole);
            action(menu, storeText)->trigger();
            QVERIFY(!s->historyStored() && !s->isModified());
            answer(QStringLiteral("historyStoredNotice"), QMessageBox::AcceptRole);
            action(menu, storeText)->trigger();
            QVERIFY(s->historyStored() && s->isModified());
            const auto paint = [&](int x, const QString& label) {
                s->doc().activeLayer()->pixels.fillRect({x, 0, 50, 50}, {static_cast<uint8_t>(x), 40, 0, 255});
                s->commit(label);
            };
            paint(10, QStringLiteral("Un"));
            paint(60, QStringLiteral("Deux"));
            const int before = s->history().count() + s->history().snapshotCount();
            QTRY_COMPARE(list->count(), before); // aucune branche : le même panneau
            s->undo();
            paint(120, QStringLiteral("Trois"));
            QTRY_COMPARE(list->count(), before + 2);
            QCOMPARE(names(list).mid(before), QStringList({QStringLiteral("Branche 1 : 1 état(s) depuis « Un »"), QStringLiteral("Branche 2 (actuelle)")}));
            QCOMPARE(list->currentRow(), panel->stateRow(s->history().index()));
            // Un clic sur la branche y passe ; un clic sur la courante ne fait rien
            list->setCurrentRow(panel->branchRow(0));
            QCOMPARE(s->history().label(s->history().index()), std::string("Deux"));
            QTRY_COMPARE(names(list).last(), QStringLiteral("Branche 2 : 1 état(s) depuis « Un »"));
            const int at = s->history().index();
            list->setCurrentRow(panel->branchRow(-1));
            QVERIFY(s->history().index() == at && s->history().currentBranchId() == 1);
            // Clic droit : renommer
            const auto rightClick = [&](int row, int choice) {
                panel->contextChoice_ = choice;
                emit list->customContextMenuRequested(list->visualItemRect(list->item(row)).center());
            };
            QTimer::singleShot(0, this, [] {
                auto* dlg = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QCOMPARE(dlg->textValue(), QStringLiteral("Branche 2"));
                dlg->setTextValue(QStringLiteral("Version claire"));
                dlg->accept();
            });
            rightClick(panel->branchRow(0), 1);
            QTRY_COMPARE(names(list).last(), QStringLiteral("Version claire : 1 état(s) depuis « Un »"));
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) QVERIFY(panel->grab().save(shots + QStringLiteral("/history-branches.png")));
            QVERIFY(w.writeFile(canvas, path, false));
            QVERIFY(!s->isModified() && bytes(path).at(8) == 9 && bytes(path).contains("IMAGHIST"));
            // Une copie dans un autre format n'a jamais d'historique
            for (const char* other : {"copie.psd", "copie.png", "copie.ora"}) {
                QVERIFY(w.writeFile(canvas, dir.filePath(QLatin1String(other)), true));
                QVERIFY(!bytes(dir.filePath(QLatin1String(other))).contains("IMAGHIST"));
            }
        }
        {
            MainWindow w;
            QVERIFY(w.openFile(path));
            Session* s = w.currentSession();
            QTRY_VERIFY(!s->loadingHistory());
            const img::History& h = s->history();
            QVERIFY(s->historyStored() && !s->isModified() && s->path() == path);
            QVERIFY(h.canUndo() && h.label(h.index()) == "Deux" && h.branchCount() == 1 && h.branchName(0) == "Version claire" && h.snapshotCount() == 1);
            QCOMPARE(h.snapshotName(0), std::string("projet.imagine"));
            const auto red = [s](int x) { return static_cast<int>(s->doc().activeLayer()->pixelAt(x, 5).r); };
            QCOMPARE(red(65), 60);
            s->undo();
            QVERIFY(red(65) == 255 && red(15) == 10);
            QVERIFY(s->switchBranch(0) && red(125) == 120 && s->isModified());
            s->undo();
            s->undo();
            QCOMPARE(red(15), 255);
            // La branche se supprime par le clic droit
            auto* panel = w.findChild<HistoryPanel*>();
            auto* list = panel->findChild<QListWidget*>(QStringLiteral("historyList"));
            QTRY_VERIFY(panel->branchRow(0) >= 0);
            panel->contextChoice_ = 2;
            emit list->customContextMenuRequested(list->visualItemRect(list->item(panel->branchRow(0))).center());
            QCOMPARE(h.branchCount(), 0);
            QTRY_COMPARE(panel->branchRow(-1), -1);
            QVERIFY(s->history().canRedo());
            // Purger : rien ne reste dans le fichier que le document
            const auto old = bytes(path).size();
            QMenu menu;
            panel->fillPanelMenu(menu);
            answer(QStringLiteral("purgeFileHistory"), QMessageBox::RejectRole);
            action(menu, purgeText)->trigger();
            QVERIFY(h.count() > 1);
            answer(QStringLiteral("purgeFileHistory"), QMessageBox::AcceptRole);
            action(menu, purgeText)->trigger();
            QVERIFY(h.count() == 1 && h.branchCount() == 0 && s->historyStored() && !s->isModified() && bytes(path).size() < old);
        }
        {
            // Le premier geste attend l'historique : une étape faite aussitôt le suit (le format nommé en rouvre une copie : sans lui, l'onglet déjà ouvert se montre)
            MainWindow w;
            const auto canvas = [&] { return w.canvasAt(0); };
            QVERIFY(w.openFile(path));
            Session* s = w.currentSession();
            for (int k = 0; k < 3; ++k) s->addLayer();
            QVERIFY(!s->loadingHistory() && s->historyStored());
            QVERIFY(w.writeFile(canvas(), path, false));
            QVERIFY(w.openFile(path, QStringLiteral("imagine")));
            Session* again = w.currentSession();
            again->addLayer();
            QCOMPARE(again->history().count(), 5);
            QVERIFY(w.openFile(path, QStringLiteral("imagine")));
            w.currentSession()->undo();
            QVERIFY(w.currentSession()->doc().layerCount() == 3 && w.currentSession()->history().canRedo());
            // La limite se dit à l'enregistrement
            QCOMPARE(Session::historyFileLimit(), 500);
            const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("history/fileLimitMb")); });
            Session::setHistoryFileLimit(1);
            Session* big = w.currentSession();
            uint32_t seed = 5;
            for (int k = 0; k < 6; ++k) {
                big->doc().activeLayer()->pixels.fillRect({0, 0, 600, 300}, {0, 0, 0, 255});
                for (int ty = 0; ty < 2; ++ty)
                    for (int tx = 0; tx < 3; ++tx) {
                        auto& px = big->doc().activeLayer()->pixels.writable(tx, ty).px;
                        for (size_t i = 0; i < px.size(); i += 4) px[i] = static_cast<uint8_t>((seed = seed * 1664525u + 1013904223u) >> 24);
                    }
                big->commit(QStringLiteral("Bruit"));
            }
            QString error, note;
            QVERIFY(big->writeNative(dir.filePath(QStringLiteral("gros.imagine")), error, false, &note));
            QVERIFY2(note.contains(QStringLiteral("limite de 1 Mo")), qPrintable(note));
        }
        {
            // Un historique abîmé, ou coupé : le document s'ouvre, et on le dit
            QByteArray whole = bytes(path);
            for (const bool cut : {false, true}) {
                QByteArray broken = whole;
                if (cut) broken.chop(40);
                else broken[broken.size() - 40] = static_cast<char>(broken[broken.size() - 40] ^ 0x55);
                const QString file = dir.filePath(cut ? QStringLiteral("coupe.imagine") : QStringLiteral("abime.imagine"));
                QFile f(file);
                QVERIFY(f.open(QIODevice::WriteOnly) && f.write(broken) == broken.size());
                f.close();
                MainWindow w;
                QVERIFY(w.openFile(file));
                Session* s = w.currentSession();
                QTRY_VERIFY(!s->loadingHistory());
                auto* told = w.findChild<QMessageBox*>(QStringLiteral("historyLost"));
                QVERIFY(told && told->text().contains(s->title()));
                told->close();
                QVERIFY(s->doc().layerCount() == 4 && s->history().count() == 1 && s->historyStored() && !s->isModified());
            }
            // Fermer pendant la lecture n'attend ni ne plante
            MainWindow w;
            QVERIFY(w.openFile(path));
        }
        {
            // Plus grand que la mémoire permise : les états éloignés vont sur le disque de travail, sinon l'historique est perdu
            const QString file = dir.filePath(QStringLiteral("immense.imagine"));
            std::vector<std::vector<uint8_t>> states;
            {
                MainWindow w;
                auto* canvas = w.newDocument(600, 300, true);
                Session* s = canvas->session();
                s->setHistoryStored(true);
                uint32_t seed = 9;
                states.push_back(img::encodeDocument(s->doc()));
                for (int k = 0; k < 8; ++k) {
                    for (uint8_t& v : s->doc().activeLayer()->pixels.writable(k % 3, 0).px) v = uint8_t((seed = seed * 1664525u + 1013904223u) >> 24) | 128;
                    s->commit(QStringLiteral("Bruit"));
                    states.push_back(img::encodeDocument(s->doc()));
                }
                QVERIFY(w.writeFile(canvas, file, false));
            }
            const auto forget = qScopeGuard([] {
                Session::historyRoom = 0;
                QSettings().remove(QStringLiteral("prefs/scratchDisks"));
            });
            QSettings().setValue(QStringLiteral("prefs/scratchDisks"), QStringList{QStringLiteral("1|") + dir.filePath(QStringLiteral("travail"))});
            Session::historyRoom = 900000;
            for (const bool disk : {false, true}) {
                MainWindow w;
                if (disk) startTestScratch(w);
                QVERIFY(w.openFile(file));
                Session* s = w.currentSession();
                QTRY_VERIFY(!s->loadingHistory());
                auto* told = w.findChild<QMessageBox*>(QStringLiteral("historyLost"));
                QCOMPARE(told != nullptr, !disk);
                if (told) told->close();
                QCOMPARE(s->history().count(), disk ? 9 : 1);
                if (!disk) continue;
                int away = 0;
                for (const auto& [k, t] : s->history().layersAt(0)->front().pixels.tiles()) away += t->away != nullptr;
                QVERIFY(away > 0 && !s->isModified());
                for (int i = 8; i-- > 0;) {
                    s->undo();
                    QCOMPARE(s->history().index(), i);
                    QVERIFY(img::encodeDocument(s->doc()) == states[size_t(i)]);
                }
                s->setUnsaved(false);
            }
        }
    }

    void historyOptions()
    {
        using O = Session::HistoryOption;
        const auto restore = qScopeGuard([] {
            Session::setHistoryOption(O::NonLinear, false);
            Session::setHistoryOption(O::VisibilityUndoable, true);
            Session::setHistoryOption(O::SnapshotOnSave, false);
        });
        img::Document doc(16, 16);
        doc.addLayer("Fond");
        Session s(doc, QStringLiteral("Ouverture"));
        Session other(doc, QStringLiteral("Copie"));
        HistoryPanel panel;
        panel.setSession(&s);
        panel.resize(310, 350);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>(QStringLiteral("historyList"));
        QVERIFY(list);
        s.addLayer();
        s.addLayer();
        s.undo();
        const auto change = [&](bool accept) {
            QTimer::singleShot(0, this, [accept] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                int found = 0;
                for (auto* box : dlg->findChildren<QCheckBox*>()) {
                    if (box->text() == QStringLiteral("Autoriser l'historique non linéaire")) {
                        QVERIFY(box->isEnabled() && !box->isChecked());
                    } else if (box->text() == QStringLiteral("Rendre les modifications de visibilité des calques annulables")) {
                        QVERIFY(box->isEnabled() && box->isChecked());
                    } else continue;
                    box->click();
                    ++found;
                }
                QCOMPARE(found, 2);
                if (accept) dlg->accept();
            });
            QCOMPARE(panel.historyOptionsDialog(), accept);
            QCOMPARE(Session::historyOption(O::NonLinear), accept);
            QCOMPARE(Session::historyOption(O::VisibilityUndoable), !accept);
        };
        change(false);
        QVERIFY(!s.deleteHistoryFrom(2));
        change(true);
        s.addLayer();
        QCOMPARE(s.history().count(), 4);
        QCOMPARE(s.doc().layerCount(), 3);
        s.undo();
        s.markSaved(QStringLiteral("Retouche.imagine"));
        const auto current = s.history().stateId(2);
        QTRY_COMPARE(list->count(), 5);
        QTRY_COMPARE(list->currentRow(), panel.stateRow(2));
        // Le clic droit ne sélectionne ni ne rétablit l'état visé.
        const auto remove = [&](int index) {
            const QPoint at = list->visualItemRect(list->item(panel.stateRow(index))).center();
            panel.contextChoice_ = 5;
            QTest::mouseClick(list->viewport(), Qt::RightButton, {}, at);
            if (panel.contextChoice_ >= 0) emit list->customContextMenuRequested(at);
        };
        remove(1);
        QCOMPARE(s.history().count(), 3);
        QCOMPARE(s.history().stateId(s.history().index()), current);
        QVERIFY(!s.isModified() && s.history().canRedo());
        QTRY_COMPARE(list->count(), 4);
        remove(2);
        QCOMPARE(s.history().count(), 2);
        QVERIFY(!s.isModified() && !s.history().canRedo());
        QVERIFY(s.deleteHistoryFrom(1));
        QVERIFY(s.isModified() && s.doc().layerCount() == 1);

        // Documents déjà ouverts et nouveaux. L'œil change aussi le prochain instantané à l'enregistrement.
        Session next(doc, QStringLiteral("Autre"));
        for (Session* session : {&other, &next}) {
            session->addLayer();
            session->undo();
            session->addLayer();
            QCOMPARE(session->history().count(), 3);
            session->setLayerVisible(0, false);
            QCOMPARE(session->history().count(), 3);
            session->undo();
            QVERIFY(!session->doc().layer(0).visible);
            session->toggleSelectedLayersVisible();
            QVERIFY(!session->doc().layer(1).visible && session->history().canRedo());
        }
        Session::setHistoryOption(O::SnapshotOnSave, true);
        s.markSaved(QStringLiteral("Retouche.imagine"));
        const int snapshots = s.history().snapshotCount();
        s.setLayerVisible(0, false);
        QVERIFY(s.isModified() && s.history().count() == 1);
        s.markSaved(s.path());
        s.markSaved(s.path());
        QCOMPARE(s.history().snapshotCount(), snapshots + 1);
        QVERIFY(s.selectSnapshot(0) && s.doc().layer(0).visible);
        s.undo();
        QVERIFY(!s.doc().layer(0).visible);
        s.redo();
        QVERIFY(s.doc().layer(0).visible);
        Session::setHistoryOption(O::NonLinear, false);
        Session::setHistoryOption(O::VisibilityUndoable, true);
        s.undo();
        s.setLayerVisible(0, true);
        QVERIFY(!s.history().canRedo() && s.history().count() == 2);
        s.undo();
        QVERIFY(!s.doc().layer(0).visible);
    }

    void nonLinearFade()
    {
        using O = Session::HistoryOption;
        const auto restore = qScopeGuard([] {
            Session::setHistoryOption(O::NonLinear, false);
            Session::setHistoryOption(O::VisibilityUndoable, true);
        });
        Session::setHistoryOption(O::NonLinear, true);
        img::Document doc(8, 8);
        doc.addLayer("Fond");
        Session s(doc, QStringLiteral("Ouverture"));
        QVERIFY(s.fill({255, 0, 0, 255}, {}, QStringLiteral("Rouge")));
        QVERIFY(s.fill({0, 255, 0, 255}, {}, QStringLiteral("Vert")));
        s.undo();
        QVERIFY(s.fill({0, 0, 255, 255}, {}, QStringLiteral("Bleu")));
        QVERIFY(s.fadeable());
        s.fadePreview(0, img::BlendMode::Normal);
        QCOMPARE(s.doc().layer(0).pixelAt(0, 0), (img::Rgba8{255, 0, 0, 255}));
        s.endFade(true);
        s.undo();
        s.fadePreview(25, img::BlendMode::Normal);
        s.endFade(true);
        QCOMPARE(s.history().count(), 6);
        QVERIFY(s.fadeable());
        s.fadePreview(100, img::BlendMode::Normal);
        s.endFade(true);
        QCOMPARE(s.history().count(), 6);
        QCOMPARE(s.doc().layer(0).pixelAt(0, 0), (img::Rgba8{0, 0, 255, 255}));
        Session::setHistoryOption(O::VisibilityUndoable, false);
        s.addLayer();
        QVERIFY(s.fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        s.setLayerVisible(0, false);
        QVERIFY(s.fadeable());
        s.setLayerVisible(1, false);
        QVERIFY(!s.fadeable());
        s.setLayerVisible(1, true);
        QVERIFY(!s.fadeable());
        QCOMPARE(s.history().count(), 8);
    }

    void historySnapshots()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        auto* panel = w.findChild<HistoryPanel*>();
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("historyList"));
        QVERIFY(list);
        // L'instantané d'ouverture, nommé d'après le document, puis l'état d'ouverture ; il est la source par défaut
        QTRY_COMPARE(list->count(), 2);
        QCOMPARE(list->item(0)->text(), s->title());
        QCOMPARE(s->history().sourceSnapshotIndex(), 0);
        const img::Rgba8 white{255, 255, 255, 255}, blue{0, 0, 255, 255}, green{0, 255, 0, 255};
        const auto paint = [&](img::Rgba8 c) {
            d.layer(0).pixels.fillRect({0, 0, 100, 60}, c);
            s->notifyPixels(QRect(0, 0, 100, 60));
            s->commit(QStringLiteral("Pinceau"));
        };
        paint(blue);
        // Bouton « Créer un instantané » : « Instantané 1 », sans état d'historique
        auto* camera = panel->findChild<QToolButton*>(QStringLiteral("historyNewSnapshot"));
        QVERIFY(camera && camera->isEnabled());
        camera->click();
        QCOMPARE(s->history().snapshotCount(), 2);
        QCOMPARE(s->history().snapshotName(1), std::string("Instantané 1"));
        QCOMPARE(s->history().count(), 2);
        paint(green);
        QTRY_COMPARE(list->count(), 2 + 3);
        // Clic dans la colonne de gauche de l'instantané : il devient la source, l'état ne change pas
        const auto sourceClick = [&](int row) {
            const QRect r = list->visualItemRect(list->item(row));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 8, r.center().y()));
        };
        sourceClick(1);
        QCOMPARE(s->history().sourceSnapshotIndex(), 1);
        QCOMPARE(s->history().index(), 2);
        QTRY_VERIFY(!list->item(1)->icon().isNull());
        // La Forme d'historique peint l'instantané (bleu) sur le vert
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::HistoryBrush);
        w.tools().historyBrush.size = 10;
        w.tools().historyBrush.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 30));
        QVERIFY(d.layer(0).pixels.pixel(50, 30) == blue);
        QVERIFY(d.layer(0).pixels.pixel(10, 30) == green);
        // Remplir › Historique (Ctrl + Alt + Retour arrière) : la sélection prend la source
        s->combineSelection(img::Mask::rect(100, 60, {0, 0, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fillHistoryUsable());
        QTest::keyClick(canvas, Qt::Key_Backspace, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(s->history().label(s->history().index()), std::string("Remplir"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5) == blue);
        QVERIFY(d.layer(0).pixels.pixel(30, 5) == green);
        // Un état comme source : l'état d'ouverture (blanc), par la colonne de gauche
        sourceClick(panel->stateRow(0));
        QCOMPARE(s->history().sourceStateIndex(), 0);
        QVERIFY(s->fillHistory({}, QStringLiteral("Remplir")).isEmpty());
        QVERIFY(d.layer(0).pixels.pixel(5, 5) == white);
        s->deselect();
        // Clic sur l'instantané : le document y revient en un nouvel état nommé d'après lui, la ligne reste choisie
        const int states = s->history().count();
        {
            const QRect r = list->visualItemRect(list->item(1));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 60, r.center().y()));
        }
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(s->history().label(s->history().index()), std::string("Instantané 1"));
        QVERIFY(d.layer(0).pixels.pixel(30, 5) == blue);
        QTRY_COMPARE(list->currentRow(), 1);
        QCOMPARE(panel->selectedSnapshot(), 1);
        // La source est cet instantané ; la corbeille le supprime (l'instantané choisi), les états restent : plus de source
        sourceClick(1);
        QCOMPARE(s->history().sourceSnapshotIndex(), 1);
        panel->findChild<QToolButton*>(QStringLiteral("historyDelete"))->click();
        QCOMPARE(s->history().snapshotCount(), 1);
        QCOMPARE(s->history().count(), states + 1);
        QVERIFY(!s->history().hasSource());
        QVERIFY(!s->fillHistoryUsable());
        // La Forme d'historique refuse de peindre
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(80, 30));
        QCOMPARE(refused.count(), 1);
        QCOMPARE(s->history().count(), states + 1);
        // Boîte « Nouvel instantané » : nom et « De : Calques fusionnés »
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("newSnapshotDialog"));
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("snapshotName"))->text(), QStringLiteral("Instantané 2"));
            dlg->findChild<QLineEdit*>(QStringLiteral("snapshotName"))->setText(QStringLiteral("Fusion"));
            auto* from = dlg->findChild<QComboBox*>(QStringLiteral("snapshotFrom"));
            from->setCurrentIndex(from->findText(QStringLiteral("Calques fusionnés")));
            dlg->accept();
        });
        QVERIFY(panel->newSnapshotDialog());
        QCOMPARE(s->history().snapshotCount(), 2);
        QCOMPARE(s->history().snapshotName(1), std::string("Fusion"));
        // Renommer un instantané ; menu du panneau : « Options d'historique… » en dernier
        QVERIFY(s->renameSnapshot(1, QStringLiteral("Fusionné")));
        QCOMPARE(s->history().snapshotName(1), std::string("Fusionné"));
        {
            QMenu menu;
            panel->fillPanelMenu(menu);
            QStringList texts;
            for (QAction* a : menu.actions()) texts << (a->isSeparator() ? QStringLiteral("-") : a->text());
            QCOMPARE(texts, (QStringList{QStringLiteral("Avancer d'un pas"), QStringLiteral("Reculer d'un pas"), QStringLiteral("-"), QStringLiteral("Nouvel instantané…"),
                                         QStringLiteral("Supprimer"), QStringLiteral("Effacer l'historique"), QStringLiteral("Nouveau document"), QStringLiteral("-"),
                                         QStringLiteral("Enregistrer l'historique avec le document"), QStringLiteral("Purger l'historique du fichier…"), QStringLiteral("-"), QStringLiteral("Options d'historique…")}));
        }
        // Options d'historique : « Afficher la boîte de dialogue Nouvel instantané par défaut »
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("historyOptionsDialog"));
            for (QCheckBox* box : dlg->findChildren<QCheckBox*>()) {
                QVERIFY(box->isEnabled());
                if (box->text() == QStringLiteral("Créer automatiquement le premier instantané")) QVERIFY(box->isChecked() && box->isEnabled());
                if (box->text() == QStringLiteral("Afficher la boîte de dialogue Nouvel instantané par défaut")) box->setChecked(true);
            }
            dlg->accept();
        });
        QVERIFY(panel->historyOptionsDialog());
        QVERIFY(Session::historyOption(Session::HistoryOption::NewSnapshotDialog));
        Session::setHistoryOption(Session::HistoryOption::NewSnapshotDialog, false);
        // #12844 : un état rétablissable choisi comme source reste, en dernier et en italique, après une nouvelle étape
        s->undo();
        const int redoRow = s->history().count() - 1;
        QTRY_COMPARE(list->count(), s->history().snapshotCount() + s->history().count());
        sourceClick(panel->stateRow(redoRow));
        QCOMPARE(s->history().sourceStateIndex(), redoRow);
        paint(green);
        QCOMPARE(s->history().sourceStateIndex(), s->history().count() - 1);
        QVERIFY(s->history().isKeptSource(s->history().count() - 1));
        QVERIFY(!s->history().canRedo());
        QTRY_VERIFY(list->item(list->count() - 1)->font().italic());
        // Edition › Purger › Historiques : les instantanés restent, la source revient à l'instantané d'ouverture
        QVERIFY(s->purgeHistory());
        QCOMPARE(s->history().count(), 1);
        QCOMPARE(s->history().snapshotCount(), 2);
        QCOMPARE(s->history().sourceSnapshotIndex(), 0);
        // Options d'historique › Créer automatiquement le premier instantané décoché : un nouveau document n'en a pas
        Session::setHistoryOption(Session::HistoryOption::FirstSnapshot, false);
        CanvasWidget* other = w.newDocument(40, 30, true);
        QCOMPARE(other->session()->history().snapshotCount(), 0);
        QCOMPARE(other->session()->history().sourceStateIndex(), 0);
        Session::setHistoryOption(Session::HistoryOption::FirstSnapshot, true);
    }

    // Déplacement basé sur le contenu › Transformer en cas de dépôt (PhotoCraft retouch_ui/tests.rs
    // content_aware_move_transform_on_drop_turns_the_patch_on_enter, canvas/cam_preview.rs) : le dépôt pose une boîte,
    // l'aperçu vient quand elle se repose, Échap abandonne tout, ✓ et Entrée valident en un seul état
    void contentMoveTransform()
    {
        MainWindow w;
        w.resize(960, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 120}, {90, 140, 90, 255});
        d.layer(0).pixels.fillRect({38, 54, 14, 3}, {250, 20, 20, 255}); // une barre horizontale
        s->notifyPixels(QRect(0, 0, 200, 120));
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(200, 120, {34, 44, 22, 22}), img::Mask::Op::Replace, QStringLiteral("Lasso"));
        w.setTool(Tool::ContentAwareMove);
        // La case est active et cochée au départ, comme dans Photoshop ; Réinitialiser l'outil la recoche
        auto* onDrop = w.findChild<QCheckBox*>(QStringLiteral("contentMoveTransformOnDrop"));
        QVERIFY(onDrop && onDrop->isEnabled() && onDrop->isChecked() && onDrop->text() == QStringLiteral("Transformer en cas de dépôt"));
        onDrop->setChecked(false);
        QVERIFY(!w.tools().patch.transformOnDrop);
        onDrop->setChecked(true);
        QVERIFY(w.tools().patch.transformOnDrop);
        ToolState reset;
        reset.patch.transformOnDrop = false;
        resetTool(reset, Tool::ContentAwareMove);
        QVERIFY(reset.patch.transformOnDrop);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto red = [&](int x, int y) { return d.layer(0).pixels.pixel(x, y).r > 200; };
        const auto drop = [&] {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(45, 55));
            QTest::mouseMove(canvas, at(95, 55));
            QTest::mouseMove(canvas, at(145, 55));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(145, 55));
        };
        const int steps = s->history().index();
        drop();
        // Le dépôt pose la boîte ; rien n'est encore calculé, les réglages attendent, ⊘ et ✓ sont là
        QVERIFY(canvas->contentMoveBoxUp());
        QCOMPARE(s->history().index(), steps);
        auto* apply = w.findChild<QToolButton*>(QStringLiteral("contentMoveApply"));
        auto* cancel = w.findChild<QToolButton*>(QStringLiteral("contentMoveCancel"));
        QVERIFY(apply && cancel && apply->isEnabled() && cancel->isEnabled());
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* next = page->findChild<QToolButton*>(QStringLiteral("optionsNext"));
        QTRY_VERIFY(next && next->isVisible() && next->isEnabled());
        for (QToolButton* button : {cancel, apply}) {
            QVERIFY(button->isVisible());
            QVERIFY(page->rect().contains(button->geometry()));
            QVERIFY(button->x() >= next->geometry().right());
        }
        QVERIFY(!w.findChild<QSpinBox*>(QStringLiteral("moveStructure"))->isEnabled() && !onDrop->isEnabled());
        auto place = canvas->contentMovePlacement();
        QVERIFY(place && place->first == QPoint(100, 0) && place->second.plain());
        // L'aperçu, une fois la boîte reposée : le document le montre, sans état d'historique
        QTRY_VERIFY_WITH_TIMEOUT(canvas->contentMovePreviewShown(), 20000);
        QVERIFY(red(145, 55) && !red(45, 55));
        QCOMPARE(s->history().index(), steps);
        // Échap abandonne tout le déplacement : les pixels d'avant, la sélection d'avant
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->contentMoveBoxUp() && !canvas->contentMovePreviewShown());
        QVERIFY(red(45, 55) && !red(145, 55) && !apply->isVisible());
        QVERIFY(d.selection().at(45, 55) > 0 && d.selection().at(145, 55) == 0);
        QCOMPARE(s->history().index(), steps);
        QVERIFY(w.findChild<QSpinBox*>(QStringLiteral("moveStructure"))->isEnabled());
        // Tirer hors de la boîte la fait pivoter autour de son centre (145, 55) : un quart de tour
        drop();
        QVERIFY(canvas->contentMoveBoxUp());
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(175, 55));
        QTest::mouseMove(canvas, at(170, 70));
        QTest::mouseMove(canvas, at(145, 85));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(145, 85));
        place = canvas->contentMovePlacement();
        QVERIFY(place && place->first == QPoint(100, 0) && std::abs(place->second.rotate - 90) < 1e-3 && place->second.scaleX == 100);
        // Annuler reprend les pas de la boîte ; sans pas, il ne fait rien, pas même au document (PhotoCraft #33337)
        {
            auto *undo = w.command(QStringLiteral("edit.undo")), *redo = w.command(QStringLiteral("edit.redo"));
            QVERIFY(undo->isEnabled() && !redo->isEnabled() && !w.command(QStringLiteral("edit.toggleLastState"))->isEnabled());
            for (int i = 0; i < 2; ++i) {
                undo->trigger();
                QVERIFY(canvas->contentMoveBoxUp() && canvas->contentMovePlacement()->second.plain());
                QVERIFY(d.hasSelection() && s->history().index() == steps && !undo->isEnabled());
            }
            QVERIFY(redo->isEnabled());
            redo->trigger();
            QVERIFY(std::abs(canvas->contentMovePlacement()->second.rotate - 90) < 1e-3 && undo->isEnabled() && !redo->isEnabled());
        }
        QTRY_VERIFY_WITH_TIMEOUT(canvas->contentMovePreviewShown(), 20000);
        QVERIFY(red(145, 52) && red(145, 58) && !red(139, 55) && !red(151, 55)); // le bord de la pièce, fondu, compté à part
        // Une lettre d'outil, seule ou avec Maj, laisse l'outil et la boîte (PhotoCraft #33347)
        for (const auto& [key, mods] : {std::pair(Qt::Key_B, Qt::KeyboardModifiers()), std::pair(Qt::Key_J, Qt::KeyboardModifiers(Qt::ShiftModifier))}) {
            QTest::keyClick(canvas, key, mods);
            QVERIFY(w.tools().tool == Tool::ContentAwareMove && canvas->contentMoveBoxUp());
        }
        // ✓ : le déplacement exact, un seul état ; la barre arrive debout, la sélection a suivi
        apply->click();
        QVERIFY(!canvas->contentMoveBoxUp());
        QCOMPARE(s->history().index(), steps + 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection déplacée selon le contenu")); // (PhotoCraft #12184)
        QVERIFY(red(145, 52) && red(145, 58) && !red(139, 55) && !red(151, 55) && !red(45, 55));
        QVERIFY(d.selection().at(145, 55) > 0 && d.selection().at(45, 55) == 0);
        s->undo();
        QVERIFY(red(45, 55) && !red(145, 52) && d.selection().at(45, 55) > 0);
        // Une poignée met à l'échelle ; Entrée valide
        drop();
        canvas->contentMoveBox()->scaleX = 1.5;
        canvas->contentMoveBoxEdited();
        place = canvas->contentMovePlacement();
        QVERIFY(place && place->second.scaleX == 150 && place->second.scaleY == 100);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->contentMoveBoxUp());
        QCOMPARE(s->history().index(), steps + 1);
        QVERIFY(red(137, 55) && red(153, 55) && !red(45, 55)); // la barre de 14 px en fait 21
        s->undo();
        // Un autre outil l'abandonne
        drop();
        w.setTool(Tool::Patch);
        QVERIFY(!canvas->contentMoveBoxUp() && red(45, 55));
        QCOMPARE(s->history().index(), steps);
    }

    // Rotation et Symétrie prennent le tracé de travail choisi, avec tout outil, et la symétrie de peinture le suit
    // (PhotoCraft #29734) ; un tracé enregistré, une sélection ou une couche visée les laissent au calque
    void workPathTurns()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(200, 200, false)->session();
        s->addLayer();
        img::Document& d = s->doc();
        const int layer = d.active();
        d.layer(layer).pixels.fillRect({0, 0, 20, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        const auto corner = [&] { return d.layer(layer).pixels.pixel(5 - d.layer(layer).x, 5 - d.layer(layer).y).a == 255; };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        s->combineSelection(img::Mask::rect(200, 200, {50, 40, 60, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")))->findChild<QToolButton*>(QStringLiteral("pathFromSelection"))->click();
        s->deselect();
        QVERIFY(s->chosenPath() == 0 && s->paths()[0].work);
        s->pathAt(0)->subpaths = {img::Subpath{.knots = {img::Knot::corner(50, 40), img::Knot::corner(50, 100)}}};
        s->pathEdited(QStringLiteral("Tracé"));
        QVERIFY(s->makeSymmetryPath(0));
        s->setActivePath(0);
        const auto knot = [&](size_t k) { return s->paths()[0].path.subpaths.at(0).knots.at(k).anchor; };
        const auto is = [](img::PathPoint p, double x, double y) { return std::hypot(p.x - x, p.y - y) < 1e-6; };
        w.setTool(Tool::Brush);
        run("edit.transform.rotate90Cw");
        QCOMPARE(label(), QStringLiteral("Rotation"));
        QVERIFY(is(knot(0), 80, 70) && is(knot(1), 20, 70) && corner());
        const auto symmetry = s->symmetry();
        QVERIFY(symmetry && !symmetry->axis.empty());
        for (const auto& line : symmetry->axis) QVERIFY(std::abs(line[1] - 70) < 1e-6 && std::abs(line[3] - 70) < 1e-6);
        run("edit.transform.flipHorizontal");
        QCOMPARE(label(), QStringLiteral("Transformer le tracé"));
        QVERIFY(is(knot(0), 20, 70) && corner());
        s->undo();
        s->undo();
        QVERIFY(is(knot(0), 50, 40));
        // Une sélection : ses pixels
        s->combineSelection(img::Mask::rect(200, 200, {0, 0, 40, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(!s->turnsWorkPath());
        s->deselect();
        QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
        QVERIFY(!s->turnsWorkPath());
        s->selectChannel(-1, false);
        // Enregistré, il laisse Rotation au calque
        s->savePath(0, QStringLiteral("Tracé 1"));
        s->setActivePath(0);
        run("edit.transform.rotate90Cw");
        QVERIFY(is(knot(0), 50, 40));
        s->setUnsaved(false);
    }

    // Ctrl+T et les commandes qui ouvrent une boîte prennent le tracé choisi dans le panneau avec tout outil ; Rotation et
    // Symétrie d'un tracé enregistré restent au calque, une sélection aussi (PhotoCraft #29673)
    void panelPathFreeTransform()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, false);
        Session* s = canvas->session();
        s->addLayer();
        img::Document& d = s->doc();
        d.activeLayer()->pixels.fillRect({0, 0, 20, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = {img::Subpath{.closed = true, .knots = {img::Knot::corner(50, 50), img::Knot::corner(150, 50), img::Knot::corner(150, 120)}}};
        s->pathEdited(QStringLiteral("Tracé"));
        const auto action = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto text = [&](const char* id) { return action(id)->text().remove(QLatin1Char('&')); };
        w.setTool(Tool::Brush);
        s->setActivePath(-1);
        QCOMPARE(text("edit.freeTransform"), QStringLiteral("Transformation manuelle"));
        QVERIFY(action("edit.contentAwareScale")->isEnabled() && action("edit.puppetWarp")->isEnabled());
        s->setActivePath(0);
        for (const Tool t : {Tool::Brush, Tool::Move, Tool::RectMarquee}) {
            w.setTool(t);
            QCOMPARE(text("edit.freeTransform"), QStringLiteral("Transformation libre du tracé"));
            QVERIFY(!action("edit.contentAwareScale")->isEnabled() && !action("edit.puppetWarp")->isEnabled());
            for (const char* id : {"edit.freeTransform", "edit.transform.warp"}) {
                action(id)->trigger();
                QVERIFY(canvas->isTransforming() && s->transformingPath());
                canvas->cancelTransform();
                QVERIFY(!canvas->isTransforming());
            }
        }
        // Même sur l'arrière-plan ou un calque verrouillé
        s->setLayerLocks(d.active(), img::LockAll);
        QVERIFY(action("edit.freeTransform")->isEnabled() && !action("edit.transform.rotate90Cw")->isEnabled());
        s->setLayerLocks(d.active(), 0);
        // Avec une sélection, ses pixels
        s->combineSelection(img::Mask::rect(200, 200, {0, 0, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QCOMPARE(text("edit.freeTransform"), QStringLiteral("Transformation manuelle"));
        QVERIFY(action("edit.contentAwareScale")->isEnabled());
        action("edit.freeTransform")->trigger();
        QVERIFY(canvas->isTransforming() && !s->transformingPath());
        canvas->cancelTransform();
        s->setUnsaved(false);
    }

    // Alt + clic sur « Récupérer le tracé comme sélection » : la boîte propose Soustraire, avec Maj Intersection ; Maj + Ctrl +
    // Alt charge le tracé tout de suite (PhotoCraft #29278)
    void pathButtonOperations()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(100, 100, true)->session();
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = {img::Subpath{.closed = true, .knots = {img::Knot::corner(20, 20), img::Knot::corner(60, 20), img::Knot::corner(60, 60), img::Knot::corner(20, 60)}}};
        s->pathEdited(QStringLiteral("Tracé"));
        auto* button = w.panel(QStringLiteral("paths"))->findChild<QToolButton*>(QStringLiteral("pathSelection"));
        const auto load = [&](Qt::KeyboardModifiers mods) {
            s->combineSelection(img::Mask::rect(100, 100, {0, 0, 40, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            s->setActivePath(0); // le tracé récupéré n'est plus choisi
            QString asked;
            QTimer poll;
            connect(&poll, &QTimer::timeout, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                poll.stop();
                for (const auto* b : dlg->findChildren<QRadioButton*>())
                    if (b->isChecked()) asked = b->text();
                dlg->accept();
            });
            poll.start(10);
            QTest::mouseClick(button, Qt::LeftButton, mods);
            QTest::keyRelease(&w, Qt::Key_Alt);
            return asked;
        };
        const auto at = [&](int x, int y) { return s->doc().hasSelection() && s->doc().selection().at(x, y) == 255; };
        QCOMPARE(load(Qt::AltModifier), QStringLiteral("Soustraire de la sélection"));
        QVERIFY(at(10, 10) && !at(30, 30) && !at(50, 50));
        QCOMPARE(load(Qt::AltModifier | Qt::ShiftModifier), QStringLiteral("Intersection avec la sélection"));
        QVERIFY(!at(10, 10) && at(30, 30) && !at(50, 50));
        QCOMPARE(load(Qt::AltModifier | Qt::ShiftModifier | Qt::ControlModifier), QString());
        QVERIFY(!at(10, 10) && at(30, 30) && at(50, 50));
        s->setUnsaved(false);
    }

    // Tracés (PhotoCraft) : Tracé de détourage…, Transformation libre du tracé, suppression d'un seul segment, tangentes du
    // dernier point après la Plume, symétrie d'après un tracé
    void pathExtras()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton,
                                 mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto square = [](double x0, double y0, double x1, double y1) {
            img::Path p;
            img::Subpath sp;
            sp.closed = true;
            for (const auto& [x, y] : {std::pair{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}) sp.knots.push_back(img::Knot::corner(x, y));
            p.subpaths.push_back(sp);
            return p;
        };
        const auto near = [](const img::Path& a, const img::Path& b) {
            if (a.subpaths.size() != b.subpaths.size()) return false;
            for (size_t i = 0; i < a.subpaths.size(); ++i) {
                if (a.subpaths[i].knots.size() != b.subpaths[i].knots.size()) return false;
                for (size_t k = 0; k < a.subpaths[i].knots.size(); ++k) {
                    const img::PathPoint p = a.subpaths[i].knots[k].anchor, q = b.subpaths[i].knots[k].anchor;
                    if (std::abs(p.x - q.x) > 1e-6 || std::abs(p.y - q.y) > 1e-6) return false;
                }
            }
            return true;
        };
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        s->newPath(QStringLiteral("Tracé 1"));
        *s->pathAt(0) = square(40, 40, 160, 160);
        s->pathEdited(QStringLiteral("Tracé"));

        // Tracé de détourage… (menu du panneau) : Tracé et Flèche ; le tracé de détourage est en gras
        const auto clipping = [&](int index, double flatness) {
            QTimer::singleShot(0, &w, [index, flatness] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QStringLiteral("clippingPathDialog"));
                dlg->findChild<QComboBox*>(QStringLiteral("clippingPathName"))->setCurrentIndex(index);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("clippingPathFlatness"))->setValue(flatness);
                dlg->accept();
            });
            QMenu menu;
            panel->fillPanelMenu(menu);
            QAction* a = menu.findChild<QAction*>(QStringLiteral("pathClipping"));
            QVERIFY(a && a->isEnabled() && a->text() == QStringLiteral("Tracé de détourage…"));
            a->trigger();
        };
        clipping(1, 2.5);
        QVERIFY(s->paths()[0].clipping && s->paths()[0].flatness == 2.5);
        // La boîte se rouvre sur la valeur gardée ; une valeur qu'elle ne montre pas exactement donne 0 (PhotoCraft #29185)
        for (const auto& [kept, shown] : {std::pair{2.5, 2.5}, {1.25, 0.}, {0.1, 0.}}) {
            s->doc().paths[0].flatness = kept;
            double got = -1;
            QTimer::singleShot(0, &w, [&got] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                got = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("clippingPathFlatness"))->value();
                dlg->reject();
            });
            QMenu menu;
            panel->fillPanelMenu(menu);
            menu.findChild<QAction*>(QStringLiteral("pathClipping"))->trigger();
            QCOMPARE(got, shown);
        }
        s->doc().paths[0].flatness = 2.5;
        QCOMPARE(label(), QStringLiteral("Tracé de détourage"));
        QVERIFY(panel->list()->item(0)->font().bold());
        s->undo();
        QVERIFY(!s->paths()[0].clipping && !panel->list()->item(0)->font().bold());
        s->redo();
        QVERIFY(s->paths()[0].clipping);
        // Un double du tracé n'est pas le tracé de détourage ; « Aucun » l'enlève
        QCOMPARE(s->paths()[static_cast<size_t>(s->duplicatePath(0))].clipping, false);
        s->undo();
        clipping(0, 0);
        QVERIFY(!s->paths()[0].clipping);
        QCOMPARE(label(), QStringLiteral("Effacer le tracé de détourage"));

        // Transformation libre du tracé : avec la Sélection de tracé, le tracé seul ; le calque ne change pas
        s->setActivePath(0);
        w.setTool(Tool::PathSelection);
        QVERIFY(canvas->pathTransformTarget());
        const img::Rgba8 white = s->doc().layer(0).pixels.pixel(40, 40);
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(s->transformingPath() && canvas->isTransforming());
        QCOMPARE(w.tools().transform.box, QRectF(40, 40, 120, 120));
        w.tools().transform.x += 10;
        w.tools().transform.y += 5;
        QVERIFY(std::abs(canvas->pathTransformPreview().subpaths[0].knots[0].anchor.x - 50) < 1e-6);
        QVERIFY(s->paths()[0].path == square(40, 40, 160, 160)); // l'aperçu seul
        canvas->commitTransform();
        QVERIFY(!s->isTransforming());
        QVERIFY(near(s->paths()[0].path, square(50, 45, 170, 165)));
        QCOMPARE(label(), QStringLiteral("Transformer le tracé"));
        QVERIFY(s->doc().layer(0).pixels.pixel(40, 40) == white);
        // Échap : le tracé reste tel qu'il était
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        w.tools().transform.scaleX = 2;
        canvas->cancelTransform();
        QVERIFY(near(s->paths()[0].path, square(50, 45, 170, 165)));
        // Répéter reprend la dernière transformation sur le tracé
        w.command(QStringLiteral("edit.transform.again"))->trigger();
        QVERIFY(near(s->paths()[0].path, square(60, 50, 180, 170)));
        QCOMPARE(label(), QStringLiteral("Transformer le tracé"));
        QVERIFY(s->doc().layer(0).pixels.pixel(40, 40) == white);
        s->undo();
        // Transformation manuelle des points (#13209) : deux points choisis suivent la boîte, les autres restent ; ils
        // n'ont pas d'aire, la boîte entoure donc leur composant (#19684)
        {
            const img::Path was = s->paths()[0].path;
            auto* free = w.command(QStringLiteral("edit.freeTransform"));
            QCOMPARE(free->text().remove(QLatin1Char('&')), QStringLiteral("Transformation libre du tracé"));
            w.setTool(Tool::DirectSelection);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({170, 45}).toPoint());
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, canvas->fromDoc({170, 165}).toPoint());
            QCOMPARE(canvas->pathSelection().size(), size_t(2));
            QCOMPARE(free->text().remove(QLatin1Char('&')), QStringLiteral("Transformation manuelle des points"));
            free->trigger();
            QCOMPARE(w.tools().transform.box, QRectF(50, 45, 120, 120));
            w.tools().transform.x += 10;
            QVERIFY(std::abs(canvas->pathTransformPreview().subpaths[0].knots[1].anchor.x - 180) < 1e-6);
            canvas->commitTransform();
            QCOMPARE(label(), QStringLiteral("Transformer les points"));
            const auto& now = s->paths()[0].path.subpaths[0].knots;
            QVERIFY(std::abs(now[0].anchor.x - 50) < 1e-6 && std::abs(now[1].anchor.x - 180) < 1e-6 && std::abs(now[2].anchor.x - 180) < 1e-6 &&
                    std::abs(now[3].anchor.x - 50) < 1e-6);
            s->undo();
            QVERIFY(s->paths()[0].path == was);
            // L'outil Ajout de point d'ancrage aussi, avec des points choisis (PhotoCraft #33087) ; sans, le calque
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({170, 45}).toPoint());
            w.setTool(Tool::AddAnchorPoint);
            QCOMPARE(canvas->pathSelection().size(), size_t(1));
            QVERIFY(canvas->pathTransformTarget());
            QCOMPARE(free->text().remove(QLatin1Char('&')), QStringLiteral("Transformation manuelle des points"));
            free->trigger();
            w.tools().transform.x += 10;
            canvas->commitTransform();
            QCOMPARE(label(), QStringLiteral("Transformer les points"));
            QVERIFY(std::abs(s->paths()[0].path.subpaths[0].knots[1].anchor.x - 180) < 1e-6 && std::abs(s->paths()[0].path.subpaths[0].knots[2].anchor.x - 170) < 1e-6);
            s->undo();
            QVERIFY(s->paths()[0].path == was);
            w.setTool(Tool::PathSelection);
        }
        // Rotation et symétrie du menu Édition : le tracé, autour du centre de son cadre
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QVERIFY(!s->isTransforming());
        const img::PathPoint first = s->paths()[0].path.subpaths[0].knots[0].anchor;
        QVERIFY(std::abs(first.x - 170) < 1e-6 && std::abs(first.y - 45) < 1e-6);
        // Torsion : les coins libres passent par l'homographie
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        w.tools().transform.makeQuad();
        (*w.tools().transform.quad)[2] += QPointF(20, 20);
        canvas->commitTransform();
        const auto& knots = s->paths()[0].path.subpaths[0].knots;
        QVERIFY(std::any_of(knots.begin(), knots.end(), [](const img::Knot& k) { return std::abs(k.anchor.x - 190) < 1e-6 && std::abs(k.anchor.y - 185) < 1e-6; }));

        // Sélection directe : un clic sur un segment, puis Suppr, le retire seul ; les quatre points restent
        s->newPath(QStringLiteral("Tracé 2"));
        *s->pathAt(1) = square(40, 40, 160, 160);
        s->pathEdited(QStringLiteral("Tracé"));
        w.setTool(Tool::DirectSelection);
        click(100, 40);
        QCOMPARE(canvas->pathSelection().size(), size_t(2));
        {
            // Les deux points du segment cliqué restent creux ; un point cliqué est plein
            const auto fill = [&](double x, double y) {
                const QImage shot = canvas->grab().toImage();
                return shot.pixelColor((canvas->fromDoc({x, y}) * shot.devicePixelRatio()).toPoint());
            };
            QCOMPARE(fill(40, 40), QColor(Qt::white));
            QCOMPARE(fill(160, 40), QColor(Qt::white));
            click(160, 160);
            QCOMPARE(canvas->pathSelection().size(), size_t(1));
            QVERIFY(fill(160, 160) != QColor(Qt::white));
            QCOMPARE(fill(40, 40), QColor(Qt::white));
            click(100, 40);
        }
        QTest::keyClick(canvas, Qt::Key_Delete);
        const img::Subpath& open = s->paths()[1].path.subpaths.at(0);
        QVERIFY(!open.closed && open.knots.size() == 4 && open.knots[0].anchor == (img::PathPoint{160, 40}) && open.knots[3].anchor == (img::PathPoint{40, 40}));
        QCOMPARE(label(), QStringLiteral("Supprimer le point d'ancrage"));
        // Sur un tracé ouvert dont les moitiés se chevaucheraient : refusé, rien ne change
        click(160, 100);
        const img::Path before = s->paths()[1].path;
        QTest::keyClick(canvas, Qt::Key_Delete);
        QVERIFY(s->paths()[1].path == before);

        // Après la Plume, la Sélection directe tire les tangentes du dernier point (3d77d27f95)
        s->setActivePath(-1);
        w.setTool(Tool::Pen);
        click(30, 180);
        drag({100, 180}, {120, 190});
        const int work = s->targetPath(); // choisi seulement une fois fini : ici, par le changement d'outil
        QVERIFY(work >= 0 && s->paths()[static_cast<size_t>(work)].work && s->activePath() == -1);
        w.setTool(Tool::DirectSelection);
        QCOMPARE(s->activePath(), work);
        drag({120, 190}, {130, 170});
        const img::Knot& last = s->paths()[static_cast<size_t>(work)].path.subpaths[0].knots.back();
        QVERIFY(std::abs(last.out.x - 130) < 1 && std::abs(last.out.y - 170) < 1 && std::abs(last.anchor.x - 100) < 1e-6);
        QCOMPARE(label(), QStringLiteral("Faire glisser le point de contrôle"));

        // Créer un tracé de symétrie (clic droit d'une ligne) : le pinceau peint aussi de l'autre côté du tracé
        s->newPath(QStringLiteral("Axe"));
        const int axisIndex = s->activePath();
        img::Subpath line;
        line.knots = {img::Knot::corner(100, 0), img::Knot::corner(100, 200)};
        s->pathAt(axisIndex)->subpaths = {line};
        s->pathEdited(QStringLiteral("Tracé"));
        {
            QMenu menu;
            panel->fillRowMenu(menu);
            QAction* off = menu.findChild<QAction*>(QStringLiteral("pathSymmetryOff"));
            QVERIFY(off && !off->isEnabled());
            QAction* make = menu.findChild<QAction*>(QStringLiteral("pathSymmetry"));
            QVERIFY(make && make->isEnabled());
            make->trigger();
        }
        QVERIFY(s->symmetry() && s->symmetry()->mode == img::SymmetryMode::Path && s->symmetry()->source == "Axe");
        QCOMPARE(label(), QStringLiteral("Tracé de symétrie"));
        QVERIFY(s->isSymmetryPath(axisIndex) && panel->list()->item(axisIndex)->toolTip() == QStringLiteral("Tracé de symétrie"));
        {
            QMenu menu;
            panel->fillRowMenu(menu);
            QVERIFY(!menu.findChild<QAction*>(QStringLiteral("pathSymmetry"))->isEnabled()); // déjà la symétrie
            QVERIFY(menu.findChild<QAction*>(QStringLiteral("pathSymmetryOff"))->isEnabled());
        }
        w.setTool(Tool::Brush);
        w.tools().brush.size = 6;
        w.tools().brush.hardness = 1;
        w.tools().foreground = Qt::black;
        click(50, 100);
        QVERIFY(s->doc().layer(0).pixels.pixel(50, 100).r < 50 && s->doc().layer(0).pixels.pixel(150, 100).r < 50);
        QVERIFY(s->doc().layer(0).pixels.pixel(100, 100).r > 200);
        {
            // Un trait lissé : la copie a son propre lissage, et finit en face du trait
            const auto smoothing = w.tools().brush.smoothing;
            w.tools().brush.smoothing = {.enabled = true, .amount = 0.5f, .catchUpOnEnd = true};
            const int states = s->history().count();
            drag({30, 40}, {70, 150});
            w.tools().brush.smoothing = smoothing;
            QCOMPARE(s->history().count(), states + 1);
            const auto dark = [&](int x, int y) { return s->doc().layer(0).pixels.pixel(x, y).r < 50; };
            QVERIFY(dark(30, 40) && dark(169, 40) && dark(70, 150) && dark(129, 150) && dark(50, 95) && dark(149, 95));
        }
        // Le tracé changé, la symétrie le suit ; supprimé, plus de symétrie (PhotoCraft #17384)
        s->pathAt(axisIndex)->subpaths[0].knots = {img::Knot::corner(120, 0), img::Knot::corner(120, 200)};
        s->pathEdited(QStringLiteral("Tracé"));
        click(60, 60);
        QVERIFY(s->doc().layer(0).pixels.pixel(180, 60).r < 50);
        s->setActivePath(axisIndex);
        panel->findChild<QToolButton*>(QStringLiteral("pathDelete"))->click();
        QVERIFY(!s->symmetry());
        s->undo(); // Annuler rend le tracé et la symétrie
        QVERIFY(s->symmetry() && s->isSymmetryPath(axisIndex));
        s->redo();
        QVERIFY(!s->symmetry());
        {
            // « Dernière symétrie utilisée » et « Tracé sélectionné » (#17378, #17379) ; le tracé supprimé ne revient pas
            auto* bar = w.findChild<OptionsBar*>();
            QVERIFY(!bar->symmetrySources().first);
            w.chooseSymmetry(int(img::SymmetryMode::Horizontal), -1, false);
            QVERIFY(!bar->symmetrySources().first);
            const int bound = int(std::ranges::find(s->paths(), std::string("Symétrie horizontale 1"), &img::NamedPath::name) - s->paths().begin());
            QVERIFY(bound < int(s->paths().size()));
            img::translatePath(*s->pathAt(bound), 0, 70 - s->symmetry()->cy);
            s->pathEdited(QStringLiteral("Tracé"));
            w.chooseSymmetry(-1);
            QVERIFY(bar->symmetrySources().first);
            s->renamePath(bound, QStringLiteral("Horizon")); // la dernière symétrie suit le nouveau nom
            emit bar->lastSymmetryRequested();
            QVERIFY(s->symmetry() && s->symmetry()->mode == img::SymmetryMode::Horizontal && std::abs(s->symmetry()->cy - 70) < 1e-9);
            w.chooseSymmetry(-1);
            // D'après un calque de forme : l'axe reste celui de ce calque quand un autre devient actif
            s->newPath(QStringLiteral("Forme"));
            line.knots = {img::Knot::corner(80, 0), img::Knot::corner(80, 200)};
            s->pathAt(s->activePath())->subpaths = {line};
            const int shape = s->shapeFromPath(s->activePath(), {0, 0, 0, 255}, std::nullopt, false);
            QVERIFY(shape >= 0);
            s->setActivePath(Session::kLayerPath);
            QVERIFY(bar->symmetrySources().second);
            emit bar->pathSymmetryRequested();
            QVERIFY(s->symmetry() && s->symmetry()->layer == s->doc().layer(shape).uid);
            s->setActiveLayer(0);
            QVERIFY(canvas->activeSymmetry() && canvas->activeSymmetry()->axis.size() == 1);
            w.chooseSymmetry(-1);
            emit bar->lastSymmetryRequested();
            QVERIFY(canvas->activeSymmetry());
            s->setActiveLayer(shape);
            s->removeLayer();
            QVERIFY(!canvas->activeSymmetry());
            w.chooseSymmetry(-1);
        }
    }

    // Transformation manuelle des points (PhotoCraft #16902) : plusieurs sous-tracés, une forme, un masque vectoriel,
    // Rotation et Symétrie des seuls points choisis
    void transformChosenPoints()
    {
        QSettings().remove(QStringLiteral("dialogs/liveShapeSkip"));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 200);
        Session* s = canvas->session();
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({x, y}).toPoint()); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto box = [](double x, double y, double side) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)};
            return sp;
        };
        const auto is = [](const img::Path& p, size_t sub, size_t k, double x, double y) {
            const img::PathPoint a = p.subpaths[sub].knots[k].anchor;
            return std::abs(a.x - x) < 1e-6 && std::abs(a.y - y) < 1e-6;
        };
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = {box(20, 20, 40), box(120, 60, 40)};
        s->pathEdited(QStringLiteral("Tracé"));
        w.setTool(Tool::DirectSelection);
        auto* free = w.command(QStringLiteral("edit.freeTransform"));
        QMenu* transform = nullptr;
        for (QMenu* m : w.findChildren<QMenu*>())
            if (m->actions().contains(w.command(QStringLiteral("edit.transform.scale"))) && m->title().startsWith(QStringLiteral("Transformation"))) transform = m;
        QVERIFY(transform);
        const QString plain = transform->title();
        // Un point de chaque composant : la boîte les entoure tous les deux
        click(60, 20);
        click(120, 100, Qt::ShiftModifier);
        QCOMPARE(canvas->pathSelection(), (std::set<std::pair<int, int>>{{0, 1}, {1, 3}}));
        QCOMPARE(free->text().remove(QLatin1Char('&')), QStringLiteral("Transformation manuelle des points"));
        QCOMPARE(transform->title(), QStringLiteral("Transformation des points"));
        const img::Path was = s->paths()[0].path;
        free->trigger();
        QCOMPARE(w.tools().transform.box, QRectF(60, 20, 60, 80));
        w.tools().transform.x += 10;
        canvas->cancelTransform();
        QVERIFY(s->paths()[0].path == was);
        QCOMPARE(canvas->pathSelection().size(), size_t(2)); // toujours choisis
        free->trigger();
        w.tools().transform.x += 10;
        w.tools().transform.y += 5;
        canvas->commitTransform();
        QCOMPARE(label(), QStringLiteral("Transformer les points"));
        QVERIFY(is(s->paths()[0].path, 0, 1, 70, 25) && is(s->paths()[0].path, 1, 3, 130, 105));
        QVERIFY(is(s->paths()[0].path, 0, 0, 20, 20) && is(s->paths()[0].path, 1, 0, 120, 60));
        s->undo();
        // Symétrie et rotation : les points choisis seuls, autour du centre de leur cadre
        click(60, 20);
        click(120, 100, Qt::ShiftModifier);
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QVERIFY(!s->isTransforming());
        QVERIFY(is(s->paths()[0].path, 0, 1, 120, 20) && is(s->paths()[0].path, 1, 3, 60, 100) && is(s->paths()[0].path, 0, 0, 20, 20));
        s->undo();
        click(60, 20);
        click(120, 100, Qt::ShiftModifier);
        w.command(QStringLiteral("edit.transform.rotate180"))->trigger();
        QVERIFY(is(s->paths()[0].path, 0, 1, 120, 100) && is(s->paths()[0].path, 1, 3, 60, 20) && is(s->paths()[0].path, 1, 0, 120, 60));
        s->undo();
        // Sans point choisi, les libellés reviennent
        w.setTool(Tool::PathSelection);
        QCOMPARE(transform->title(), plain);

        // Masque vectoriel d'un calque de pixels : le calque garde ses pixels
        s->setActivePath(-1);
        s->addLayer();
        s->doc().activeLayer()->vmask.emplace();
        s->doc().activeLayer()->vmask->path.subpaths = {box(20, 20, 40)};
        s->setActivePath(Session::kLayerPath);
        w.setTool(Tool::DirectSelection);
        click(60, 60);
        QCOMPARE(free->text().remove(QLatin1Char('&')), QStringLiteral("Transformation manuelle des points"));
        free->trigger();
        QVERIFY(s->transformingPath());
        w.tools().transform.x += 15;
        canvas->commitTransform();
        QVERIFY(is(s->doc().activeLayer()->vmask->path, 0, 2, 75, 60) && is(s->doc().activeLayer()->vmask->path, 0, 1, 60, 20));

        // Forme dynamique : la question ; pendant qu'elle est ouverte les commandes sont refusées ; Non remet tout en place
        w.setTool(Tool::Rectangle);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(180, 20));
        QTest::mouseMove(canvas, at(200, 40));
        QMouseEvent move(QEvent::MouseMove, QPointF(at(240, 80)), canvas->mapToGlobal(QPointF(at(240, 80))), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(240, 80));
        const int shape = s->doc().active();
        QVERIFY(s->doc().layer(shape).vmask && img::liveShape(*s->doc().layer(shape).vmask));
        const img::Path rect = s->doc().layer(shape).vmask->path;
        const auto corner = rect.subpaths[0].knots[0].anchor;
        w.setTool(Tool::DirectSelection);
        click(corner.x, corner.y);
        QCOMPARE(canvas->pathSelection().size(), size_t(1));
        const int steps = s->history().index();
        bool refused = false;
        const auto answer = [&](QMessageBox::StandardButton button) {
            QTimer::singleShot(0, [&, button] {
                auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(prompt && prompt->objectName() == QStringLiteral("liveShapePrompt"));
                QVERIFY(CanvasWidget::liveShapeQuestionOpen());
                const int layers = s->doc().layerCount();
                w.command(QStringLiteral("layer.new.layer"))->trigger();
                canvas->commitTransform();
                refused = s->doc().layerCount() == layers && s->isTransforming();
                prompt->button(button)->click();
            });
        };
        free->trigger();
        w.tools().transform.x += 10;
        answer(QMessageBox::No);
        QVERIFY(!canvas->commitTransform());
        QVERIFY(refused);
        QVERIFY(!s->isTransforming() && s->history().index() == steps);
        QVERIFY(s->doc().layer(shape).vmask->path == rect && img::liveShape(*s->doc().layer(shape).vmask));
        QCOMPARE(canvas->pathSelection().size(), size_t(1));
        free->trigger();
        w.tools().transform.x += 10;
        answer(QMessageBox::Yes);
        QVERIFY(canvas->commitTransform());
        QVERIFY(is(s->doc().layer(shape).vmask->path, 0, 0, corner.x + 10, corner.y));
        QVERIFY(!img::liveShape(*s->doc().layer(shape).vmask));
        QCOMPARE(s->history().index(), steps + 1);
        s->undo();
        QVERIFY(img::liveShape(*s->doc().layer(shape).vmask));
    }

    // Préférences › Gestion des fichiers › Ignorer les métadonnées de rotation (PhotoCraft #25913)
    void ignoreRotationMetadata()
    {
        QTemporaryDir dir;
        const auto put = [&](const QString& name, const QByteArray& data) {
            QFile file(dir.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        QVERIFY(put(QStringLiteral("fixe.webp"), QByteArray::fromBase64("UklGRmoAAABXRUJQVlA4WAoAAAAIAAAABAAAAgAAVlA4ICoAAACwAQCdASoFAAMAAcAuJaACdLoABDAAAP7v3l/ELvY23/5mj9JvpN3MAABFWElGGgAAAE1NACoAAAAIAAEBEgADAAAAAQAGAAAAAAAA")));
        {
            QImage image(12, 8, QImage::Format_RGB32);
            image.fill(Qt::red);
            QByteArray jpeg;
            QBuffer buffer(&jpeg);
            QVERIFY(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "jpeg"));
            // Un bloc EXIF réduit à l'orientation 6, juste après le début de l'image
            jpeg.insert(2, QByteArray::fromHex("ffe100224578696600004d4d002a00000008000101120003000000010006000000000000"));
            QVERIFY(put(QStringLiteral("photo.jpg"), jpeg));
        }
        const auto size = [&](const QString& name, bool stored) {
            img::Document doc;
            QString error;
            return imageio::read(dir.filePath(name), {}, doc, error, nullptr, nullptr, stored) ? QSize(doc.width(), doc.height()) : QSize();
        };
        QCOMPARE(size(QStringLiteral("photo.jpg"), false), QSize(8, 12));
        QCOMPARE(size(QStringLiteral("photo.jpg"), true), QSize(12, 8));
        QCOMPARE(size(QStringLiteral("fixe.webp"), false), QSize(3, 5));
        QCOMPARE(size(QStringLiteral("fixe.webp"), true), QSize(5, 3));
        // La case, éteinte au départ, et sa valeur enregistrée
        Preferences edited;
        QVERIFY(!edited.ignoreRotation);
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("prefsIgnoreRotation"));
            QVERIFY(box && !box->isChecked());
            box->setChecked(true);
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, edited, 0));
        QVERIFY(edited.ignoreRotation);
        const Preferences kept = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(kept); });
        edited = kept;
        edited.ignoreRotation = true;
        edited.save();
        QVERIFY(Preferences::load().ignoreRotation);
        // Ouvrir, Version précédente et Charger des fichiers dans une pile la suivent ; un contenu placé reste redressé
        MainWindow w;
        const QString photo = dir.filePath(QStringLiteral("photo.jpg"));
        QVERIFY(w.openFile(photo));
        Session* s = w.currentSession();
        QCOMPARE(QSize(s->doc().width(), s->doc().height()), QSize(12, 8));
        w.command(QStringLiteral("file.revert"))->trigger();
        QCOMPARE(QSize(s->doc().width(), s->doc().height()), QSize(12, 8));
        w.newDocument(40, 40, true);
        w.placeFile(false, photo);
        if (w.currentCanvas()->isTransforming()) w.currentCanvas()->commitTransform();
        const auto& placed = w.currentSession()->doc().activeLayer()->smart;
        QVERIFY(placed && placed->contents);
        QCOMPARE(QSize(placed->contents->width(), placed->contents->height()), QSize(8, 12));
        // Le contenu d'un objet lié s'ouvre redressé, comme l'objet ; Version précédente aussi
        const QString linked = dir.filePath(QStringLiteral("lien.jpg"));
        QVERIFY(QFile::copy(photo, linked));
        w.newDocument(40, 40, true);
        w.placeFile(true, linked);
        if (w.currentCanvas()->isTransforming()) w.currentCanvas()->commitTransform();
        w.command(QStringLiteral("layer.smartObjects.editContents"))->trigger();
        Session* contents = w.currentSession();
        QCOMPARE(contents->path(), linked);
        QCOMPARE(QSize(contents->doc().width(), contents->doc().height()), QSize(8, 12));
        w.command(QStringLiteral("file.revert"))->trigger();
        QCOMPARE(QSize(contents->doc().width(), contents->doc().height()), QSize(8, 12));
    }

    void webpFiles()
    {
        const auto webp = QStringLiteral("webp");
        QCOMPARE(imageio::readableSuffixes().count(webp), 1);
        QCOMPARE(imageio::writableSuffixes().count(webp), 1);
        QVERIFY(!imageio::readableSuffixes().contains(QStringLiteral("imagine-webp")));
        QVERIFY(!imageio::writableSuffixes().contains(QStringLiteral("imagine-webp")));
        QTemporaryDir dir;
        const auto put = [](const QString& path, const QByteArray& data) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        // Mires indépendantes de l'encodeur d'Imagine. VP8X avec EXIF, orientation 6, 5 × 3.
        const auto rotated = QByteArray::fromBase64("UklGRmoAAABXRUJQVlA4WAoAAAAIAAAABAAAAgAAVlA4ICoAAACwAQCdASoFAAMAAcAuJaACdLoABDAAAP7v3l/ELvY23/5mj9JvpN3MAABFWElGGgAAAE1NACoAAAAIAAEBEgADAAAAAQAGAAAAAAAA");
        const QString path = dir.filePath(QStringLiteral("Mire tournée.WEBP"));
        QVERIFY(put(path, rotated));
        MainWindow w;
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        QVERIFY(s);
        QCOMPARE(s->doc().width(), 3);
        QCOMPARE(s->doc().height(), 5);
        const auto pixel = s->doc().layer(0).pixelAt(0, 0);
        QVERIFY(pixel.r > 140 && pixel.g < 72 && pixel.b < 72 && pixel.a == 255);
        const QString other = dir.filePath(QStringLiteral("sans-extension"));
        QVERIFY(put(other, rotated));
        img::Document back;
        QString error;
        QVERIFY2(imageio::read(other, "WEBP", back, error), qPrintable(error));
        QCOMPARE(back.width(), 3);
        QVERIFY(put(other, rotated.left(32)));
        QVERIFY(!imageio::read(other, {}, back, error) && !error.isEmpty());

        // Les tuiles d’Imagine stockent les composantes prémultipliées.
        img::Document doc(17, 9);
        doc.layer(doc.addLayer("Couleur")).pixels.fillRect(doc.bounds(), {87, 40, 16, 128});
        doc.color.setProfile(img::IccProfile::builtin("display-p3"));
        imageio::WriteOptions options;
        options.quality = 100;
        const auto encoded = imageio::write(doc, webp, options, error);
        QVERIFY2(encoded.startsWith("RIFF") && encoded.mid(8, 4) == "WEBP" && encoded.contains("VP8L"), qPrintable(error));
        QVERIFY(put(other, encoded));
        QVERIFY2(imageio::read(other, {}, back, error), qPrintable(error));
        QCOMPARE(back.layer(0).pixelAt(2, 4), (img::Rgba8{87, 40, 16, 128}));
        QVERIFY(back.color.profile && back.color.profile->bytes() == doc.color.profile->bytes());
        options.quality = 82;
        options.embed = false;
        const auto lossy = imageio::write(doc, webp, options, error);
        QVERIFY(lossy.contains("VP8 ") && !lossy.contains("ICCP"));
        QCOMPARE(QImage::fromData(lossy).pixelColor(4, 2).alpha(), 128);

        // Trois images composées dont une semi-transparente. Le premier calque vient du premier canevas.
        const auto animation = QByteArray::fromBase64("UklGRrYAAABXRUJQVlA4WAoAAAASAAAABgAABAAAQU5JTQYAAAAAAAAAAwBBTk1GKAAAAAAAAAAAAAYAAAQAAFoAAAJWUDhMDwAAAC8GAAEABxD9j/4HIqL/AQBBTk1GKAAAAAAAAAAAAAYAAAQAAHgAAAJWUDhMEAAAAC8GAAEQB1DA6H8BAxHR/wBBTk1GKgAAAAAAAAAAAAYAAAQAAJYAAABWUDhMEQAAAC8GAAEAB1C8ohS+/4GI6H8AAA==");
        QTemporaryDir frames;
        QVERIFY(put(frames.filePath(QStringLiteral("reprise.webp")), animation));
        s = w.newDocument(7, 5, true)->session();
        const int before = s->doc().layerCount();
        QVERIFY(w.videoFramesToLayers(frames.path()));
        QCOMPARE(s->doc().layerCount(), before + 3);
        QCOMPARE(s->doc().layer(before).pixelAt(2, 2), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(s->doc().layer(before + 1).pixelAt(2, 2), (img::Rgba8{0, 64, 128, 128}));
        QCOMPARE(s->doc().layer(before + 2).pixelAt(2, 2), (img::Rgba8{40, 120, 240, 255}));
    }

    void saveDdsAlpha()
    {
        img::Document doc(4, 4);
        doc.layer(doc.addLayer("Texture")).pixels.fillRect(doc.bounds(), {79, 30, 21, 96});
        auto channel = [&](const char* name, uint8_t level) -> img::AlphaChannel& {
            auto& c = doc.channels.emplace_back();
            c.name = name;
            c.plane.pixels.fillRect(doc.bounds(), {level, level, level, 255});
            return c;
        };
        channel("Masque", 15).quickMask = true;
        channel("Encre", 30).spot = true;
        channel("Contour", 68);
        imageio::WriteOptions options;
        const auto choose = [&](int expected, int index) {
            QTimer::singleShot(0, this, [=] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([dialog] { dialog->accept(); });
                auto* combo = dialog->findChild<QComboBox*>(QStringLiteral("ddsAlpha"));
                auto* note = dialog->findChild<QLabel*>(QStringLiteral("ddsAlphaNote"));
                QVERIFY(combo && note && combo->isEnabled());
                QCOMPARE(combo->currentIndex(), expected);
                QCOMPARE(combo->itemText(1), QStringLiteral("Contour"));
                QCOMPARE(combo->count(), index == 2 ? 3 : 2);
                combo->setCurrentIndex(index);
                dialog->findChild<QRadioButton*>(QStringLiteral("ddsBc5"))->click();
                QVERIFY(!combo->isEnabled() && note->text().contains(QStringLiteral("BC5")));
                dialog->findChild<QRadioButton*>(QStringLiteral("ddsBc3"))->click();
                QVERIFY(combo->isEnabled() && note->text().contains(QStringLiteral("BC3")));
                QCOMPARE(combo->currentIndex(), index);
                if (index == 2) {
                    QCOMPARE(combo->currentText(), QStringLiteral("Opacité"));
                    if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                        dialog->grab().save(shots + QStringLiteral("/options-dds.png"));
                }
            });
            QVERIFY(saveoptions::ask(nullptr, doc, QStringLiteral("dds"), 92, options));
            QCOMPARE(options.raster.ddsAlpha, index);
            QString error;
            const auto file = imageio::write(doc, QStringLiteral("dds"), options, error);
            QVERIFY2(!file.isEmpty(), qPrintable(error));
            img::RasterImage back;
            std::string why;
            QVERIFY(img::decodeDds(std::vector<uint8_t>(file.begin(), file.end()), back, why));
            QCOMPARE(back.data[3], index == 2 ? 204 : 96);
        };
        choose(1, 0);
        channel("Opacité", 204);
        choose(0, 2);
    }

    void jpeg2000Files()
    {
        const QString jp2 = QStringLiteral("jp2");
        const auto sources = imageio::readableSuffixes();
        for (const char* ext : {"jp2", "j2k", "j2c", "jpc"}) QVERIFY(sources.contains(QLatin1String(ext)));
        QVERIFY(imageio::writableSuffixes().contains(jp2) && saveformats::ids().contains(jp2));
        // JP2 gris et alpha de 3 × 2 pixels produit par FFmpeg, sans bloc cdef.
        const auto fixture = QByteArray::fromBase64(
            "AAAADGpQICANCocKAAAAFGZ0eXBqcDIgAAAAAGpwMiAAAAAtanAyaAAAABZpaGRyAAAAAgAAAAMAAggHAAAAAAAPY29scg"
            "EAAAAAABIAAACtanAyY/9P/1EALAAAAAAAAwAAAAIAAAAAAAAAAAAAAQAAAAEAAAAAAAAAAAAAAgcBAQcBAf9SAAwAAAAB"
            "AAYCAgAB/1wAFiBASEhQSEhQSEhQSEhQSEhQSEhQ/2QAEQABTGF2YzYzLjI0LjEwMP+QAAoAAAAAADoAAf+TwfCCA8fOBA"
            "IAAAAAAAAAAM+0BAPfgBABi8D4Qb8AOB8gEAkCdO8Jp9oEBSX/2Q==");
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("Gris sans extension"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(fixture), fixture.size());
        file.close();
        img::Document doc;
        QString error;
        QVERIFY2(imageio::read(path, {}, doc, error), qPrintable(error));
        QCOMPARE(doc.width(), 3);
        QCOMPARE(doc.height(), 2);
        QCOMPARE(doc.color.format.mode, img::ColorMode::Grayscale);
        QCOMPARE(doc.layer(0).pixelAt(1, 0).a, 128);
        QCOMPARE(doc.layer(0).pixelAt(0, 1).a, 85);
        QCOMPARE(saveoptions::kindFor(doc, QStringLiteral("JP2")), saveoptions::Kind::Jp2);
        const QString key = QStringLiteral("saveOptions/jp2Quality");
        QSettings().remove(key);
        const auto clean = qScopeGuard([&] { QSettings().remove(key); });
        imageio::WriteOptions options;
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([dialog] { dialog->accept(); });
            auto* quality = dialog->findChild<QSpinBox*>(QStringLiteral("jp2Quality"));
            auto* profile = dialog->findChild<QCheckBox*>(QStringLiteral("jp2Profile"));
            QVERIFY(quality && profile && profile->isChecked());
            QCOMPARE(quality->value(), 100);
            profile->setChecked(false);
            quality->setValue(87);
        });
        QVERIFY(saveoptions::ask(nullptr, doc, jp2, 77, options));
        QCOMPARE(options.jp2Quality, 87);
        QCOMPARE(options.jxlQuality, 100);
        QCOMPARE(QSettings().value(key).toInt(), 87);
        QVERIFY(!options.embed);
        const auto data = imageio::write(doc, jp2, options, error);
        QVERIFY2(!data.isEmpty(), qPrintable(error));
        img::FlatImage f;
        std::string why;
        QVERIFY(img::decodeJp2({reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())}, f, why));
        QVERIFY(f.alpha && f.icc.empty() && f.format.mode == img::ColorMode::Grayscale);
        const auto offset = fixture.indexOf("jp2c");
        QVERIFY(offset >= 0);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(fixture.mid(offset + 4)) > 0);
        file.close();
        QVERIFY2(imageio::read(path, "J2K", doc, error), qPrintable(error));
        QCOMPARE(doc.layer(0).pixelAt(1, 1).a, 170);
    }

    void saveJxl()
    {
        const QString jxl = QStringLiteral("jxl");
        QVERIFY(imageio::readableSuffixes().contains(jxl) && imageio::writableSuffixes().contains(jxl));
        QVERIFY(saveformats::ids().contains(jxl));
        const QString key = QStringLiteral("saveOptions/jxlQuality");
        QSettings().remove(key);
        const auto clean = qScopeGuard([&] { QSettings().remove(key); });
        img::Document doc(23, 17);
        doc.layer(doc.addLayer("Ciel")).pixels.fillRect(doc.bounds(), {83, 55, 11, 128});
        doc.color.setProfile(img::IccProfile::builtin("display-p3"));
        QCOMPARE(saveoptions::kindFor(doc, QStringLiteral("JXL")), saveoptions::Kind::Jxl);
        imageio::WriteOptions options;
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([dialog] { dialog->accept(); });
            auto* quality = dialog->findChild<QSpinBox*>(QStringLiteral("jxlQuality"));
            auto* profile = dialog->findChild<QCheckBox*>(QStringLiteral("jxlProfile"));
            QVERIFY(quality && profile && profile->isChecked());
            QCOMPARE(quality->value(), 100);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                dialog->grab().save(shots + QStringLiteral("/options-jxl.png"));
        });
        QVERIFY(saveoptions::ask(nullptr, doc, jxl, 83, options));
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([dialog] { dialog->reject(); });
            dialog->findChild<QSpinBox*>(QStringLiteral("jxlQuality"))->setValue(38);
            dialog->findChild<QCheckBox*>(QStringLiteral("jxlProfile"))->setChecked(false);
        });
        QVERIFY(!saveoptions::ask(nullptr, doc, jxl, 83, options));
        QCOMPARE(QSettings().value(key).toInt(), 100);
        QCOMPARE(options.jxlQuality, 100);
        QVERIFY(options.embed);
        QString error;
        const QByteArray bytes = imageio::write(doc, jxl, options, error);
        QVERIFY2(!bytes.isEmpty(), qPrintable(error));
        QTemporaryDir dir;
        QFile file(dir.filePath(QStringLiteral("Forêt.JXL")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        img::Document back;
        QVERIFY2(imageio::read(file.fileName(), {}, back, error), qPrintable(error));
        QCOMPARE(back.width(), doc.width());
        QCOMPARE(back.height(), doc.height());
        QCOMPARE(back.layer(0).pixelAt(20, 10), doc.layer(0).pixelAt(20, 10));
        QVERIFY(back.color.profile && back.color.profile->bytes() == doc.color.profile->bytes());
        QVERIFY(file.rename(dir.filePath(QStringLiteral("Sans extension"))));
        QVERIFY2(imageio::read(file.fileName(), {}, back, error), qPrintable(error));
        QVERIFY2(imageio::read(file.fileName(), "jxl", back, error), qPrintable(error));
        options.embed = false;
        options.jxlQuality = 86;
        const auto converted = imageio::write(doc, jxl, options, error);
        img::FlatImage flat;
        std::string why;
        QVERIFY(img::decodeJxl({reinterpret_cast<const uint8_t*>(converted.constData()), size_t(converted.size())}, flat, why));
        QVERIFY(flat.icc != doc.color.profile->bytes());
        QVERIFY(flat.alpha && flat.at(0)[3] == 128);
    }

    void saveAvif()
    {
        const QString avif = QStringLiteral("avif");
        QCOMPARE(imageio::writableSuffixes().contains(avif), img::canEncodeAvif());
        QCOMPARE(saveformats::ids().contains(avif), img::canEncodeAvif());
        if (!img::canEncodeAvif()) return;
        const QString key = QStringLiteral("saveOptions/avifQuality");
        QSettings().remove(key);
        img::Document doc(35, 29);
        doc.layer(doc.addLayer("Photo")).pixels.fillRect(doc.bounds(), {105, 40, 28, 128});
        doc.color.setProfile(img::IccProfile::builtin("display-p3"));
        QCOMPARE(saveoptions::kindFor(doc, QStringLiteral("AVIF")), saveoptions::Kind::Avif);
        imageio::WriteOptions options;
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([dialog] { dialog->accept(); });
            auto* quality = dialog->findChild<QSpinBox*>(QStringLiteral("avifQuality"));
            auto* profile = dialog->findChild<QCheckBox*>(QStringLiteral("avifProfile"));
            QVERIFY(quality && profile && profile->isChecked());
            QCOMPARE(quality->value(), 83);
            quality->setValue(91);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                dialog->grab().save(shots + QStringLiteral("/options-avif.png"));
        });
        QVERIFY(saveoptions::ask(nullptr, doc, avif, 83, options));
        QCOMPARE(options.quality, 91);
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([dialog] { dialog->reject(); });
            auto* quality = dialog->findChild<QSpinBox*>(QStringLiteral("avifQuality"));
            QCOMPARE(quality->value(), 91);
            quality->setValue(10);
            dialog->findChild<QCheckBox*>(QStringLiteral("avifProfile"))->setChecked(false);
        });
        QVERIFY(!saveoptions::ask(nullptr, doc, avif, 83, options));
        QCOMPARE(QSettings().value(key).toInt(), 91);
        QCOMPARE(options.quality, 91);
        QVERIFY(options.embed);
        QSettings().remove(key);
        QString error;
        const QByteArray bytes = imageio::write(doc, avif, options, error);
        QVERIFY2(!bytes.isEmpty(), qPrintable(error));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Forêt.AVIF"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        img::Document back;
        QVERIFY2(imageio::read(path, {}, back, error), qPrintable(error));
        QCOMPARE(back.width(), doc.width());
        QCOMPARE(back.height(), doc.height());
        QCOMPARE(back.layer(0).pixelAt(20, 10).a, 128);
        QVERIFY(back.color.profile && back.color.profile->bytes() == doc.color.profile->bytes());
        options.embed = false;
        const QByteArray untagged = imageio::write(doc, avif, options, error);
        QVERIFY(!untagged.isEmpty() && !untagged.contains("prof"));
        img::Document gray(1, 3);
        gray.color.format.mode = img::ColorMode::Grayscale;
        gray.layer(gray.addLayer("Gris")).pixels.fillRect(gray.bounds(), {83, 83, 83, 128});
        options.embed = true;
        const auto grayBytes = imageio::write(gray, avif, options, error);
        QVERIFY2(!grayBytes.isEmpty(), qPrintable(error));
        img::FlatImage flat;
        std::string why;
        QVERIFY(img::decodeHeif({reinterpret_cast<const uint8_t*>(grayBytes.constData()), size_t(grayBytes.size())}, flat, why));
        QVERIFY(flat.icc == img::IccProfile::builtin("srgb")->bytes());
        QCOMPARE(flat.at(0)[3], 128);
        QVERIFY(std::abs(flat.at(0)[0] - flat.at(0)[2]) <= 2);
    }

    // Balayages de Photoshop. Une passe DC peut réunir toutes les composantes, les passes AC
    // n'en contiennent qu'une. Compter les marqueurs SOS sans profil ni commentaire.
    void jpegProgressiveScans()
    {
        using namespace img;
        const auto jpg = QStringLiteral("jpg");
        for (const auto mode : {ColorMode::Grayscale, ColorMode::Rgb, ColorMode::Cmyk}) {
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
            if (mode == ColorMode::Cmyk) continue;
#endif
            FlatImage f;
            QVERIFY(f.allocate(73, 51, {mode, SampleType::U8}));
            const int n = f.format.colors();
            for (size_t i = 0; i < f.pixels(); ++i) {
                for (int c = 0; c < n; ++c) f.at(i)[c] = uint8_t(i * 19 + 27 * c);
                f.at(i)[n] = 255;
            }
            const auto doc = documentFromFlat(f, "a", "b");
            for (int q : {6, 7}) {
                imageio::WriteOptions o;
                o.quality = jpegQualityPercent(q);
                o.embed = false;
                QString error;
                const auto baseline = imageio::write(doc, jpg, o, error);
                const auto reference = QImage::fromData(baseline, "jpeg");
                QVERIFY2(!reference.isNull(), qPrintable(error));
                QCOMPARE(baseline.count("\xff\xda"), 1);
                o.jpegFormat = imageio::JpegFormat::Optimized;
                const auto optimized = imageio::write(doc, jpg, o, error);
                QCOMPARE(optimized.count("\xff\xda"), 1);
                QCOMPARE(QImage::fromData(optimized, "jpeg"), reference);
                o.jpegFormat = imageio::JpegFormat::Progressive;
                for (int scans = 3; scans <= 5; ++scans) {
                    o.jpegScans = scans;
                    const auto data = imageio::write(doc, jpg, o, error);
                    QVERIFY2(!data.isEmpty(), qPrintable(error));
                    const auto frame = data.indexOf("\xff\xc2");
                    QVERIFY(frame >= 0 && frame + 10 + n * 3 <= data.size());
                    QCOMPARE(data[frame + 9], char(n));
                    QCOMPARE(data[frame + 11], char(n > 1 && q == 6 ? 0x22 : 0x11));
                    QCOMPARE(data.count("\xff\xda"), scans == 3 ? 1 + 2 * n : scans == 4 ? 1 + 3 * n : 2 + 4 * n);
                    QCOMPARE(QImage::fromData(data, "jpeg"), reference);
                }
            }
        }
    }

    // La boîte « Enregistrer au format PDF » : la norme de l'imprimeur, ce qui l'empêche, et la réponse gardée par une action
    void pdfForPrint()
    {
        QSettings().remove(QStringLiteral("saveOptions"));
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("saveOptions")); });
        img::Document d(300, 150);
        d.resolution = 300;
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 300, 150}, {200, 40, 60, 255});
        img::AlphaChannel ink;
        ink.name = "Vernis";
        ink.spot = true;
        d.channels = {ink};
        imageio::WriteOptions o;
        bool opened = false;
        const auto ask = [&](std::function<void(QDialog*)> fill, bool accept = true) {
            opened = false;
            QTimer::singleShot(0, qApp, [&opened, fill, accept] {
                auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!box) return;
                opened = box->objectName() == QLatin1String("pdfOptions");
                fill(box);
                accept ? box->accept() : box->reject();
            });
            return saveoptions::ask(nullptr, d, QStringLiteral("pdf"), 90, o);
        };
        const auto combo = [](QDialog* box, const char* name) { return box->findChild<QComboBox*>(QLatin1String(name)); };
        const auto label = [](QDialog* box, const char* name) { return box->findChild<QLabel*>(QLatin1String(name))->text(); };
        // Au départ, un PDF ordinaire : aucune norme, rien à régler
        QVERIFY(ask([&](QDialog* box) {
            QCOMPARE(combo(box, "pdfStandard")->currentData().toString(), QStringLiteral("none"));
            QCOMPARE(label(box, "pdfCompatibility"), QStringLiteral("PDF 1.4"));
            QVERIFY(!combo(box, "pdfConversion")->isEnabled() && !box->findChild<QDoubleSpinBox*>(QStringLiteral("pdfBleed"))->isEnabled());
            QVERIFY(label(box, "pdfNotice").isEmpty());
        }));
        QVERIFY(opened && !o.pdfX);
        // PDF/X-4 vers l'espace de travail (version 4), 3 mm de fond perdu ; les tons directs sont annoncés perdus
        QVERIFY(ask([&](QDialog* box) {
            auto* ok = box->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            auto* destination = combo(box, "pdfDestination");
            destination->setCurrentIndex(destination->findData(QStringLiteral("working-cmyk")));
            combo(box, "pdfStandard")->setCurrentIndex(1);
            QVERIFY(!ok->isEnabled() && !label(box, "pdfNotice").isEmpty()); // PDF/X-1a : il faut un profil de version 2
            QVERIFY(!combo(box, "pdfConversion")->isEnabled());
            combo(box, "pdfStandard")->setCurrentIndex(3);
            QVERIFY(ok->isEnabled() && combo(box, "pdfConversion")->isEnabled() && label(box, "pdfNotice").contains(QStringLiteral("Vernis")));
            auto* bleed = box->findChild<QDoubleSpinBox*>(QStringLiteral("pdfBleed"));
            bleed->setValue(7); // la page a 12,7 mm de haut
            QVERIFY(!ok->isEnabled());
            bleed->setValue(3);
            QVERIFY(ok->isEnabled());
            QVERIFY(!label(box, "pdfSumTrim").isEmpty());
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                for (int k = 0; k < 4; ++k) {
                    box->findChild<QListWidget*>(QStringLiteral("pdfSections"))->setCurrentRow(k);
                    box->grab().save(shots + QStringLiteral("/pdfx-%1.png").arg(k));
                }
        }));
        QVERIFY(o.pdfX && o.pdfX->standard == img::PdfXStandard::X4 && o.pdfX->convert && o.pdfX->bleedMm == 3 && o.pdfX->output == "working-cmyk");
        const PdfSaveResult pdf = documentToPdfX(d, *o.pdfX, QStringLiteral("carte"));
        QVERIFY(pdf.error.isEmpty() && pdf.bytes.startsWith("%PDF-1.6") && pdf.bytes.contains("/TrimBox [8.50 8.50 63.50 27.50]") && pdf.bytes.contains("/Title (carte)"));
        QVERIFY(pdf.warnings.size() == 3 && pdf.warnings[1].contains(QStringLiteral("Vernis")));
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QFile f(shots + QStringLiteral("/pdfx4.pdf"));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(pdf.bytes) == pdf.bytes.size());
        }
        // L'étape d'une action garde la réponse ; un fichier qui n'est pas un profil du système est refusé
        const QString kept = saveoptions::answers(o, false);
        imageio::WriteOptions back;
        QVERIFY(saveoptions::setAnswers(back, kept) && back.pdfX && back.pdfX->standard == img::PdfXStandard::X4 && back.pdfX->bleedMm == 3 && back.pdfX->output == "working-cmyk");
        QCOMPARE(documentToPdfX(d, *back.pdfX, QStringLiteral("carte")).bytes.size(), pdf.bytes.size());
        QVERIFY(!pdfoptions::fromText(QStringLiteral("x4-2008|1|3|/etc/passwd")) && !pdfoptions::fromText(QStringLiteral("x4-2008|1|99|working-cmyk")));
        QVERIFY(!pdfoptions::fromText(QStringLiteral("x9|1|3|working-cmyk")) && !pdfoptions::fromText(QStringLiteral("x4-2008|1|nan|working-cmyk")));
        // La boîte suivante part de cette réponse ; Annuler ne change rien
        QVERIFY(!ask([&](QDialog* box) {
            QCOMPARE(combo(box, "pdfStandard")->currentData().toString(), QStringLiteral("x4-2008"));
            QCOMPARE(box->findChild<QDoubleSpinBox*>(QStringLiteral("pdfBleed"))->value(), 3.0);
        }, false));
        QVERIFY(o.pdfX);
        // Un mode que le PDF/X ne tient pas
        QVERIFY(img::convertMode(d, img::ColorMode::Lab, true, "Fond"));
        const PdfSaveResult lab = documentToPdfX(d, *o.pdfX, {});
        QVERIFY(lab.bytes.isEmpty() && !lab.error.isEmpty());
    }

    // Options JPEG, Options TIFF, Options Targa et Options DDS (PhotoCraft format_prompts) : Fichier › Enregistrer les
    // ouvre avant d'écrire le fichier du document ; écrire sans options (lots, scripts) ne demande rien
    void saveFormatOptions()
    {
        QSettings().remove(QStringLiteral("saveOptions"));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        // La boîte ouverte par la prochaine commande : fill la règle, puis OK (ou Annuler)
        QString seen;
        const auto answer = [&seen](std::function<void(QDialog*)> fill, bool ok = true) {
            QTimer::singleShot(0, [&seen, fill, ok] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                seen = d->objectName() == QLatin1String("saveOptions") ? d->windowTitle() : QStringLiteral("autre");
                if (fill) fill(d);
                if (ok) d->accept();
                else d->reject();
            });
        };
        const auto bytes = [](const QString& path) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) return std::vector<uint8_t>();
            const QByteArray b = f.readAll();
            return std::vector<uint8_t>(b.begin(), b.end());
        };
        const auto save = [&] {
            w.currentSession()->setUnsaved(true); // sans changement, Enregistrer est grisé
            w.command(QStringLiteral("file.save"))->trigger();
        };

        // JPEG : un fichier enregistré à 95 ; la boîte part de sa qualité, gardée telle quelle à l'écriture
        const QString jpg = dir.filePath(QStringLiteral("photo.jpg"));
        {
            QImage noise(96, 64, QImage::Format_RGB32);
            for (int y = 0; y < noise.height(); ++y)
                for (int x = 0; x < noise.width(); ++x) noise.setPixel(x, y, qRgb((x * 37 + y * 11) % 256, (x * y) % 256, (x * 5 + y * 91) % 256));
            QImageWriter writer(jpg, "jpeg");
            writer.setQuality(95);
            QVERIFY(writer.write(noise));
        }
        QVERIFY(w.openFile(jpg));
        Session* s = w.currentSession();
        QCOMPARE(saveoptions::kindFor(s->doc(), QStringLiteral("JPG")), saveoptions::Kind::Jpeg);
        QCOMPARE(s->doc().sourceJpegQuality, 95);
        // Le fichier a été déplacé depuis l'ouverture. Les tables du JPEG ne sont pas relues à l'enregistrement.
        const QString moved = dir.filePath(QStringLiteral("source.bin"));
        QVERIFY(QFile::rename(jpg, moved));
        img::Document reread;
        QString error;
        QVERIFY(imageio::read(moved, "jpeg", reread, error));
        QCOMPARE(reread.sourceJpegQuality, 95);
        CanvasWidget* canvas = w.currentCanvas();
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        int startQuality = -1, startPreset = -1;
        QString sizeText;
        answer([&](QDialog* d) {
            startQuality = d->findChild<QSpinBox*>(QStringLiteral("jpegQuality"))->value();
            startPreset = d->findChild<QComboBox*>(QStringLiteral("jpegPreset"))->currentIndex();
            QTRY_VERIFY(d->findChild<QLabel*>(QStringLiteral("jpegSize"))->text().endsWith(QLatin1String("Ko")));
            sizeText = d->findChild<QLabel*>(QStringLiteral("jpegSize"))->text();
            QVERIFY(d->findChild<QRadioButton*>(QStringLiteral("jpegBaseline"))->isChecked());
            QVERIFY(!d->findChild<QComboBox*>(QStringLiteral("jpegMatte"))->isEnabled() && !d->findChild<QComboBox*>(QStringLiteral("jpegScans"))->isEnabled());
        });
        save();
        QCOMPARE(seen, QStringLiteral("Options JPEG"));
        QVERIFY(startQuality == 11 && startPreset == 3 && !sizeText.isEmpty()); // 95 sur l'échelle de 0 à 12 : 11, Maximum
        QCOMPARE(img::jpegFileQuality(bytes(jpg)), 95);
        QVERIFY(!s->isModified());
        QVERIFY(!QSettings().contains(QStringLiteral("saveOptions/jpegQuality"))); // la qualité du fichier n'est pas une réponse
        // Un préréglage choisi règle la qualité ; Progressif écrit des balayages progressifs (SOF2)
        int afterPreset = -1;
        answer([&](QDialog* d) {
            auto* preset = d->findChild<QComboBox*>(QStringLiteral("jpegPreset"));
            preset->setCurrentIndex(1);
            emit preset->activated(1);
            afterPreset = d->findChild<QSlider*>(QStringLiteral("jpegQualitySlider"))->value();
            d->findChild<QSpinBox*>(QStringLiteral("jpegQuality"))->setValue(3);
            d->findChild<QRadioButton*>(QStringLiteral("jpegProgressive"))->setChecked(true);
            auto* scans = d->findChild<QComboBox*>(QStringLiteral("jpegScans"));
            QVERIFY(scans->isEnabled());
            QCOMPARE(scans->currentText(), QStringLiteral("3"));
            scans->setCurrentIndex(2);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                d->grab().save(shots + QStringLiteral("/options-jpeg-progressif.png"));
        });
        save();
        QCOMPARE(afterPreset, 5);
        std::vector<uint8_t> file = bytes(jpg);
        QCOMPARE(img::jpegFileQuality(file), img::jpegQualityPercent(3));
        const auto marker = [](const std::vector<uint8_t>& f, uint8_t m) {
            for (size_t i = 0; i + 1 < f.size(); ++i)
                if (f[i] == 0xFF && f[i + 1] == m) return true;
            return false;
        };
        QVERIFY(marker(file, 0xC2) && !marker(file, 0xC0));
        QCOMPARE(QSettings().value(QStringLiteral("saveOptions/jpegQuality")).toInt(), 3);
        QCOMPARE(QSettings().value(QStringLiteral("saveOptions/jpegFormat")).toString(), QStringLiteral("progressive"));
        QCOMPARE(QSettings().value(QStringLiteral("saveOptions/jpegScans")).toInt(), 5);
        // Le JPEG sur disque est maintenant au cran 3. La boîte garde la qualité d'ouverture et le dernier format.
        int again = -1;
        bool progressive = false;
        answer(
            [&](QDialog* d) {
                again = d->findChild<QSpinBox*>(QStringLiteral("jpegQuality"))->value();
                progressive = d->findChild<QRadioButton*>(QStringLiteral("jpegProgressive"))->isChecked();
                auto* scans = d->findChild<QComboBox*>(QStringLiteral("jpegScans"));
                QVERIFY(scans->isEnabled());
                QCOMPARE(scans->currentText(), QStringLiteral("5"));
                scans->setCurrentIndex(1);
            },
            false);
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        save();
        QVERIFY(again == 11 && progressive && s->isModified());
        QCOMPARE(QSettings().value(QStringLiteral("saveOptions/jpegScans")).toInt(), 5);
        QCOMPARE(saveoptions::jpegStart(img::Document{}, 92).quality, 3); // un document neuf reprend la dernière réponse
        QCOMPARE(bytes(jpg), file);
        QCOMPARE(w.statusBar()->currentMessage(), QStringLiteral("Enregistrement annulé."));
        // Ligne de base optimisée : les mêmes pixels, des tables de Huffman ajustées, un fichier plus petit
        answer([](QDialog* d) {
            d->findChild<QSpinBox*>(QStringLiteral("jpegQuality"))->setValue(8);
            d->findChild<QRadioButton*>(QStringLiteral("jpegBaseline"))->setChecked(true);
        });
        save();
        const size_t baseline = bytes(jpg).size();
        answer([](QDialog* d) {
            d->findChild<QSpinBox*>(QStringLiteral("jpegQuality"))->setValue(8);
            d->findChild<QRadioButton*>(QStringLiteral("jpegOptimized"))->setChecked(true);
        });
        save();
        file = bytes(jpg);
        QVERIFY(file.size() < baseline && marker(file, 0xC0) && img::jpegFileQuality(file) == img::jpegQualityPercent(8));
        // Écrire sans options (traitement par lots, scripts) ne demande rien
        seen.clear();
        QVERIFY(w.writeFile(canvas, dir.filePath(QStringLiteral("lot.jpg")), true));
        QVERIFY(seen.isEmpty());
        QCOMPARE(img::jpegFileQuality(bytes(dir.filePath(QStringLiteral("lot.jpg")))), 95);
        // Enregistrer une copie au format natif, puis la rouvrir, garde aussi la valeur exacte.
        const QString native = dir.filePath(QStringLiteral("photo.imagine"));
        QVERIFY(w.writeFile(canvas, native, true));
        QVERIFY(Session::readNative(native, reread, error));
        QCOMPARE(saveoptions::jpegStart(reread, 80).ownPercent, 95);
        QVERIFY(imageio::read(jpg, {}, reread, error));
        QCOMPARE(reread.sourceJpegQuality, img::jpegQualityPercent(8));

        // TIFF : sans arrière-plan, Enregistrer la transparence est cochée ; LZW, pyramide, transparence posée sur du blanc
        CanvasWidget* layered = w.newDocument(200, 100, false);
        Session* t = layered->session();
        const QString tif = dir.filePath(QStringLiteral("image.tif"));
        t->markSaved(tif);
        bool transparencyOffered = false, jpegGreyed = false;
        answer([&](QDialog* d) {
            auto* transparency = d->findChild<QCheckBox*>(QStringLiteral("tiffTransparency"));
            transparencyOffered = transparency->isEnabled() && transparency->isChecked();
            jpegGreyed = !d->findChild<QRadioButton*>(QStringLiteral("tiffJpeg"))->isEnabled() && d->findChild<QRadioButton*>(QStringLiteral("tiffNone"))->isChecked();
            d->findChild<QRadioButton*>(QStringLiteral("tiffLzw"))->setChecked(true);
            d->findChild<QCheckBox*>(QStringLiteral("tiffPyramid"))->setChecked(true);
            transparency->setChecked(false);
        });
        save();
        QCOMPARE(seen, QStringLiteral("Options TIFF"));
        QVERIFY(transparencyOffered && jpegGreyed);
        file = bytes(tif);
        img::FlatImage flat;
        std::string why;
        QVERIFY(img::decodeTiff(file, flat, why));
        QVERIFY(flat.width == 200 && !flat.alpha && flat.at(0)[0] == 255 && flat.warnings.empty()); // posé sur du blanc
        QVERIFY(file.size() >= 8 && file[0] == 'M' && file[1] == 'M'); // les calques sont en ordre Macintosh
        const uint8_t subfile[] = {0, 0xfe, 0, 4, 0, 0, 0, 1, 0, 0, 0, 1}; // NewSubfileType, LONG, 1 : un niveau réduit
        QVERIFY(std::search(file.begin(), file.end(), std::begin(subfile), std::end(subfile)) != file.end());
        // La réponse sert de départ à la boîte suivante de la session
        bool remembered = false;
        answer([&](QDialog* d) {
            remembered = d->findChild<QRadioButton*>(QStringLiteral("tiffLzw"))->isChecked() && d->findChild<QCheckBox*>(QStringLiteral("tiffPyramid"))->isChecked();
        }, false);
        t->markSaved(tif);
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        save();
        QVERIFY(remembered);

        // Les deux ordres sont disponibles avec ou sans calques. L'ordre des couches est indépendant.
        imageio::WriteOptions settings;
        answer([](QDialog* d) {
            auto* intel = d->findChild<QRadioButton*>("tiffIbmPc");
            auto* mac = d->findChild<QRadioButton*>("tiffMacintosh");
            QVERIFY(intel->isEnabled() && mac->isChecked());
            d->findChild<QRadioButton*>("tiffDiscardLayers")->click();
            QVERIFY(intel->isEnabled() && mac->isEnabled());
            mac->click();
            d->findChild<QRadioButton*>("tiffPerChannel")->click();
        });
        QVERIFY(saveoptions::ask(&w, t->doc(), "tif", 92, settings));
        QVERIFY(!settings.tiffLayers && settings.tiffLayout.planar && settings.tiffLayout.byteOrder == img::TiffByteOrder::Macintosh);
        const auto planar = imageio::write(t->doc(), "tif", settings, error);
        QVERIFY(planar.startsWith("MM"));
        QVERIFY(img::decodeTiff({planar.begin(), planar.end()}, flat, why));

        // Le choix du JPEG ne doit supprimer ni transparence ni couche à l'insu de l'utilisateur.
        answer([](QDialog* d) {
            auto* jpeg = d->findChild<QRadioButton*>("tiffJpeg");
            auto* quality = d->findChild<QSpinBox*>("tiffJpegQuality");
            auto* alpha = d->findChild<QCheckBox*>("tiffTransparency");
            QVERIFY(!jpeg->isEnabled() && quality && !quality->isEnabled());
            alpha->setChecked(false);
            QVERIFY(!jpeg->isEnabled());
            d->findChild<QRadioButton*>("tiffInterleaved")->click();
            QVERIFY(jpeg->isEnabled());
            jpeg->click();
            QVERIFY(quality->isEnabled() && quality->minimum() == 0 && quality->maximum() == 12);
            quality->setValue(11);
            alpha->setChecked(true);
            QVERIFY(!jpeg->isEnabled() && !quality->isEnabled() && d->findChild<QRadioButton*>("tiffNone")->isChecked());
            alpha->setChecked(false);
            jpeg->click();
            d->findChild<QRadioButton*>("tiffPerChannel")->click();
            QVERIFY(!jpeg->isChecked() && !jpeg->isEnabled());
            d->findChild<QRadioButton*>("tiffInterleaved")->click();
            jpeg->click();
            d->findChild<QRadioButton*>("tiffLayersZip")->click();
            auto* intel = d->findChild<QRadioButton*>("tiffIbmPc");
            QVERIFY(intel->isEnabled());
            intel->click();
        });
        QVERIFY(saveoptions::ask(&w, t->doc(), "tif", 92, settings));
        QVERIFY(settings.tiff == img::TiffCompression::Jpeg && settings.tiffLayers && settings.tiffLayerZip);
        QCOMPARE(settings.tiffLayout.jpegQuality, 11);
        const auto compressed = imageio::write(t->doc(), "tif", settings, error);
        QVERIFY2(compressed.startsWith("II"), qPrintable(error));
        QVERIFY(compressed.contains("MIB8ryaL"));
        QVERIFY(compressed.contains(QByteArray::fromHex("ffd8ff")));
        QVERIFY(img::decodeTiff({compressed.begin(), compressed.end()}, flat, why) && !flat.alpha);
        img::Document opaque(40, 30);
        opaque.addLayer("Fond");
        opaque.layer(0).background = true;
        answer([](QDialog* d) {
            QVERIFY(d->findChild<QRadioButton*>("tiffJpeg")->isChecked());
            auto* q = d->findChild<QSpinBox*>("tiffJpegQuality");
            QCOMPARE(q->value(), 11);
            QVERIFY(d->findChild<QRadioButton*>("tiffIbmPc")->isChecked());
            q->setValue(1);
        }, false);
        QVERIFY(!saveoptions::ask(&w, opaque, "tif", 92, settings));
        QCOMPARE(settings.tiffLayout.jpegQuality, 11);
        opaque.color.format.sample = img::SampleType::U16;
        answer([](QDialog* d) {
            QVERIFY(!d->findChild<QRadioButton*>("tiffJpeg")->isEnabled());
            QCOMPARE(d->findChild<QSpinBox*>("tiffJpegQuality")->value(), 11);
        }, false);
        QVERIFY(!saveoptions::ask(&w, opaque, "tif", 92, settings));

        img::Document transparent(40, 30);
        transparent.addLayer("Dessin");
        answer([](QDialog* d) {
            auto* matte = d->findChild<QComboBox*>("jpegMatte");
            QVERIFY(matte && matte->isEnabled() && matte->currentData().value<QColor>() == Qt::white);
            matte->setCurrentIndex(1);
        });
        QVERIFY(saveoptions::ask(&w, transparent, "jpg", 92, settings, QColor(22, 65, 138), Qt::white));
        const auto jpgMatte = QImage::fromData(imageio::write(transparent, "jpg", settings, error));
        QVERIFY(!jpgMatte.isNull());
        const auto color = jpgMatte.pixelColor(10, 10);
        QVERIFY(std::abs(color.red() - 22) <= 3 && std::abs(color.green() - 65) <= 3 && std::abs(color.blue() - 138) <= 3);

        // Un arrière-plan masqué ne doit pas interdire le cache ni la transparence.
        transparent.layer(0).background = true;
        transparent.layer(0).visible = false;
        answer([](QDialog* d) { QVERIFY(d->findChild<QComboBox*>("jpegMatte")->isEnabled()); });
        QVERIFY(saveoptions::ask(&w, transparent, "jpg", 92, settings));
        answer([](QDialog* d) { QVERIFY(d->findChild<QCheckBox*>("tiffTransparency")->isEnabled()); });
        QVERIFY(saveoptions::ask(&w, transparent, "tif", 92, settings));
        QVERIFY(settings.tiffTransparency.value_or(false));

        // Targa : 24 bits d'abord sans couche alpha ; 32 bits donnent un Targa RVBA ; en gris, aucune boîte
        const QString tga = dir.filePath(QStringLiteral("texture.tga"));
        t->markSaved(tga);
        bool start24 = false;
        answer([&](QDialog* d) {
            start24 = d->findChild<QRadioButton*>(QStringLiteral("tgaBits24"))->isChecked();
            QVERIFY(d->findChild<QRadioButton*>(QStringLiteral("tgaBits16"))->isEnabled());
            d->findChild<QRadioButton*>(QStringLiteral("tgaBits32"))->setChecked(true);
        });
        save();
        QCOMPARE(seen, QStringLiteral("Options Targa"));
        QVERIFY(start24);
        img::RasterImage raster;
        QVERIFY(img::decodeTga(bytes(tga), raster, why) && raster.layout == img::RasterImage::Layout::Rgba);
        answer([](QDialog* d) { d->findChild<QRadioButton*>(QStringLiteral("tgaBits24"))->setChecked(true); });
        save();
        QVERIFY(img::decodeTga(bytes(tga), raster, why) && raster.layout == img::RasterImage::Layout::Rgb);
        answer([](QDialog* d) {
            d->findChild<QRadioButton*>("tgaBits16")->click();
            d->findChild<QCheckBox*>("tgaRle")->click();
        });
        save();
        file = bytes(tga);
        QVERIFY(file.size() == 44 + 2 * 200 * 100 && file[2] == 2 && file[16] == 16);
        QVERIFY(img::decodeTga(file, raster, why) && raster.layout == img::RasterImage::Layout::Rgb);
        img::Document gray(4, 4);
        gray.color.format.mode = img::ColorMode::Grayscale;
        QCOMPARE(saveoptions::kindFor(gray, QStringLiteral("tga")), saveoptions::Kind::None);

        // DDS : BC3 et mipmaps
        const QString dds = dir.filePath(QStringLiteral("texture.dds"));
        t->markSaved(dds);
        answer([](QDialog* d) {
            d->findChild<QRadioButton*>(QStringLiteral("ddsBc3"))->setChecked(true);
            d->findChild<QCheckBox*>(QStringLiteral("ddsMipmaps"))->setChecked(true);
        });
        save();
        QCOMPARE(seen, QStringLiteral("Options DDS"));
        file = bytes(dds);
        QVERIFY(file.size() > 128 && std::memcmp(file.data() + 84, "DXT5", 4) == 0 && file[28] == 8); // 200 × 100 jusqu'à 1 × 1
        for (const int bc : {4, 5}) {
            answer([bc](QDialog* d) { d->findChild<QRadioButton*>(QStringLiteral("ddsBc%1").arg(bc))->click(); });
            save();
            file = bytes(dds);
            QVERIFY(file.size() > 148 && !std::memcmp(file.data() + 84, "DX10", 4));
            QCOMPARE(file[128], bc == 4 ? 80 : 83);
        }
        // Un PNG n'a pas de boîte
        t->markSaved(dir.filePath(QStringLiteral("image.png")));
        seen.clear();
        answer({}, false);
        save();
        QVERIFY(seen.isEmpty() || seen == QStringLiteral("autre"));
        QTest::qWait(10); // la minuterie de answer, restée sans boîte

        // Calques vers fichiers : la qualité JPEG de 0 à 12 et la compression TIFF
        canvas = w.newDocument(64, 64, true);
        Session* l = canvas->session();
        l->addLayer();
        const QString out = dir.filePath(QStringLiteral("calques"));
        QVERIFY(QDir().mkpath(out));
        QVERIFY(QDir().mkpath(out + QStringLiteral("/bas")) && QDir().mkpath(out + QStringLiteral("/haut")));
        QVERIFY(w.exportLayers(l, out + QStringLiteral("/bas"), QStringLiteral("c"), QStringLiteral("jpg"), false, false, true, 0) > 0);
        QVERIFY(w.exportLayers(l, out + QStringLiteral("/haut"), QStringLiteral("c"), QStringLiteral("jpg"), false, false, true, 12) > 0);
        for (const QFileInfo& f : QDir(out + QStringLiteral("/bas")).entryInfoList(QDir::Files)) QCOMPARE(img::jpegFileQuality(bytes(f.filePath())), 1);
        for (const QFileInfo& f : QDir(out + QStringLiteral("/haut")).entryInfoList(QDir::Files)) QCOMPARE(img::jpegFileQuality(bytes(f.filePath())), 100);
        // Sans qualité, celle du codeur (90) ; un TIFF prend la compression choisie
        QVERIFY(w.exportLayers(l, out, QStringLiteral("d"), QStringLiteral("jpg"), false, false) > 0);
        const QFileInfoList plain = QDir(out).entryInfoList({QStringLiteral("d*.jpg")}, QDir::Files);
        QVERIFY(!plain.isEmpty());
        for (const QFileInfo& f : plain) QCOMPARE(img::jpegFileQuality(bytes(f.filePath())), 90);
        QVERIFY(w.exportLayers(l, out, QStringLiteral("e"), QStringLiteral("tif"), false, false, true, -1, img::TiffCompression::Lzw) > 0);
        for (const QFileInfo& f : QDir(out).entryInfoList({QStringLiteral("e*.tif")}, QDir::Files)) {
            const std::vector<uint8_t> t = bytes(f.filePath());
            const uint8_t lzw[] = {0x03, 0x01, 3, 0, 1, 0, 0, 0, 5, 0}; // Compression, SHORT, 1 : LZW
            QVERIFY(std::search(t.begin(), t.end(), std::begin(lzw), std::end(lzw)) != t.end());
        }
    }

    void gradientDropEffects()
    {
        const auto preset = img::builtinGradients()[0].items[0];
        const auto styled = [](img::Effect e) { return std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {e}}); };
        img::Document doc(80, 80);
        doc.addLayer("Couleur unie");
        img::FillContent solid;
        solid.kind = img::FillContent::Kind::Solid;
        solid.color = {0, 1, 0};
        doc.layer(0).fill = std::make_shared<const img::FillContent>(solid);
        doc.addLayer("Pixels");
        doc.layer(1).pixels.fillRect({20, 20, 40, 40}, {255, 0, 0, 255});
        doc.layer(1).fillOpacity = 0;
        const auto checkDrop = [&](QPoint p, int expected) {
            Session s(doc, QStringLiteral("Image"));
            const int count = doc.layerCount();
            QCOMPARE(s.dropGradient(preset, p, {0, 0, 0}, {1, 1, 1}), expected);
            QCOMPARE(s.doc().layerCount(), count + (expected > 0));
            const auto& result = s.doc().layer(expected);
            QVERIFY(result.fill && result.fill->kind == img::FillContent::Kind::Gradient);
            QCOMPARE(result.clipped, expected > 0);
            s.undo();
            QCOMPARE(s.doc().layerCount(), count);
            QVERIFY(s.doc().layer(0).fill && s.doc().layer(0).fill->kind == img::FillContent::Kind::Solid);
            QCOMPARE(s.doc().layer(1).style, doc.layer(1).style);
        };
        // Le fond transparent laisse atteindre le remplissage du dessous.
        checkDrop({40, 40}, 0);
        img::Effect st = img::defaultEffect(img::FxKind::Stroke);
        st.position = img::StrokePosition::Outside;
        st.size = 5;
        doc.layer(1).style = styled(st);
        checkDrop({40, 40}, 0);
        checkDrop({18, 40}, 2); // seul le contour peint à cet endroit
        checkDrop({10, 40}, 0);
        doc.layer(1).style = styled(img::defaultEffect(img::FxKind::ColorOverlay));
        checkDrop({40, 40}, 2);
        doc.layer(1).mask.emplace(0);
        checkDrop({40, 40}, 0);
        doc.layer(1).mask.reset();
        doc.layer(1).style.reset();
        // Une base transparente ne laisse pas le calque écrêté intercepter le dépôt.
        doc.addLayer("Écrêté");
        doc.layer(2).clipped = true;
        doc.layer(2).pixels.fillRect(doc.bounds(), {0, 0, 255, 255});
        checkDrop({40, 40}, 0);
        doc.layer(1).style = styled(st);
        checkDrop({18, 40}, 3);
    }

    // Clic droit du Dégradé : ses paramètres prédéfinis, aussi en 16 bits, CMJN et Niveaux de gris ; rien en Lab ni en 32
    // bits, ni sur un calque masqué d'un plan de travail (PhotoCraft #12013, #17508, #32952)
    void gradientRightClickPicker()
    {
        for (const auto& [mode, depth, picks] : {std::tuple{"", 8, true}, {"", 16, true}, {"", 32, false}, {"cmyk", 8, true}, {"grayscale", 16, true}, {"lab", 8, false}}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            CanvasWidget* canvas = w.newDocument(100, 80, true);
            Session* s = canvas->session();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            s->doc().color.format.mode = *mode ? QLatin1String(mode) == QLatin1String("cmyk") ? img::ColorMode::Cmyk
                                                 : QLatin1String(mode) == QLatin1String("lab") ? img::ColorMode::Lab
                                                                                               : img::ColorMode::Grayscale
                                               : img::ColorMode::Rgb;
            s->doc().color.format.sample = depth == 8 ? img::SampleType::U8 : depth == 16 ? img::SampleType::U16 : img::SampleType::F32;
            w.setTool(Tool::Gradient);
            const auto click = [&](QPointF at) {
                w.contextChoice_ = QStringLiteral("\x01"); // un menu qui s'ouvrirait se ferme sans choix
                w.lastContextLabels_.clear();
                emit canvas->contextMenuRequested(at, canvas->mapToGlobal(canvas->fromDoc({30, 30}).toPoint()));
                auto* popup = QApplication::activePopupWidget();
                const bool picker = popup && popup->findChild<GradientPicker*>();
                if (popup) popup->close();
                return picker;
            };
            QVERIFY2(click({30, 30}) == picks, qPrintable(QStringLiteral("%1 %2").arg(QLatin1String(mode)).arg(depth)));
            QVERIFY(w.lastContextLabels_.isEmpty()); // aucun autre menu dans l'image
            if (!picks) {
                click({-5, 40});
                QVERIFY(!w.lastContextLabels_.isEmpty()); // autour, celui de la table de montage
            }
            w.setTool(Tool::Move);
        }
    }

    // La Galerie de filtres ne prend que le RVB et le gris en 8 bits, sauf sur un masque ; grisée avant de proposer de
    // pixelliser un texte, comme Dernier filtre quand il la reprend ; ses effets seuls restent (PhotoCraft #30204)
    void galleryRefusedByMode()
    {
        const auto initial = Preferences::load();
        const auto restore = qScopeGuard([&] {
            restorePreferences(initial);
            QSettings().remove(QStringLiteral("filter/gallery"));
            QSettings().remove(QStringLiteral("filter/galleryPreset/chrome"));
        });
        QSettings().remove(QStringLiteral("filter/gallery"));
        QSettings().remove(QStringLiteral("filter/galleryPreset/chrome"));
        auto prefs = initial;
        prefs.galleryMenus = true;
        prefs.save();
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QAction* gallery = w.command(QStringLiteral("filter.filterGallery"));
        QAction* last = w.command(QStringLiteral("filter.lastFilter"));
        auto* chrome = w.findChild<QAction*>(QStringLiteral("filter.gallery.chrome"));
        QVERIFY(gallery && last && chrome);
        QVERIFY(!gallery->isEnabled() && !chrome->isEnabled()); // aucun document
        const auto accept = [&](QAction* a) {
            bool shown = false;
            QTimer::singleShot(0, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                shown = d && d->objectName() == QLatin1String("filterGallery");
                if (d) d->accept();
            });
            a->trigger();
            return shown;
        };
        // Les questions des conversions de mode ; jamais celle d'une galerie refusée, qui n'en pose pas
        QTimer yes;
        connect(&yes, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                for (QAbstractButton* b : box->buttons())
                    if (box->buttonRole(b) == QMessageBox::AcceptRole || box->buttonRole(b) == QMessageBox::YesRole || box->standardButton(b) == QMessageBox::Ok) return b->click();
        });
        yes.start(20);
        for (const char* mode : {"rgb", "grayscale"}) {
            Session* s = w.newDocument(60, 40, false)->session();
            if (QLatin1String(mode) == QLatin1String("grayscale")) w.command(QStringLiteral("image.mode.grayscale"))->trigger();
            QVERIFY(gallery->isEnabled());
            QVERIFY(accept(gallery));
            QVERIFY(last->isEnabled());
            w.command(QStringLiteral("image.mode.bits16"))->trigger();
            QCOMPARE(s->doc().color.format.sample, img::SampleType::U16);
            QVERIFY(!gallery->isEnabled());
            QVERIFY(!last->isEnabled()); // il reprendrait la galerie
            QVERIFY(chrome->isEnabled());
            QVERIFY(accept(chrome));
            QVERIFY(!gallery->isEnabled());
            QVERIFY(last->isEnabled()); // un effet seul
            // Une action aussi joue un effet seul, mais pas une pile
            auto* panel = w.findChild<ActionsPanel*>();
            QVERIFY(panel);
            panel->askContinue = [](const QString&) { return false; };
            const auto effect = img::gallery::makeEffect(0);
            const auto step = [](const std::vector<img::gallery::Effect>& stack) {
                img::ActionStep one{"filter.filterGallery"};
                one.values = {"-", "l:0#" + img::gallery::encode(stack)};
                one.hasDialog = true;
                return one;
            };
            const int before = s->history().index();
            QVERIFY(panel->playSteps({step({effect})}));
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(!gallery->isEnabled() && last->isEnabled());
            QVERIFY(!panel->playSteps({step({effect, effect})}));
            QCOMPARE(s->history().index(), before + 1);
            // Un masque est du gris : la galerie y reste
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            QVERIFY(s->editingMask());
            QVERIFY(gallery->isEnabled());
            s->setEditingMask(false);
            QVERIFY(!gallery->isEnabled());
        }
        // Un texte en 16 bits : aucune question
        Session* s = w.newDocument(60, 40, true)->session();
        img::TextContent text;
        text.text = "A";
        s->newTextLayer(text);
        QVERIFY(gallery->isEnabled());
        s->doc().color.format.sample = img::SampleType::U16;
        emit s->layersChanged();
        QVERIFY(!gallery->isEnabled());
        for (const auto mode : {img::ColorMode::Cmyk, img::ColorMode::Lab, img::ColorMode::Multichannel}) {
            Session* other = w.newDocument(60, 40, true)->session();
            QVERIFY(gallery->isEnabled());
            other->doc().color.format.mode = mode;
            emit other->layersChanged();
            QVERIFY(!gallery->isEnabled());
        }
    }

    // Dégradé sur un masque de fusion : niveaux de gris de la méthode (PhotoCraft #17547, #17548) ; dégradé du panneau
    // Dégradés déposé sur l'image (PhotoCraft 1a67d02b95)
    void gradientDropAndMaskLevels()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 100);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };

        // Masque de fusion d'un document RVB 8 bits : noir vers blanc Lisse, 77 au milieu (99 sur des pixels), dans les deux modes
        s->addLayer();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QVERIFY(s->editingMask());
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        w.tools().gradient.dither = false;
        w.tools().gradient.method = img::GradientMethod::Smooth;
        w.setTool(Tool::Gradient);
        const auto level = [&](int x) { return static_cast<int>(s->doc().activeLayer()->mask->value(x, 150)); };
        for (const bool classic : {true, false}) {
            w.tools().gradient.classic = classic;
            drag(at(100, 150), at(300, 150));
            // L'étape porte le nom du mode de l'outil (PhotoCraft #32949, #12014)
            QCOMPARE(label(), classic ? QStringLiteral("Dessiner un dégradé classique sur le masque") : QStringLiteral("Dessiner un dégradé sur le masque"));
            QVERIFY2(std::abs(level(200) - 77) <= 4, qPrintable(QString::number(level(200))));
            QVERIFY(level(50) == 0 && level(350) == 255);
        }
        // Gris unis, Méthode Classique : le gris de travail en Dégradé classique (128 → 105, rouge → 107), la luminance
        // Rec. 601 en mode Dégradé (128, rouge → 76)
        w.tools().gradient.method = img::GradientMethod::Classic;
        const auto flat = [&](QColor c, bool classic) {
            w.tools().gradient.classic = classic;
            w.tools().foreground = w.tools().background = c;
            drag(at(100, 150), at(300, 150));
            return level(200);
        };
        QVERIFY(std::abs(flat(QColor(128, 128, 128), true) - 105) <= 1);
        QVERIFY(std::abs(flat(QColor(255, 0, 0), true) - 107) <= 1);
        QVERIFY(std::abs(flat(QColor(128, 128, 128), false) - 128) <= 1);
        QVERIFY(std::abs(flat(QColor(255, 0, 0), false) - 76) <= 1);
        // Sur les pixels, la rampe reste celle du RVB
        s->setEditingMask(false);
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        w.tools().gradient.classic = true;
        w.tools().gradient.method = img::GradientMethod::Smooth;
        drag(at(100, 150), at(300, 150));
        QVERIFY(std::abs(static_cast<int>(s->doc().activeLayer()->pixelAt(200, 150).r) - 99) <= 4);
        QCOMPARE(label(), QStringLiteral("Dessiner un dégradé classique"));
        // En mode Masque, dans les deux modes de l'outil (PhotoCraft #12014, #32949)
        for (const bool classic : {true, false}) {
            w.tools().gradient.classic = classic;
            s->toggleQuickMask();
            drag(at(100, 150), at(300, 150));
            QCOMPARE(label(), QStringLiteral("Dessiner un dégradé classique"));
            s->undo();
            s->toggleQuickMask();
        }
        w.setTool(Tool::Move);
        while (s->doc().layerCount() > 1) s->undo();

        // Dépôt : le glisser du panneau porte le dégradé lui-même
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel && panel->dragEnabled());
        const img::GradientGroup& basics = panel->groups().front();
        const QModelIndex group = panel->model()->index(0, 0);
        const QModelIndex second = panel->model()->index(static_cast<int>(basics.subgroups.size()) + 1, 0, group);
        std::unique_ptr<QMimeData> mime(panel->model()->mimeData({second}));
        QVERIFY(mime && mime->hasFormat(QLatin1String(GradientPicker::kMime)));
        const std::optional<img::GradientPreset> carried = GradientPicker::presetFromMime(mime.get());
        QVERIFY(carried && carried->name == basics.items[1].name && carried->colors.size() == basics.items[1].colors.size());
        const auto drop = [&](double x, double y) {
            const QPoint p = at(x, y);
            QDragEnterEvent enter(p, Qt::CopyAction, mime.get(), Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &enter);
            QDragMoveEvent move(p, Qt::CopyAction, mime.get(), Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
            const bool accepted = move.isAccepted();
            QDropEvent ev(QPointF(p), Qt::CopyAction, mime.get(), Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &ev);
            return accepted;
        };
        // Les autres dépôts (fichiers) passent de l'image à la fenêtre, qui les prend
        QMimeData files;
        files.setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/x.png"))});
        QDragEnterEvent enter(at(10, 10), Qt::CopyAction, &files, Qt::LeftButton, {});
        QApplication::sendEvent(canvas, &enter);
        QVERIFY(enter.isAccepted());

        // Calque de pixels sous le pointeur : un calque Dégradé juste au-dessus, écrêté ; le calque actif plus haut reste
        s->addLayer();
        const int hit = s->doc().active();
        s->doc().activeLayer()->pixels.fillRect({50, 50, 100, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(50, 50, 100, 100));
        s->addLayer(); // vide, actif
        const uint64_t above = s->doc().activeLayer()->uid;
        int states = s->history().count();
        QVERIFY(drop(80, 80));
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(s->doc().active(), hit + 1);
        const img::Layer& fill = s->doc().layer(hit + 1);
        QVERIFY(fill.fill && fill.fill->kind == img::FillContent::Kind::Gradient && fill.clipped && !fill.fill->dither && fill.fill->align);
        QCOMPARE(fill.fill->opacity, carried->opacity);
        QCOMPARE(s->doc().layer(3).uid, above);
        QCOMPARE(label(), QStringLiteral("Nouveau calque Dégradé"));
        QCOMPARE(s->history().count(), states + 1);
        // Calque Dégradé sous le pointeur : son dégradé change
        drop(80, 80);
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(label(), QStringLiteral("Modifier le dégradé prédéfini"));
        s->undo();
        s->undo();
        QCOMPARE(s->doc().layerCount(), 3);
        // Hors de l'image : rien
        states = s->history().count();
        QVERIFY(!drop(-14, 80));
        QCOMPARE(s->history().count(), states);
        // Arrière-plan (rien au-dessus au point) : au-dessus de lui, non écrêté
        drop(300, 250);
        QCOMPARE(s->doc().layerCount(), 4);
        QVERIFY(s->doc().layer(1).fill && !s->doc().layer(1).clipped);
        s->undo();
        // Une sélection reste : le calque déposé n'en fait pas son masque
        s->selectAll();
        drop(300, 250);
        QVERIFY(s->doc().hasSelection() && s->doc().layer(1).fill && s->doc().layer(1).mask && s->doc().layer(1).mask->value(300, 250) == 255);
        s->undo();
        s->undo();
        QVERIFY(!s->doc().hasSelection());
        // Calque entièrement verrouillé : non écrêté
        s->doc().layer(hit).locks = img::LockAll;
        s->doc().refreshGroupLocks();
        drop(80, 80);
        QVERIFY(s->doc().layer(hit + 1).fill && !s->doc().layer(hit + 1).clipped);
        s->undo();
        s->doc().layer(hit).locks = 0;
        // Calque de forme : son fond devient le dégradé, en un état
        img::Path sq;
        sq.subpaths.push_back({true, {img::Knot::corner(200, 20), img::Knot::corner(260, 20), img::Knot::corner(260, 80), img::Knot::corner(200, 80)}});
        const int shape = s->newShapeLayer(sq, {0, 0, 255, 255}, QStringLiteral("Rectangle"));
        const int layers = s->doc().layerCount();
        drop(230, 50);
        QCOMPARE(s->doc().layerCount(), layers);
        QVERIFY(s->doc().layer(shape).fill->kind == img::FillContent::Kind::Gradient && s->doc().layer(shape).shape);
        QCOMPARE(label(), QStringLiteral("Définir le remplissage du calque de forme"));
        s->undo();
        QVERIFY(s->doc().layer(shape).fill->kind == img::FillContent::Kind::Solid);
        // Calque de texte : une Incrustation en dégradé Lisse, sans Simuler
        img::TextContent t;
        t.text = "Haut";
        t.size = 40;
        t.m = {1, 0, 0, 1, 20, 260};
        const int text = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const img::Rect box = img::contentBounds(s->doc().layer(text));
        QVERIFY(!box.empty());
        drop(box.x + box.w / 2.0, box.y + box.h / 2.0);
        const img::Layer& typed = s->doc().layer(text);
        QVERIFY(typed.style && typed.style->enabled && typed.style->items.size() == 1);
        const img::Effect& overlay = typed.style->items.front();
        QVERIFY(overlay.kind == img::FxKind::GradientOverlay && !overlay.dither && overlay.gradient.method == img::GradientMethod::Smooth);
        QCOMPARE(label(), QStringLiteral("Incrustation en dégradé"));
        drop(box.x + box.w / 2.0, box.y + box.h / 2.0); // une seconde la remplace
        QCOMPARE(s->doc().layer(text).style->items.size(), size_t(1));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Déformation : style Cylindre et ses poignées, grille Personnalisée… (Taille de grille personnalisée), plusieurs
    // ancres choisies (Maj + clic, rectangle avec Maj) qui bougent ensemble (PhotoCraft)
    void warpCylinderAndGrid()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto alpha = [&](int x, int y) { return s->doc().layer(1).pixelAt(x, y).a; };
        TransformState& t = w.tools().transform;
        s->doc().layer(1).pixels.fillRect({100, 100, 100, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Carré"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.transform.warp"))->isEnabled());
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        auto* grid = w.findChild<QComboBox*>(QStringLiteral("warpGrid"));
        QVERIFY(style && grid);
        // Cylindre : actif, dernier du menu ; le cylindre de départ sur la boîte, sans grille ni fractionnement
        const int cylinder = style->findData(int(img::WarpStyle::Cylinder));
        QCOMPARE(cylinder, style->count() - 1);
        QVERIFY(qobject_cast<QStandardItemModel*>(style->model())->item(cylinder)->isEnabled());
        QVERIFY(qobject_cast<QStandardItemModel*>(grid->model())->item(grid->findData(-1))->isEnabled());
        style->setCurrentIndex(cylinder);
        QVERIFY(t.warp && t.warp->style == img::WarpStyle::Cylinder);
        QCOMPARE(t.warp->values, img::CylinderValues::forBox({100, 100, 200, 200}).values());
        QVERIFY(!grid->isEnabled() && !w.findChild<QDoubleSpinBox*>(QStringLiteral("warpBend"))->isEnabled());
        QVERIFY(!w.findChild<QToolButton*>(QStringLiteral("warpSplit0"))->isEnabled());
        // Les réglages génériques lus dans un PSD survivent aux poignées et au déplacement par les flèches.
        t.warp->vertical = true;
        t.warp->hDistort = 35;
        t.warp->vDistort = -100;
        // Le coin haut droit rentre de 10 px : la profondeur des arcs reste en pixels ; Bas descend de 10 px
        drag(at(200, 100), at(190, 100));
        img::CylinderValues v = img::CylinderValues::fromValues(t.warp->values);
        QVERIFY(std::abs(v.right - 190) < 1 && std::abs(v.topDepth * (v.right - v.left) / 2 - 25) < 1e-6);
        const auto bottom = v.handlePoints()[3];
        drag(at(bottom[0], bottom[1]), at(bottom[0], bottom[1] + 10));
        const img::CylinderValues after = img::CylinderValues::fromValues(t.warp->values);
        QVERIFY(after.bottomDepth > v.bottomDepth + 0.15 && after.topDepth == v.topDepth);
        QVERIFY(t.warp->vertical && t.warp->hDistort == 35 && t.warp->vDistort == -100);
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(t.warp->values.front(), after.left + 1);
        QVERIFY(t.warp->vertical && t.warp->hDistort == 35 && t.warp->vDistort == -100);
        QTest::keyClick(canvas, Qt::Key_Left);
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) w.grab().save(shots + QStringLiteral("/deformation-cylindre.png"));
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Déformation"));
        QCOMPARE(int(alpha(145, 115)), 0);   // le bord haut s'arrondit vers le bas au milieu
        QCOMPARE(int(alpha(145, 160)), 255);
        QCOMPARE(int(alpha(145, 228)), 255); // le bas descend sur l'arc
        s->undo();
        QCOMPARE(int(alpha(145, 228)), 0);

        // Grille › Personnalisé… : 2 colonnes et 6 lignes ; Annuler ne change rien
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        const auto answer = [&](bool ok, int columns, int rows) {
            QTimer::singleShot(0, &w, [ok, columns, rows] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QLatin1String("warpCustomGridDialog"));
                QCOMPARE(dlg->windowTitle(), QStringLiteral("Taille de grille personnalisée"));
                auto* c = dlg->findChild<QSpinBox*>(QStringLiteral("warpGridColumns"));
                auto* r = dlg->findChild<QSpinBox*>(QStringLiteral("warpGridRows"));
                QCOMPARE(c->value(), 3);
                QCOMPARE(r->maximum(), 50);
                c->setValue(columns);
                r->setValue(rows);
                if (ok) dlg->accept();
                else dlg->reject();
            });
        };
        // Le choix d'une personne : la ligne change, puis la liste l'annonce
        const auto custom = [&] {
            const int row = grid->findData(-1);
            grid->setCurrentIndex(row);
            emit grid->activated(row);
        };
        answer(false, 7, 7);
        custom();
        QCOMPARE(t.warp->mesh->us.size(), size_t(2));
        QCOMPARE(grid->currentData().toInt(), 1);
        answer(true, 2, 6);
        custom();
        QCOMPARE(t.warp->mesh->us.size(), size_t(3));
        QCOMPARE(t.warp->mesh->vs.size(), size_t(7));
        QCOMPARE(grid->currentData().toInt(), -1);

        // Plusieurs ancres : grille 3 × 3, Maj + clic sur deux ancres, puis l'une glissée emmène l'autre
        grid->setCurrentIndex(grid->findData(3));
        const size_t nx = t.warp->mesh->nx();
        const size_t a = 3 * nx + 3, b = 3 * nx + 6;
        const img::P2 pa = t.warp->mesh->points[a], pb = t.warp->mesh->points[b];
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(pa[0], pa[1]));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(pb[0], pb[1]));
        QCOMPARE(canvas->warpSelectedAnchors(), (std::vector<size_t>{a, b}));
        drag(at(pa[0], pa[1]), at(pa[0] + 8, pa[1] + 6));
        QVERIFY(std::abs(t.warp->mesh->points[a][0] - pa[0] - 8) < 1 && std::abs(t.warp->mesh->points[b][0] - pb[0] - 8) < 1);
        QVERIFY(std::abs(t.warp->mesh->points[b][1] - pb[1] - 6) < 1);
        // Maj + clic de nouveau : l'ancre sort du choix ; un clic dans un carreau vide le choix
        const img::P2 qb = t.warp->mesh->points[b];
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(qb[0], qb[1]));
        QCOMPARE(canvas->warpSelectedAnchors(), (std::vector<size_t>{a}));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(185, 185));
        QVERIFY(canvas->warpSelectedAnchors().empty());
        // Maj + glisser hors des points : le rectangle choisit les ancres qu'il entoure (coin haut gauche, 4 ancres)
        drag(at(90, 90), at(125, 125), Qt::ShiftModifier);
        QCOMPARE(canvas->warpSelectedAnchors().size(), size_t(1));
        drag(at(90, 90), at(160, 160), Qt::ShiftModifier);
        QCOMPARE(canvas->warpSelectedAnchors().size(), size_t(4));
        // Les flèches déplacent les ancres choisies
        const img::P2 corner = t.warp->mesh->points[0];
        QTest::keyClick(canvas, Qt::Key_Right);
        QVERIFY(std::abs(t.warp->mesh->points[0][0] - corner[0] - 1) < 1e-9);
        QVERIFY(std::abs(t.warp->mesh->points[3 * nx * 3 + 9][0] - 200) < 1e-6); // le coin bas droit ne bouge pas
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
    }

    void kritaFile()
    {
        // LZF (liblzf) : littéraux puis renvoi qui chevauche ce qu'il produit
        std::vector<uint8_t> out;
        const uint8_t lzf[] = {2, 'a', 'b', 'c', (3 << 5) | 0, 2}; // « abc », puis 5 octets depuis 3 en arrière
        QVERIFY(krafile::lzfDecompress(lzf, sizeof lzf, 8, out));
        QCOMPARE(std::string(out.begin(), out.end()), std::string("abcabcab"));
        QVERIFY(!krafile::lzfDecompress(lzf, sizeof lzf, 7, out));
        const uint8_t bad[] = {(1 << 5) | 0, 9};
        QVERIFY(!krafile::lzfDecompress(bad, sizeof bad, 3, out));

        // Un document Krita fait à la main : un calque de peinture RVBA 8 bits décalé, tuile brute (BVRA), avec son
        // masque de transparence (tuile LZF par plans), un groupe en passe-transmission replié, un calque vectoriel
        const auto tileFile = [](int tw, int th, int ps, const std::vector<std::pair<std::string, std::vector<uint8_t>>>& tiles) {
            std::string head = "VERSION 2\nTILEWIDTH " + std::to_string(tw) + "\nTILEHEIGHT " + std::to_string(th) + "\nPIXELSIZE " + std::to_string(ps) +
                               "\nDATA " + std::to_string(tiles.size()) + "\n";
            std::vector<uint8_t> b(head.begin(), head.end());
            for (const auto& [pos, data] : tiles) {
                const std::string l = pos + ",LZF," + std::to_string(data.size()) + "\n";
                b.insert(b.end(), l.begin(), l.end());
                b.insert(b.end(), data.begin(), data.end());
            }
            return b;
        };
        std::vector<uint8_t> raw{0};
        for (int i = 0; i < 4; ++i) raw.insert(raw.end(), {0, 0, 255, 255}); // rouge opaque en B, V, R, A
        // Masque 2 × 2 : 255, 0, 255, 0 en LZF (un seul plan de 4 octets, littéraux)
        const std::vector<uint8_t> maskTile{1, 3, 255, 0, 255, 0};
        img::ZipWriter z;
        const std::string mime = "application/x-krita";
        z.add("mimetype", {mime.begin(), mime.end()}, true);
        const std::string maindoc = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE DOC PUBLIC '-//KDE//DTD krita 2.0//EN' 'http://www.calligra.org/DTD/krita-2.0.dtd'>
<DOC syntaxVersion="2.0">
 <IMAGE name="essai" width="20" height="10" colorspacename="RGBA" x-res="150" y-res="150">
  <layers>
   <layer nodetype="shapelayer" name="Vecteur"/>
   <layer nodetype="grouplayer" name="Groupe" passthrough="1" collapsed="1" visible="1" opacity="255" compositeop="normal">
    <layers>
     <layer nodetype="paintlayer" name="Rouge" filename="layer2" colorspacename="RGBA" x="3" y="4" opacity="128" compositeop="multiply" locked="1">
      <masks>
       <mask nodetype="transparencymask" name="Masque" filename="mask1" x="0" y="0" visible="1"/>
      </masks>
     </layer>
    </layers>
   </layer>
   <layer nodetype="paintlayer" name="Fond" filename="layer1" colorspacename="RGBA" visible="0" compositeop="soft_light"/>
  </layers>
 </IMAGE>
</DOC>)";
        z.add("maindoc.xml", {maindoc.begin(), maindoc.end()});
        z.add("essai/layers/layer2", tileFile(2, 2, 4, {{"0,0", raw}}));
        z.add("essai/layers/mask1.pixelselection", tileFile(2, 2, 1, {{"0,0", maskTile}}));
        z.add("essai/layers/layer1", tileFile(2, 2, 4, {}));
        const std::vector<uint8_t> file = z.finish();
        const QByteArray bytes(reinterpret_cast<const char*>(file.data()), static_cast<qsizetype>(file.size()));
        QVERIFY(krafile::matches(bytes));
        QVERIFY(!orafile::matches(bytes));
        img::Document doc;
        QString error;
        QStringList warnings;
        QVERIFY2(krafile::decode(bytes, doc, error, &warnings), qPrintable(error));
        QCOMPARE(doc.width(), 20);
        QCOMPARE(doc.resolution, 150.0);
        QCOMPARE(doc.layerCount(), 3); // Fond, Rouge, Groupe (le calque vectoriel laissé de côté)
        QCOMPARE(QString::fromStdString(doc.layer(0).name), QStringLiteral("Fond"));
        QVERIFY(!doc.layer(0).visible);
        QCOMPARE(doc.layer(0).blend, img::BlendMode::SoftLight);
        const img::Layer& red = doc.layer(1);
        QCOMPARE(red.depth, 1);
        QCOMPARE(red.opacity, 128);
        QCOMPARE(red.blend, img::BlendMode::Multiply);
        QVERIFY(red.locks & img::LockAll);
        QCOMPARE(img::contentBounds(red), (img::Rect{3, 4, 2, 2}));
        QCOMPARE(red.pixels.pixel(3, 4).r, 255);
        QVERIFY(red.mask);
        QCOMPARE(red.mask->value(3, 4), 255);
        QCOMPARE(red.mask->value(4, 4), 0);
        QCOMPARE(red.mask->value(10, 8), 0); // hors du masque : caché
        QVERIFY(doc.layer(2).group);
        QCOMPARE(doc.layer(2).blend, img::BlendMode::PassThrough);
        QVERIFY(!doc.layer(2).expanded);
        const QString told = warnings.join(QLatin1Char(' '));
        QVERIFY(told.contains(QStringLiteral("vectoriels")));
        QVERIFY(told.contains(QStringLiteral("soft_light"))); // rendu de façon approchée

        // Un espace de couleurs que le portage ne lit pas : l'image fusionnée seule
        img::ZipWriter z2;
        z2.add("mimetype", {mime.begin(), mime.end()}, true);
        const std::string cmyk = R"(<DOC><IMAGE name="c" width="4" height="3" colorspacename="CMYKA"><layers/></IMAGE></DOC>)";
        z2.add("maindoc.xml", {cmyk.begin(), cmyk.end()});
        QImage merged(4, 3, QImage::Format_RGBA8888);
        merged.fill(Qt::green);
        QByteArray png;
        QBuffer pb(&png);
        pb.open(QIODevice::WriteOnly);
        merged.save(&pb, "PNG");
        z2.add("mergedimage.png", {png.begin(), png.end()}, true);
        const std::vector<uint8_t> f2 = z2.finish();
        QVERIFY2(krafile::decode(QByteArray(reinterpret_cast<const char*>(f2.data()), static_cast<qsizetype>(f2.size())), doc, error, &warnings), qPrintable(error));
        QCOMPARE(doc.width(), 4);
        QCOMPARE(doc.layerCount(), 1);
        QVERIFY(warnings.join(QLatin1Char(' ')).contains(QStringLiteral("CMYKA")));

        // Par la fenêtre : Ouvrir
        QTemporaryDir dir;
        QFile saved(dir.filePath(QStringLiteral("essai.kra")));
        QVERIFY(saved.open(QIODevice::WriteOnly));
        saved.write(bytes);
        saved.close();
        MainWindow w;
        QVERIFY(w.openFile(saved.fileName()));
        QCOMPARE(w.currentCanvas()->session()->doc().layerCount(), 3);
    }

    // Un document Affinity : ouvert en calques, jamais réécrit, son aperçu seul quand le reste est abîmé
    void affinityFiles()
    {
        const auto bytesOf = [](const afx::Bytes& b) { return QByteArray(reinterpret_cast<const char*>(b.data()), static_cast<qsizetype>(b.size())); };
        QImage picture(4, 4, QImage::Format_RGBA8888);
        picture.fill(Qt::blue);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(picture.save(&buffer, "PNG"));
        const afx::Bytes image(png.begin(), png.end());
        std::vector<afx::Value> layers = afx::boards(1);
        layers.push_back(afx::node("TxtA", afx::story("Affinity", {{8, 12, QFont().family().toStdString()}}, 0, false, {{"Xfrm", afx::numbers({0.3, 0, 0, 0, 0.3, 0})}})));
        layers.push_back(afx::node("ImgN", {{"Bitm", afx::node("DyBm", {{"BmpW", afx::i32(4)}, {"BmpH", afx::i32(4)}, {"Frmt", afx::choice(0)}, {"Bckg", afx::entry("c/1")}})}}));
        const std::vector<afx::Entry> entries{{"c/1", afx::stream({{"Data", afx::blob(image)}}), afx::Method::Zlib, {}, 0}};
        const QByteArray bytes = bytesOf(afx::file(layers, {}, entries, image));
        QVERIFY(affinityfile::matches(bytes.left(16)));
        QVERIFY(!affinityfile::matches(png));
        img::Document doc;
        QString error;
        QStringList warnings;
        QVERIFY2(affinityfile::decode(bytes, doc, error, &warnings), qPrintable(error));
        QVERIFY(doc.sourceReadOnly && !doc.previewOnly);
        QCOMPARE(doc.layerCount(), 6);
        QVERIFY(doc.layer(4).text && !doc.layer(4).pixels.tiles().empty());
        QVERIFY(doc.layer(5).smart);
        QCOMPARE(doc.layer(5).pixels.pixel(1, 1).b, 255);
        // L'appelant arrête la lecture : ni document, ni message
        bool asked = false;
        const bool read = affinityfile::decode(bytesOf(afx::file(std::vector<afx::Value>(20'000, layers[0]), {}, entries)), doc, error, nullptr, [&] {
            asked = true;
            return false;
        });
        QVERIFY(!asked || !read);

        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        for (const char* n : {"un.af", "deux.afphoto", "trois.AFDESIGN", "quatre.afpub", "faux.png"}) QVERIFY(writeText(at(n), bytes));
        // Par la fenêtre, sous chaque nom, y compris celui d'un autre format ; Enregistrer n'a pas de fichier à récrire
        for (const char* n : {"un.af", "deux.afphoto", "trois.AFDESIGN", "quatre.afpub", "faux.png"}) {
            MainWindow w;
            QVERIFY2(w.openFile(at(n)), n);
            Session* s = w.currentCanvas()->session();
            QCOMPARE(s->doc().layerCount(), 6);
            QVERIFY(s->path().isEmpty() && !s->isModified());
            QCOMPARE(s->title(), QFileInfo(at(n)).completeBaseName());
            QCOMPARE(readBytes(at(n)), bytes);
        }
        MainWindow w;
        QVERIFY(w.openFile(at("un.af"), QStringLiteral("af"))); // Ouvrir en tant que
        // Importer et incorporer : un seul calque, un objet dynamique
        w.newDocument(60, 40, 72, true);
        Session* into = w.currentCanvas()->session();
        const int before = into->doc().layerCount();
        w.placeFile(false, at("deux.afphoto"));
        QCOMPARE(into->doc().layerCount(), before + 1);
        QVERIFY(into->doc().activeLayer()->smart);
        QCOMPARE(into->doc().activeLayer()->smart->contents->layerCount(), 6);

        // Le document abîmé : son aperçu s'ouvre avec un avis, mais ne passe pas pour l'image ailleurs
        QByteArray broken = bytes;
        broken[90] = static_cast<char>(broken[90] ^ 0x55);
        QVERIFY(writeText(at("casse.af"), broken));
        QVERIFY(w.openFile(at("casse.af")));
        Session* shown = w.currentCanvas()->session();
        QCOMPARE(shown->doc().width(), 4);
        QCOMPARE(shown->doc().layerCount(), 1);
        QVERIFY(shown->path().isEmpty());
        auto* told = w.findChild<QMessageBox*>(QStringLiteral("affinityPreview"));
        QVERIFY(told && told->text().contains(QStringLiteral("4 × 4")));
        told->close();
        w.newDocument(60, 40, 72, true);
        into = w.currentCanvas()->session();
        QString why;
        QTimer closer;
        connect(&closer, &QTimer::timeout, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                why = box->text();
                box->accept();
            }
        });
        closer.start(20);
        w.placeFile(false, at("casse.af"));
        QCOMPARE(into->doc().layerCount(), before);
        QTRY_VERIFY(why.contains(QStringLiteral("aperçu incorporé")));
        // Ni l'un ni l'autre lisible : un refus, une seule raison
        why.clear();
        QVERIFY(writeText(at("rien.af"), broken.left(200)));
        const int tabs = w.documentArea()->count();
        QVERIFY(!w.openFile(at("rien.af")));
        QVERIFY(!why.isEmpty());
        QCOMPARE(w.documentArea()->count(), tabs);
        closer.stop();

        // En ligne de commande
        CliRun r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("un.af"), QStringLiteral("un.png")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(QImage(at("un.png")).size(), QSize(40, 16));
        QCOMPARE(QImage(at("un.png")).pixelColor(30, 10), QColor(Qt::red));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("un.af")}).json().value(QStringLiteral("width")).toInt(), 40);
        r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("un.png"), QStringLiteral("z.af")}); // ne s'écrit pas
        QVERIFY(r.code == 1 && !QFileInfo::exists(at("z.af")));
        QCOMPARE(readBytes(at("un.af")), bytes);
    }

    void rasterMetadata()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        for (const QString& suffix : {QStringLiteral("fits"), QStringLiteral("dpx")}) {
            const img::TextMetadata fields = suffix == QLatin1String("fits")
                ? img::TextMetadata{{"OBJECT", "NGC 246"}, {"EXPTIME", "480.0"}, {"HISTORY", "first"}, {"HISTORY", "second"}}
                : img::TextMetadata{{"DPX:Creator", "Camera"}, {"DPX:Project", "Reel 7"}, {"DPX:Transfer", "3"}, {"DPX:TimeCode", "01:00:00:12"}};
            auto* canvas = w.newDocument(8, 6, true);
            canvas->session()->doc().textMetadata = fields;
            const QString source = dir.filePath(QStringLiteral("source.") + suffix);
            const QString native = dir.filePath(suffix + QStringLiteral(".imagine"));
            const QString exported = dir.filePath(QStringLiteral("copie.") + suffix);
            QString why;
            QVERIFY2(w.writeFile(canvas, source, true, &why), qPrintable(why));
            QVERIFY(w.openFile(source));
            QVERIFY(w.currentSession()->doc().textMetadata == fields);
            w.command(QStringLiteral("image.adjustments.invert"))->trigger();
            QVERIFY(w.currentSession()->isModified());
            QVERIFY2(w.writeFile(w.currentCanvas(), native, false, &why), qPrintable(why));
            QVERIFY(w.openFile(native));
            QVERIFY(w.currentSession()->doc().textMetadata == fields);
            QVERIFY2(w.writeFile(w.currentCanvas(), exported, true, &why), qPrintable(why));
            QVERIFY(w.openFile(exported));
            const img::Document& back = w.currentSession()->doc();
            QVERIFY(back.textMetadata == fields);
            QCOMPARE(back.layer(0).pixelAt(0, 0).r, 0);
        }
    }

    void floatingPointRasterProfiles()
    {
        using img::ColorMode;
        using img::SampleType;
        for (ColorMode mode : {ColorMode::Rgb, ColorMode::Grayscale}) {
            img::FlatImage image;
            QVERIFY(image.allocate(2, 1, {mode, SampleType::F32}));
            for (size_t i = 0; i < 2; ++i) {
                for (int c = 0; c < image.format.colors(); ++c) img::writeSample(image.at(i), SampleType::F32, c, i ? 0.250001f : 0.25f);
                img::writeSample(image.at(i), SampleType::F32, image.format.colors(), 1.f);
            }
            auto doc = img::documentFromFlat(image, "Image", "Image");
            for (bool tagged : {false, true}) {
                if (tagged) doc.color.setProfile(img::IccProfile::builtin(mode == ColorMode::Rgb ? "linear-srgb" : "linear-gray"));
                for (const QString& suffix : {QStringLiteral("fits"), QStringLiteral("pfm")}) {
                    QString why;
                    QStringList notes;
                    const QByteArray b = imageio::write(doc, suffix, {}, why, &notes);
                    QVERIFY2(!b.isEmpty(), qPrintable(why));
                    const auto fmt = img::rasterFormatForSuffix(suffix.toStdString());
                    img::FlatImage decoded;
                    std::string err;
                    QVERIFY2(img::decodeRasterFile(fmt, {b.begin(), b.end()}, decoded, err), err.c_str());
                    QVERIFY(decoded.format == image.format && decoded.icc.empty());
                    const float first = img::readSample(decoded.at(0), SampleType::F32, 0);
                    const float second = img::readSample(decoded.at(1), SampleType::F32, 0);
                    QVERIFY(second > first && second - first < 0.00001f);
                    if (tagged && suffix == QLatin1String("fits")) {
                        QVERIFY(first > 0.48f && first < 0.56f);
                        QVERIFY(!notes.isEmpty());
                    } else if (tagged) { // un PFM porte la lumière linéaire (PhotoCraft #30972)
                        QVERIFY(std::abs(first - 0.25f) < 0.0001f);
                    } else {
                        QCOMPARE(first, 0.25f);
                        QCOMPARE(second, 0.250001f);
                        QVERIFY(notes.isEmpty());
                    }
                }
            }
        }
    }

    void openDdsCube()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("cube.dds"));
        std::string why;
        img::RasterImage face;
        QVERIFY(face.allocate(5, 5, img::RasterImage::Layout::Rgba, img::RasterImage::Sample::U8));
        std::vector<uint8_t> data;
        for (int i = 0; i < 6; ++i) {
            for (size_t j = 0; j < face.data.size(); j += 4) {
                face.data[j] = uint8_t(25 * (i + 1));
                face.data[j + 3] = 255;
            }
            if (!i) face.data[3] = 0;
            const auto part = img::encodeDds(face, {img::DdsCompression::None, true}, why);
            QVERIFY2(part.size() > 128, why.c_str());
            data.insert(data.end(), part.begin() + (i ? 128 : 0), part.end());
        }
        data[113] = 0xfe; // les six faces
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(reinterpret_cast<const char*>(data.data()), qint64(data.size())), qint64(data.size()));
        file.close();
        img::Document doc;
        QString error;
        QStringList warnings;
        QVERIFY2(imageio::read(path, {}, doc, error, nullptr, &warnings), qPrintable(error));
        QCOMPARE(warnings.size(), 1);
        QCOMPARE(doc.active(), 5);
        QCOMPARE(doc.layerCount(), 6);
        const char* names[] = {"Face +X", "Face -X", "Face +Y", "Face -Y", "Face +Z", "Face -Z"};
        for (int i = 0; i < 6; ++i) {
            const auto& layer = doc.layer(5 - i);
            QCOMPARE(QString::fromStdString(layer.name), QLatin1String(names[i]));
            QCOMPARE(layer.visible, !i);
            QVERIFY(!layer.background);
            QCOMPARE(int(layer.pixels.pixel(4, 4).r), 25 * (i + 1));
        }
        QCOMPARE(int(doc.layer(5).pixels.pixel(0, 0).a), 0);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(reinterpret_cast<const char*>(data.data()), qint64(data.size() - 1)) > 0);
        file.close();
        QVERIFY(!imageio::read(path, {}, doc, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(doc.layerCount(), 6);
    }

    // Un GIF opaque, d'une image, sans couleur transparente, s'ouvre sur l'arrière-plan ; tout autre sur « Calque 0 »
    // (PhotoCraft #30999)
    void gifBackground()
    {
        QTemporaryDir dir;
        const auto first = [&](const QByteArray& bytes) {
            QFile f(dir.filePath(QStringLiteral("a.gif")));
            if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) return QString();
            f.close();
            img::Document doc;
            QString error;
            if (!imageio::read(f.fileName(), {}, doc, error)) return error;
            return QString::fromStdString(doc.layer(0).name) + (doc.layer(0).background ? QStringLiteral(" *") : QString());
        };
        const auto still = [](int transparent) {
            const auto gif = img::encodeGif(8, 8, std::vector<uint8_t>(64, 0), {img::Rgba8{0, 255, 0, 255}, img::Rgba8{9, 9, 9, 255}}, transparent);
            return QByteArray(reinterpret_cast<const char*>(gif.data()), qsizetype(gif.size()));
        };
        QCOMPARE(first(still(-1)), QStringLiteral("Arrière-plan *"));
        QCOMPARE(first(still(1)), QStringLiteral("Calque 0"));
        QCOMPARE(first(footageGif()), QStringLiteral("Calque 0"));
        QByteArray smaller = still(-1);
        smaller[6] = 9; // une image moins large que le document
        QCOMPARE(first(smaller), QStringLiteral("Calque 0"));
    }

    // Targa, DDS, FITS, DPX, Cineon, Amiga IFF et Netpbm écrits puis rouverts par la fenêtre ; QOI et PCX lus seulement
    // (core/rastercodecs.h, Enregistrer sous de PhotoCraft)
    void openRasterFormats()
    {
        for (const char* s : {"tga", "dds", "fits", "dpx", "cin", "iff", "pnm"}) {
            QVERIFY(imageio::writableSuffixes().contains(QLatin1String(s)));
            QVERIFY(saveformats::ids().contains(QLatin1String(s)));
        }
        for (const char* s : {"qoi", "pcx", "dcm", "pfm", "pam", "lbm", "fts"}) QVERIFY(imageio::readableSuffixes().contains(QLatin1String(s)));
        QVERIFY(!imageio::writableSuffixes().contains(QStringLiteral("qoi")) && !imageio::writableSuffixes().contains(QStringLiteral("pcx")));

        MainWindow w;
        CanvasWidget* canvas = w.newDocument(6, 4, true);
        Session* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 3, 4}, {200, 100, 50, 255});
        s->notifyPixels(QRect(0, 0, 6, 4));
        s->commit(QStringLiteral("Essai"));
        QTemporaryDir dir;
        for (const char* suffix : {"tga", "dds", "fits", "dpx", "cin", "iff", "pnm"}) {
            const QString path = dir.filePath(QStringLiteral("essai.") + QLatin1String(suffix));
            QString failure;
            QVERIFY2(w.writeFile(canvas, path, true, &failure), qPrintable(failure));
            QVERIFY2(w.openFile(path), suffix);
            const img::Document& doc = w.currentCanvas()->session()->doc();
            QCOMPARE(doc.width(), 6);
            QCOMPARE(doc.height(), 4);
            const img::Rgba8 a = doc.layer(0).pixels.pixel(1, 1), b = doc.layer(0).pixels.pixel(5, 3);
            QVERIFY2(std::abs(a.r - 200) <= 2 && std::abs(a.g - 100) <= 2 && std::abs(a.b - 50) <= 2 && a.a == 255, suffix);
            QVERIFY2(b.r >= 253 && b.g >= 253 && b.b >= 253, suffix);
            QVERIFY(doc.channels.empty());
        }
        // Un Targa 32 bits s'ouvre en arrière-plan opaque avec la couche « Alpha 1 », comme dans Photoshop
        img::RasterImage rgba;
        rgba.allocate(2, 1, img::RasterImage::Layout::Rgba, img::RasterImage::Sample::U8);
        rgba.data = {10, 20, 30, 0, 40, 50, 60, 255};
        std::string why;
        const std::vector<uint8_t> tga = img::encodeTga(rgba, why);
        QFile f(dir.filePath(QStringLiteral("alpha.tga")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(reinterpret_cast<const char*>(tga.data()), static_cast<qint64>(tga.size()));
        f.close();
        QVERIFY(w.openFile(f.fileName()));
        QCOMPARE(w.currentCanvas()->session()->doc().channels.size(), size_t(1));
        QVERIFY(w.currentCanvas()->session()->doc().layer(0).background);
        // QOI fait à la main, ouvert d'après son contenu malgré une autre extension
        const QByteArray qoi("qoif\0\0\0\x02\0\0\0\x01\x03\0\xfe\x0a\x14\x1e\xc0\0\0\0\0\0\0\0\x01", 27);
        QFile q(dir.filePath(QStringLiteral("image.bin")));
        QVERIFY(q.open(QIODevice::WriteOnly));
        q.write(qoi);
        q.close();
        QVERIFY(w.openFile(q.fileName()));
        QCOMPARE(w.currentCanvas()->session()->doc().width(), 2);
        QCOMPARE(w.currentCanvas()->session()->doc().layer(0).pixels.pixel(1, 0).g, uint8_t(20));
        // Ouvrir sous un format qui n'est pas celui du fichier : refusé
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        QVERIFY(!w.openFile(q.fileName(), QStringLiteral("pcx")));
    }

    void lensfunProfiles()
    {
        const QByteArray database = R"(<!DOCTYPE lensdatabase SYSTEM "lensfun-database.dtd">
            <lensdatabase version="2">
              <lens><maker>ABC</maker><model>Essai 12-24 mm</model><model lang="en">Other</model>
                <mount>XL</mount><cropfactor>1.5</cropfactor><aspect-ratio>4:3</aspect-ratio>
                <calibration>
                  <distortion model="ptlens" focal="12" b="-0.1"/>
                  <distortion model="poly5" focal="24" k1="-0.01" k2="0.001"/>
                  <vignetting model="pa" focal="12" aperture="4" distance="10" k1="-0.2" k2="0" k3="0"/>
                  <tca model="poly3" focal="12" vr="1.001" vb="0.998"/>
                </calibration>
              </lens>
              <lens><maker>XYZ</maker><model>Autre 35 mm</model><cropfactor>1</cropfactor>
                <calibration><distortion model="poly3" focal="35" k1="-0.04"/></calibration></lens>
              <lens><model>Fisheye</model><type>fisheye</type><cropfactor>1</cropfactor>
                <calibration><distortion model="poly3" focal="12" k1="-0.2"/></calibration></lens>
            </lensdatabase>)";
        const auto archive = [](const QByteArray& data) {
            img::ZipWriter zip;
            zip.add("lensfun-master/data/db/test.xml", {data.begin(), data.end()});
            zip.add("lensfun-master/tests/other.xml", {'x'});
            const auto bytes = zip.finish();
            return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        };
        const auto bytes = archive(database);
        const auto entries = lensfun::catalog(bytes);
        QCOMPARE(entries.size(), size_t(2));
        QCOMPARE(entries[0].model, QStringLiteral("Essai 12-24 mm"));
        QCOMPARE(entries[0].mounts, QStringList{"XL"});
        QVERIFY(lensfun::catalog(bytes.first(40)).empty());
        QVERIFY(lensfun::catalog(archive("<!DOCTYPE x [<!ENTITY x 'test'>]><lensdatabase/>")).empty());
        const auto xml = entries.front().xml;
        QVERIFY(xml.contains("CC BY-SA 3.0"));
        QVERIFY(!readLensProfile(QByteArray(xml).replace("-0.1", "nan")));
        QVERIFY(!readLensProfile(QByteArray(xml).replace("1.5</cropfactor>", "0</cropfactor>")));
        img::CameraInfo camera;
        camera.focal = 12;
        camera.focal35 = 18;
        camera.fNumber = 4;
        img::LensCorrection c;
        c.profile = readLensProfile(xml, camera);
        QVERIFY(c.profile && c.profile->make == "ABC" && c.profile->lens == "Essai 12-24 mm");
        const auto sample = img::LensMap(c, {0, 0, 400, 300}).sample(200, 300);
        QVERIFY(sample);
        const double radius = 150 * (1. - .1 / std::pow(1.1, 3));
        QVERIFY(std::abs(sample->p[1] - (150 + radius)) < 1e-6);
        QVERIFY(std::abs(sample->pr[1] - (150 + radius * 1.001)) < 1e-6);
        QVERIFY(std::abs(sample->pb[1] - (150 + radius * .998)) < 1e-6);
        QVERIFY(std::abs(sample->gain - 1. / (1. - .2 * std::pow(radius / 250, 2))) < 1e-5);
        // Hors du cercle utile, une courbe de réponse négative donne du noir.
        c.profile = readLensProfile(QByteArray(xml).replace("-0.2", "-2"), camera);
        c.correctDistortion = false;
        const auto corner = img::LensMap(c, {0, 0, 400, 300}).sample(0, 0);
        QVERIFY(corner && corner->gain == 0);
        LensPreset preset;
        preset.xml = xml;
        camera.focal = 24;
        camera.focal35 = 36;
        const auto back = decodeLensPreset(encodeLensPreset(preset), camera);
        QVERIFY(back && back->xml == xml && back->correction.profile);
        const auto zoomed = img::LensMap(back->correction, {0, 0, 300, 400}).sample(300, 200);
        QVERIFY(zoomed && std::abs(zoomed->p[0] - (150 + 150 * .991)) < 1e-6);

        // Le cache de test suffit : aucun accès au réseau pour ces contrôles.
        QVERIFY(QStandardPaths::isTestModeEnabled());
        const auto path = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        QVERIFY(!path.isEmpty() && QDir().mkpath(path));
        QFile cache(QDir(path).filePath("lensfun.zip"));
        QTemporaryDir bak;
        QVERIFY(bak.isValid());
        const auto saved = bak.filePath("ancien.zip");
        if (cache.exists()) QVERIFY(QFile::rename(cache.fileName(), saved));
        const auto cleanup = qScopeGuard([&] {
            cache.remove();
            if (QFileInfo::exists(saved)) QFile::rename(saved, cache.fileName());
        });
        QVERIFY(cache.open(QIODevice::WriteOnly));
        QCOMPARE(cache.write(bytes), bytes.size());
        cache.close();

        MainWindow w;
        w.show();
        auto* s = w.newDocument(120, 80, false)->session();
        s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {80, 120, 150, 255});
        s->notifyPixels(QRect(0, 0, 120, 80));
        s->commit(QStringLiteral("Photo"));
        auto* cmd = w.command(QStringLiteral("filter.lensCorrection"));
        QTRY_VERIFY(cmd->isEnabled());
        std::string capture;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = currentLensDialog();
            if (!dlg) return;
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* online = dlg->findChild<QPushButton*>("lensOnline");
            QVERIFY(online && online->isEnabled());
            QTimer::singleShot(0, dlg, [&] {
                auto* search = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!search) return;
                const auto cancel = qScopeGuard([&] { if (search->isVisible()) search->reject(); });
                auto* query = search->findChild<QLineEdit*>("lensQuery");
                auto* list = search->findChild<QListWidget*>("lensMatches");
                auto* use = search->findChild<QPushButton*>("lensUse");
                QVERIFY(list && query && use);
                QCOMPARE(list->count(), 2);
                query->setText("inconnu");
                QVERIFY(!use->isEnabled());
                query->setText("abc XL 12-24");
                QVERIFY(use->isEnabled() && list->currentItem()->text().contains("Essai"));
                use->click();
            });
            online->click();
            const auto settings = currentLensSettings();
            QVERIFY(settings.profile && settings.profile->lens == "Essai 12-24 mm");
            capture = captureLensCorrection();
        });
        cmd->trigger();
        QVERIFY(!capture.empty());
        // Le même profil passe dans l'automatisation et se conserve sans le catalogue.
        const auto forget = qScopeGuard([] { LensBatchSettings().save(); });
        QTemporaryDir input, output;
        QVERIFY(input.isValid() && output.isValid());
        LensBatchSettings kept;
        kept.format = "png";
        kept.autoScale = false;
        kept.save();
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* online = dlg->findChild<QPushButton*>("lensBatchOnline");
            auto* selected = dlg->findChild<QLabel*>("lensBatchSelection");
            auto* match = dlg->findChild<QCheckBox*>("lensBatchMatchBest");
            QVERIFY(online && selected && match && match->isChecked());
            QTimer::singleShot(0, dlg, [] {
                auto* search = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (search) search->accept();
            });
            online->click();
            QVERIFY(!match->isChecked());
            QVERIFY(selected->isVisible() && selected->text().contains("Essai 12-24 mm"));
            dlg->accept(); // sans passer par OK, qui demande les deux dossiers
        });
        const auto settings = askLensBatch(&w);
        QVERIFY(settings && !settings->matchBest && settings->lensfunProfile == xml);
        LensBatchSettings reopened;
        reopened.load();
        QVERIFY(reopened.lensfunProfile.isEmpty()); // gardé seulement après un traitement fait
        settings->save();
        reopened.load();
        QCOMPARE(reopened.lensfunProfile, xml);
        reopened.input = input.path();
        reopened.output = output.path();
        QVERIFY(cache.remove());
        QVERIFY(recordedLensCorrection({capture}));
        QImage photo(100, 80, QImage::Format_RGB32);
        photo.fill(Qt::black);
        for (int y = 0; y < 80; ++y)
            for (int x = 0; x < 100; ++x)
                if (x % 10 == 0) photo.setPixelColor(x, y, Qt::white);
        QVERIFY(photo.save(input.filePath("photo.png")));
        QStringList written, errors;
        runLensBatch(reopened, written, errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(' ')));
        QCOMPARE(written.size(), 1);
        const auto corrected = QImage(written.first()).convertToFormat(QImage::Format_RGB32);
        QVERIFY(!corrected.isNull() && corrected != photo);
        reopened.lensfunProfile = "<lens source='bad'/>";
        written.clear();
        runLensBatch(reopened, written, errors);
        QVERIFY(!errors.isEmpty() && written.isEmpty());
    }

    void lensCalibration()
    {
        const QByteArray xml = R"(<p:CameraProfiles xmlns:p="urn:profile"><p:Description p:LensPrettyName="Objectif" p:FocalLength="28">
            <p:PerspectiveModel p:FocalLengthX="0.8" p:RadialDistortParam1="-0.6"><p:FocalLengthY>0.8</p:FocalLengthY>
            <p:ChromaticRedGreenModel p:FocalLengthX="1" p:FocalLengthY="1" p:ScaleFactor="1.02"/>
            <p:VignetteModel p:FocalLengthX="1" p:FocalLengthY="1" p:VignetteModelParam1="-0.3"/>
            </p:PerspectiveModel></p:Description></p:CameraProfiles>)";
        auto profile = readLensProfile(xml);
        QVERIFY(profile && profile->name == "Objectif");
        img::LensCorrection c;
        c.profile = profile;
        const auto corner = img::LensMap(c, {0, 0, 120, 80}).sample(0, 0);
        QVERIFY(corner && corner->p[0] > 10 && corner->pr[0] < corner->p[0] && corner->gain > 1);
        auto fish = readLensProfile(QByteArray(xml).replace("PerspectiveModel", "FisheyeModel"));
        QVERIFY(fish && fish->models[img::GeometryModel]->fisheye);
        QVERIFY(!readLensProfile("<CameraProfiles><FisheyeModel/></CameraProfiles>"));
        const QByteArray multi = R"(<CameraProfiles xmlns:rdf="urn:rdf"><rdf:Seq>
          <rdf:li><rdf:Description FocalLength="18" SensorFormatFactor="1.5" ApertureValue="2">
          <PerspectiveModel><rdf:Description RadialDistortParam1="-0.3"><VignetteModel VignetteModelParam1="0.1"/></rdf:Description></PerspectiveModel>
          </rdf:Description></rdf:li>
          <rdf:li><rdf:Description FocalLength="18" SensorFormatFactor="1.5" ApertureValue="6">
          <PerspectiveModel RadialDistortParam1="-0.1"><VignetteModel VignetteModelParam1="0.3"/></PerspectiveModel>
          </rdf:Description></rdf:li>
          <rdf:li><rdf:Description FocalLength="72" SensorFormatFactor="1.5" FNumber="4">
          <PerspectiveModel RadialDistortParam1="0.1"/></rdf:Description></rdf:li>
          </rdf:Seq></CameraProfiles>)";
        img::CameraInfo camera;
        camera.focal = 36;
        camera.focal35 = 54;
        camera.fNumber = 4;
        const auto calibrated = readLensProfile(multi, camera);
        QVERIFY(calibrated && calibrated->models[0] && calibrated->models[img::VignetteModel]);
        QVERIFY(std::abs(calibrated->models[0]->radial[0] + .05) < 1e-7);
        QVERIFY(std::abs(calibrated->models[img::VignetteModel]->radial[0] - .2) < 1e-7);
        LensPreset preset;
        preset.xml = multi;
        preset.correction.distortion = -42.5;
        preset.correction.edge = img::LensEdge::Black;
        preset.autoScale = false;
        auto restored = decodeLensPreset(encodeLensPreset(preset), camera);
        QVERIFY(restored && restored->correction.profile && !restored->autoScale && restored->xml == multi);
        QCOMPARE(restored->correction.edge, img::LensEdge::Black);
        QCOMPARE(restored->correction.distortion, -42.5);
        QCOMPARE(restored->correction.profile->models[0]->radial[0], calibrated->models[0]->radial[0]);
        QVERIFY(!decodeLensPreset("{}"));
        QVERIFY(!readLensProfile(QByteArray(xml).replace("0.8", "nan")));
        QVERIFY(!readLensProfile("<!DOCTYPE CameraProfiles>" + xml));
        QVERIFY(!readLensProfile(QByteArray(xml).replace("</p:Description>", "<p:PerspectiveModel/></p:Description>")));
        QTemporaryDir in, out;
        QVERIFY(in.isValid() && out.isValid());
        QFile lcp(out.filePath(QStringLiteral("test.lcp")));
        QVERIFY(lcp.open(QIODevice::WriteOnly) && lcp.write(xml) == xml.size());
        lcp.close();
        QImage photo(120, 80, QImage::Format_RGB32);
        photo.fill(Qt::white);
        photo.setPixelColor(0, 0, Qt::black);
        QVERIFY(photo.save(in.filePath(QStringLiteral("test.png"))));
        LensBatchSettings st;
        st.input = in.path();
        st.output = out.path();
        st.format = QStringLiteral("png");
        st.profilePath = lcp.fileName();
        st.matchBest = st.autoScale = false;
        QStringList written, errors;
        runLensBatch(st, written, errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char(' '))));
        QCOMPARE(written.size(), 1);
        QCOMPARE(QImage(written.first()).pixelColor(0, 0), QColor(Qt::white));
        QVERIFY(QDir(in.path()).mkdir("sous-dossier"));
        QVERIFY(photo.save(in.filePath("sous-dossier/test.png")));
        st.recursive = true;
        st.output = in.filePath("résultats");
        for (int i = 0; i < 2; ++i) {
            written.clear();
            runLensBatch(st, written, errors);
            QVERIFY2(errors.isEmpty(), qPrintable(errors.join(' ')));
            QCOMPARE(written.size(), 2);
            QVERIFY(QFileInfo::exists(in.filePath("résultats/sous-dossier/test.png")));
            QVERIFY(QFileInfo::exists(in.filePath("résultats/test.png")));
        }
    }

    void photographicFormats()
    {
        QString error;
        for (const QString& name : {QStringLiteral("colors.heic"), QStringLiteral("colors.avif")}) {
            img::Document doc;
            QVERIFY2(imageio::read(QStringLiteral(IMAGINE_TEST_FIXTURES "/") + name, {}, doc, error), qPrintable(error));
            QCOMPARE(doc.width(), 32);
            QCOMPARE(doc.height(), 24);
            QCOMPARE(doc.color.format.sample, name.endsWith(QLatin1String("avif")) ? img::SampleType::U16 : img::SampleType::U8);
        }
        QTemporaryDir dir;
        img::Document original(43, 21);
        original.layer(original.addLayer("Ciel")).pixels.fillRect(original.bounds(), {70, 127, 210, 255});
        original.layer(original.addLayer("Sol")).pixels.fillRect({0, 10, 43, 11}, {71, 61, 43, 255});
        for (bool discard : {false, true}) {
            imageio::WriteOptions options;
            QTimer::singleShot(0, qApp, [discard] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                auto* choice = d->findChild<QRadioButton*>(discard ? QStringLiteral("tiffDiscardLayers") : QStringLiteral("tiffLayersZip"));
                if (!choice || !choice->isEnabled()) { d->reject(); return; }
                choice->click();
                d->accept();
            });
            QVERIFY(saveoptions::ask(nullptr, original, QStringLiteral("tif"), 92, options));
            QCOMPARE(options.tiffLayers, !discard);
            QCOMPARE(options.tiffLayerZip, !discard);
            const auto bytes = imageio::write(original, QStringLiteral("tif"), options, error);
            QVERIFY2(!bytes.isEmpty(), qPrintable(error));
            QFile out(dir.filePath(QStringLiteral("photo.tif")));
            QVERIFY(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size());
            out.close();
            img::Document copy;
            QVERIFY2(imageio::read(out.fileName(), {}, copy, error), qPrintable(error));
            QCOMPARE(copy.layerCount(), discard ? 1 : 2);
            if (!discard) QCOMPARE(copy.layer(1).name, std::string("Sol"));
        }
        // Fichier › Enregistrer doit valider l’historique si et seulement si la pile reste modifiable.
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* session = w.newDocument(60, 40, true)->session();
        const auto path = dir.filePath(QStringLiteral("calques.tiff"));
        session->markSaved(path);
        for (bool discard : {false, true}) {
            session->addLayer();
            QVERIFY(session->isModified());
            QTimer::singleShot(0, &w, [discard] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                auto* remove = d->findChild<QRadioButton*>(QStringLiteral("tiffDiscardLayers"));
                if (!remove) { d->reject(); return; }
                if (discard) remove->click();
                d->accept();
            });
            w.command(QStringLiteral("file.save"))->trigger();
            QCOMPARE(session->isModified(), discard);
            img::Document saved;
            QVERIFY2(imageio::read(path, {}, saved, error), qPrintable(error));
            QCOMPARE(saved.layerCount(), discard ? 1 : 2);
        }
    }

    void cameraRawSmartFilter()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        auto* canvas = w.newDocument(60, 40, true);
        auto* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {80, 60, 45, 255});
        s->notifyPixels(QRect(0, 0, 60, 40));
        s->commit(QStringLiteral("Photo"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<CameraRawDialog*>(QApplication::activeModalWidget())) {
                img::CameraRaw settings;
                settings.exposure = 1;
                settings.hslSat[2] = 18;
                dlg->setSettings(settings);
                dlg->accept();
            }
        });
        w.command(QStringLiteral("filter.cameraRaw"))->trigger();
        QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(1));
        const int light = s->render().pixelColor(30, 20).red();
        QVERIFY(light > 90);
        const auto path = dir.filePath(QStringLiteral("raw.psd"));
        QVERIFY(w.writeFile(canvas, path));
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(path));
        Session* back = w.currentSession();
        QVERIFY(back != s);
        const auto smart = back->doc().activeLayer()->smart;
        QVERIFY(smart && smart->filters.size() == 1 && smart->filters[0].fn);
        QCOMPARE(smart->filters[0].command, std::string("filter.cameraRaw"));
        auto* toggle = w.command(QStringLiteral("layer.smartFilter.disableSmartFilters"));
        toggle->trigger();
        QVERIFY(back->render().pixelColor(30, 20).red() < light - 10);
        toggle->trigger();
        QVERIFY(std::abs(back->render().pixelColor(30, 20).red() - light) <= 1);
        bool edited = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<CameraRawDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto p = dlg->settings();
            edited = p.exposure == 1 && p.hslSat[2] == 18;
            dlg->resetToDefault();
            dlg->resetToOpen();
            edited = edited && p == dlg->settings();
            p.exposure = -1;
            dlg->setSettings(p);
            dlg->accept();
        });
        w.editSmartFilter(back->doc().active(), 0);
        QVERIFY(edited);
        QVERIFY(back->render().pixelColor(30, 20).red() < 70);
        QCOMPARE(back->doc().activeLayer()->smart->filters.size(), size_t(1));
    }

    void rawOpening()
    {
        struct Restore {
            rawio::Defaults old = rawio::Defaults::load();
            ~Restore() { old.save(); }
        } restore;
        rawio::Defaults defaults;
        defaults.save();
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        // Certains fichiers portant le suffixe DNG ne contiennent qu’un JPEG avec des EXIF DNG.
        QImage jpeg(32, 24, QImage::Format_RGB32);
        jpeg.fill(Qt::green);
        const auto mislabeled = tmp.filePath(QStringLiteral("photo.dng"));
        QVERIFY(jpeg.save(mislabeled, "JPEG"));
        img::Document plain;
        QString issue;
        QVERIFY2(imageio::read(mislabeled, {}, plain, issue), qPrintable(issue));
        QCOMPARE(plain.color.format.sample, img::SampleType::U8);
        QCOMPARE(plain.width(), 32);
        const auto bytes = bayerDng();
        QFile raw(tmp.filePath("photo.test.DNG"));
        QVERIFY(raw.open(QIODevice::WriteOnly));
        QCOMPARE(raw.write(reinterpret_cast<const char*>(bytes.data()), qint64(bytes.size())), qint64(bytes.size()));
        raw.close();
        img::Document doc;
        QString error;
        QVERIFY2(imageio::read(raw.fileName(), {}, doc, error), qPrintable(error));
        QCOMPARE(doc.color.format.sample, img::SampleType::U16);
        QCOMPARE(doc.width(), 128);
        QCOMPARE(doc.resolution, 300.);
        QCOMPARE(doc.color.profile->bytes(), img::IccProfile::builtin("prophoto-compat")->bytes());
        const auto before = doc.layer(0).pixels.pixel(64, 48);
        QFile side(tmp.filePath("photo.test.xmp"));
        QVERIFY(side.open(QIODevice::WriteOnly));
        img::CameraRaw settings;
        settings.exposure = -1;
        const auto xml = saveCameraRawXmp(settings);
        side.write(xml);
        side.close();
        QVERIFY(imageio::read(raw.fileName(), {}, doc, error));
        QVERIFY(doc.layer(0).pixels.pixel(64, 48).g < before.g);
        MainWindow w;
        QVERIFY(w.command("edit.preferences.rawDefaults")->isEnabled());
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            dialog->findChild<QSpinBox*>("rawResolution")->setValue(240);
            dialog->findChild<QComboBox*>("rawDepth")->setCurrentIndex(0);
            dialog->accept();
        });
        w.command("edit.preferences.rawDefaults")->trigger();
        QCOMPARE(rawio::Defaults::load().resolution, 240);
        QVERIFY(imageio::read(raw.fileName(), {}, doc, error));
        QCOMPARE(doc.color.format.sample, img::SampleType::U8);
        QCOMPARE(doc.resolution, 240.);
        bool opened = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto* dlg = currentCameraRawDialog()) {
                opened = dlg->settings().exposure == -1;
                dlg->reject();
            }
        });
        QVERIFY(!w.openFile(raw.fileName()));
        QVERIFY(opened);
        QVERIFY(side.open(QIODevice::ReadOnly));
        QCOMPARE(side.readAll(), xml);
        QVERIFY(!imageio::writableSuffixes().contains("dng"));
    }

    void rawSmartSource()
    {
        const auto before = rawio::Defaults::load();
        const auto restore = qScopeGuard([&] { before.save(); });
        rawio::Defaults defaults;
        defaults.smart = true;
        defaults.interactive = false;
        defaults.save();
        QTemporaryDir tmp;
        const auto dng = bayerDng();
        QFile raw(tmp.filePath("original.dng"));
        QVERIFY(raw.open(QIODevice::WriteOnly));
        QCOMPARE(raw.write(reinterpret_cast<const char*>(dng.data()), dng.size()), qint64(dng.size()));
        raw.close();
        img::CameraRaw settings;
        settings.exposure = -1;
        img::RawCrop crop{.25, .25, .75, .75, 12};
        QFile xmp(tmp.filePath("original.xmp"));
        QVERIFY(xmp.open(QIODevice::WriteOnly));
        xmp.write(saveCameraRawXmp(settings, crop));
        xmp.close();
        MainWindow w;
        QVERIFY(w.openFile(raw.fileName()));
        auto* s = w.currentSession();
        QCOMPARE(s->doc().width(), 64);
        QVERIFY(s->doc().activeLayer()->smart && s->doc().activeLayer()->smart->raw);
        const auto saved = img::encodeDocument(s->doc());
        QFile project(tmp.filePath("independent.imagine"));
        QVERIFY(project.open(QIODevice::WriteOnly));
        QCOMPARE(project.write(reinterpret_cast<const char*>(saved.data()), saved.size()), qint64(saved.size()));
        project.close();
        QVERIFY(raw.remove() && xmp.remove());
        defaults.smart = false;
        defaults.depth = 8;
        defaults.save();
        // Le profil incorporé ProPhoto peut différer de l’espace de travail.
        QTimer::singleShot(0, &w, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            if (auto* keep = dialog->findChild<QRadioButton*>("open0")) {
                keep->setChecked(true);
                dialog->accept();
            }
        });
        QVERIFY(w.openFile(project.fileName()));
        s = w.currentSession();
        const auto old = s->doc().activeLayer()->smart;
        QVERIFY(old && old->raw && *old->raw->bytes == dng);
        const auto level = s->render().pixelColor(32, 24).green();
        bool edited = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = currentCameraRawDialog();
            if (!dialog) return;
            const auto close = qScopeGuard([&] { dialog->accept(); });
            QCOMPARE(dialog->settings().exposure, -1.f);
            QVERIFY(dialog->crop() == crop);
            dialog->findChild<QDoubleSpinBox*>("crCropAngle")->setValue(-7.5);
            QVERIFY(dialog->undo() && dialog->crop() == crop);
            QVERIFY(dialog->redo() && dialog->crop().angle == -7.5);
            dialog->setSettings({});
            edited = dialog->saveSettings(xmp.fileName());
        });
        w.command("layer.smartObjects.editContents")->trigger();
        QVERIFY(edited);
        const auto changed = s->doc().activeLayer()->smart;
        QVERIFY(changed && changed->raw && changed->raw->bytes == old->raw->bytes);
        QCOMPARE(changed->contents->color.format.sample, img::SampleType::U16);
        QVERIFY(s->render().pixelColor(32, 24).green() > level);
        QVERIFY(xmp.open(QIODevice::ReadOnly));
        img::RawCrop check;
        QVERIFY(loadCameraRawXmp(xmp.readAll(), {}, nullptr, nullptr, &check));
        QCOMPARE(check.angle, -7.5);
        s->undo();
        QVERIFY(s->doc().activeLayer()->smart->raw->crop == crop);
        QCOMPARE(s->render().pixelColor(32, 24).green(), level);
        s->redo();
        QTimer::singleShot(0, &w, [] { if (auto* dlg = currentCameraRawDialog()) dlg->reject(); });
        w.command("layer.smartObjects.editContents")->trigger();
        QCOMPARE(s->doc().activeLayer()->smart->raw->crop.angle, -7.5);
    }

    // Un curseur de couleur ou de détail ne refait ni la lumière ni les tons de l'aperçu (PhotoCraft #32312)
    void cameraRawKeepsTones()
    {
        MainWindow w;
        Session* s = w.newDocument(300, 100, true)->session();
        CameraRawDialog d(&w, s);
        auto* view = d.findChild<CameraRawPreview*>();
        QVERIFY(view);
        img::CameraRaw p;
        p.exposure = -1;
        p.shadows = 20;
        p.saturation = 30;
        view->develop(p, false);
        QCOMPARE(view->toneRuns(), 1);
        p.saturation = -10;
        view->develop(p, false);
        p.sharpenAmount = 40;
        view->develop(p, false);
        QCOMPARE(view->toneRuns(), 1);
        p.shadows = 10;
        view->develop(p, false);
        QCOMPARE(view->toneRuns(), 2);
        const QImage kept = view->image();
        CameraRawDialog other(&w, s);
        auto* fresh = other.findChild<CameraRawPreview*>();
        fresh->develop(p, false);
        QCOMPARE(fresh->image(), kept);
    }

    void cameraRawNavigation()
    {
        MainWindow w;
        Session* s = w.newDocument(1200, 400, true)->session();
        CameraRawDialog d(&w, s);
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        auto* view = d.findChild<CameraRawPreview*>();
        auto* hist = d.findChild<QWidget*>("cameraRawHistogram");
        QVERIFY(view && hist);
        auto click = [&](const char* name) { d.findChild<QToolButton*>(QLatin1String(name))->click(); };
        QCOMPARE(d.image().width(), 900);
        click("crActual");
        QCOMPARE(view->zoom(), 1.);
        QTRY_VERIFY(view->refined());
        d.setBefore(true);
        QCOMPARE(view->zoom(), 1.);
        d.setBefore(false);
        click("crSampler");
        const auto center = view->rect().center();
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, center);
        QCOMPARE(view->probes(), 1);
        QTest::mouseClick(view, Qt::LeftButton, Qt::AltModifier, center);
        QCOMPARE(view->probes(), 0);
        QVERIFY(!d.undo());
        const auto at = hist->rect().center();
        QTest::mousePress(hist, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseMove(hist, at + QPoint(24, 0));
        QTest::mouseRelease(hist, Qt::LeftButton, Qt::NoModifier, at + QPoint(24, 0));
        QVERIFY(d.settings().exposure > 0);
        QVERIFY(d.undo());
        QVERIFY(d.settings().isIdentity());
        click("crScopes");
        QVERIFY(hist->minimumHeight() > 200);
        click("crDetach");
        auto* panel = d.findChild<QDialog*>("crFloatingScope");
        QVERIFY(panel && panel->isVisible() && panel->isAncestorOf(hist));
        panel->close();
        QVERIFY(d.isAncestorOf(hist) && !panel->isAncestorOf(hist));
        QTest::mouseClick(hist, Qt::LeftButton, Qt::NoModifier, QPoint(hist->width()-10, 9));
        QVERIFY(!d.undo());
        d.reject();
    }

    // Le filtre lit les valeurs avec la courbe du profil du document, et la garde avec ses réglages
    // Filtre › Divers › Séparation de fréquences : deux volets, rayon réglé en glissant, un seul état d'historique, bascule
    void frequencySeparation()
    {
        QSettings().remove(QStringLiteral("filter/frequencyRadius"));
        QSettings().remove(QStringLiteral("filter/frequencyMethod"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(400, 300, true)->session();
        img::Layer& photo = *s->doc().activeLayer();
        for (int y = 0; y < 300; y += 2)
            for (int x = 0; x < 400; x += 2) {
                const int g = ((x / 2 + y / 2) & 1) ? 12 : -12;
                photo.pixels.fillRect({x, y, 2, 2}, x < 200 ? img::Rgba8{uint8_t(200 + g), uint8_t(150 + g), uint8_t(130 + g), 255} : img::Rgba8{uint8_t(60 + g), uint8_t(40 + g), uint8_t(30 + g), 255});
            }
        s->notifyPixels(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Photo"));
        const QImage before = s->render();
        const int states = s->history().index();
        QAction* cmd = w.command(QStringLiteral("layer.frequencySeparation"));
        QAction* other = w.command(QStringLiteral("layer.switchFrequency"));
        QVERIFY(cmd->isEnabled() && !other->isEnabled());
        QCOMPARE(other->shortcut(), QKeySequence(QStringLiteral("Ctrl+Alt+H")));

        const auto run = [&](const std::function<void(AdjustDialog*)>& act) {
            bool seen = false;
            QTimer waiting;
            QObject::connect(&waiting, &QTimer::timeout, &w, [&] {
                auto* d = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                waiting.stop();
                seen = true;
                act(d);
            });
            waiting.start(10);
            cmd->trigger();
            QVERIFY(seen);
        };
        // Annuler ne change rien
        run([](AdjustDialog* d) { d->reject(); });
        QCOMPARE(s->history().index(), states);
        QCOMPARE(s->doc().layerCount(), 1);

        run([&](AdjustDialog* d) {
            const auto close = qScopeGuard([d] { d->accept(); });
            auto* radius = d->findChild<QDoubleSpinBox*>(QStringLiteral("frequencyRadius"));
            auto* method = d->findChild<QComboBox*>(QStringLiteral("frequencyMethod"));
            auto* tolerance = d->findChild<QDoubleSpinBox*>(QStringLiteral("frequencyTolerance"));
            auto* view = d->findChild<PluginPreview*>();
            QVERIFY(radius && method && tolerance && view);
            QCOMPARE(radius->value(), 4.0);
            QCOMPARE(method->currentIndex(), 0);
            QVERIFY(!tolerance->isEnabled());
            QTRY_VERIFY(view->settled());
            // À gauche le ton sans le grain, à droite le gris du détail
            QVERIFY(std::abs(view->leftAt({60, 150}).red() - 200) <= 2);
            QVERIFY(std::abs(view->resultAt({60, 150}).red() - 128) <= 8);
            QVERIFY(view->leftAt({201, 150}).red() > 90); // le gaussien bave au contour
            // Glisser de 120 points vers la droite double le rayon ; la ligne du milieu n'a pas bougé
            const QPoint from(view->width() / 4, view->height() / 2);
            QTest::mousePress(view, Qt::LeftButton, {}, from);
            QTest::mouseMove(view, from + QPoint(120, 0));
            QTest::mouseRelease(view, Qt::LeftButton, {}, from + QPoint(120, 0));
            QCOMPARE(radius->value(), 8.0);
            QCOMPARE(view->split(), 0.5);
            method->setCurrentIndex(2);
            QVERIFY(tolerance->isEnabled());
            QTRY_VERIFY(view->settled() && view->leftAt({201, 150}).red() < 75); // le bilatéral garde le contour
            radius->setValue(5);
        });
        QCOMPARE(s->history().index(), states + 1); // un seul état
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(s->doc().active(), 1);
        QCOMPARE(QString::fromStdString(s->doc().layer(1).name), QStringLiteral("Basse fréquence"));
        QCOMPARE(QString::fromStdString(s->doc().layer(2).name), QStringLiteral("Haute fréquence"));
        QCOMPARE(s->render(), before);
        QVERIFY(other->isEnabled());
        other->trigger();
        QCOMPARE(s->doc().active(), 2);
        other->trigger();
        QCOMPARE(s->doc().active(), 1);
        QCOMPARE(s->history().index(), states + 1); // changer de calque n'est pas un état
        w.command(QStringLiteral("edit.undo"))->trigger();
        QCOMPARE(s->doc().layerCount(), 1);
        QVERIFY(!other->isEnabled());

        // Les réglages sont retenus ; refusée sur un masque et hors du RVB et du gris
        run([](AdjustDialog* d) {
            const auto close = qScopeGuard([d] { d->reject(); });
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("frequencyRadius"))->value(), 5.0);
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("frequencyMethod"))->currentIndex(), 2);
        });
        w.command(QStringLiteral("image.mode.lab"))->trigger();
        QTRY_COMPARE(s->doc().color.format.mode, img::ColorMode::Lab);
        QVERIFY(!cmd->isEnabled());
    }

    void cameraRawFollowsTheProfile()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto applied = [&](const char* profile, bool smart) {
            Session* s = w.newDocument(60, 40, true)->session();
            s->doc().color.setProfile(img::IccProfile::builtin(profile));
            s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {30, 26, 21, 255});
            s->notifyPixels(QRect(0, 0, 60, 40));
            s->commit(QStringLiteral("Photo"));
            if (smart) w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            // La boîte peut mettre plus d'un tour de boucle à s'ouvrir : on l'attend
            QTimer waiting;
            QObject::connect(&waiting, &QTimer::timeout, &w, [&waiting] {
                QWidget* modal = QApplication::activeModalWidget();
                if (!modal) return;
                auto* dlg = qobject_cast<CameraRawDialog*>(modal);
                if (!dlg) {
                    qWarning("boîte inattendue : %s « %s »", modal->metaObject()->className(), qPrintable(modal->windowTitle()));
                    modal->close();
                    return;
                }
                waiting.stop();
                img::CameraRaw settings;
                settings.whites = 60;
                settings.blacks = -60;
                settings.encodingGamma = 3; // venue d'un autre document : celle de ce document la remplace
                dlg->setSettings(settings);
                dlg->accept();
            });
            waiting.start(10);
            w.command(QStringLiteral("filter.cameraRaw"))->trigger();
            return s;
        };
        // Les mêmes nombres, développés par le moteur avec le gamma attendu
        const auto expected = [](float gamma) {
            img::CameraRaw p;
            p.whites = 60;
            p.blacks = -60;
            std::vector<float> px(size_t(60) * 40 * 4);
            for (size_t i = 0; i < px.size(); i += 4) px[i] = 30 / 255.f, px[i + 1] = 26 / 255.f, px[i + 2] = 21 / 255.f, px[i + 3] = 1;
            img::cameraRawDevelop(px, 60, 40, p, {.encodingGamma = gamma});
            return int(std::lround(px[(20 * 60 + 30) * 4] * 255));
        };
        QVERIFY(std::abs(expected(1.8f) - expected(0)) >= 2);
        for (const auto& [id, gamma] : {std::pair{"srgb", 0.f}, {"display-p3", 0.f}, {"prophoto-compat", 1.8f}, {"adobe-rgb-compat", 563.f / 256}, {"linear-srgb", 1.f}}) {
            QCOMPARE(img::cameraRawGamma(img::IccProfile::builtin(id)), gamma);
            const int got = applied(id, false)->doc().activeLayer()->pixels.pixel(30, 20).r;
            QVERIFY2(std::abs(got - expected(gamma)) <= 1, qPrintable(QStringLiteral("%1 : %2, attendu %3").arg(QLatin1String(id)).arg(got).arg(expected(gamma))));
        }
        const auto stored = [](Session* s) { return s->doc().activeLayer()->smart->filters.at(0).values.at(0); };
        Session* pro = applied("prophoto-compat", true);
        const auto gammaOf = [&](Session* s) {
            const auto p = img::crDecode(stored(s).substr(2));
            return p ? p->encodingGamma : -1.f;
        };
        QCOMPARE(gammaOf(pro), 1.8f);
        // Un aller et retour en PSD la garde aussi
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("pro.psd"));
        QVERIFY(w.writeFile(w.currentCanvas(), path));
        QTimer question; // « Non-concordance du profil incorporé » : on garde celui du fichier
        QObject::connect(&question, &QTimer::timeout, &w, [&question] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            auto* keep = d ? d->findChild<QRadioButton*>(QStringLiteral("open%1").arg(int(img::OpenAction::Preserve))) : nullptr;
            if (!keep) return;
            question.stop();
            keep->setChecked(true);
            d->accept();
        });
        question.start(10);
        QVERIFY(w.openFile(path));
        QCOMPARE(gammaOf(w.currentSession()), 1.8f);
        QVERIFY(stored(applied("srgb", true)).find("encodingGamma") == std::string::npos);
    }

    void cameraRawFilter()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(200, 120, true)->session();
        img::Layer& bg = *s->doc().activeLayer();
        for (int x = 0; x < 200; x += 10) bg.pixels.fillRect({x, 0, 10, 120}, {uint8_t(x), uint8_t(x / 2 + 20), uint8_t(200 - x), 255});
        s->notifyPixels(QRect(0, 0, 200, 120));
        s->commit(QStringLiteral("Essai"));
        const int before = s->doc().layer(0).pixels.pixel(100, 60).g;
        QAction* cmd = w.command(QStringLiteral("filter.cameraRaw"));
        QVERIFY(cmd->isEnabled());
        QCOMPARE(cmd->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+A")));
        bool checked = false;
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, timer, [&, timer] {
            auto* d = qobject_cast<CameraRawDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            timer->stop();
            timer->deleteLater();
            struct Close {
                QDialog* d;
                ~Close() { if (d->isVisible()) d->reject(); }
            } close{d};
            QCOMPARE(currentCameraRawDialog(), d);
            QCOMPARE(d->windowTitle(), QStringLiteral("Filtre de développement RAW (Arrière-plan)"));
            QVERIFY(d->settings().isIdentity());
            for (const char* name : {"crSection_light", "crSection_color", "crSection_effects", "crSection_curve", "crSection_colorMixer", "crSection_colorGrading",
                                     "crSection_detail", "crSection_calibration"})
                QVERIFY2(d->findChild<QToolButton*>(QLatin1String(name)), name);
            // Exposition +1 : l'aperçu s'éclaircit
            const int shownBefore = d->image().pixelColor(100, 60).green();
            d->findChild<QDoubleSpinBox*>(QStringLiteral("cr_exposure"))->setValue(1);
            QCOMPARE(d->settings().exposure, 1.0f);
            QTRY_VERIFY(d->image().pixelColor(100, 60).green() > shownBefore + 20);
            // Avant : l'image d'origine
            d->setBefore(true);
            QCOMPARE(d->image().pixelColor(100, 60).green(), shownBefore);
            d->setBefore(false);
            // Annuler et rétablir dans l'espace de travail
            d->findChild<QDoubleSpinBox*>(QStringLiteral("cr_clarity"))->setValue(30);
            QVERIFY(d->undo());
            QCOMPARE(d->settings().clarity, 0.0f);
            QVERIFY(d->redo());
            QCOMPARE(d->settings().clarity, 30.0f);
            // Les réglages en texte font l'aller et retour
            img::CameraRaw p = d->settings();
            p.pointCurve = {{0, 0}, {128, 150}, {255, 255}};
            p.gradeShadows.hue = 200;
            p.vignetteStyle = img::CrVignetteStyle::PaintOverlay;
            QVERIFY(CameraRawDialog::decode(CameraRawDialog::encode(p)) == p);
            // Enregistrer puis charger les paramètres (.xmp de Camera Raw)
            const QString xmp = QDir::temp().filePath(QStringLiteral("imagine-camera-raw-test.xmp"));
            QVERIFY(d->saveSettings(xmp));
            d->resetToDefault();
            QVERIFY(d->settings().isIdentity());
            QVERIFY(d->loadSettings(xmp));
            QCOMPARE(d->settings().exposure, 1.0f);
            QCOMPARE(d->settings().clarity, 30.0f);
            QFile::remove(xmp);
            QStringList ignored;
            const QByteArray preset = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                                      "<rdf:Description xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\" crs:Exposure2012=\"+0.05\" crs:IncrementalTint=\"+10\""
                                      " crs:VignetteAmount=\"-20\" crs:GrainSeed=\"28\"><crs:Dehaze>+12</crs:Dehaze><crs:ToneCurvePV2012Red><rdf:Seq><rdf:li>0, 0</rdf:li>"
                                      "<rdf:li>128, 140</rdf:li><rdf:li>255, 255</rdf:li></rdf:Seq></crs:ToneCurvePV2012Red></rdf:Description></rdf:RDF></x:xmpmeta>";
            const auto loaded = loadCameraRawXmp(preset, img::CameraRaw{}, &ignored, nullptr);
            QVERIFY(loaded.has_value());
            QCOMPARE(loaded->exposure, 0.05f);
            QCOMPARE(loaded->tint, 10.0f);
            QCOMPARE(loaded->dehaze, 12.0f);
            QCOMPARE(loaded->pointCurveRed.size(), size_t(3));
            QCOMPARE(ignored, QStringList{QStringLiteral("VignetteAmount")});
            QVERIFY(!loadCameraRawXmp("pas du xml", img::CameraRaw{}, nullptr, nullptr));
            // Un réglage sans équivalent n'est signalé que s'il change l'image (PhotoCraft #28641, #28623)
            const auto named = [](const char* attributes) {
                QStringList out;
                const QByteArray xmp = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                                       "<rdf:Description xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\" crs:Exposure2012=\"+1.00\" " + QByteArray(attributes) +
                                       "/></rdf:RDF></x:xmpmeta>";
                return loadCameraRawXmp(xmp, img::CameraRaw{}, &out, nullptr) ? out.join(QLatin1Char(' ')) : QStringLiteral("illisible");
            };
            for (const char* quiet : {R"(crs:Glow="0" crs:GlowRange="50" crs:GlowSpread="50" crs:ColorNoiseReductionSmoothness="50")",
                                      R"(crs:ColorNoiseReduction="25" crs:ColorNoiseReductionSmoothness="50")",
                                      R"(crs:GlowWarmth="+20" crs:GlowStyle="2" crs:GlowDirection="90" crs:GlowSoftness="70")",
                                      R"(crs:ColorNoiseReductionSmoothness="80" crs:ColorNoiseReduction="0")", R"(crs:CurveRefineSaturation="100")"})
                QCOMPARE(named(quiet), QString());
            for (const auto& [attributes, names] : {std::pair{R"(crs:Glow="30" crs:GlowRange="50" crs:GlowSpread="80")", "Glow GlowRange GlowSpread"},
                                                    {R"(crs:GlowRange="80" crs:Glow="unreadable")", "Glow GlowRange"},
                                                    {R"(crs:Glow="0" crs:GlowUnknown="1")", "GlowUnknown"},
                                                    {R"(crs:Glow="0" crs:GlowRange="wide")", "GlowRange"},
                                                    {R"(crs:ColorNoiseReduction="0" crs:ColorNoiseReductionSmoothness="soft")", "ColorNoiseReductionSmoothness"},
                                                    {R"(crs:ColorNoiseReductionSmoothness="80" crs:ColorNoiseReduction="25")", "ColorNoiseReductionSmoothness"},
                                                    {R"(crs:ColorNoiseReductionSmoothness="0" crs:ColorNoiseReduction="25")", "ColorNoiseReductionSmoothness"},
                                                    {R"(crs:CurveRefineSaturation="0")", "CurveRefineSaturation"}})
                QCOMPARE(named(attributes), QString::fromLatin1(names));
            // Auto règle le panneau Lumière
            d->resetToDefault();
            d->findChild<QPushButton*>(QStringLiteral("crAuto"))->click();
            QVERIFY(!d->settings().isIdentity());
            d->resetToDefault();
            d->findChild<QDoubleSpinBox*>(QStringLiteral("cr_exposure"))->setValue(1);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QStringLiteral("/camera-raw.png"));
            checked = true;
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        timer->start(20);
        cmd->trigger();
        QVERIFY(checked);
        QVERIFY(s->doc().layer(0).pixels.pixel(100, 60).g > before + 20);
        QCOMPARE(s->doc().layer(0).pixels.pixel(100, 60).a, uint8_t(255));
        s->undo();
        QCOMPARE(int(s->doc().layer(0).pixels.pixel(100, 60).g), before);
    }

    void smartLensCorrection()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString key = QStringLiteral("lens/recentProfiles");
        const auto initial = QSettings().value(key);
        const auto restore = qScopeGuard([&] {
            if (initial.isValid()) QSettings().setValue(key, initial);
            else QSettings().remove(key);
        });
        QStringList files;
        for (const auto& maker : {QStringLiteral("Alpha"), QStringLiteral("Bravo")}) {
            QFile file(dir.filePath(maker + ".lcp"));
            const auto xml = QStringLiteral(R"(<CameraProfiles><Description Make="%1" Model="%1 120" Lens="%1 40 mm"
                LensPrettyName="Objectif %1" FocalLength="40"><PerspectiveModel FocalLengthX="0.8" FocalLengthY="0.8"
                RadialDistortParam1="-0.22"/></Description></CameraProfiles>)").arg(maker).toUtf8();
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(xml) == xml.size());
            files << file.fileName();
        }
        QSettings().setValue(key, files);
        MainWindow w;
        w.show();
        auto* s = w.newDocument(120, 80, false)->session();
        s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {120, 60, 35, 255});
        s->notifyPixels(QRect(0, 0, 120, 80));
        s->commit(QStringLiteral("Photo"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        auto* cmd = w.command(QStringLiteral("filter.lensCorrection"));
        QTRY_VERIFY(cmd->isEnabled());
        bool configured = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = currentLensDialog();
            if (!dlg) return;
            const auto close = qScopeGuard([&] { if (configured) dlg->accept(); else dlg->reject(); });
            auto* a = dlg->findChild<QComboBox*>("lensExif0");
            auto* b = dlg->findChild<QComboBox*>("lensExif1");
            auto* c = dlg->findChild<QComboBox*>("lensExif2");
            auto* list = dlg->findChild<QListWidget*>("lensProfiles");
            QVERIFY(a && b && c && list);
            a->setCurrentText("Bravo");
            QCOMPARE(b->count(), 2);
            QCOMPARE(b->itemText(1), QStringLiteral("Bravo 120"));
            b->setCurrentIndex(1);
            c->setCurrentIndex(1);
            QCOMPARE(c->currentText(), QStringLiteral("Bravo 40 mm"));
            int visible = 0;
            for (int i = 1; i < list->count(); ++i)
                if (!list->item(i)->isHidden()) {
                    ++visible;
                    list->setCurrentRow(i);
                }
            QCOMPARE(visible, 1);
            QVERIFY(currentLensSettings().profile && currentLensSettings().profile->make == "Bravo");
            // Une calibration enregistrée sur une autre photo ne change pas les EXIF des autres profils.
            const auto capture = [] { return QJsonDocument::fromJson(QByteArray::fromStdString(captureLensCorrection()).mid(2)).object(); };
            const auto original = capture();
            auto saved = original;
            saved["focal"] = 127;
            QVERIFY(restoreLensCorrection({"l:" + QJsonDocument(saved).toJson(QJsonDocument::Compact).toStdString()}));
            QCOMPARE(capture()["focal"].toDouble(), 127.);
            const auto alpha = list->findItems("Objectif Alpha", Qt::MatchExactly);
            QCOMPARE(alpha.size(), 1);
            a->setCurrentIndex(0);
            list->setCurrentItem(alpha.first());
            QCOMPARE(capture()["focal"].toDouble(), original["focal"].toDouble());
            QVERIFY(restoreLensCorrection({"l:" + QJsonDocument(original).toJson(QJsonDocument::Compact).toStdString()}));
            auto* dial = dlg->findChild<QWidget*>("lensAngleDial");
            QVERIFY(dial);
            dlg->findChild<QDoubleSpinBox*>("lensAngle")->setValue(35);
            QTest::keyClick(dial, Qt::Key_Up);
            QCOMPARE(currentLensSettings().angle, 34.);
            dlg->findChild<QCheckBox*>("lensAutoScale")->setChecked(false);
            configured = true;
        });
        cmd->trigger();
        QVERIFY(configured);
        const auto smart = s->doc().activeLayer()->smart;
        QVERIFY(smart && smart->filters.size() == 1 && smart->filters[0].fn);
        QCOMPARE(smart->filters[0].command, std::string("filter.lensCorrection"));
        const auto expected = s->render();
        QVERIFY(expected.pixelColor(0, 0).alpha() < 255);
        QString error;
        const auto path = dir.filePath("corrige.imagine");
        QVERIFY2(s->writeNative(path, error), qPrintable(error));
        for (const auto& file : files) QVERIFY(QFile::remove(file));
        QVERIFY(w.openFile(path));
        auto* back = w.currentSession();
        QVERIFY(back && back != s);
        const auto sm = back->doc().activeLayer()->smart;
        QVERIFY(sm && sm->filters.size() == 1 && sm->filters[0].fn);
        w.command(QStringLiteral("layer.smartFilter.disableSmartFilters"))->trigger();
        QVERIFY(back->render() != expected);
        w.command(QStringLiteral("layer.smartFilter.disableSmartFilters"))->trigger();
        QCOMPARE(back->render(), expected);
        bool edited = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = currentLensDialog();
            if (!dlg) return;
            const auto close = qScopeGuard([&] { if (edited) dlg->accept(); else dlg->reject(); });
            const auto lc = currentLensSettings();
            QVERIFY(lc.profile && lc.profile->make == "Bravo");
            QCOMPARE(lc.angle, 34.);
            const auto input = back->filterInput();
            QVERIFY(input && input->pixelAt(0, 0).a == 255);
            dlg->findChild<QDoubleSpinBox*>("lensAngle")->setValue(-7);
            edited = true;
        });
        w.editSmartFilter(back->doc().active(), 0);
        QVERIFY(edited && back->doc().activeLayer()->smart->filters.size() == 1);
        QVERIFY(back->render() != expected);
        back->undo();
        QCOMPARE(back->render(), expected);
        QVERIFY(!recordedLensCorrection({"l:{}"}));
    }

    void lensCorrection()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 200, 120}, {200, 40, 40, 255});
        QAction* cmd = w.command(QStringLiteral("filter.lensCorrection"));
        QVERIFY(cmd->isEnabled());
        QCOMPARE(cmd->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+R")));
        bool checked = false;
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, timer, [&, timer] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d || d->objectName() != QLatin1String("lensDialog")) return;
            timer->stop();
            timer->deleteLater();
            QCOMPARE(currentLensDialog(), d);
            auto* presets = d->findChild<QToolButton*>("lensPresetMenu");
            QVERIFY(presets && presets->menu() && presets->menu()->actions().size() == 2);
            auto* view = d->findChild<QWidget*>(QStringLiteral("lensView"));
            QVERIFY(view);
            QVERIFY(d->findChild<QToolButton*>(QStringLiteral("lensRemoveDistortionTool"))->isChecked());
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("lensEdge"))->currentText(), QStringLiteral("Transparence"));
            QVERIFY(currentLensSettings().identity());
            const double scale = std::min({(view->width() - 20) / 200.0, (view->height() - 20) / 120.0, 1.0});
            const QPointF origin((view->width() - 200 * scale) / 2, (view->height() - 120 * scale) / 2);
            const auto at = [&](double x, double y) { return (origin + QPointF(x, y) * scale).toPoint(); };
            // Outil Suppression de la déformation : tirer vers l'extérieur augmente la valeur
            QTest::mousePress(view, Qt::LeftButton, {}, at(150, 60));
            QTest::mouseMove(view, at(170, 60));
            QTest::mouseRelease(view, Qt::LeftButton, {}, at(170, 60));
            const double expected = 20 / (std::hypot(200.0, 120.0) / 2) * 100;
            QVERIFY(std::abs(currentLensSettings().distortion - expected) < 2);
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("lensSettings"))->currentIndex(), 2); // Personnalisé
            // Outil Redressement : la ligne tracée devient horizontale
            d->findChild<QToolButton*>(QStringLiteral("lensStraightenTool"))->click();
            QTest::mousePress(view, Qt::LeftButton, {}, at(20, 50));
            QTest::mouseMove(view, at(100, 55));
            QTest::mouseRelease(view, Qt::LeftButton, {}, at(180, 60));
            const double want = -std::atan2((at(180, 60).y() - at(20, 50).y()) / scale, (at(180, 60).x() - at(20, 50).x()) / scale) * 180 / std::numbers::pi;
            QVERIFY(std::abs(d->findChild<QDoubleSpinBox*>(QStringLiteral("lensAngle"))->value() - want) < 0.05);
            // Par défaut remet tout à zéro ; puis une correction de barillet sans mise à l'échelle auto vide le milieu des côtés
            auto* settings = d->findChild<QComboBox*>(QStringLiteral("lensSettings"));
            settings->setCurrentIndex(0);
            emit settings->activated(0);
            QVERIFY(currentLensSettings().identity());
            d->findChild<QCheckBox*>(QStringLiteral("lensAutoScale"))->setChecked(false);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("lensDistortion"))->setValue(60);
            QCOMPARE(currentLensSettings().scale, 100.0);
            if (const char* dir = std::getenv("IMAGINE_CAPTURES")) {
                d->findChild<QCheckBox*>(QStringLiteral("lensShowGrid"))->setChecked(true);
                d->grab().save(QStringLiteral("%1/correction-objectif.png").arg(QLatin1String(dir)));
                d->findChild<QCheckBox*>(QStringLiteral("lensShowGrid"))->setChecked(false);
            }
            // Avec la mise à l'échelle auto, l'image s'agrandit pour cacher les vides
            d->findChild<QCheckBox*>(QStringLiteral("lensAutoScale"))->setChecked(true);
            QVERIFY(currentLensSettings().scale > 100);
            d->findChild<QCheckBox*>(QStringLiteral("lensAutoScale"))->setChecked(false);
            // Un profil générique s'ajoute aux réglages
            d->findChild<QListWidget*>(QStringLiteral("lensProfiles"))->setCurrentRow(2);
            QVERIFY(currentLensSettings().profile.has_value());
            d->findChild<QListWidget*>(QStringLiteral("lensProfiles"))->setCurrentRow(0);
            checked = true;
            d->accept();
        });
        timer->start(20);
        cmd->trigger();
        QVERIFY(checked);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Correction de l'objectif"));
        QVERIFY(s->doc().activeLayer()->pixelAt(100, 0).a < 10); // les coins restent en place, le milieu des côtés rentre
        QCOMPARE(s->doc().activeLayer()->pixelAt(100, 60).a, 255);
        QVERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
    }

    // Correction de l'objectif change l'arrière-plan en calque, quel que soit le contour, et le Dernier filtre aussi (PhotoCraft
    // #30704, #30705)
    void lensCorrectionBackground()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto correct = [&](int edge) {
            QTimer::singleShot(0, &w, [edge] {
                QDialog* d = currentLensDialog();
                if (!d) return;
                const auto close = qScopeGuard([d] { d->accept(); });
                d->findChild<QCheckBox*>(QStringLiteral("lensAutoScale"))->setChecked(false);
                d->findChild<QDoubleSpinBox*>(QStringLiteral("lensDistortion"))->setValue(60);
                d->findChild<QComboBox*>(QStringLiteral("lensEdge"))->setCurrentIndex(edge);
            });
            w.command(QStringLiteral("filter.lensCorrection"))->trigger();
        };
        const auto floating = [](Session* s) {
            const img::Layer& l = s->doc().layer(0);
            return !l.background && l.locks == 0 && QString::fromStdString(l.name) == QStringLiteral("Calque 0");
        };
        for (int edge = 0; edge < 4; ++edge) {
            Session* s = w.newDocument(60, 40, true)->session();
            QVERIFY(s->doc().layer(0).background);
            const int step = s->history().index();
            correct(edge);
            QVERIFY(floating(s) && s->history().index() == step + 1);
            QCOMPARE(s->doc().layer(0).pixelAt(30, 0).a < 10, edge == 1); // Transparence : le milieu des côtés se vide
            s->undo();
            QVERIFY(s->doc().layer(0).background);
        }
        Session* s = w.newDocument(60, 40, true)->session();
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QVERIFY(floating(s));
    }

    // Translation : la zone libérée prend la couleur d'arrière-plan sur l'Arrière-plan, se vide ailleurs même si les pixels
    // transparents sont verrouillés, et le Dernier filtre suit le calque et la couleur du moment (PhotoCraft #31290, #31292)
    void offsetUndefinedAreas()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTimer::singleShot(0, &w, [] {
            auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(box);
            const auto close = qScopeGuard([box] { box->accept(); });
            box->findChildren<QSpinBox*>().at(0)->setValue(5);
            box->findChildren<QSpinBox*>().at(1)->setValue(0);
            QCOMPARE(box->findChildren<QRadioButton*>().first()->text(), QStringLiteral("Définir comme arrière-plan"));
            box->findChildren<QRadioButton*>().first()->setChecked(true);
        });
        Session* s = w.newDocument(20, 10, true)->session();
        w.tools().background = QColor(255, 0, 0);
        w.command(QStringLiteral("filter.other.offset"))->trigger();
        QCOMPARE(s->doc().layer(0).pixelAt(2, 5), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(s->doc().layer(0).pixelAt(7, 5), (img::Rgba8{255, 255, 255, 255}));
        w.tools().background = QColor(0, 0, 255);
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(s->doc().layer(0).pixelAt(2, 5), (img::Rgba8{0, 0, 255, 255}));
        QCOMPARE(s->doc().layer(0).pixelAt(7, 5), (img::Rgba8{255, 0, 0, 255}));
        s = w.newDocument(20, 10, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 20, 10}, {0, 200, 0, 255});
        s->doc().layer(0).locks = img::LockTransparency;
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(int(s->doc().layer(0).pixelAt(2, 5).a), 0);
        QCOMPARE(s->doc().layer(0).pixelAt(7, 5), (img::Rgba8{0, 200, 0, 255}));
        for (const char* key : {"offsetH", "offsetV", "offsetUndefined"}) QSettings().remove(QStringLiteral("filter/") + QLatin1String(key));
    }

    // Mezzo-tinto : un trait entre les points, les traits et les barres, sans changer les rangs relevés (PhotoCraft #30877)
    void mezzotintSeparators()
    {
        MainWindow w;
        img::Document& d = w.newDocument(20, 20, false)->session()->doc();
        const auto choose = [&](const char* command, int row, int before) {
            QTimer::singleShot(0, &w, [row, before] {
                auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(box);
                const auto close = qScopeGuard([box] { box->accept(); });
                QComboBox* type = nullptr;
                for (auto* c : box->findChildren<QComboBox*>())
                    if (c->itemText(0) == QStringLiteral("Points fins")) type = c;
                QVERIFY(type);
                QCOMPARE(type->count(), 12);
                for (int i = 0; i < type->count(); ++i) QCOMPARE(type->itemText(i).isEmpty(), i == 4 || i == 8);
                if (before >= 0) QCOMPARE(type->currentIndex(), before);
                type->setCurrentIndex(row);
            });
            w.command(QLatin1String(command))->trigger();
        };
        choose("layer.newFilterLayer.pixelate.mezzotint", 9, -1);
        QVERIFY(d.layer(1).filterLayer && d.layer(1).filterLayer->params[0] == 7); // Barres courtes
        choose("layer.layerContentOptions", 5, 9);
        QCOMPARE(d.layer(1).filterLayer->params[0], 4.f); // Traits courts
    }

    // Edition › Remplissage d'après le contenu… : l'espace de travail de PhotoCraft
    void variablesAndDataSets()
    {
        for (const char* k : {"importPath", "importEncoding", "firstColumn", "replace", "exportFolder", "exportNaming", "exportUpper", "exportWindows", "exportMac", "exportUnix"})
            QSettings().remove(QStringLiteral("dataSets/") + QLatin1String(k));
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
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // Une image de remplacement 10 × 10 bleue
        const QString bluePath = dir.filePath(QStringLiteral("bleu.png"));
        {
            QImage blue(10, 10, QImage::Format_ARGB32);
            blue.fill(Qt::blue);
            QVERIFY(blue.save(bluePath));
        }
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        s->addLayer();
        const int photo = s->doc().active();
        s->doc().layer(photo).name = "Photo";
        s->doc().layer(photo).pixels.fillRect({20 - s->doc().layer(photo).x, 10 - s->doc().layer(photo).y, 40, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peinture"));
        img::TextContent t;
        t.text = "Ancien";
        t.size = 20;
        t.m = {1, 0, 0, 1, 20, 100};
        const int title = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const uint64_t photoUid = s->doc().layer(photo).uid, titleUid = s->doc().layer(title).uid;
        const auto layerOf = [&](uint64_t uid) -> img::Layer& {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).uid == uid) return s->doc().layer(i);
            return s->doc().layer(0);
        };
        QAction* define = w.command(QStringLiteral("image.variables.define"));
        QAction* sets = w.command(QStringLiteral("image.variables.dataSets"));
        QAction* apply = w.command(QStringLiteral("image.applyDataSet"));
        QAction* import = w.command(QStringLiteral("file.import.variableDataSets"));
        QAction* exportCmd = w.command(QStringLiteral("file.export.dataSetsAsFiles"));
        QTRY_VERIFY(define->isEnabled() && sets->isEnabled());
        QVERIFY(!apply->isEnabled() && !import->isEnabled() && !exportCmd->isEnabled());
        int states = s->history().count();

        // Définir : le texte du calque Titre, la visibilité et les pixels du calque Photo
        bool seen = false;
        whenDialog(QStringLiteral("Variables"), [&](QDialog* box) {
            auto* d = static_cast<VariablesDialog*>(box);
            seen = true;
            QCOMPARE(d->page(), VariablesDialog::Page::Define);
            d->selectLayer(title);
            QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("variablesText"))->isVisibleTo(d));
            QVERIFY(!d->findChild<QCheckBox*>(QStringLiteral("variablesPixels"))->isVisibleTo(d));
            d->setKind(img::VarKind::Text, true);
            QCOMPARE(d->state().defs.size(), size_t(1));
            QCOMPARE(d->state().defs[0].name, std::string("var1"));
            d->setName(img::VarKind::Text, QStringLiteral("Titre"));
            d->selectLayer(photo);
            QVERIFY(!d->findChild<QCheckBox*>(QStringLiteral("variablesText"))->isVisibleTo(d));
            d->setKind(img::VarKind::Visibility, true);
            d->setName(img::VarKind::Visibility, QStringLiteral("Titre"));
            QVERIFY(!d->problem().isEmpty()); // nom déjà pris
            QVERIFY(!d->findChild<QPushButton*>(QStringLiteral("variablesOk"))->isEnabled());
            d->setName(img::VarKind::Visibility, QStringLiteral("Vu"));
            QVERIFY(d->problem().isEmpty());
            d->setKind(img::VarKind::Pixels, true);
            d->setName(img::VarKind::Pixels, QStringLiteral("Img"));
            d->findChild<QComboBox*>(QStringLiteral("variablesMethod"))->setCurrentIndex(1); // Remplir
            d->findChild<QRadioButton*>(QStringLiteral("variablesAlign0"))->click();
            d->findChild<QCheckBox*>(QStringLiteral("variablesClip"))->setChecked(true);
            // Ensembles de données : un nouvel ensemble prend les valeurs du document
            d->setPage(VariablesDialog::Page::DataSets);
            d->newSet();
            QCOMPARE(d->state().dataSets.size(), size_t(1));
            QCOMPARE(d->state().dataSets[0].name, std::string("Ensemble de données 1"));
            QCOMPARE(d->state().dataSets[0].get("Titre")->text, std::string("Ancien"));
            QVERIFY(d->state().dataSets[0].get("Vu")->visible);
            d->setValue(QStringLiteral("Titre"), QStringLiteral("Bonjour"));
            d->setValue(QStringLiteral("Img"), bluePath);
            d->newSet();
            d->setSetName(QStringLiteral("Second"));
            d->setValue(QStringLiteral("Titre"), QStringLiteral("Deux"));
            d->setValue(QStringLiteral("Vu"), false);
            d->setValue(QStringLiteral("Img"), bluePath);
            {
                // La table : triée par nom, la première ligne d'un texte, un chemin abrégé (PhotoCraft)
                auto* table = d->findChild<QTreeWidget*>(QStringLiteral("variablesTable"));
                QCOMPARE(table->topLevelItemCount(), 3);
                const auto column = [table](int c) {
                    QStringList out;
                    for (int r = 0; r < table->topLevelItemCount(); ++r) out << table->topLevelItem(r)->text(c);
                    return out;
                };
                QCOMPARE(column(0), (QStringList{"Img", "Titre", "Vu"}));
                QCOMPARE(column(1), (QStringList{QStringLiteral("/.../") + QFileInfo(bluePath).fileName(), "Deux", "Invisible"}));
                table->header()->setSortIndicator(0, Qt::DescendingOrder);
                QCOMPARE(column(0), (QStringList{"Vu", "Titre", "Img"}));
                d->setValue(QStringLiteral("Titre"), QStringLiteral("Zut\nsuite"));
                QCOMPARE(column(1).at(1), QStringLiteral("Zut"));
                d->setValue(QStringLiteral("Titre"), QStringLiteral("Deux"));
                QCOMPARE(column(0), (QStringList{"Vu", "Titre", "Img"}));
                table->header()->setSortIndicator(0, Qt::AscendingOrder);
            }
            if (const QString cap = qEnvironmentVariable("IMAGINE_CAPTURES"); !cap.isEmpty()) {
                d->grab().save(cap + QStringLiteral("/variables-ensembles.png"));
                d->setPage(VariablesDialog::Page::Define);
                d->grab().save(cap + QStringLiteral("/variables-definir.png"));
            }
            d->accept();
        });
        define->trigger();
        QVERIFY(seen);
        const img::Variables& v = s->doc().variables;
        QCOMPARE(v.defs.size(), size_t(3));
        QVERIFY(v.def("Titre") && v.def("Titre")->layer == titleUid && v.def("Titre")->kind == img::VarKind::Text);
        QVERIFY(v.def("Img") && v.def("Img")->method == img::PixelMethod::Fill && v.def("Img")->align == 0 && v.def("Img")->clip);
        QCOMPARE(v.dataSets.size(), size_t(2));
        // Un seul état, que Annuler reprend et qu'un état antérieur ne perd plus (PhotoCraft, #26723)
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier les variables"));
        {
            const img::Variables kept = s->doc().variables;
            s->undo();
            QVERIFY(s->doc().variables.defs.empty());
            s->redo();
            QVERIFY(s->doc().variables == kept);
            // OK sans changement ajoute aussi son état ; Appliquer (sans l'option) n'en ajoute pas
            s->setVariables(kept);
            QCOMPARE(s->history().count(), states + 1);
            s->setVariables(kept, true);
            QCOMPARE(s->history().count(), states + 2);
        }
        states = s->history().count();
        QTRY_VERIFY(apply->isEnabled() && import->isEnabled() && exportCmd->isEnabled());

        // Appliquer l'ensemble de données : l'aperçu ne fait pas d'état, Appliquer en fait un
        seen = false;
        whenDialog(QStringLiteral("Appliquer l'ensemble de données"), [&](QDialog* box) {
            auto* d = static_cast<ApplyDataSetDialog*>(box);
            seen = true;
            QCOMPARE(d->findChild<QListWidget*>(QStringLiteral("applyDataSetList"))->count(), 2);
            d->select(1);
            d->setPreview(true);
            QVERIFY(!layerOf(photoUid).visible);
            QCOMPARE(QString::fromStdString(layerOf(titleUid).text->text), QStringLiteral("Deux"));
            QCOMPARE(s->history().count(), states);
            d->setPreview(false);
            QVERIFY(layerOf(photoUid).visible);
            QCOMPARE(QString::fromStdString(layerOf(titleUid).text->text), QStringLiteral("Ancien"));
            d->setPreview(true);
            d->accept();
        });
        apply->trigger();
        QVERIFY(seen);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Appliquer l'ensemble de données"));
        QVERIFY(!layerOf(photoUid).visible);
        QCOMPARE(QString::fromStdString(layerOf(titleUid).text->text), QStringLiteral("Deux"));
        // Remplir, en haut à gauche, écrêté : le bleu couvre le cadre 20,10 40 × 20
        QCOMPARE(img::contentBounds(layerOf(photoUid)), (img::Rect{20, 10, 40, 20}));
        QCOMPARE(layerOf(photoUid).pixelAt(30, 20), (img::Rgba8{0, 0, 255, 255}));
        QCOMPARE(s->doc().variables.active, 1);
        s->undo();
        QVERIFY(layerOf(photoUid).visible);
        QCOMPARE(QString::fromStdString(layerOf(titleUid).text->text), QStringLiteral("Ancien"));
        // Un fichier introuvable : rien n'est appliqué, l'essai reste un état, avec l'alerte
        {
            QString error;
            const auto missing = [](const std::string&) {
                img::LoadedImage got;
                got.missing = true;
                return got;
            };
            const int before = s->history().index();
            QVERIFY(!s->applyDataSet(0, missing, error));
            QVERIFY(error.startsWith(QStringLiteral("Impossible d'appliquer l'ensemble de données, car le fichier de remplacement est introuvable.")));
            QCOMPARE(s->history().index(), before + 1);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Appliquer l'ensemble de données"));
            QCOMPARE(QString::fromStdString(layerOf(titleUid).text->text), QStringLiteral("Ancien"));
            s->undo();
        }

        // Importer : un fichier à tabulations, noms d'après la première colonne, ajoutés à la suite
        const QString csv = dir.filePath(QStringLiteral("donnees.txt"));
        {
            QFile f(csv);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("Nom\tTitre\tVu\tImg\nTrois\tCaf\xE9\tfalse\tbleu.png\n"); // ISO Latin 1
        }
        seen = false;
        whenDialog(QStringLiteral("Importer un ensemble de données"), [&](QDialog* box) {
            auto* d = static_cast<ImportDataSetDialog*>(box);
            seen = true;
            QVERIFY(!d->findChild<QPushButton*>(QStringLiteral("importDataSetOk"))->isEnabled());
            d->setPath(csv);
            QVERIFY(d->findChild<QPushButton*>(QStringLiteral("importDataSetOk"))->isEnabled());
            d->setOptions(true, false);
            d->accept();
        });
        // « Nom » n'est ni une variable ni « DataSet » : une colonne de trop, refusée avec l'alerte qui le dit
        QString alert;
        auto* alertTimer = new QTimer(&w);
        QObject::connect(alertTimer, &QTimer::timeout, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                alert = box->text();
                box->accept();
            }
        });
        alertTimer->start(10);
        import->trigger();
        QVERIFY(seen);
        QTRY_VERIFY(!alert.isEmpty());
        QVERIFY2(alert.contains(QStringLiteral("trop de noms")), qPrintable(alert));
        QCOMPARE(s->doc().variables.dataSets.size(), size_t(2));
        {
            QFile f(csv);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("DataSet\tTitre\tVu\tImg\nTrois\tCaf\xE9\tfalse\tbleu.png\n");
        }
        whenDialog(QStringLiteral("Importer un ensemble de données"), [&](QDialog* box) {
            auto* d = static_cast<ImportDataSetDialog*>(box);
            QCOMPARE(d->path(), csv); // gardé de la fois précédente
            QVERIFY(d->options().firstColumnNames && !d->options().replace);
            d->accept();
        });
        const int beforeImport = s->history().index();
        import->trigger();
        QCOMPARE(s->doc().variables.dataSets.size(), size_t(3));
        QCOMPARE(s->doc().variables.dataSets[2].name, std::string("Trois"));
        QCOMPARE(QString::fromStdString(s->doc().variables.dataSets[2].get("Titre")->text), QStringLiteral("Café"));
        QCOMPARE(s->history().index(), beforeImport + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Importer les ensembles de données"));
        alertTimer->stop();

        // Exporter : un PSD par ensemble ; le document ne change pas (l'image relative se lit dans le dossier du
        // document : le document est d'abord enregistré dans le dossier temporaire)
        {
            QString error;
            const QString model = dir.filePath(QStringLiteral("modele.imagine"));
            QVERIFY(s->writeNative(model, error));
            s->markSaved(model);
        }
        const QString out = dir.filePath(QStringLiteral("sortie"));
        whenDialog(QStringLiteral("Exporter les ensembles de données sous forme de fichiers"), [&](QDialog* box) {
            auto* d = static_cast<ExportDataSetsDialog*>(box);
            d->setFolder(out);
            d->setNaming(QStringLiteral("{document} {name}"), false, false, false, true);
            d->accept();
        });
        const int beforeExport = s->history().index();
        exportCmd->trigger();
        QStringList files = QDir(out).entryList(QDir::Files, QDir::Name);
        QCOMPARE(files, (QStringList{QStringLiteral("modele-Ensemble-de-données-1.psd"), QStringLiteral("modele-Second.psd"), QStringLiteral("modele-Trois.psd")}));
        QCOMPARE(s->history().index(), beforeExport);
        QVERIFY(layerOf(photoUid).visible);
        QCOMPARE(QString::fromStdString(layerOf(titleUid).text->text), QStringLiteral("Ancien"));
        {
            img::Document second;
            QString error;
            QVERIFY(psdfiles::read(QDir(out).filePath(QStringLiteral("modele-Second.psd")), second, error));
            bool hidden = false, deux = false;
            for (int i = 0; i < second.layerCount(); ++i) {
                if (second.layer(i).name == "Photo") hidden = !second.layer(i).visible;
                if (second.layer(i).text && second.layer(i).text->text == "Deux") deux = true;
            }
            QVERIFY(hidden && deux);
        }
    }

    void matchFont()
    {
        // La boîte : coins, côtés, intérieur ; un côté tiré au-delà de l'autre s'arrête à 6 pixels
        const QRectF b(10, 10, 100, 50);
        QCOMPARE(CanvasWidget::editBoxPart(b, {10, 10}, 3), 6);
        QCOMPARE(CanvasWidget::editBoxPart(b, {110, 60}, 3), 9);
        QCOMPARE(CanvasWidget::editBoxPart(b, {10, 30}, 3), 2);
        QCOMPARE(CanvasWidget::editBoxPart(b, {60, 60}, 3), 5);
        QCOMPARE(CanvasWidget::editBoxPart(b, {60, 30}, 3), 1);
        QCOMPARE(CanvasWidget::editBoxPart(b, {200, 200}, 3), 0);
        QCOMPARE(CanvasWidget::editBoxDragged(b, 1, {5.4, -3}), QRectF(15, 7, 100, 50));
        QCOMPARE(CanvasWidget::editBoxDragged(b, 9, {10, 10}), QRectF(10, 10, 110, 60));
        QCOMPARE(CanvasWidget::editBoxDragged(b, 2, {500, 0}), QRectF(104, 10, 6, 50));
        QCOMPARE(MatchFontDialog::defaultBox(200, 100), QRectF(20, 12.5, 160, 75));

        QSettings().remove(QStringLiteral("type/favoriteFonts"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(700, 200, true);
        Session* s = canvas->session();
        const QString family = QFontInfo(QFont(QStringLiteral("DejaVu Serif"))).family();
        img::TextContent t;
        t.text = "Hamburgefonstiv";
        t.family = family.toStdString();
        t.size = 64;
        t.m = {1, 0, 0, 1, 20, 130};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const int states = s->history().count();
        QAction* cmd = w.command(QStringLiteral("type.matchFont"));
        QTRY_VERIFY(cmd->isEnabled());
        cmd->trigger();
        MatchFontDialog* d = currentMatchFontDialog();
        QVERIFY(d && d->isVisible());
        QCOMPARE(canvas->editBox().value(), MatchFontDialog::defaultBox(700, 200));
        QVERIFY(!d->searched());
        QVERIFY(!d->findChild<QPushButton*>(QStringLiteral("matchFontOk"))->isEnabled());
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QStringLiteral("/correspondance-police-0.png"));
        // La boîte autour du texte, puis la recherche
        d->setBox(QRectF(10, 40, 680, 120));
        d->waitSearch();
        QVERIFY(d->searched());
        QVERIFY(!d->rows().empty() && d->rows().size() <= img::matchfont::kMaxMatches);
        QVERIFY(d->findChild<QPushButton*>(QStringLiteral("matchFontOk"))->isEnabled());
        QVERIFY(!d->findChild<QLabel*>(QStringLiteral("matchFontNotFound"))->isVisible());
        // Le coin bas droit tiré à la souris : la boîte suit, le coin opposé reste, et la recherche reprend
        {
            const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
            const QPoint from = at(690, 160), to = from + QPoint(-30, -20);
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
            const QRectF moved = canvas->editBox().value();
            QCOMPARE(moved.topLeft(), QPointF(10, 40));
            QVERIFY(moved.right() < 690 && moved.bottom() < 160);
            QVERIFY(d->searching());
            d->waitSearch();
            QCOMPARE(d->box(), moved);
            QCOMPARE(s->history().count(), states); // l'appui est pour la boîte, pas pour l'outil
        }
        QStringList families;
        for (const auto& r : d->rows()) families << r.family;
        QVERIFY2(families.contains(family), qPrintable(families.join(u", ")));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QStringLiteral("/correspondance-police.png"));
        // Une ligne : aperçu sur le calque de texte, sans état d'historique ; Annuler le retire
        const int other = [&] {
            for (size_t i = 0; i < d->rows().size(); ++i)
                if (d->rows()[i].family != family) return static_cast<int>(i);
            return -1;
        }();
        QVERIFY(other >= 0);
        const QString otherFamily = d->rows()[static_cast<size_t>(other)].family;
        d->select(other);
        QVERIFY(d->previewing());
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->family), otherFamily);
        QCOMPARE(s->history().count(), states);
        // L'étoile : une famille favorite, gardée dans les réglages
        // Chaque étoile est un interrupteur au nom de sa police (PhotoCraft #29862)
        const auto star = [&] { return d->findChild<QToolButton*>(QStringLiteral("matchFontStar%1").arg(other)); };
        QVERIFY(star() && star()->isCheckable() && !star()->isChecked() && star()->width() >= 24 && star()->height() >= 24);
        QCOMPARE(star()->accessibleName(), QStringLiteral("Favori : ") + d->rows()[static_cast<size_t>(other)].name);
        QCOMPARE(star()->toolTip(), star()->accessibleName());
        star()->click();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(star() && star()->isChecked());
        QVERIFY(d->rows()[static_cast<size_t>(other)].favorite);
        QVERIFY(QSettings().value(QStringLiteral("type/favoriteFonts")).toStringList().contains(otherFamily));
        // Favorites seulement : la recherche ne garde que cette famille
        d->findChild<QCheckBox*>(QStringLiteral("matchFontFavorites"))->setChecked(true);
        d->waitSearch();
        QVERIFY(!d->rows().empty());
        for (const auto& r : d->rows()) QCOMPARE(r.family, otherFamily);
        d->setFavoritesOnly(false);
        d->waitSearch();
        for (size_t i = 0; i < d->rows().size(); ++i)
            if (d->rows()[i].family == otherFamily) {
                d->toggleFavorite(static_cast<int>(i));
                QVERIFY(!d->rows()[i].favorite);
                break;
            }
        d->reject();
        QVERIFY(!currentMatchFontDialog());
        QVERIFY(!canvas->editBox());
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->family), family);
        QCOMPARE(s->history().count(), states);
        // Une boîte sans texte : « Impossible de trouver le texte » ; OK sans ligne ferme seulement
        cmd->trigger();
        d = currentMatchFontDialog();
        QVERIFY(d);
        d->setBox(QRectF(600, 170, 50, 20));
        d->waitSearch();
        QVERIFY(d->searched() && d->rows().empty());
        QVERIFY(d->findChild<QLabel*>(QStringLiteral("matchFontNotFound"))->isVisible());
        // L'option Japonais : une nouvelle recherche, gardée pour la fenêtre suivante
        d->setScript(MatchFontDialog::Script::Japanese);
        d->waitSearch();
        QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("matchFontScript"))->currentIndex(), 1);
        d->accept();
        QCOMPARE(s->history().count(), states);
        // OK : la police sur le calque, en un état, et pour l'outil Texte
        cmd->trigger();
        d = currentMatchFontDialog();
        QCOMPARE(d->script(), MatchFontDialog::Script::Japanese);
        d->setScript(MatchFontDialog::Script::Roman);
        d->setBox(QRectF(10, 40, 680, 120));
        d->waitSearch();
        int pick = -1;
        for (size_t i = 0; i < d->rows().size(); ++i)
            if (d->rows()[i].family == otherFamily) pick = static_cast<int>(i);
        QVERIFY(pick >= 0);
        d->select(pick);
        d->accept();
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(label(), QStringLiteral("Définir le style de caractère"));
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->family), otherFamily);
        QCOMPARE(QString::fromStdString(w.tools().textDefault.family), otherFamily);
        // Le document fermé pendant que la fenêtre est ouverte : elle se ferme avec lui
        CanvasWidget* blank = w.newDocument(100, 80, true);
        QVERIFY(blank && !blank->session()->isModified());
        cmd->trigger();
        QVERIFY(currentMatchFontDialog());
        QVERIFY(w.closeDocumentView(blank));
        QTRY_VERIFY(!currentMatchFontDialog());
        QVERIFY(!canvas->editBox());
        QSettings().remove(QStringLiteral("type/favoriteFonts"));
    }

    void contentAwareLassoEdges()
    {
        QSettings().remove(QStringLiteral("contentAwareFill"));
        MainWindow w;
        Session* s = w.newDocument(72, 60, true)->session();
        s->selectMask(img::Mask::rect(72, 60, {8, 17, 8, 8}), QStringLiteral("Sélection"));
        const int before = s->history().index();
        {
            ContentAwareFillDialog d(&w, s);
            d.show();
            QVERIFY(QTest::qWaitForWindowExposed(&d));
            d.setSampling(img::CafSampling::Rectangular);
            d.setOutput(ContentAwareFillDialog::Output::NewLayer);
            d.setTool(ContentAwareFillDialog::Tool::Lasso);
            d.setLassoMode(ContentAwareFillDialog::LassoMode::Add);
            auto* aa = d.findChild<QCheckBox*>(QStringLiteral("cafAntialias"));
            auto* feather = d.findChild<QSpinBox*>(QStringLiteral("cafFeather"));
            QVERIFY(aa && aa->isChecked() && feather && !feather->value());
            const auto draw = [&] {
                d.press({28.75, 20}, {});
                d.move({42.75, 20});
                d.move({42.75, 38});
                d.release({28.75, 38});
            };
            const auto hit = [&](int x) { return d.fillArea()[28 * 72 + x] != 0; };
            aa->setChecked(false);
            draw();
            QVERIFY(!hit(28) && hit(29));
            d.undo();
            aa->setChecked(true);
            draw();
            QVERIFY(!hit(27) && hit(28));
            d.undo();
            feather->setValue(3);
            draw();
            QVERIFY(hit(27) && !d.samplingArea()[28 * 72 + 27]);
            QCOMPARE(d.state().edits.size(), size_t(1));
            QVERIFY(d.state().edits.front().antialias && d.state().edits.front().feather == 3);
            // Changer les options ne retouche pas le geste déjà enregistré.
            aa->setChecked(false);
            feather->setValue(0);
            d.undo();
            QVERIFY(!hit(35));
            d.redo();
            QVERIFY(hit(27));
            d.waitPreview();
            QVERIFY(d.previewReady());
            QCOMPARE(s->history().index(), before);
            QVERIFY(d.apply());
            QCOMPARE(s->history().index(), before + 1);
            const auto& filled = *s->doc().activeLayer();
            const auto alpha = filled.pixelAt(27, 28).a;
            QVERIFY(alpha > 0 && alpha < 128);
            QCOMPARE(filled.pixelAt(10, 20).a, uint8_t(255));
            QCOMPARE(filled.pixelAt(60, 28).a, uint8_t(0));
            d.reject();
        }
        s->undo();
        QCOMPARE(s->doc().layerCount(), 1);
        QSettings().remove(QStringLiteral("contentAwareFill"));
    }

    void contentAwarePreviewProgress()
    {
        QSettings().remove(QStringLiteral("contentAwareFill"));
        MainWindow w;
        Session* s = w.newDocument(120, 80, true)->session();
        s->selectMask(img::Mask::rect(120, 80, {48, 28, 24, 24}), QStringLiteral("Sélection"));
        {
            ContentAwareFillDialog d(&w, s);
            d.show();
            auto* bar = d.findChild<QProgressBar*>("cafPreviewProgress");
            QVERIFY(bar && !bar->isHidden() && bar->value() == 0);
            QSignalSpy values(bar, &QProgressBar::valueChanged);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                connect(bar, &QProgressBar::valueChanged, &d, [&, dir](int p) {
                    if (p == 50) d.grab().save(dir + QStringLiteral("/remplissage-progression.png"));
                });
            d.waitPreview();
            QVERIFY(d.previewReady() && bar->isHidden());
            QVERIFY(values.size() > 2);
            QCOMPARE(bar->value(), 100);
            int previous = 0;
            for (const auto& args : values) {
                QVERIFY(args.front().toInt() > previous);
                previous = args.front().toInt();
            }
            // Ignorer les notifications en attente après changement d'option ou Appliquer.
            d.setSampling(img::CafSampling::Rectangular);
            d.setMirror(true);
            d.setMirror(false);
            QCOMPARE(bar->value(), 0);
            d.waitPreview();
            QVERIFY(d.previewReady() && bar->isHidden() && bar->value() == 100);
            d.setColorAdaptation(img::ColorAdaptation::High);
            QVERIFY(d.apply());
            d.waitPreview();
            QVERIFY(d.previewReady() && bar->isHidden() && bar->value() == 100);
            d.setSampling(img::CafSampling::Custom);
            d.waitPreview();
            QVERIFY(!d.previewReady() && bar->isHidden());
            d.reject();
        }
        QSettings().remove(QStringLiteral("contentAwareFill"));
    }

    void contentAwareFillWorkspace()
    {
        QSettings().remove(QStringLiteral("contentAwareFill"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        s->addLayer();
        // Bandes verticales sombres et claires
        img::Layer& l = *s->doc().activeLayer();
        for (int x = 0; x < 200; x += 6) {
            l.pixels.fillRect({x - l.x, -l.y, 3, 120}, {40, 40, 40, 255});
            l.pixels.fillRect({x + 3 - l.x, -l.y, 3, 120}, {220, 220, 220, 255});
        }
        emit s->pixelsChanged(QRect(0, 0, 200, 120));
        const int source = s->doc().active();
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        QAction* cmd = w.command(QStringLiteral("edit.contentAwareFill"));
        QTRY_VERIFY(!cmd->isEnabled()); // pas de sélection
        s->selectMask(img::Mask::rect(200, 120, {90, 50, 20, 20}), QStringLiteral("Sélection"));
        QTRY_VERIFY(cmd->isEnabled());
        // Calque masqué : la commande est grisée. Verrouillé lui-même, il la garde (PhotoCraft #23469) : la boîte s'ouvre, et
        // Appliquer refuse chaque sortie avec un message ; Supprimer et remplir la sélection, qui écrit dedans, est grisée
        s->doc().layer(source).visible = false;
        QVERIFY(!s->contentAwareFillUnavailable().isEmpty());
        s->doc().layer(source).visible = true;
        for (const auto lock : {img::LockPixels, img::LockAll}) {
            s->doc().layer(source).locks = lock;
            emit s->layersChanged();
            QVERIFY(cmd->isEnabled());
            QTRY_VERIFY(!w.command(QStringLiteral("edit.deleteAndFillSelection"))->isEnabled());
            QVERIFY(!s->deleteAndFillSelection());
            bool offered = false;
            w.setTool(Tool::RectMarquee);
            for (const auto& item : w.canvasContextItems(QPointF(100, 60)))
                offered = offered || (item.id == QLatin1String("edit.contentAwareFill") && item.enabled);
            QVERIFY(offered);
            const int steps = s->history().index(), layers = s->doc().layerCount();
            bool refused = false;
            QTimer::singleShot(0, &w, [&] {
                auto* d = dynamic_cast<ContentAwareFillDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { d->reject(); });
                for (auto output : {ContentAwareFillDialog::Output::Current, ContentAwareFillDialog::Output::NewLayer, ContentAwareFillDialog::Output::Duplicate}) {
                    d->setOutput(output);
                    QVERIFY(!d->apply());
                    QVERIFY(d->errorText().startsWith(QStringLiteral("Le calque est verrouillé")));
                }
                d->setOutput(ContentAwareFillDialog::Output::NewLayer);
                refused = true;
            });
            cmd->trigger();
            QVERIFY(refused);
            QCOMPARE(s->history().index(), steps);
            QCOMPARE(s->doc().layerCount(), layers);
        }
        s->doc().layer(source).locks = 0;
        emit s->layersChanged();
        QTRY_VERIFY(w.command(QStringLiteral("edit.deleteAndFillSelection"))->isEnabled());
        s->doc().layer(source).groupLocks = img::LockAll; // groupe verrouillé (PhotoCraft #20772)
        QVERIFY(!s->contentAwareFillUnavailable().isEmpty());
        s->doc().layer(source).groupLocks = 0;
        QVERIFY(s->contentAwareFillUnavailable().isEmpty());
        const auto run = [&](const std::function<void(ContentAwareFillDialog*)>& finish) {
            bool seen = false;
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, finish, &seen] {
                ContentAwareFillDialog* d = currentContentAwareFillDialog();
                if (!d || !d->isVisible()) return;
                timer->stop();
                timer->deleteLater();
                seen = true;
                d->waitPreview();
                finish(d);
                if (d->isVisible()) d->reject(); // un échec ne laisse pas l'espace ouvert
            });
            timer->start(10);
            cmd->trigger();
            return seen;
        };
        const int states = s->history().index();
        const int layers = s->doc().layerCount();
        QVERIFY(run([&](ContentAwareFillDialog* d) {
            QVERIFY(d->windowTitle().startsWith(QStringLiteral("Remplissage d'après le contenu (Calque 1, ")));
            QCOMPARE(d->tool(), ContentAwareFillDialog::Tool::Brush);
            QCOMPARE(d->state().sampling, img::CafSampling::Auto);
            QCOMPARE(d->output(), ContentAwareFillDialog::Output::NewLayer);
            QCOMPARE(d->reduction(), 1);
            QCOMPARE(std::count(d->fillArea().begin(), d->fillArea().end(), 1), 400);
            QVERIFY(d->previewReady());
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QStringLiteral("/remplissage-contenu.png"));
            QCOMPARE(d->brushSize(), 20.0); // 0,4 × √(50 × 50)
            // Touches : outils, taille de la brosse, mode
            d->handleKey(Qt::Key_L, {}, true, false);
            QCOMPARE(d->tool(), ContentAwareFillDialog::Tool::Lasso);
            d->handleKey(Qt::Key_E, {}, true, false);
            QCOMPARE(d->lassoMode(), ContentAwareFillDialog::LassoMode::Add);
            d->handleKey(Qt::Key_B, {}, true, false);
            d->handleKey(Qt::Key_BracketRight, {}, true, false);
            QCOMPARE(d->brushSize(), 25.0);
            d->handleKey(Qt::Key_BracketLeft, {}, true, false);
            QCOMPARE(d->brushSize(), 20.0);
            d->handleKey(Qt::Key_E, {}, true, false);
            QVERIFY(!d->brushAdd());
            d->handleKey(Qt::Key_E, {}, true, false);
            d->handleKey(Qt::Key_H, Qt::ControlModifier, true, false);
            QVERIFY(d->tintHidden());
            d->handleKey(Qt::Key_H, Qt::ControlModifier, true, false);
            // Lasso qui ajoute : la zone de remplissage grandit ; annulable dans l'espace seulement
            d->setTool(ContentAwareFillDialog::Tool::Lasso);
            d->press({130, 50}, {});
            d->move({150, 50});
            d->move({150, 70});
            d->release({130, 70});
            QCOMPARE(d->state().edits.size(), size_t(1));
            QVERIFY(std::count(d->fillArea().begin(), d->fillArea().end(), 1) > 700);
            d->undo();
            QCOMPARE(std::count(d->fillArea().begin(), d->fillArea().end(), 1), 400);
            d->redo();
            QCOMPARE(d->state().edits.size(), size_t(1));
            d->undo();
            // Un Lasso qui retire tout est refusé
            d->press({80, 40}, Qt::AltModifier);
            d->move({120, 40});
            d->move({120, 80});
            d->release({80, 80});
            QVERIFY(d->state().edits.empty());
            QCOMPARE(d->errorText(), QStringLiteral("La zone de remplissage est vide."));
            // Dilater de 2 pixels
            d->setExpandBy(2);
            d->expandFillArea(true);
            QCOMPARE(std::count(d->fillArea().begin(), d->fillArea().end(), 1), 24 * 24 - 12); // coins arrondis (distance euclidienne)
            d->undo();
            QVERIFY(d->errorText().isEmpty());
            // Personnalisée : l'alerte, l'image sans remplissage et l'indication ; Appliquer ne fait rien
            d->setSampling(img::CafSampling::Custom);
            auto* alert = d->findChild<QMessageBox*>(QStringLiteral("cafCustomAlert"));
            QVERIFY(alert);
            alert->accept();
            d->waitPreview();
            QVERIFY(!d->previewReady());
            QVERIFY(d->hintText().startsWith(QStringLiteral("Peignez avec la Brosse d'échantillonnage")));
            QVERIFY(!d->apply());
            QCOMPARE(s->history().index(), states);
            // Un trait de la brosse : sa zone s'échantillonne
            d->press({20, 20}, {});
            d->move({60, 20});
            d->release({60, 20});
            QCOMPARE(d->state().strokes.size(), size_t(1));
            QVERIFY(d->samplingArea()[20 * 200 + 40]);
            d->waitPreview();
            QVERIFY(d->previewReady());
            // Rectangulaire, puis Appliquer : un nouveau calque au-dessus, l'espace reste ouvert
            d->setSampling(img::CafSampling::Rectangular);
            QVERIFY(d->state().strokes.size() == 1); // la brosse reste après Personnalisée
            QVERIFY(d->apply());
            QCOMPARE(s->doc().layerCount(), layers + 1);
            QCOMPARE(s->history().index(), states + 1);
            QCOMPARE(label(), QStringLiteral("Remplissage d'après le contenu"));
            const img::Layer& added = s->doc().layer(source + 1);
            QCOMPARE(QString::fromStdString(added.name), QStringLiteral("Calque 1 copie"));
            const img::Rgba8 p = added.pixelAt(100, 60), outside = added.pixelAt(20, 20);
            QVERIFY(p.a == 255 && (p.r < 90 || p.r > 170));
            QCOMPARE(outside.a, uint8_t(0));
            QVERIFY(d->isVisible());
            // Sortie vers le calque actif : le calque d'origine est rempli
            d->setOutput(ContentAwareFillDialog::Output::Current);
            d->setColorAdaptation(img::ColorAdaptation::High);
            img::Layer& src = s->doc().layer(source);
            src.pixels.fillRect({90 - src.x, 50 - src.y, 20, 20}, {255, 0, 0, 255});
            QVERIFY(d->apply());
            const img::Rgba8 q = s->doc().layer(source).pixelAt(100, 60);
            QVERIFY(q.a == 255 && q.r == q.g && (q.r < 110 || q.r > 150));
            QCOMPARE(s->history().index(), states + 2);
            d->reject();
        }));
        QVERIFY(!currentContentAwareFillDialog());
        // Rouvert : la zone et la sortie sont mémorisées, les Paramètres de remplissage reviennent à leurs défauts
        s->doc().setActive(source);
        QVERIFY(run([&](ContentAwareFillDialog* d) {
            QCOMPARE(d->state().sampling, img::CafSampling::Rectangular);
            QCOMPARE(d->output(), ContentAwareFillDialog::Output::Current);
            QCOMPARE(d->request().color, img::ColorAdaptation::Default);
            QVERIFY(d->state().strokes.empty());
            d->reject();
        }));
        // Verrous (règles de PhotoCraft) : verrouillé lui-même, aucune sortie ; par son groupe, ni lui ni sa copie, et
        // pas de nouveau calque dans le groupe
        img::CafRequest rq;
        rq.sampling = img::CafSampling::Rectangular;
        QString why;
        s->doc().layer(source).locks = img::LockAll;
        QVERIFY(!s->contentAwareFillWorkspace(source, rq, Session::CafOutput::NewLayer, false, &why));
        QVERIFY(why.startsWith(QStringLiteral("Le calque est verrouillé")));
        s->doc().layer(source).locks = 0;
        s->doc().layer(source).groupLocks = img::LockPixels;
        QVERIFY(!s->contentAwareFillWorkspace(source, rq, Session::CafOutput::Duplicate, false, &why));
        QVERIFY(why.startsWith(QStringLiteral("Le calque est verrouillé")));
        QVERIFY(!s->contentAwareFillWorkspace(source, rq, Session::CafOutput::NewLayer, false, &why));
        QVERIFY(why.startsWith(QStringLiteral("Le groupe du calque est verrouillé")));
        s->doc().layer(source).groupLocks = 0;
        // Dupliquer le calque : la copie est remplie, au-dessus
        const int before = s->doc().layerCount();
        QVERIFY(s->contentAwareFillWorkspace(source, rq, Session::CafOutput::Duplicate, false, &why));
        QCOMPARE(s->doc().layerCount(), before + 1);
        QCOMPARE(s->doc().active(), source + 1);
        QCOMPARE(QString::fromStdString(s->doc().layer(source + 1).name), QStringLiteral("Calque 1 copie 2"));
        // Tout le document à remplir en Automatique : rien ne se passe, sans erreur
        s->selectMask(img::Mask::all(200, 120), QStringLiteral("Tout sélectionner"));
        const int at = s->history().index();
        img::CafRequest all;
        QVERIFY(s->contentAwareFillWorkspace(source, all, Session::CafOutput::Current, false, &why));
        QCOMPARE(s->history().index(), at);
        QSettings().remove(QStringLiteral("contentAwareFill"));
    }

    // PhotoCraft #14254 : l'étape garde les réglages ; vide, elle prend ceux du dernier remplissage fait
    void contentAwareFillActions()
    {
        using Fill = ContentAwareFillDialog;
        QSettings().remove(QStringLiteral("contentAwareFill"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(160, 100, true)->session();
        s->addLayer();
        for (int x = 0; x < 160; x += 6) s->doc().activeLayer()->pixels.fillRect({x, 0, 3, 100}, {40, 40, 40, 255});
        emit s->pixelsChanged(QRect(0, 0, 160, 100));
        const int layer = s->doc().active();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
            QSettings().remove(QStringLiteral("contentAwareFill"));
        });
        QStringList messages;
        panel->askContinue = [&](const QString& m) {
            messages << m;
            return false;
        };
        const auto ready = [&] {
            while (s->doc().layerCount() > layer + 1) s->removeLayer();
            s->setActiveLayer(layer);
            s->selectMask(img::Mask::rect(160, 100, {70, 40, 20, 16}), QStringLiteral("Sélection"));
        };
        const auto inWorkspace = [&](const std::function<void(Fill*)>& act) {
            bool ran = false;
            QTimer::singleShot(0, &w, [&] {
                auto* d = dynamic_cast<Fill*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] {
                    if (d->isVisible()) d->reject();
                });
                act(d);
                ran = true;
            });
            w.command(QStringLiteral("edit.contentAwareFill"))->trigger();
            return ran;
        };
        const auto play = [&](std::vector<std::string> values) {
            img::ActionStep step;
            step.command = "edit.contentAwareFill";
            step.hasDialog = true;
            step.values = std::move(values);
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Remplir", .steps = {step}}}}});
            messages.clear();
            return panel->playAction(0, 0);
        };
        const std::vector<std::string> empty{img::atn::value({.kind = img::atn::Op::Kind::ContentFill, .v = {-1}})};

        // Avant tout remplissage : un nouveau calque, même si l'espace s'est fermé sur un autre choix
        ready();
        QVERIFY(inWorkspace([](Fill* d) { d->setOutput(Fill::Output::Current); }));
        ready();
        QVERIFY(play(empty));
        QCOMPARE(s->doc().layerCount(), layer + 2);

        // Enregistrer : deux Appliquer puis Annuler, une étape avec les deux remplissages et leurs réglages
        ready();
        panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Remplir"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        QVERIFY(inWorkspace([](Fill* d) {
            d->setSampling(img::CafSampling::Rectangular);
            d->setColorAdaptation(img::ColorAdaptation::High);
            d->setMirror(true);
            d->setOutput(Fill::Output::Duplicate);
            QVERIFY(d->apply());
            d->setOutput(Fill::Output::Current);
            QVERIFY(d->apply());
        }));
        panel->stop();
        const auto steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(steps[0].command, std::string("edit.contentAwareFill"));
        const auto ops = img::atn::ops(steps[0].values);
        QCOMPARE(ops.size(), size_t(2));
        QVERIFY(ops[0].v == (std::array<double, 6>{1, 0, 2, 0, 2, 2}));
        QVERIFY(ops[1].v == (std::array<double, 6>{1, 0, 2, 0, 2, 0}));
        // Rejouée, sans ouvrir l'espace : la copie, puis le calque lui-même
        ready();
        QVERIFY(play({steps[0].values[0]}));
        QCOMPARE(s->doc().layerCount(), layer + 2);
        QVERIFY(QString::fromStdString(s->doc().activeLayer()->name).contains(QStringLiteral("copie")));
        // Vide, elle prend le dernier remplissage fait : le calque actif
        ready();
        QVERIFY(play(empty));
        QCOMPARE(s->doc().layerCount(), layer + 1);

        // Zone Personnalisée : son dessin est dans l'étape enregistrée, mais une étape vide s'arrête et dit pourquoi
        QSettings().setValue(QStringLiteral("contentAwareFill/skipCustomAlert"), true);
        ready();
        std::vector<std::string> drawn;
        QVERIFY(inWorkspace([&](Fill* d) {
            d->setSampling(img::CafSampling::Custom);
            d->press({20, 20}, {});
            d->move({50, 80});
            d->release({50, 80});
            QVERIFY(d->apply());
            drawn = {img::atn::value(d->fills().back())};
        }));
        ready();
        const int at = s->history().index();
        QVERIFY(!play(empty));
        QCOMPARE(messages.size(), 1);
        QVERIFY(messages[0].contains(QStringLiteral("Personnalisée")));
        QCOMPARE(s->history().index(), at);
        QVERIFY(play(drawn));
        QCOMPARE(s->history().index(), at + 1);
    }

    // Couleur unie et Motif ouverts par la vignette du panneau Calques : une étape avec ce qui a changé, rejouée sans boîte
    void fillLayerActions()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        QVERIFY(canvas);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        auto* panel = w.findChild<ActionsPanel*>();
        auto* layers = w.findChild<LayersPanel*>();
        QVERIFY(panel && layers);
        const int solid = s->newFillLayer(img::FillContent{}, QStringLiteral("Uni"), QStringLiteral("Uni"));
        QVERIFY(PatternLibrary::instance().groups().size() > 0);
        const auto& items = PatternLibrary::instance().groups().front().items;
        QVERIFY(items.size() > 1);
        img::FillContent tiles;
        setFillPattern(tiles, items[0]);
        const int pattern = s->newFillLayer(tiles, QStringLiteral("Carreaux"), QStringLiteral("Carreaux"));
        s->commit(QStringLiteral("Deux calques"));
        const int first = s->history().index();
        panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Fonds"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        const auto open = [&](int layer, const std::function<void(QDialog*)>& act) {
            bool ran = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                ran = true;
                act(dlg);
                dlg->accept();
            });
            emit layers->editAdjustment(layer);
            return ran;
        };
        QVERIFY(open(pattern, [](QDialog* dlg) {
            dlg->findChild<QSpinBox*>(QStringLiteral("scale"))->setValue(150);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("angle"))->setValue(20);
        }));
        QVERIFY(open(solid, [](QDialog* dlg) { static_cast<ColorPickerDialog*>(dlg)->setColor(QColor(10, 200, 30)); })); // pas le calque actif : choisi d'abord
        QVERIFY(open(solid, [](QDialog*) {})); // rien de changé : pas d'étape
        panel->stop();
        const auto steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(2));
        using Kind = img::atn::Op::Kind;
        const auto a = img::atn::ops(steps[0].values), b = img::atn::ops(steps[1].values);
        QCOMPARE(a.size(), size_t(1));
        QCOMPARE(b.size(), size_t(2));
        QVERIFY(a[0].kind == Kind::EditFill && a[0].v[1] == 150 && a[0].v[2] == 20 && a[0].v[3] == img::atn::Op::kKept && a[0].text.empty());
        QVERIFY(b[0].kind == Kind::SelectLayer && b[1].kind == Kind::EditFill && b[1].v[0] == 0);
        QCOMPARE(QString::fromStdString(steps[0].label), QStringLiteral("Remplissage de motif"));
        const auto before = *d.layer(solid).fill, look = *d.layer(pattern).fill;
        while (s->history().index() > first) s->undo();
        QVERIFY(d.layer(solid).fill->color != before.color);
        s->setActiveLayer(pattern);
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(d.layer(solid).fill->color, before.color);
        QVERIFY(d.layer(pattern).fill->scale == look.scale && d.layer(pattern).fill->patternAngle == look.patternAngle);

        // Un document CMJN garde les encres saisies dans le sélecteur (PhotoCraft #8568)
        QVERIFY(img::convertMode(d, img::ColorMode::Cmyk, false, "Fond"));
        QVERIFY(open(solid, [](QDialog* dlg) {
            static_cast<ColorPickerDialog*>(dlg)->setPickedInks({.25f, .5f, .75f, 0});
            static_cast<ColorPickerDialog*>(dlg)->setColor(QColor(0, 0, 0));
        }));
        QVERIFY(d.layer(solid).fill->inks.all().empty()); // une autre couleur ensuite : plus d'encres choisies
        const img::ExactInks::Cmyk k{.25f, .5f, .75f, .1f};
        const auto shown = img::cmykToRgb(k, d.color.cmyk.get());
        QVERIFY(open(solid, [&](QDialog* dlg) {
            auto* picker = static_cast<ColorPickerDialog*>(dlg);
            picker->setColor(QColor(qRound(shown[0] * 255), qRound(shown[1] * 255), qRound(shown[2] * 255)));
            picker->setPickedInks(k);
        }));
        const auto* held = d.layer(solid).fill->inks.find(d.layer(solid).fill->color);
        QVERIFY(held && std::abs((*held)[2] - .75f) < 1e-4f && std::abs((*held)[3] - .1f) < 1e-4f);
    }

    // Un calque de remplissage ou de réglage créé par le bouton du panneau Calques, puis retouché dans Propriétés, s'enregistre
    void newLayerButtonActions()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        auto* panel = w.findChild<ActionsPanel*>();
        auto* layers = w.findChild<LayersPanel*>();
        auto* properties = w.findChild<PropertiesPanel*>();
        QVERIFY(panel && layers && properties);
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
        });
        QMenu* menu = nullptr;
        for (auto* b : layers->findChildren<QToolButton*>())
            if (b->menu() && b->menu()->actions().size() > 15 && b->menu()->actions().front()->text() == QStringLiteral("Couleur unie…")) menu = b->menu();
        QVERIFY(menu);
        const auto item = [&](const char* text) {
            for (QAction* a : menu->actions())
                if (a->text() == QLatin1String(text) || a->text() == QString::fromUtf8(text)) return a;
            return static_cast<QAction*>(nullptr);
        };
        panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Calques"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        const auto make = [&](const char* text, const std::function<void(QDialog*)>& act, bool ok = true) {
            QTimer::singleShot(0, &w, [&, act, ok] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                act(dlg);
                ok ? dlg->accept() : dlg->reject();
            });
            QAction* a = item(text);
            if (a) a->trigger();
            return a != nullptr;
        };
        QVERIFY(make("Couleur unie…", [](QDialog*) {}, false)); // annulé : ni calque, ni étape
        QCOMPARE(d.layerCount(), 1);
        QVERIFY(make("Couleur unie…", [](QDialog* dlg) { static_cast<ColorPickerDialog*>(dlg)->setColor(QColor(10, 200, 30)); }));
        QVERIFY(make("Dégradé…", [](QDialog*) {}));
        QVERIFY(make("Motif…", [](QDialog* dlg) { dlg->findChild<QSpinBox*>(QStringLiteral("scale"))->setValue(150); }));
        QVERIFY(make("Seuil…", [](QDialog*) {}));
        QCOMPARE(d.layerCount(), 5);
        // Deux retouches de suite : une étape, la dernière valeur
        for (const int level : {90, 60}) {
            img::Adjustment a = *d.layer(4).adjustment;
            a.threshold = level;
            s->setLayerAdjustment(4, a);
            s->commit(QStringLiteral("Seuil"));
            AdjustDialog::recordAdjustment(d, 4);
        }
        panel->stop();
        const auto steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(5));
        using Kind = img::atn::Op::Kind;
        for (const int i : {0, 1, 2}) {
            const auto ops = img::atn::ops(steps[size_t(i)].values);
            QVERIFY(ops.size() == 1 && ops[0].kind == Kind::NewFill && ops[0].v[5] == i && ops[0].text.find("i:") == std::string::npos);
        }
        QCOMPARE(QString::fromStdString(steps[2].label), QStringLiteral("Nouveau calque Motif"));
        QCOMPARE(QString::fromStdString(steps[3].command), QStringLiteral("layer.newAdjustmentLayer.threshold"));
        QCOMPARE(img::atn::ops(steps[4].values).at(0).kind, Kind::SetAdjustment);
        // Rejouée sans boîte dans un autre document
        std::vector<img::Layer> made;
        for (int i = 1; i < 5; ++i) made.push_back(d.layer(i));
        CanvasWidget* other = w.newDocument(80, 60, true);
        const img::Document& e = other->session()->doc();
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(e.layerCount(), 5);
        for (int i = 0; i < 4; ++i) QCOMPARE(e.layer(i + 1).name, made[size_t(i)].name);
        for (const int c : {0, 1, 2}) QVERIFY(std::abs(e.layer(1).fill->color[size_t(c)] - made[0].fill->color[size_t(c)]) < 1e-3f);
        QCOMPARE(e.layer(2).fill->stops.size(), made[1].fill->stops.size());
        QVERIFY(e.layer(3).fill->patternPixels == made[2].fill->patternPixels && e.layer(3).fill->scale == 1.5f);
        QCOMPARE(e.layer(4).adjustment->threshold, 60);
    }

    // Déformation, marionnette et perspective : validées pendant l'enregistrement, une étape chacune, qui refait les mêmes pixels
    void warpActions()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 120, true);
        Session* s = canvas->session();
        s->addLayer();
        for (int x = 20; x < 140; x += 20) s->doc().activeLayer()->pixels.fillRect({x, 30, 20, 60}, {static_cast<uint8_t>(x), 90, static_cast<uint8_t>(255 - x), 255});
        s->commit(QStringLiteral("Bandes"));
        const int start = s->history().index();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
        });
        panel->askContinue = [](const QString&) { return false; };
        using Kind = img::atn::Op::Kind;
        const auto check = [&](Kind kind, const char* command, const std::function<void()>& change) {
            const QImage before = s->render();
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Déformer"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            w.command(QLatin1String(command))->trigger();
            QVERIFY(canvas->isTransforming());
            change();
            QVERIFY(canvas->commitTransform());
            panel->stop();
            const QImage made = s->render();
            QVERIFY(made != before);
            const auto steps = panel->sets()[0].actions[0].steps;
            QCOMPARE(steps.size(), size_t(1));
            const auto o = img::atn::op(steps[0].values);
            QVERIFY(o && o->kind == kind);
            const QString label = QString::fromStdString(s->history().label(s->history().index()));
            QCOMPARE(QString::fromStdString(steps[0].label), label);
            const auto back = [&] {
                while (s->history().index() > start) s->undo();
                QCOMPARE(s->render(), before);
            };
            back();
            QVERIFY(panel->playAction(0, 0));
            QCOMPARE(s->history().index(), start + 1);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), label);
            QCOMPARE(s->render(), made);
            back();
            // Sur un groupe, elle s'arrête sans rien changer (un calque à la fois)
            const int layer = s->doc().active();
            s->newGroup(QStringLiteral("Dossier"));
            const int at = s->history().index();
            QVERIFY(!panel->playAction(0, 0));
            QCOMPARE(s->history().index(), at);
            QVERIFY(!canvas->isTransforming());
            back();
            s->setActiveLayer(layer);
            // Annulée ou sans effet : pas d'étape
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Rien"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            w.command(QLatin1String(command))->trigger();
            change();
            canvas->cancelTransform();
            w.command(QLatin1String(command))->trigger();
            canvas->commitTransform();
            panel->stop();
            QVERIFY(panel->sets()[0].actions[0].steps.empty());
        };
        check(Kind::Warp, "edit.transform.warp", [&] {
            auto& warp = w.tools().transform.warp;
            QVERIFY(warp && warp->mesh);
            warp->mesh->points[0] = {8.5, 12.25};
        });
        check(Kind::PuppetWarp, "edit.puppetWarp", [&] {
            canvas->puppetSetPins({{.src = {30, 60}, .dst = {30, 60}}, {.src = {130, 60}, .dst = {128, 84.5}, .rotate = 20.0, .depth = 1}}, {1});
        });
        check(Kind::PerspectiveWarp, "edit.perspectiveWarp", [&] {
            canvas->perspectiveSetPlanes({{{{{20, 30}, {140, 30}, {140, 90}, {20, 90}}}, {{{26.5, 20}, {130, 34}, {140, 90}, {20, 96}}}}}, 0);
        });
        // Un objet dynamique tourné et déjà déformé : l'étape remplace sa déformation, puis la retire
        QVERIFY(img::convertToSmartObject(s->doc()));
        auto& object = s->doc().layer(s->doc().active());
        QVERIFY(img::warpSmartObject(object, {.style = img::WarpStyle::Arc, .bend = 25, .bounds = {20, 30, 140, 90}}));
        QVERIFY(img::transformSmartObject(object, {{0.96, -0.28, 20, 0.28, 0.96, -20, 0, 0, 1}}));
        s->commit(QStringLiteral("Objet"));
        const int first = s->history().index();
        for (const bool reset : {false, true}) {
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Déformer"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            w.command(QStringLiteral("edit.transform.warp"))->trigger();
            QVERIFY(w.tools().transform.stored && w.tools().transform.stored->overSource);
            if (reset) canvas->resetWarp();
            else
                for (auto& p : w.tools().transform.warp->mesh->points) p[1] += 9;
            QVERIFY(canvas->commitTransform());
            panel->stop();
            const QImage made = s->render();
            QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(1));
            s->undo();
            QCOMPARE(s->history().index(), first);
            QVERIFY(s->render() != made);
            QVERIFY(panel->playAction(0, 0));
            QCOMPARE(s->history().index(), first + 1);
            QCOMPARE(s->render(), made);
            s->undo();
        }
    }

    void selectMaskBackgroundPreview()
    {
        img::Document doc(1664, 48);
        auto& layer = doc.layer(doc.addLayer("Photo"));
        layer.pixels.fillRect(doc.bounds(), {255, 0, 0, 255});
        doc.setSelection(img::Mask::rect(1664, 48, {0, 0, 832, 48}));
        Session session(std::move(doc), QStringLiteral("Ouvrir"));
        {
            SelectMaskDialog d(nullptr, &session, false);
            auto* quality = d.findChild<QCheckBox*>(QStringLiteral("selectMaskHighQuality"));
            QVERIFY(quality);
            quality->setChecked(false);
            d.setView(SelectMaskDialog::View::MarchingAnts);
            // Démarrer le calcul sans livrer sa réponse. Plusieurs changements le remplacent par le dernier.
            QCoreApplication::sendPostedEvents(&d, QEvent::MetaCall);
            QVERIFY(d.previewPending());
            QVERIFY(d.preview().isNull());
            d.clearSelection();
            d.invert();
            quality->setChecked(true);
            d.setView(SelectMaskDialog::View::BlackAndWhite);
            QTRY_VERIFY(!d.previewPending());
            QVERIFY(d.ants().empty());
            QCOMPARE(d.preview().size(), QSize(1664, 48));
            QCOMPARE(d.reduction(), 1);
            QCOMPARE(d.coverage().at(1500, 24), uint8_t(255));
            QCOMPARE(QColor(d.preview().pixel(1500, 24)), QColor(Qt::white));
            // L'annulation raccourcit la liste des retouches mises en cache. Retour au masque d'origine.
            d.undo();
            d.undo();
            quality->setChecked(false);
            QTRY_VERIFY(!d.previewPending());
            QCOMPARE(d.reduction(), 2);
            QCOMPARE(d.preview().size(), QSize(832, 24));
            QCOMPARE(d.coverage().at(100, 12), uint8_t(255));
            QCOMPARE(d.coverage().at(700, 12), uint8_t(0));
            d.redo();
            QTRY_VERIFY(!d.previewPending());
            QVERIFY(d.coverage().empty());
            // La fermeture peut intervenir avant la fin d'un autre calcul.
            d.redo();
            QCoreApplication::sendPostedEvents(&d, QEvent::MetaCall);
            QVERIFY(d.previewPending());
        }
        QVERIFY(!currentSelectMaskDialog());
        QCOMPARE(session.doc().selection().at(1500, 24), uint8_t(0));
        QCOMPARE(session.history().index(), 0);
    }

    void decontaminateKeepsDepth()
    {
        using Output = Session::RefineOutput;
        img::Document doc(4, 1);
        doc.color.format = {img::ColorMode::Rgb, img::SampleType::F32};
        auto& layer = doc.layer(doc.addLayer("Frange"));
        layer.x = 1;
        const float px[] = {2.12543f, 0.43211f, 0.11111f, 1, 0.01f, 0.2f, 0.83214f, 0.43212f};
        img::writeNative(layer.pixels, doc.color, {-1, 0, 2, 1}, px);
        const uint8_t mask[] = {255, 128, 0, 0};
        doc.setSelection(img::Mask::fromBytes(4, 1, mask, 4));
        Session session(std::move(doc), QStringLiteral("Ouvrir"));
        const auto fringe = [](const img::Document& d) {
            const img::Layer& l = *d.activeLayer();
            std::array<float, 4> p{};
            img::readNative(l.pixels, d.color, {1 - l.x, -l.y, 1, 1}, p.data());
            return p;
        };
        const auto original = fringe(session.doc());
        for (Output output : {Output::NewDocument, Output::NewDocumentWithMask, Output::NewLayer, Output::NewLayerWithMask}) {
            Session::RefineEdgeOptions o;
            o.output = output;
            o.decontaminate = true;
            std::optional<img::Document> copy;
            QVERIFY(session.selectAndMask(o, &copy));
            QCOMPARE(bool(copy), output == Output::NewDocument || output == Output::NewDocumentWithMask);
            const auto& d = copy ? *copy : session.doc();
            const auto p = fringe(d);
            const bool withMask = output == Output::NewLayerWithMask || output == Output::NewDocumentWithMask;
            QCOMPARE(bool(d.activeLayer()->mask), withMask);
            for (size_t c = 0; c < 3; ++c) QVERIFY(std::abs(p[c] - px[c]) < 1e-6f);
            QVERIFY(std::abs(p[3] - px[7] * (withMask ? 1.f : 128.f / 255)) < 1e-6f);
            if (withMask) QCOMPARE(d.activeLayer()->mask->value(1, 0), uint8_t(128));
            if (!copy) session.undo();
            QVERIFY(fringe(session.doc()) == original);
            QCOMPARE(session.doc().layerCount(), 1);
            QVERIFY(session.doc().hasSelection());
        }
    }

    void recordSelectAndMask()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(100, 64, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 50, 64}, {255, 0, 0, 255});
        s->selectMask(img::Mask::rect(100, 64, {0, 0, 50, 64}), QStringLiteral("Sélection"));
        const int start = s->history().index();
        auto* panel = w.findChild<ActionsPanel*>();
        const auto saved = panel->sets();
        const auto restore = qScopeGuard([&] { panel->stop(); panel->setSets(saved); });
        for (const int which : {0, 1, 2}) {
            const bool all = which != 0, paint = which == 2;
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Contour"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            const auto open = [&](bool cancel) {
                QTimer::singleShot(0, &w, [=] {
                    SelectMaskDialog* d = currentSelectMaskDialog();
                    QVERIFY(d);
                    if (cancel) return d->reject();
                    d->reset();
                    d->findChild<QDoubleSpinBox*>(QStringLiteral("selectMaskFeather"))->setValue(2.5);
                    d->findChild<QDoubleSpinBox*>(QStringLiteral("selectMaskShiftEdge"))->setValue(-12);
                    d->findChild<QCheckBox*>(QStringLiteral("selectMaskSampleAll"))->setChecked(all);
                    if (paint) {
                        d->setTool(SelectMaskDialog::Tool::Brush);
                        d->setBrushSize(12);
                        d->press({80, 10}, false, false, 1, 1);
                        d->move({80, 30}, false, 1);
                        d->release({80, 40}, 1);
                    }
                    d->findChild<QComboBox*>(QStringLiteral("selectMaskOutput"))->setCurrentIndex(1);
                    d->accept();
                });
                w.command(QStringLiteral("select.selectAndMask"))->trigger();
            };
            QTRY_VERIFY(w.command(QStringLiteral("select.selectAndMask"))->isEnabled());
            open(true);
            QVERIFY(panel->sets()[0].actions[0].steps.empty());
            open(false);
            panel->stop();
            QVERIFY(s->doc().activeLayer()->mask);
            const auto mask = img::selectionFromMask(*s->doc().activeLayer()->mask, 100, 64);
            QCOMPARE(mask.at(80, 25) > 128, paint);
            // Aller-retour par le fichier : deux évènements de Photoshop, et une étape d'Imagine si on a peint.
            img::atn::Report out, in;
            const auto bytes = img::atn::write(panel->sets(), out);
            QVERIFY(out.error.empty());
            QCOMPARE(out.own.size(), size_t(paint));
            if (!paint) QVERIFY(QByteArrayView(reinterpret_cast<const char*>(bytes.data()), bytes.size()).contains(all ? "smartBrushWorkspace" : "refineSelectionEdge"));
            const auto read = img::atn::read(bytes, in);
            QVERIFY(in.error.empty() && in.kept.empty() && read.size() == 1 && read[0].actions.size() == 1);
            const auto& steps = read[0].actions[0].steps;
            QCOMPARE(steps.size(), size_t(1));
            const auto op = img::atn::op(steps[0].values);
            const auto settings = op ? img::atn::selectAndMask(*op) : std::nullopt;
            QVERIFY(settings && settings->params.feather == 2.5f && settings->params.shiftEdge == -12 && settings->output == 1);
            QCOMPARE(settings->allLayers, all);
            QCOMPARE(settings->edits.size(), size_t(paint));
            s->jumpTo(start);
            QVERIFY(!s->doc().activeLayer()->mask);
            QVERIFY(panel->playSteps(steps));
            QVERIFY(s->doc().activeLayer()->mask);
            QVERIFY(img::selectionFromMask(*s->doc().activeLayer()->mask, 100, 64) == mask);
            s->jumpTo(start);
        }
    }

    void selectAndMask()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        s->addLayer();
        // Moitié gauche rouge, moitié droite bleue
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 100, 120}, {255, 0, 0, 255});
        l.pixels.fillRect({100 - l.x, -l.y, 100, 120}, {0, 0, 255, 255});
        emit s->pixelsChanged(QRect(0, 0, 200, 120));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        QAction* cmd = w.command(QStringLiteral("select.selectAndMask"));
        QCOMPARE(cmd->shortcut(), QKeySequence(QStringLiteral("Ctrl+Alt+R")));
        QTRY_VERIFY(!cmd->isEnabled()); // ni sélection ni masque de fusion
        s->selectMask(img::Mask::rect(200, 120, {0, 0, 100, 120}), QStringLiteral("Sélection"));
        QTRY_VERIFY(cmd->isEnabled());
        // L'espace de travail ouvert, finish le referme
        const auto run = [&](const std::function<void(SelectMaskDialog*)>& finish, const std::function<void()>& open = {}) {
            bool seen = false;
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, finish, &seen] {
                SelectMaskDialog* d = currentSelectMaskDialog();
                if (!d || !d->isVisible() || d->previewPending()) return;
                timer->stop();
                timer->deleteLater();
                seen = true;
                finish(d);
            });
            timer->start(10);
            if (open) open();
            else cmd->trigger();
            return seen;
        };
        // Une étape lue dans un .atn se joue sans la boîte : décalage du contour, sortie en masque de fusion (PhotoCraft #31892)
        {
            img::atn::SelectAndMask r;
            r.params.shiftEdge = 50;
            r.params.feather = 4;
            r.output = 1;
            auto* actions = w.findChild<ActionsPanel*>();
            const auto play = [&] { return actions->playSteps({{.command = std::string(img::kActionPhotoshopStep), .values = {img::atn::value(img::atn::selectAndMaskOp(r))}}}); };
            const int at = s->history().index();
            Session::RefineEdgeOptions same;
            same.params = r.params;
            same.output = Session::RefineOutput::LayerMask;
            QVERIFY(s->selectAndMask(same));
            const auto mask = s->doc().activeLayer()->mask;
            QVERIFY(mask);
            s->jumpTo(at);
            QVERIFY(!s->doc().activeLayer()->mask);
            QVERIFY(play());
            const auto& played = s->doc().activeLayer()->mask;
            QVERIFY(played);
            for (int y = 0; y < 120; ++y)
                for (int x = 0; x < 200; ++x) QVERIFY(played->pixelAt(x, y) == mask->pixelAt(x, y));
            s->jumpTo(at);
        }
        const int states = s->history().index();
        // La disposition de Photoshop : outils, barre d'options, Propriétés
        QVERIFY(run([&](SelectMaskDialog* d) {
            QVERIFY(d->windowTitle().startsWith(QStringLiteral("Sélectionner et masquer (")));
            QCOMPARE(d->tool(), SelectMaskDialog::Tool::Quick);
            QCOMPARE(d->view(), SelectMaskDialog::View::OnionSkin);
            QCOMPARE(d->reduction(), 1);
            QCOMPARE(d->preview().size(), QSize(200, 120));
            QVERIFY(!d->findChild<QPushButton*>(QStringLiteral("selectMaskRefineHair"))->isEnabled());  // Améliorer les cheveux : grisé
            QVERIFY(!d->findChild<QPushButton*>(QStringLiteral("selectMaskObjectAware"))->isEnabled()); // Sensible aux objets : grisé
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("selectMaskViewCombo"))->count(), 7);
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("selectMaskOutput"))->count(), 6);
            QCOMPARE(d->findChild<QSpinBox*>(QStringLiteral("selectMaskSize"))->value(), 30);
            // Pelure d'oignon à 50 % : le calque montré en entier dans la sélection, à moitié hors d'elle
            QCOMPARE(QColor(d->preview().pixel(20, 60)).red(), 255);
            QVERIFY(qAlpha(d->preview().pixel(180, 60)) > 110 && qAlpha(d->preview().pixel(180, 60)) < 145);
            // Les touches : outils, affichages, taille de la forme, ajout et retrait
            d->handleKey(Qt::Key_W, {}, true, false);
            QCOMPARE(d->tool(), SelectMaskDialog::Tool::Object);
            d->handleKey(Qt::Key_L, {}, true, false);
            QCOMPARE(d->tool(), SelectMaskDialog::Tool::Lasso);
            d->handleKey(Qt::Key_L, Qt::ShiftModifier, true, false);
            QCOMPARE(d->tool(), SelectMaskDialog::Tool::PolygonalLasso);
            d->handleKey(Qt::Key_W, {}, true, false);
            QCOMPARE(d->tool(), SelectMaskDialog::Tool::Object); // le dernier outil de l'emplacement W
            d->handleKey(Qt::Key_B, {}, true, false);
            QCOMPARE(d->tool(), SelectMaskDialog::Tool::Brush);
            d->handleKey(Qt::Key_BracketRight, {}, true, false);
            QCOMPARE(d->brushSize(), 33.0);
            d->handleKey(Qt::Key_BracketLeft, {}, true, false);
            QCOMPARE(d->brushSize(), 30.0);
            d->handleKey(Qt::Key_E, {}, true, false);
            QVERIFY(!d->addMode());
            d->handleKey(Qt::Key_E, {}, true, false);
            d->handleKey(Qt::Key_K, {}, true, false);
            QCOMPARE(d->view(), SelectMaskDialog::View::BlackAndWhite);
            QTRY_VERIFY(!d->previewPending());
            QCOMPARE(QColor(d->preview().pixel(20, 60)), QColor(Qt::white));
            QCOMPARE(QColor(d->preview().pixel(180, 60)), QColor(Qt::black));
            d->handleKey(Qt::Key_F, {}, true, false);
            QCOMPARE(d->view(), SelectMaskDialog::View::OnLayers);
            d->handleKey(Qt::Key_M, {}, true, false);
            QTRY_VERIFY(!d->previewPending());
            QVERIFY(!d->ants().empty()); // Tracés de sélection
            // X tenu : l'image sans affichage
            d->handleKey(Qt::Key_K, {}, true, false);
            d->handleKey(Qt::Key_X, {}, true, false);
            QTRY_VERIFY(!d->previewPending());
            QCOMPARE(QColor(d->preview().pixel(180, 60)), QColor(Qt::blue));
            d->handleKey(Qt::Key_X, {}, false, false);
            QTRY_VERIFY(!d->previewPending());
            QCOMPARE(QColor(d->preview().pixel(180, 60)), QColor(Qt::black));
            // Un trait du Pinceau ajoute à la sélection, Ctrl+Z le reprend, Ctrl+Maj+Z le refait
            d->press(QPointF(150, 20), false, false, 1, 1);
            d->move(QPointF(150, 60), false, 1);
            d->release(QPointF(150, 100), 1);
            QCOMPARE(d->state().edits.size(), size_t(1));
            QTRY_VERIFY(!d->previewPending());
            QCOMPARE(QColor(d->preview().pixel(150, 60)), QColor(Qt::white));
            QTest::keyClick(d, Qt::Key_Z, Qt::ControlModifier);
            QVERIFY(d->state().edits.empty());
            QTest::keyClick(d, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(d->state().edits.size(), size_t(1));
            // Lasso polygonal : clics, puis Entrée ferme le polygone (Alt au premier clic : soustraire)
            d->setTool(SelectMaskDialog::Tool::PolygonalLasso);
            d->press(QPointF(0, 0), true, false, 1, 1);
            d->press(QPointF(30, 0), false, false, 1, 1);
            d->press(QPointF(30, 30), false, false, 1, 1);
            QVERIFY(d->polygonOpen());
            d->handleKey(Qt::Key_Return, {}, true, false);
            QVERIFY(!d->polygonOpen());
            QCOMPARE(d->state().edits.size(), size_t(2));
            QVERIFY(!d->state().edits.back().add);
            // Effacer la sélection et Inverser
            d->findChild<QPushButton*>(QStringLiteral("selectMaskClear"))->click();
            d->findChild<QPushButton*>(QStringLiteral("selectMaskInvert"))->click();
            QTRY_VERIFY(!d->previewPending());
            QCOMPARE(QColor(d->preview().pixel(20, 60)), QColor(Qt::white));
            // Contour progressif : un bord doux ; Décontaminer passe la sortie à Nouveau calque avec masque de fusion
            d->reset();
            QVERIFY(d->state().edits.empty());
            d->findChild<QDoubleSpinBox*>(QStringLiteral("selectMaskFeather"))->setValue(4);
            QTRY_VERIFY(!d->previewPending());
            const int edge = qRed(d->preview().pixel(99, 60));
            QVERIFY(edge > 128 && edge < 230);
            d->findChild<QCheckBox*>(QStringLiteral("selectMaskDecontaminate"))->setChecked(true);
            QCOMPARE(d->state().refine.output, Session::RefineOutput::NewLayerWithMask);
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("selectMaskOutput"))->count(), 4);
            if (const char* dir = std::getenv("IMAGINE_CAPTURES")) {
                d->handleKey(Qt::Key_O, {}, true, false);
                QTRY_VERIFY(!d->previewPending());
                QCoreApplication::processEvents();
                d->grab().save(QStringLiteral("%1/selectionner-et-masquer.png").arg(QLatin1String(dir)));
            }
            d->reject();
        }));
        // Annuler : rien ne change
        QCOMPARE(s->history().index(), states);
        // OK, sortie Sélection, Contour progressif : la sélection est adoucie, en un état d'historique
        QVERIFY(run([](SelectMaskDialog* d) {
            d->findChild<QDoubleSpinBox*>(QStringLiteral("selectMaskFeather"))->setValue(4);
            d->accept();
        }));
        QCOMPARE(label(), QStringLiteral("Sélectionner et masquer"));
        QCOMPARE(s->history().index(), states + 1);
        QVERIFY(s->doc().selection().at(99, 60) > 128 && s->doc().selection().at(99, 60) < 230);
        QCOMPARE(s->doc().selection().at(10, 60), uint8_t(255));
        // Sortie Masque de fusion : le masque du calque, la sélection retirée
        const int layers = s->doc().layerCount();
        QVERIFY(run([](SelectMaskDialog* d) {
            auto* out = d->findChild<QComboBox*>(QStringLiteral("selectMaskOutput"));
            out->setCurrentIndex(1);
            QCOMPARE(d->state().refine.output, Session::RefineOutput::LayerMask);
            d->accept();
        }));
        QVERIFY(s->doc().activeLayer()->mask);
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->doc().activeLayer()->mask->value(10, 60), uint8_t(255));
        QCOMPARE(s->doc().activeLayer()->mask->value(190, 60), uint8_t(0));
        // Sans sélection, le masque est le départ et la sortie par défaut ; le menu du masque ouvre l'espace de travail
        // sur lui, Améliorer le contour aussi (grisé sur le masque d'un calque de réglage)
        QTRY_VERIFY(cmd->isEnabled());
        using P = LayersPanel::MenuPart;
        const int active = s->doc().active();
        const auto items = w.layerContextItems(active, int(P::Mask));
        const auto find = [&](const QString& name) {
            for (const auto& it : items)
                if (it.label == name) return it;
            return MainWindow::ContextItem{};
        };
        QVERIFY(find(QStringLiteral("Sélectionner et masquer…")).enabled);
        QVERIFY(find(QStringLiteral("Améliorer le contour")).enabled);
        QVERIFY(run(
            [](SelectMaskDialog* d) {
                QCOMPARE(d->state().refine.output, Session::RefineOutput::LayerMask);
                // Le masque de départ : la moitié gauche
                d->handleKey(Qt::Key_P, {}, true, false);
                d->handleKey(Qt::Key_K, {}, true, false);
                QTRY_VERIFY(!d->previewPending());
                QCOMPARE(QColor(d->preview().pixel(20, 60)), QColor(Qt::white));
                QCOMPARE(QColor(d->preview().pixel(180, 60)), QColor(Qt::black));
                // Nouveau calque : les pixels dosés par la sélection, au-dessus du calque masqué
                d->findChild<QComboBox*>(QStringLiteral("selectMaskOutput"))->setCurrentIndex(2);
                d->accept();
            },
            [&] { find(QStringLiteral("Améliorer le contour")).run(); }));
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QVERIFY(!s->doc().layer(s->doc().active() - 1).visible);
        QVERIFY(!s->doc().activeLayer()->mask);
        QCOMPARE(s->doc().activeLayer()->pixelAt(10, 60), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(s->doc().activeLayer()->pixelAt(190, 60).a, uint8_t(0));
        QCOMPARE(label(), QStringLiteral("Sélectionner et masquer"));
        // Nouveau document avec masque de fusion : un document de plus, un calque masqué
        s->selectMask(img::Mask::rect(200, 120, {0, 0, 50, 120}), QStringLiteral("Sélection"));
        const int docs = w.findChildren<CanvasWidget*>().size();
        QVERIFY(run([](SelectMaskDialog* d) {
            d->findChild<QComboBox*>(QStringLiteral("selectMaskOutput"))->setCurrentIndex(5);
            QCOMPARE(d->state().refine.output, Session::RefineOutput::NewDocumentWithMask);
            d->accept();
        }));
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), docs + 1);
        const img::Document& made = w.currentCanvas()->session()->doc();
        QVERIFY(QRegularExpression(QStringLiteral("^Sans titre \\d+$")).match(w.currentCanvas()->session()->title()).hasMatch() && w.currentCanvas()->session()->title() != s->title()); // PhotoCraft #31891
        QCOMPARE(w.currentCanvas()->session()->history().label(0), QStringLiteral("Sélectionner et masquer"));
        QCOMPARE(made.layerCount(), 1);
        QVERIFY(made.layer(0).mask);
        QCOMPARE(made.layer(0).mask->value(10, 60), uint8_t(255));
        QCOMPARE(made.layer(0).mask->value(100, 60), uint8_t(0));
        // Calque › Cache › Décontamination des couleurs… : boîte Quantité et Rayon, un état d'historique
        {
            CanvasWidget* c = w.newDocument(60, 20, true);
            Session* ds = c->session();
            ds->addLayer();
            img::Layer& dl = *ds->doc().activeLayer();
            dl.pixels.fillRect({-dl.x, -dl.y, 30, 20}, {255, 0, 0, 255});
            dl.pixels.fillRect({30 - dl.x, -dl.y, 3, 20}, {0, 0, 128, 128});
            dl.pixels.fillRect({-30 - dl.x, -dl.y, 2, 20}, {0, 255, 0, 255});
            dl.pixels.fillRect({-28 - dl.x, -dl.y, 1, 20}, {0, 0, 128, 128});
            ds->selectMask(img::Mask::rect(60, 20, {1, 1, 2, 2}), QStringLiteral("Sélection"));
            const int before = ds->history().index();
            emit ds->pixelsChanged(QRect(0, 0, 60, 20));
            QAction* dc = w.command(QStringLiteral("layer.matting.colorDecontaminate"));
            // Elle lit le masque de fusion : grisée sans lui, ou s'il est désactivé (PhotoCraft #27198)
            emit ds->layersChanged();
            QVERIFY(!dc->isEnabled() && w.command(QStringLiteral("layer.matting.defringe"))->isEnabled());
            dl.mask = img::LayerMask(255);
            dl.mask->enabled = false;
            emit ds->layersChanged();
            QVERIFY(!dc->isEnabled());
            dl.mask->enabled = true;
            emit ds->layersChanged();
            QVERIFY(dc->isEnabled());
            QTimer::singleShot(0, [ds] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto at = [ds] { return ds->doc().activeLayer()->pixelAt(-28, 10); };
                const auto preview = at();
                d->findChild<QSpinBox*>(QStringLiteral("decontaminateAmount"))->setValue(0);
                const auto zero = at();
                d->reject();
                QVERIFY(preview == (img::Rgba8{0, 128, 0, 128}));
                QVERIFY(zero == (img::Rgba8{0, 0, 128, 128}));
            });
            dc->trigger();
            QCOMPARE(ds->history().index(), before);
            QVERIFY(ds->doc().activeLayer()->pixelAt(-28, 10) == (img::Rgba8{0, 0, 128, 128}));
            QTimer::singleShot(0, [] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d && d->objectName() == QLatin1String("colorDecontaminateDialog"));
                QCOMPARE(d->findChild<QSpinBox*>(QStringLiteral("decontaminateAmount"))->value(), 100);
                QCOMPARE(d->findChild<QSpinBox*>(QStringLiteral("decontaminateRadius"))->value(), 4);
                d->accept();
            });
            dc->trigger();
            QCOMPARE(QString::fromStdString(ds->history().label(ds->history().index())), QStringLiteral("Décontamination des couleurs"));
            const img::Rgba8 f = ds->doc().activeLayer()->pixelAt(31, 10);
            QVERIFY(f.a == 128 && f.r > 100 && f.b < 30);
            QVERIFY(ds->doc().activeLayer()->pixelAt(-28, 10) == (img::Rgba8{0, 128, 0, 128}));
            QCOMPARE(ds->history().index(), before + 1);
            ds->undo();
            QVERIFY(ds->doc().activeLayer()->pixelAt(-28, 10) == (img::Rgba8{0, 0, 128, 128}));
            ds->redo();
            QVERIFY(ds->doc().activeLayer()->pixelAt(-28, 10) == (img::Rgba8{0, 128, 0, 128}));
        }
        // Image › Recouvrement… : document CMJN seulement ; largeur demandée, un état d'historique
        {
            CanvasWidget* c = w.newDocument(8, 4, true);
            Session* ts = c->session();
            QAction* trap = w.command(QStringLiteral("image.trap"));
            QTRY_VERIFY(!trap->isEnabled()); // RVB
            QTimer::singleShot(50, &w, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()); box && box->defaultButton()) box->defaultButton()->click();
            });
            w.command(QStringLiteral("image.mode.cmyk"))->trigger();
            QCOMPARE(ts->doc().color.format.mode, img::ColorMode::Cmyk);
            const img::DocumentColor color = ts->doc().color;
            const auto n = static_cast<size_t>(color.format.channels());
            std::vector<float> px(8 * 4 * n, 0.f);
            for (size_t i = 0; i < 8 * 4; ++i) {
                px[i * n + (i % 8 < 4 ? 0 : 1)] = 1;
                px[i * n + n - 1] = 1;
            }
            img::writeNative(ts->doc().layer(0).pixels, color, ts->doc().bounds(), px.data());
            emit ts->pixelsChanged(QRect(0, 0, 8, 4));
            QTRY_VERIFY(trap->isEnabled());
            const img::DocumentColor bytes = ts->doc().color;
            ts->doc().color.format.sample = img::SampleType::U16; // 8 bits seulement (PhotoCraft #26679)
            QVERIFY(!ts->canTrap());
            ts->doc().color = bytes;
            QTimer::singleShot(0, [] {
                auto* d = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(d && d->intValue() == 1);
                d->setIntValue(2);
                d->accept();
            });
            trap->trigger();
            QCOMPARE(QString::fromStdString(ts->history().label(ts->history().index())), QStringLiteral("Recouvrement"));
            std::vector<float> ink(n);
            img::readNative(ts->doc().layer(0).pixels, color, {3, 1, 1, 1}, ink.data()); // les deux encres se partagent la largeur : un pixel chacune
            QVERIFY(ink[0] == 1 && ink[1] == 1);
            img::readNative(ts->doc().layer(0).pixels, color, {4, 1, 1, 1}, ink.data());
            QVERIFY(ink[0] == 1 && ink[1] == 1);
            img::readNative(ts->doc().layer(0).pixels, color, {2, 1, 1, 1}, ink.data()); // au-delà : rien
            QVERIFY(ink[1] == 0);
        }
        // Le bouton de la barre d'options des outils de sélection ouvre l'espace de travail, même sans sélection
        w.setTool(Tool::QuickSelection);
        CanvasWidget* empty = w.newDocument(80, 60, true);
        QVERIFY(!empty->session()->canSelectAndMask());
        auto* bar = w.findChild<OptionsBar*>();
        QPushButton* button = nullptr;
        for (QPushButton* b : bar->findChildren<QPushButton*>(QStringLiteral("selectAndMask")))
            if (b->isVisibleTo(bar)) button = b;
        QVERIFY(button && button->isEnabled());
        QVERIFY(run([](SelectMaskDialog* d) { d->reject(); }, [&] { button->click(); }));
    }

    void liquify()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        s->addLayer();
        // Des bandes verticales noires et blanches : une déformation horizontale les change
        img::Layer& l = *s->doc().activeLayer();
        for (int x = 0; x < 200; x += 10) l.pixels.fillRect({x - l.x, -l.y, 5, 120}, {255, 255, 255, 255});
        for (int x = 5; x < 200; x += 10) l.pixels.fillRect({x - l.x, -l.y, 5, 120}, {0, 0, 0, 255});
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto signature = [&] {
            long long sum = 0;
            for (int y = 0; y < 120; y += 3)
                for (int x = 0; x < 200; ++x) sum += (x + 1) * s->doc().activeLayer()->pixelAt(x, y).r;
            return sum;
        };
        QVERIFY(w.command(QStringLiteral("filter.liquify"))->isEnabled());
        QCOMPARE(w.command(QStringLiteral("filter.liquify"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+X")));
        // Un glisser de la Déformation avant au milieu de l'image, puis action (accepter, annuler, tout restaurer)
        const auto run = [&](const std::function<void(QDialog*)>& finish) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, finish] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d || d->objectName() != QLatin1String("liquifyDialog")) return;
                timer->stop();
                timer->deleteLater();
                auto* view = d->findChild<QWidget*>(QStringLiteral("liquifyView"));
                QVERIFY(view);
                QVERIFY(d->findChild<QToolButton*>(QStringLiteral("liquifyForwardWarp"))->isChecked());
                QVERIFY(!d->findChild<QToolButton*>(QStringLiteral("liquifyFace"))->isEnabled()); // Fluidité de visage : grisée
                // La vue montre le document en entier, centré
                const double scale = std::min({(view->width() - 20) / 200.0, (view->height() - 20) / 120.0, 4.0}); // jusqu'à 400 %
                const QPointF origin((view->width() - 200 * scale) / 2, (view->height() - 120 * scale) / 2);
                const auto at = [&](double x, double y) { return (origin + QPointF(x, y) * scale).toPoint(); };
                d->findChild<QDoubleSpinBox*>(QStringLiteral("liquifySize"))->setValue(60);
                QTest::mousePress(view, Qt::LeftButton, {}, at(80, 60));
                for (int k = 1; k <= 10; ++k) QTest::mouseMove(view, at(80 + 3 * k, 60));
                QTest::mouseRelease(view, Qt::LeftButton, {}, at(110, 60));
                if (const char* dir = std::getenv("IMAGINE_CAPTURES")) {
                    d->findChild<QCheckBox*>(QStringLiteral("liquifyShowMesh"))->setChecked(true);
                    QWidget* behind = d->parentWidget();
                    const QSize usual = behind->size();
                    for (const QSize size : {QSize(1366, 768), QSize(1920, 1080), usual}) {
                        behind->resize(size);
                        QCoreApplication::processEvents();
                        d->grab().save(QStringLiteral("%1/fluidite-%2.png").arg(QLatin1String(dir)).arg(size.width()));
                    }
                    d->findChild<QCheckBox*>(QStringLiteral("liquifyShowMesh"))->setChecked(false);
                }
                finish(d);
            });
            timer->start(10);
            w.command(QStringLiteral("filter.liquify"))->trigger();
        };
        const long long before = signature();
        const int states = s->history().index();
        // Annuler : rien ne change
        run([](QDialog* d) { d->reject(); });
        QCOMPARE(signature(), before);
        QCOMPARE(s->history().index(), states);
        // Restaurer tout puis OK : rien à appliquer
        run([](QDialog* d) {
            d->findChild<QPushButton*>(QStringLiteral("liquifyRestoreAll"))->click();
            d->accept();
        });
        QCOMPARE(signature(), before);
        QCOMPARE(s->history().index(), states);
        // Ctrl+Z dans la boîte reprend le trait
        run([](QDialog* d) {
            QTest::keyClick(d, Qt::Key_Z, Qt::ControlModifier);
            d->accept();
        });
        QCOMPARE(s->history().index(), states);
        // OK : le calque est déformé, un état d'historique « Fluidité »
        run([](QDialog* d) { d->accept(); });
        QCOMPARE(label(), QStringLiteral("Fluidité"));
        const long long after = signature();
        QVERIFY(after != before);
        // Dernier filtre (Ctrl+Alt+F) : le même maillage encore une fois
        QVERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(label(), QStringLiteral("Fluidité"));
        QVERIFY(signature() != after);
        // Une action garde tout le maillage, et le rejoue (dans une boîte neuve) au nœud près
        {
            std::vector<std::string> values, details;
            run([&](QDialog* d) {
                ActionsPanel::captureDialog(d, values, details);
                d->reject();
            });
            QVERIFY(values.size() == 1 && values[0].starts_with("l:liquify1 "));
            QTimer::singleShot(0, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                ActionsPanel::applyDialog(d, values);
                std::vector<std::string> again;
                ActionsPanel::captureDialog(d, again, details);
                const auto close = qScopeGuard([d] { d->reject(); });
                QVERIFY(again == values);
            });
            w.command(QStringLiteral("filter.liquify"))->trigger();
        }
        // Le dernier maillage est proposé à la prochaine ouverture
        run([](QDialog* d) {
            QVERIFY(d->findChild<QPushButton*>(QStringLiteral("liquifyLoadLastMesh"))->isEnabled());
            d->reject();
        });

        // L'espace de travail de PhotoCraft : toute la fenêtre, le calque et le zoom dans le titre, ses touches
        const long long last = signature();
        run([&](QDialog* d) {
            auto* view = d->findChild<QWidget*>(QStringLiteral("liquifyView"));
            const auto button = [d](const char* name) { return d->findChild<QToolButton*>(QLatin1String(name)); };
            const auto check = [d](const char* name) { return d->findChild<QCheckBox*>(QLatin1String(name)); };
            auto* size = d->findChild<QDoubleSpinBox*>(QStringLiteral("liquifySize"));
            // Elle couvre la fenêtre et la suit
            QCOMPARE(d->geometry(), w.geometry());
            const QSize usual = w.size();
            w.resize(usual + QSize(120, 60));
            QTRY_COMPARE(d->geometry(), w.geometry());
            w.resize(usual);
            QTRY_COMPARE(d->geometry(), w.geometry());
            QCOMPARE(d->windowTitle(), QStringLiteral("Fluidité (Calque 1, 400 %)"));
            QCOMPARE(d->findChild<QLabel*>(QStringLiteral("fullWindowTitle"))->text(), d->windowTitle());
            QTest::keyClick(view, Qt::Key_1, Qt::ControlModifier);
            QCOMPARE(d->windowTitle(), QStringLiteral("Fluidité (Calque 1, 100 %)"));
            QTest::keyClick(view, Qt::Key_Minus, Qt::ControlModifier);
            QCOMPARE(d->windowTitle(), QStringLiteral("Fluidité (Calque 1, 66,67 %)"));
            QTest::keyClick(view, Qt::Key_0, Qt::ControlModifier);
            QCOMPARE(d->windowTitle(), QStringLiteral("Fluidité (Calque 1, 400 %)"));
            const QPointF origin((view->width() - 800) / 2.0, (view->height() - 480) / 2.0);
            const auto at = [&](double x, double y) { return (origin + QPointF(x, y) * 4).toPoint(); };
            QTest::keyClick(view, Qt::Key_L);
            QVERIFY(button("liquifyLasso")->isChecked());
            QTest::keyClick(view, Qt::Key_C);
            QVERIFY(button("liquifyTwirl")->isChecked());
            QTest::keyClick(view, Qt::Key_W);
            // La taille suit [ et ], puis Alt + glisser du bouton droit (la densité descend et monte avec la hauteur)
            size->setValue(100);
            QTest::keyClick(view, Qt::Key_BracketRight);
            QCOMPARE(size->value(), 110.0);
            QTest::keyClick(view, Qt::Key_BracketLeft);
            QCOMPARE(size->value(), 99.0);
            auto* density = d->findChild<QDoubleSpinBox*>(QStringLiteral("liquifyDensity"));
            density->setValue(50);
            QTest::mousePress(view, Qt::RightButton, Qt::AltModifier, at(100, 60));
            QTest::mouseMove(view, at(110, 65));
            QCOMPARE(size->value(), 119.0);
            QCOMPARE(density->value(), 60.0);
            QTest::keyClick(d, Qt::Key_Escape); // le geste seul
            QVERIFY(d->isVisible());
            QCOMPARE(size->value(), 99.0);
            QTest::mouseRelease(view, Qt::RightButton, Qt::AltModifier, at(110, 65));
            // P : l'aperçu ; Ctrl+H : le masque
            QTest::keyClick(view, Qt::Key_P);
            QVERIFY(!check("liquifyPreview")->isChecked());
            QTest::keyClick(view, Qt::Key_H, Qt::ControlModifier);
            QVERIFY(!check("liquifyShowMask")->isChecked());
            QVERIFY(!d->findChild<QWidget*>(QStringLiteral("liquifyBackdropMode"))->isVisible());
            check("liquifyShowBackdrop")->setChecked(true);
            QVERIFY(d->findChild<QWidget*>(QStringLiteral("liquifyBackdropMode"))->isVisible());
            // Échap pendant un trait rend le champ d'avant ; il reste le trait du début à reprendre
            QTest::mousePress(view, Qt::LeftButton, {}, at(40, 60));
            QTest::mouseMove(view, at(60, 60));
            QTest::keyClick(d, Qt::Key_Escape);
            QVERIFY(d->isVisible());
            QTest::mouseRelease(view, Qt::LeftButton, {}, at(60, 60));
            QTest::keyClick(d, Qt::Key_Z, Qt::ControlModifier);
            d->accept(); // plus aucune déformation : rien à appliquer
        });
        QCOMPARE(signature(), last);
        // Tout bloquer (Ctrl+D puis Ctrl+I) empêche la déformation ; les réglages d'affichage sont ceux de la dernière fois
        run([&](QDialog* d) {
            auto* view = d->findChild<QWidget*>(QStringLiteral("liquifyView"));
            QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("liquifyPreview"))->isChecked());
            QVERIFY(!d->findChild<QCheckBox*>(QStringLiteral("liquifyShowMask"))->isChecked());
            QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("liquifyShowBackdrop"))->isChecked());
            d->findChild<QCheckBox*>(QStringLiteral("liquifyShowBackdrop"))->setChecked(false);
            d->findChild<QCheckBox*>(QStringLiteral("liquifyShowMask"))->setChecked(true);
            QTest::keyClick(d, Qt::Key_Z, Qt::ControlModifier);
            QTest::keyClick(d, Qt::Key_D, Qt::ControlModifier);
            QTest::keyClick(d, Qt::Key_I, Qt::ControlModifier);
            QTest::mousePress(view, Qt::LeftButton, {}, view->rect().center());
            QTest::mouseMove(view, view->rect().center() + QPoint(80, 0));
            QTest::mouseRelease(view, Qt::LeftButton, {}, view->rect().center() + QPoint(80, 0));
            // Reconstruire à 100 % ne touche pas non plus ce qui est bloqué
            d->findChild<QPushButton*>(QStringLiteral("liquifyReconstruct"))->click();
            QTest::keyClick(d, Qt::Key_Return);
        });
        QCOMPARE(signature(), last);
    }

    // Une image au-delà de l'aperçu réduit (4 Mpx) : agrandie, la partie visible est calculée en pleine résolution ; le
    // lasso bloque son intérieur
    void liquifyLarge()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(4000, 2400, true);
        Session* s = canvas->session();
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        for (int x = 1900; x < 2100; x += 2) l.pixels.fillRect({x - l.x, 1100 - l.y, 1, 200}, {255, 0, 0, 255});
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d && d->objectName() == QLatin1String("liquifyDialog"));
            auto* view = d->findChild<QWidget*>(QStringLiteral("liquifyView"));
            QTest::keyClick(view, Qt::Key_1, Qt::ControlModifier);
            // Colonnes alternées d'un pixel : seule la pleine résolution les montre
            const QPoint c = view->rect().center();
            const auto crisp = [&] {
                const QImage g = view->grab().toImage();
                const double k = g.devicePixelRatio();
                int pure = 0;
                for (int x = -20; x < 20; ++x) {
                    const QColor p = g.pixelColor(qRound((c.x() + x) * k), qRound(c.y() * k));
                    pure += p.red() > 250 && p.green() < 5;
                }
                return pure >= 18 && pure <= 22;
            };
            QTRY_VERIFY(crisp());
            QTest::keyClick(view, Qt::Key_L);
            QTest::mousePress(view, Qt::LeftButton, {}, c + QPoint(-60, -60));
            for (const QPoint q : {QPoint(60, -60), QPoint(60, 60), QPoint(-60, 60)}) QTest::mouseMove(view, c + q);
            QTest::mouseRelease(view, Qt::LeftButton, {}, c + QPoint(-60, 60));
            QTest::keyClick(view, Qt::Key_W);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("liquifySize"))->setValue(80);
            QTest::mousePress(view, Qt::LeftButton, {}, c);
            QTest::mouseMove(view, c + QPoint(7, 0));
            QTest::mouseRelease(view, Qt::LeftButton, {}, c + QPoint(7, 0));
            d->findChild<QCheckBox*>(QStringLiteral("liquifyShowMask"))->setChecked(false);
            QVERIFY(crisp()); // bloqué : rien n'a bougé
            d->findChild<QCheckBox*>(QStringLiteral("liquifyShowMask"))->setChecked(true);
            d->reject();
        });
        w.command(QStringLiteral("filter.liquify"))->trigger();
        QCOMPARE(s->doc().activeLayer()->pixelAt(1900, 1200).r, 255);
    }

    // Flamme : les six types dans l'ordre de Photoshop, chacun avec la valeur qu'il a toujours eue (PhotoCraft #30287)
    void flameTypeOrder()
    {
        QSettings().setValue(QStringLiteral("render/flameType"), 5); // gardé par une version précédente : dans une direction
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("render")); });
        MainWindow w;
        w.newDocument(80, 60, false);
        const auto run = [&](std::function<void(QDialog*, QComboBox*)> edit) {
            bool ran = false;
            QTimer::singleShot(100, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* type = dlg->findChild<QComboBox*>(QStringLiteral("flameType"));
                QVERIFY(type);
                edit(dlg, type);
                ran = true;
            });
            w.command(QStringLiteral("filter.render.flame"))->trigger();
            QVERIFY(ran);
        };
        run([&](QDialog* dlg, QComboBox* type) {
            QStringList names;
            for (int i = 0; i < type->count(); ++i) names << type->itemText(i);
            QCOMPARE(names, (QStringList{QStringLiteral("1. Une flamme le long du tracé"), QStringLiteral("2. Plusieurs flammes le long du tracé"),
                                         QStringLiteral("3. Plusieurs flammes dans une direction"), QStringLiteral("4. Plusieurs flammes dans la direction du tracé"),
                                         QStringLiteral("5. Plusieurs flammes avec différentes longueurs"), QStringLiteral("6. Flamme de bougie")}));
            QCOMPARE(type->currentIndex(), 2);
            auto* angle = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("flameAngle"));
            auto* interval = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("flameInterval"));
            QVERIFY(angle && interval && angle->isEnabled() && interval->isEnabled());
            type->setCurrentIndex(5);
            QVERIFY(!angle->isEnabled() && !interval->isEnabled());
            type->setCurrentIndex(3);
            QVERIFY(!angle->isEnabled() && interval->isEnabled());
            dlg->accept();
        });
        QCOMPARE(QSettings().value(QStringLiteral("render/flameType")).toInt(), 2);
        run([&](QDialog*, QComboBox* type) { QCOMPARE(type->currentIndex(), 3); });
    }

    // Flamme passe un tracé de travail vide (PhotoCraft #33463) ; Arbre se dresse dans la sélection (#32287)
    void renderArtPlaces()
    {
        for (const char* key : {"render/flameType", "render/flameLength", "render/flameWidth"}) QSettings().remove(QLatin1String(key));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto drawn = [&w](const char* id, const std::function<void(Session*)>& prepare) {
            Session* s = w.newDocument(400, 300, true)->session();
            s->addLayer();
            prepare(s);
            QTimer timer;
            QObject::connect(&timer, &QTimer::timeout, [&timer] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    timer.stop();
                    d->accept();
                }
            });
            timer.start(10);
            w.command(QLatin1String(id))->trigger();
            return img::contentBounds(*s->doc().activeLayer());
        };
        const img::Rect flame = drawn("filter.render.flame", [](Session* s) {
            img::NamedPath kept, work;
            kept.name = "Tracé 1";
            kept.path.subpaths.push_back({.knots = {img::Knot::corner(20, 200), img::Knot::corner(60, 200)}});
            work.work = true;
            s->doc().paths = {work, kept};
            s->setActivePath(-1);
        });
        QVERIFY(!flame.empty() && flame.right() < 150);
        const img::Rect tree = drawn("filter.render.tree", [](Session* s) {
            s->selectMask(img::Mask::rect(400, 300, {200, 100, 80, 100}), QStringLiteral("x"));
        });
        QVERIFY(tree.x > 200 && tree.right() < 280 && tree.y > 100 && tree.bottom() < 200);
        QVERIFY(std::max(tree.w, tree.h) > 65);
    }

    void renderArt()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto opaque = [&] {
            int n = 0;
            const img::Layer& l = *s->doc().activeLayer();
            for (int y = 0; y < 200; y += 2)
                for (int x = 0; x < 300; x += 2) n += l.pixelAt(x, y).a > 0;
            return n;
        };
        // L'aperçu avec zoom des boîtes de filtre : l'image porte le rendu pendant la boîte, sans état d'historique
        const auto checkPane = [&](QDialog* d) {
            const auto before = s->documentBeforeArt();
            auto* pane = d->findChild<FilterPane*>();
            auto* well = d->findChild<QWidget*>(QStringLiteral("filterPane"));
            auto* preview = d->findChild<QCheckBox*>(QStringLiteral("preview"));
            QVERIFY(pane && well && preview && preview->isChecked());
            QCOMPARE(pane->zoom(), 1.0);
            if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) d->grab().save(out + QStringLiteral("/rendu.png"));
            const int states = s->history().count(), layers = before.layerCount();
            const QImage drawn = s->render();
            preview->setChecked(false);
            const QImage plain = s->render();
            QVERIFY(plain != drawn);
            QCOMPARE(s->doc().layerCount(), layers);
            preview->setChecked(true);
            QCOMPARE(s->render(), drawn);
            // Le puits montre l'image rendue, puis celle d'avant tant que la case est tenue
            pane->fit();
            QTest::qWait(150);
            const QImage shown = well->grab().toImage();
            pane->setComparing(true);
            QVERIFY(well->grab().toImage() != shown);
            pane->setComparing(false);
            QCOMPARE(well->grab().toImage(), shown);
            d->findChild<QToolButton*>(QStringLiteral("filterPaneIn"))->click();
            QVERIFY(pane->zoom() > 0.5);
            QCOMPARE(s->history().count(), states);
        };
        struct Case {
            const char* id;
            const char* title;
            const char* label;
        };
        // Grisés sur un groupe, pas sur son masque ni sur un plan de travail (PhotoCraft #30208)
        {
            const auto enabled = [&](bool want) {
                emit s->layersChanged();
                QApplication::processEvents();
                return std::ranges::all_of(std::array{"filter.render.flame", "filter.render.pictureFrame", "filter.render.tree"},
                                           [&](const char* id) { return w.command(QLatin1String(id))->isEnabled() == want; });
            };
            const img::Document kept = s->doc();
            s->newGroup(QStringLiteral("Groupe"));
            QVERIFY(s->doc().activeLayer()->group && enabled(false));
            s->doc().activeLayer()->mask.emplace(255);
            s->setEditingMask(true);
            QVERIFY(enabled(true));
            s->setEditingMask(false);
            s->undo();
            QVERIFY(s->doc().layerCount() == kept.layerCount() && enabled(true));
        }
        for (const Case& c : {Case{"filter.render.tree", "Arbre", "Arbre"}, Case{"filter.render.pictureFrame", "Cadre", "Cadre photo"},
                              Case{"filter.render.flame", "Flamme", "Flamme"}}) {
            QTRY_VERIFY(w.command(QLatin1String(c.id))->isEnabled());
            const int before = opaque();
            const int layers = s->doc().layerCount();
            const QString title = QString::fromUtf8(c.title);
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [&checkPane, timer, title] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()); d && d->windowTitle() == title) {
                    timer->stop();
                    timer->deleteLater();
                    const auto close = qScopeGuard([d] { d->accept(); });
                    checkPane(d);
                    if (const char* dir = std::getenv("IMAGINE_CAPTURES")) d->grab().save(QStringLiteral("%1/rendu-%2.png").arg(QLatin1String(dir), title));
                }
            });
            timer->start(10);
            w.command(QLatin1String(c.id))->trigger();
            QCOMPARE(label(), QString::fromUtf8(c.label));
            QCOMPARE(s->doc().layerCount(), layers); // le calque de pixels actif reçoit le dessin
            QVERIFY(opaque() > before);
        }
        // Sur un calque sans pixels (un fond), le rendu va dans un nouveau calque
        s->doc().addLayer("Fond");
        s->doc().activeLayer()->fill = std::make_shared<const img::FillContent>();
        const int layers = s->doc().layerCount();
        const QImage before = s->render();
        const int states = s->history().count();
        for (const bool ok : {false, true}) { // Annuler rend l'image et retire le calque de l'aperçu
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [&, timer, ok] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()); d && d->windowTitle() == QStringLiteral("Arbre")) {
                    timer->stop();
                    timer->deleteLater();
                    const auto close = qScopeGuard([&] { ok ? d->accept() : d->reject(); });
                    QCOMPARE(s->doc().layerCount(), layers + 1);
                    checkPane(d);
                }
            });
            timer->start(10);
            w.command(QStringLiteral("filter.render.tree"))->trigger();
            if (ok) continue;
            QCOMPARE(s->doc().layerCount(), layers);
            QCOMPARE(s->render(), before);
            QCOMPARE(s->history().count(), states);
        }
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->name), QStringLiteral("Arbre"));
    }

    // Fusionner les composants de forme de la barre d'options, sur un tracé du panneau Tracés : ses opérations
    // fondues en contours simples, en un état d'historique
    void mergePathComponents()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        const int index = s->newPath(QStringLiteral("Tracé 1"));
        s->setActivePath(index);
        img::Path* path = s->pathAt(index);
        QVERIFY(path);
        img::Subpath a, b;
        a.closed = b.closed = true;
        a.knots = {img::Knot::corner(10, 10), img::Knot::corner(50, 10), img::Knot::corner(50, 50), img::Knot::corner(10, 50)};
        b.knots = {img::Knot::corner(30, 30), img::Knot::corner(70, 30), img::Knot::corner(70, 70), img::Knot::corner(30, 70)};
        b.op = img::PathOp::Combine;
        path->subpaths = {a, b};
        s->pathEdited(QStringLiteral("test"));
        w.setTool(Tool::Pen);
        QAction* merge = nullptr;
        for (QAction* m : w.findChild<OptionsBar*>()->findChildren<QAction*>(QStringLiteral("mergeComponents")))
            merge = m;
        QVERIFY(merge);
        merge->trigger();
        path = s->pathAt(index);
        QCOMPARE(path->subpaths.size(), size_t(1)); // les deux carrés réunis en un contour
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Fusionner les composants de forme"));
        const auto cb = path->controlBounds();
        QVERIFY(cb && std::abs((*cb)[0] - 10) < 0.6 && std::abs((*cb)[2] - 70) < 0.6);
        s->undo();
        QCOMPARE(s->pathAt(index)->subpaths.size(), size_t(2));
        // Rien de choisi : la Plume fond le tracé de travail, même caché, sans le choisir (PhotoCraft merge_target)
        const auto subs = [&](int i) { return s->pathAt(i)->subpaths.size(); };
        s->setActivePath(-1);
        const int work = s->drawingPath();
        const auto refill = [&] {
            s->setActivePath(work);
            s->pathAt(work)->subpaths = {a, b};
            s->pathEdited(QStringLiteral("test"));
        };
        refill();
        s->forgetPath();
        QVERIFY(s->activePath() == -1 && s->shownWorkPath() == -1);
        w.setTool(Tool::PathSelection); // la Sélection de tracé ne vise pas un tracé caché
        int before = s->history().index();
        merge->trigger();
        QVERIFY(subs(work) == 2 && s->history().index() == before);
        w.setTool(Tool::Pen);
        merge->trigger();
        QVERIFY(subs(work) == 1 && subs(index) == 2 && s->history().index() == before + 1);
        QVERIFY(s->activePath() == -1 && s->shownWorkPath() == work); // changé, il se montre à nouveau
        merge->trigger(); // un seul composant : rien à fondre
        QCOMPARE(s->history().index(), before + 1);
        // En mode Forme, le calque de forme, jamais le tracé de travail choisi
        w.tools().penShape = true;
        refill();
        before = s->history().index();
        merge->trigger();
        QVERIFY(subs(work) == 2 && s->history().index() == before);
        s->newShapeLayer({{a, b}}, {255, 0, 0, 255}, QStringLiteral("F"));
        s->setActivePath(work);
        merge->trigger();
        QVERIFY(subs(work) == 2 && s->doc().activeLayer()->vmask->path.subpaths.size() == 1);
        // En mode Tracé, le tracé de travail choisi, pas la forme active ; sans tracé, la forme non choisie reste
        w.tools().penShape = false;
        s->setActivePath(work);
        merge->trigger();
        QCOMPARE(subs(work), size_t(1));
        s->deletePath(work, QStringLiteral("essai"));
        s->pathAt(Session::kLayerPath)->subpaths = {a, b};
        s->setActivePath(-1);
        merge->trigger();
        QCOMPARE(s->doc().activeLayer()->vmask->path.subpaths.size(), size_t(2));
        s->setActivePath(Session::kLayerPath); // choisie, elle est fondue
        merge->trigger();
        QCOMPARE(s->doc().activeLayer()->vmask->path.subpaths.size(), size_t(1));
        s->setUnsaved(false);
    }

    // Un sous-tracé ouvert, ou un point seul : la fusion est refusée avec sa raison et ne change rien, sur un tracé, une forme,
    // plusieurs formes ou un masque vectoriel (PhotoCraft bake_path, merge_refuses_open_subpaths)
    void mergeRefusesOpenSubpaths()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        const auto square = [](double at) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(at, at), img::Knot::corner(at + 40, at), img::Knot::corner(at + 40, at + 40), img::Knot::corner(at, at + 40)};
            return sp;
        };
        img::Subpath line, dot;
        line.knots = {img::Knot::corner(10, 10), img::Knot::corner(60, 60)};
        dot.knots = {img::Knot::corner(70, 70)};
        w.tools().penShape = false;
        w.setTool(Tool::Pen);
        QAction* merge = nullptr;
        for (QAction* m : w.findChild<OptionsBar*>()->findChildren<QAction*>(QStringLiteral("mergeComponents"))) merge = m;
        QVERIFY(merge);
        const auto refused = [&](const std::function<void()>& run) {
            const int before = s->history().index();
            QString said;
            QTimer answer;
            connect(&answer, &QTimer::timeout, this, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    said = box->text();
                    box->reject();
                }
            });
            answer.start(20);
            run();
            return s->history().index() == before && said.contains(QStringLiteral("sous-tracés ouverts"));
        };
        for (const img::Subpath& open : {line, dot}) {
            const img::Path mixed{{square(10), square(30), open}};
            // Un tracé enregistré, sans masque visé
            s->setActiveLayer(0);
            const int saved = s->newPath(QStringLiteral("Tracé"));
            s->setActivePath(saved);
            *s->pathAt(saved) = mixed;
            s->pathEdited(QStringLiteral("essai"));
            QVERIFY(refused([&] { merge->trigger(); }) && *s->pathAt(saved) == mixed);
            // Fermé, il se fond
            s->pathAt(saved)->subpaths.pop_back();
            merge->trigger();
            QCOMPARE(s->pathAt(saved)->subpaths.size(), size_t(1));
            s->setActivePath(-1);
            // Un calque de forme, puis deux
            s->newShapeLayer(mixed, {255, 0, 0, 255}, QStringLiteral("F"));
            const int first = s->doc().activeOrNone();
            QVERIFY(refused([&] { w.combineShapes(-1); }) && s->doc().layer(first).vmask->path == mixed);
            s->newShapeLayer({{square(20)}}, {255, 0, 0, 255}, QStringLiteral("F"));
            const int count = s->doc().layerCount();
            s->setLayerSelection({first, s->doc().activeOrNone()}, s->doc().activeOrNone());
            QVERIFY(refused([&] { w.combineShapes(-1); }) && s->doc().layerCount() == count && s->doc().layer(first).vmask->path == mixed);
            // Les autres opérations ne fondent rien : elles restent permises
            w.combineShapes(int(img::PathOp::Combine));
            QCOMPARE(s->doc().layerCount(), count - 1);
            // Un masque vectoriel visé
            s->addLayer();
            QVERIFY(s->addVectorMask(0));
            s->doc().activeLayer()->vmask = img::VectorMask{mixed};
            s->commit(QStringLiteral("essai"));
            QVERIFY(s->editingVectorMask());
            QVERIFY(refused([&] { merge->trigger(); }) && s->doc().activeLayer()->vmask->path == mixed && !s->doc().activeLayer()->vmask->inverted);
        }
        s->setUnsaved(false);
    }

    // Fusionner les composants d'un masque vectoriel visé, avec la Plume en mode Tracé : lui d'abord, même devant un tracé
    // choisi ; non visé, le tracé de travail (PhotoCraft merge_target)
    void mergeVectorMaskComponents()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        const auto square = [](double at, img::PathOp op) {
            img::Subpath sp;
            sp.closed = true;
            sp.op = op;
            sp.knots = {img::Knot::corner(at, at), img::Knot::corner(at + 40, at), img::Knot::corner(at + 40, at + 40), img::Knot::corner(at, at + 40)};
            return sp;
        };
        const img::Path two{{square(10, img::PathOp::Combine), square(30, img::PathOp::Combine)}};
        s->addLayer();
        QVERIFY(s->addVectorMask(0));
        const auto mask = [&]() -> img::VectorMask& { return *s->doc().activeLayer()->vmask; };
        const auto refill = [&](const img::Path& path) {
            mask() = img::VectorMask{path};
            s->commit(QStringLiteral("essai"));
        };
        refill(two);
        const int work = s->drawingPath();
        s->pathAt(work)->subpaths = two.subpaths;
        s->pathEdited(QStringLiteral("essai"));
        w.tools().penShape = false;
        w.setTool(Tool::Pen);
        QAction* merge = nullptr;
        for (QAction* m : w.findChild<OptionsBar*>()->findChildren<QAction*>(QStringLiteral("mergeComponents"))) merge = m;
        QVERIFY(merge && s->editingVectorMask() && s->chosenPath() == work);
        int before = s->history().index();
        merge->trigger();
        QVERIFY(mask().path.subpaths.size() == 1 && s->pathAt(work)->subpaths.size() == 2);
        QVERIFY(s->history().index() == before + 1 && s->chosenPath() == work); // un état, et le tracé choisi le reste
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Fusionner les composants de forme"));
        merge->trigger(); // un seul composant : rien à fondre
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QCOMPARE(mask().path.subpaths.size(), size_t(2));
        // En mode Forme, rien ; verrouillé, rien
        w.tools().penShape = true;
        merge->trigger();
        QCOMPARE(mask().path.subpaths.size(), size_t(2));
        w.tools().penShape = false;
        s->doc().activeLayer()->locks |= img::LockPixels;
        merge->trigger();
        QCOMPARE(mask().path.subpaths.size(), size_t(2));
        s->doc().activeLayer()->locks = 0;
        // Des composants qui s'annulent : le masque vide s'inverse, il cache toujours tout
        refill({{square(10, img::PathOp::Combine), square(10, img::PathOp::Subtract)}});
        QVERIFY(!mask().inverted);
        merge->trigger();
        QVERIFY(mask().path.empty() && mask().inverted);
        // Le masque n'est plus visé : le tracé de travail
        refill(two);
        s->setEditingVectorMask(false);
        QVERIFY(!s->editingVectorMask());
        before = s->history().index();
        merge->trigger();
        QVERIFY(mask().path.subpaths.size() == 2 && s->pathAt(work)->subpaths.size() == 1 && s->history().index() == before + 1);
        s->setUnsaved(false);
    }

    // « Créer : Masque » et « Forme » de la barre des plumes : masque vectoriel, puis calque de forme d'après le
    // tracé de travail (qui devient la forme)
    void penMakeMaskAndShape()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        w.setTool(Tool::Pen);
        const int work = s->drawingPath();
        img::Path* path = s->pathAt(work);
        QVERIFY(path);
        path->subpaths.push_back({true, {img::Knot::corner(10, 10), img::Knot::corner(60, 10), img::Knot::corner(60, 60), img::Knot::corner(10, 60)}});
        s->pathEdited(QStringLiteral("test"));
        s->setActivePath(work);
        QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* mask = page->findChild<QPushButton*>(QStringLiteral("pathMakeMask"));
        auto* shape = page->findChild<QPushButton*>(QStringLiteral("pathMakeShape"));
        QVERIFY(mask && mask->isEnabled() && shape && shape->isEnabled());
        mask->click();
        QVERIFY(s->doc().activeLayer()->vmask);
        s->undo();
        QVERIFY(!s->doc().activeLayer()->vmask);
        // Forme : un calque « Forme 1 » de la couleur de premier plan ; le tracé de travail quitte le panneau
        w.tools().foreground = QColor(0, 128, 255);
        w.tools().shape.fill = QColor();
        const size_t paths = s->paths().size();
        s->setActivePath(work);
        shape->click();
        const img::Layer* l = s->doc().activeLayer();
        QVERIFY(l && l->shape && l->vmask);
        QCOMPARE(QString::fromStdString(l->name), QStringLiteral("Forme 1"));
        QCOMPARE(l->vmask->path.subpaths.size(), size_t(1));
        QCOMPARE(s->paths().size(), paths - 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Créer une forme à partir du tracé"));
        uint8_t px[4];
        s->doc().composite({30, 30, 1, 1}, px, 4);
        QVERIFY(px[0] == 0 && px[1] == 128 && px[2] == 255);
        s->undo();
        QCOMPARE(s->paths().size(), paths);
    }

    // Couleurs indexées : la Plume et la Plume de courbure gardent le mode Tracé, et Créer : Forme refuse (PhotoCraft #33443)
    void penShapeRefusedWhenIndexed()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(100, 100, true)->session();
        const auto restore = qScopeGuard([&w, was = w.tools().penShape] { w.tools().penShape = was; });
        w.tools().penShape = false;
        img::IndexedOptions o;
        img::Document doc = s->doc();
        QVERIFY(img::convertToIndexed(doc, o, "Index", "Arrière-plan"));
        s->replaceColors(std::move(doc), QStringLiteral("Couleurs indexées"));
        for (const Tool t : {Tool::Pen, Tool::CurvaturePen}) {
            w.setTool(t);
            QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
            auto* mode = page->findChild<QComboBox*>(QStringLiteral("penMode"));
            QVERIFY(mode && mode->currentIndex() == 1);
            mode->setCurrentIndex(0);
            QVERIFY(!w.tools().penShape && mode->currentIndex() == 1);
            const int work = s->drawingPath();
            s->pathAt(work)->subpaths = {{true, {img::Knot::corner(10, 10), img::Knot::corner(60, 10), img::Knot::corner(60, 60)}}};
            s->pathEdited(QStringLiteral("essai"));
            s->setActivePath(work);
            const int states = s->history().index(), layers = s->doc().layerCount();
            QString said;
            QTimer::singleShot(0, &w, [&said] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    said = box->text();
                    box->accept();
                }
            });
            page->findChild<QPushButton*>(QStringLiteral("pathMakeShape"))->click();
            QVERIFY2(said.contains(QStringLiteral("indexées")), qPrintable(said));
            QVERIFY(s->history().index() == states && s->doc().layerCount() == layers && s->paths().size() == 1);
        }
        s->setUnsaved(false);
    }

    // Options de tracé de l'engrenage : épaisseur et couleur d'affichage des tracés, partagées par les plumes et les formes
    void pathDisplayOptions()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Pen);
        const int work = s->drawingPath();
        s->pathAt(work)->subpaths.push_back({false, {img::Knot::corner(20, 100), img::Knot::corner(180, 100)}});
        s->pathEdited(QStringLiteral("test"));
        s->setActivePath(work);
        QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* thickness = page->findChild<QDoubleSpinBox*>(QStringLiteral("pathThickness"));
        auto* color = page->findChild<QToolButton*>(QStringLiteral("pathColor"));
        auto* reset = page->findChild<QToolButton*>(QStringLiteral("pathColorDefault"));
        QVERIFY(thickness && thickness->isEnabled() && color && color->isEnabled());
        QVERIFY(reset && !reset->isEnabled() && !w.tools().pathColor.isValid());
        const auto chip = [](QToolButton* b) { return b->icon().pixmap(14, 14).toImage().pixelColor(7, 7); };
        const QColor accent = QApplication::palette().color(QPalette::Active, QPalette::Highlight);
        QCOMPARE(chip(color), accent);
        thickness->setValue(5);
        const auto pick = [&](QColor chosen, bool accept) {
            auto* menu = qobject_cast<QMenu*>(color->window());
            QVERIFY(menu);
            menu->popup(page->mapToGlobal(QPoint(15, 15)));
            QTRY_VERIFY(color->isVisible());
            bool opened = false;
            QTimer::singleShot(40, &w, [&] {
                auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                opened = true;
                dlg->setColor(chosen);
                if (accept) dlg->accept();
                else dlg->reject();
            });
            QTest::mouseClick(color, Qt::LeftButton);
            menu->close();
            QVERIFY(opened);
        };
        pick(QColor(17, 27, 38), false);
        QVERIFY(!reset->isEnabled() && !w.tools().pathColor.isValid());
        pick(QColor(0xff, 0x4a, 0x4a), true);
        QVERIFY(reset->isEnabled());
        QCOMPARE(w.tools().pathThickness, 5.0);
        QCOMPARE(w.tools().pathColor, QColor(0xff, 0x4a, 0x4a));
        // L'écran : une ligne rouge d'au moins 4 px d'épaisseur au milieu du tracé
        const QImage shot = canvasView(canvas);
        const QPoint mid = canvas->fromDoc({100, 100}).toPoint();
        int reds = 0;
        for (int dy = -4; dy <= 4; ++dy) {
            const QColor c = shot.pixelColor((mid + QPoint(0, dy)) * shot.devicePixelRatio());
            if (c.red() > 200 && c.green() < 110 && c.blue() < 110) ++reds;
        }
        QVERIFY2(reds >= 4, qPrintable(QString::number(reds)));
        // La page des formes montre les mêmes réglages
        w.setTool(Tool::Rectangle);
        page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        QCOMPARE(page->findChild<QDoubleSpinBox*>(QStringLiteral("pathThickness"))->value(), 5.0);
        // Plume › Élastique : après un clic, le segment suivant suit le pointeur (rien sans l'option)
        {
            w.tools().pathThickness = 3;
            w.setTool(Tool::Pen);
            QWidget* penPage = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
            auto* rubber = penPage->findChild<QCheckBox*>(QStringLiteral("rubberBand"));
            QVERIFY(rubber && rubber->isEnabled() && !rubber->isChecked());
            s->setActivePath(-1);
            const QPoint a = canvas->fromDoc({30, 40}).toPoint(), b = canvas->fromDoc({170, 40}).toPoint();
            QTest::mouseClick(canvas, Qt::LeftButton, {}, a);
            QVERIFY(canvas->penSubpath() >= 0);
            const auto redAt = [&](QPointF d) {
                const QImage shot = canvasView(canvas);
                const QPoint q = canvas->fromDoc(d).toPoint();
                const QColor c = shot.pixelColor(q * shot.devicePixelRatio());
                return c.red() > 200 && c.green() < 110;
            };
            QTest::mouseMove(canvas, b);
            QVERIFY(!redAt({100, 40}));
            rubber->setChecked(true);
            QTest::mouseMove(canvas, b + QPoint(0, 1));
            QTest::mouseMove(canvas, b);
            QVERIFY(redAt({100, 40}));
            canvas->endPath();
            // Plume de courbure : le même engrenage et le même réglage ; sur deux points, le pointeur montre la courbe du clic
            // suivant, et Réinitialiser l'outil coupe Élastique (PhotoCraft #33411)
            w.setTool(Tool::CurvaturePen);
            penPage = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
            auto* both = penPage->findChild<QCheckBox*>(QStringLiteral("rubberBand"));
            QVERIFY(both && both != rubber && both->isChecked());
            s->setActivePath(-1);
            const auto place = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
            QTest::mouseClick(canvas, Qt::LeftButton, {}, place(30, 120));
            QTest::mouseClick(canvas, Qt::LeftButton, {}, place(100, 120));
            const auto nearby = [&] { // points rouges au-dessus de la corde, loin des points d'ancrage
                const QImage shot = canvasView(canvas);
                const QRect zone(place(45, 90), place(85, 117));
                int n = 0;
                for (int y = zone.top(); y <= zone.bottom(); ++y)
                    for (int x = zone.left(); x <= zone.right(); ++x)
                        if (const QColor q = shot.pixelColor(QPoint(x, y) * shot.devicePixelRatio()); q.red() > 200 && q.green() < 110) ++n;
                return n;
            };
            QTest::mouseMove(canvas, place(150, 169));
            QTest::mouseMove(canvas, place(150, 170));
            QVERIFY(nearby() > 10); // le premier segment se courberait
            both->setChecked(false);
            QTest::mouseMove(canvas, place(150, 169));
            QCOMPARE(nearby(), 0);
            both->setChecked(true);
            canvas->endPath();
            resetTool(w.tools(), Tool::CurvaturePen);
            QVERIFY(!w.tools().rubberBand && !w.tools().pathColor.isValid());
            w.tools().pathColor = QColor(0xff, 0x4a, 0x4a);
            w.tools().pathThickness = 3;
        }
        auto* shapeColor = page->findChild<QToolButton*>(QStringLiteral("pathColor"));
        QVERIFY(shapeColor);
        QCOMPARE(chip(shapeColor), QColor(0xff, 0x4a, 0x4a));
        // Préférences › Repères, grille et tranches › Tracé : le même réglage que l'engrenage (PhotoCraft #18995) ;
        // Commandes › Couleur des commandes, séparateur après Par défaut
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* color = dlg->findChild<QComboBox*>(QStringLiteral("prefsPathColor"));
            auto* width = dlg->findChild<QComboBox*>(QStringLiteral("prefsPathWidth"));
            auto* control = dlg->findChild<QComboBox*>(QStringLiteral("prefsControlColor"));
            QVERIFY(color && width && control && dlg->findChild<QLabel*>(QStringLiteral("prefsPathPreview")));
            QCOMPARE(color->count(), 10);
            QCOMPARE(color->currentText(), QStringLiteral("Rouge clair"));
            QCOMPARE(width->currentText(), QStringLiteral("3 px"));
            QCOMPARE(width->count(), 5); // Autre, séparateur, 1, 2, 3 px
            QCOMPARE(control->count(), 15);
            QCOMPARE(control->currentText(), QStringLiteral("Par défaut"));
            const int cyan = color->findText(QStringLiteral("Cyan"));
            color->setCurrentIndex(cyan);
            emit color->activated(cyan);
            width->setEditText(QStringLiteral("2,5 px"));
            emit width->lineEdit()->editingFinished();
            width->setEditText(QStringLiteral("40"));
            emit width->lineEdit()->editingFinished();
            QCOMPARE(width->currentText(), QStringLiteral("8 px"));
            width->setEditText(QStringLiteral("2,5"));
            emit width->lineEdit()->editingFinished();
            QCOMPARE(width->currentText(), QStringLiteral("2,5 px"));
            dlg->accept();
        });
        w.command(QStringLiteral("edit.preferences.guidesGridAndSlices"))->trigger();
        QCOMPARE(w.tools().pathColor, QColor(0x4a, 0xff, 0xff));
        QCOMPARE(w.tools().pathThickness, 2.5);
        QCOMPARE(page->findChild<QDoubleSpinBox*>(QStringLiteral("pathThickness"))->value(), 2.5);
        QCOMPARE(chip(shapeColor), QColor(0x4a, 0xff, 0xff));
        QCOMPARE(chip(color), chip(shapeColor));
        auto* shapeReset = page->findChild<QToolButton*>(QStringLiteral("pathColorDefault"));
        QVERIFY(shapeReset && shapeReset->isEnabled());
        shapeReset->click();
        QVERIFY(!reset->isEnabled() && !shapeReset->isEnabled());
        QVERIFY(!w.tools().pathColor.isValid());
        QCOMPARE(chip(color), accent);
        QCOMPARE(chip(shapeColor), accent);
        QCOMPARE(w.tools().pathThickness, 2.5);
        // Une couleur personnalisée identique à l'accent reste un choix explicite.
        pick(accent, true);
        QVERIFY(reset->isEnabled());
        pick(Qt::black, false);
        QCOMPARE(w.tools().pathColor, accent);
        reset->click();
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* choice = dlg->findChild<QComboBox*>(QStringLiteral("prefsPathColor"));
            QCOMPARE(choice->currentText(), QStringLiteral("Par défaut"));
            QCOMPARE(choice->count(), 10);
            dlg->reject();
        });
        w.command(QStringLiteral("edit.preferences.guidesGridAndSlices"))->trigger();
    }

    void pathColorSettings()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath(QStringLiteral("traces.ini")), QSettings::IniFormat);
        ToolState t;
        const QColor oldBlue(0, 120, 215);
        t.pathColor = oldBlue;
        saveToolSettings(settings, t);
        ToolState back;
        loadToolSettings(settings, back);
        QCOMPARE(back.pathColor, oldBlue);
        settings.setValue(QStringLiteral("tools/version"), 2);
        loadToolSettings(settings, back);
        QVERIFY(!back.pathColor.isValid());
        settings.setValue(QStringLiteral("tools/pathColor"), QStringLiteral("#123456"));
        loadToolSettings(settings, back);
        QCOMPARE(back.pathColor, QColor(0x12, 0x34, 0x56));
        t.pathColor = QColor();
        saveToolSettings(settings, t);
        loadToolSettings(settings, back);
        QVERIFY(!back.pathColor.isValid());
    }

    // Alignement et Disposition des tracés : Sélection de tracé sur trois composants, Maj + clic pour en ajouter
    void pathAlignArrange()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Pen);
        const int work = s->drawingPath();
        const auto sq = [](double x, double y, double ww) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + ww, y), img::Knot::corner(x + ww, y + ww), img::Knot::corner(x, y + ww)};
            return sp;
        };
        s->pathAt(work)->subpaths = {sq(10, 10, 20), sq(80, 40, 30), sq(150, 70, 25)};
        s->pathEdited(QStringLiteral("test"));
        s->setActivePath(work);
        w.setTool(Tool::PathSelection);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 10));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(95, 40));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(160, 70));
        QCOMPARE(canvas->pathSelection().size(), size_t(12));
        // Opération choisie avec des composants choisis : eux seuls changent (le premier combine toujours), l'outil
        // garde la sienne ; sans composant choisi, c'est celle de l'outil
        {
            auto* subtract = w.findChild<QAction*>(QStringLiteral("pathOp1"));
            QVERIFY(subtract);
            const img::PathOp tool = w.tools().pathOp, first = s->pathAt(work)->subpaths[0].op;
            QVERIFY(tool != img::PathOp::Subtract);
            subtract->trigger();
            QVERIFY(s->pathAt(work)->subpaths[0].op == first);
            QVERIFY(s->pathAt(work)->subpaths[1].op == img::PathOp::Subtract && s->pathAt(work)->subpaths[2].op == img::PathOp::Subtract);
            QVERIFY(w.tools().pathOp == tool);
            s->undo();
            QVERIFY(canvas->pathSelection().empty() || canvas->pathSelection().size() == 12);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 150));
            QVERIFY(canvas->pathSelection().empty());
            subtract->trigger();
            QVERIFY(w.tools().pathOp == img::PathOp::Subtract);
            w.tools().pathOp = tool;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 10));
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(95, 40));
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(160, 70));
        }
        // Alt + glisser : les copies des sous-tracés choisis se déplacent, en dernier ; les originaux restent
        const int states = s->history().index() + 1;
        QTest::mousePress(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 10));
        QTest::mouseMove(canvas, at(40, 25));
        QTest::mouseMove(canvas, at(50, 30));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::AltModifier, at(50, 30));
        QCOMPARE(s->pathAt(work)->subpaths.size(), size_t(6));
        for (size_t i = 0; i < 3; ++i) {
            const auto from = img::subpathBounds(s->pathAt(work)->subpaths[i]), to = img::subpathBounds(s->pathAt(work)->subpaths[i + 3]);
            QCOMPARE(from[0], (std::array{10., 80., 150.}[i]));
            QVERIFY(std::abs(to[0] - from[0] - 30) < 1 && std::abs(to[1] - from[1] - 20) < 1);
        }
        QCOMPARE(canvas->pathSelection().begin()->first, 3);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Dupliquer le tracé"));
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 10)); // un simple clic ne copie rien
        QCOMPARE(s->pathAt(work)->subpaths.size(), size_t(3));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 150));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 10));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(95, 40));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(160, 70));
        QCOMPARE(canvas->pathSelection().size(), size_t(12));
        QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* align = page->findChild<QToolButton*>(QStringLiteral("pathAlign"));
        auto* arrange = page->findChild<QToolButton*>(QStringLiteral("pathArrange"));
        QVERIFY(align && align->isEnabled() && arrange && arrange->isEnabled());
        // Aligner les bords supérieurs : tous à 10, un état d'historique
        align->menu()->findChild<QAction*>(QStringLiteral("pathAlign0_3"))->trigger();
        const img::Path& path = *s->pathAt(work);
        for (const img::Subpath& sp : path.subpaths) QCOMPARE(img::subpathBounds(sp)[1], 10.0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Aligner les composants"));
        // Répartir les centres horizontaux : 20, 95, 162,5 → 20, 91,25, 162,5
        align->menu()->findChild<QAction*>(QStringLiteral("pathAlign1_1"))->trigger();
        QCOMPARE(img::subpathBounds(s->pathAt(work)->subpaths[1])[0], 76.25);
        // Aligner sur la zone de travail : bords droits à 200
        align->menu()->findChild<QAction*>(QStringLiteral("pathAlignToCanvas"))->trigger();
        QVERIFY(w.tools().pathAlignToCanvas);
        align->menu()->findChild<QAction*>(QStringLiteral("pathAlign0_2"))->trigger();
        for (const img::Subpath& sp : s->pathAt(work)->subpaths) QCOMPARE(img::subpathBounds(sp)[2], 200.0);
        w.tools().pathAlignToCanvas = false;
        // Disposition : seul le premier composant choisi, mis au premier plan (en fin de liste)
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({100, 150}).toPoint()); // dans le vide
        QVERIFY(canvas->pathSelection().empty());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({180, 30}).toPoint()); // coin du premier carré
        const img::Subpath first = s->pathAt(work)->subpaths[0];
        QCOMPARE(canvas->pathSelection().size(), size_t(4));
        arrange->menu()->findChild<QAction*>(QStringLiteral("pathArrange0"))->trigger();
        QCOMPARE(s->pathAt(work)->subpaths.back(), first);
        QCOMPARE(canvas->pathSelection().begin()->first, 2);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Mettre la forme au premier plan"));
        s->undo();
        QCOMPARE(s->pathAt(work)->subpaths.front(), first);
    }

    // Plume en mode Forme : le premier clic crée un calque de forme « Forme 1 », les clics suivants ajoutent ses points ;
    // la Plume libre aussi
    void penShapeMode()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.tools().foreground = QColor(255, 0, 0);
        w.setTool(Tool::Pen);
        QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* mode = page->findChild<QComboBox*>(QStringLiteral("penMode"));
        QVERIFY(mode);
        auto* model = qobject_cast<QStandardItemModel*>(mode->model());
        QVERIFY(model->item(0)->isEnabled() && !model->item(2)->isEnabled());
        QVERIFY(!page->findChild<QToolButton*>(QStringLiteral("shapeFill"))->isVisibleTo(page));
        mode->setCurrentIndex(0);
        QVERIFY(w.tools().penShape);
        w.tools().shape.fill = Qt::red; // fond noir par défaut
        // Mode Forme : Fond, Contour, L et H dans la barre, comme Photoshop
        QVERIFY(page->findChild<QToolButton*>(QStringLiteral("shapeFill"))->isVisibleTo(page));
        QVERIFY(page->findChild<QToolButton*>(QStringLiteral("shapeStroke"))->isVisibleTo(page));
        const int layers = d.layerCount();
        const int states = s->history().count();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(d.layerCount(), layers + 1);
        QVERIFY(d.activeLayer()->shape);
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Forme 1"));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Nouveau calque de forme"));
        QCOMPARE(s->history().count(), states + 1);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(120, 20));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(120, 120));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20)); // fermé sur le premier point
        QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), size_t(1));
        QVERIFY(d.activeLayer()->vmask->path.subpaths[0].closed);
        uint8_t px[4];
        d.composite({90, 40, 1, 1}, px, 4); // dans le triangle : rouge
        QVERIFY(px[0] == 255 && px[1] == 0);
        canvas->endPath();
        // Annuler jusqu'avant le calque de forme
        while (s->history().index() > states - 1) s->undo();
        QCOMPARE(d.layerCount(), layers);
        // Plume libre : un calque de forme d'après le trait
        w.setTool(Tool::FreeformPen);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(30, 150));
        for (int i = 1; i <= 10; ++i) QTest::mouseMove(canvas, at(30 + i * 10, 150 + (i % 2) * 5));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(130, 150));
        QCOMPARE(d.layerCount(), layers + 1);
        QVERIFY(d.activeLayer()->shape);
        w.tools().penShape = false;
    }

    // Tab : panneaux, outils et barre d'options masqués puis rendus ; Maj + Tab : les panneaux seuls ; dans un champ,
    // Tab garde son rôle
    void tabHidesPanels()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        canvas->setFocus();
        QWidget* layers = w.panel(QStringLiteral("layers"));
        auto* bar = w.findChild<OptionsBar*>();
        QTRY_VERIFY(layers->isVisible() && bar->isVisible());
        QTest::keyClick(canvas, Qt::Key_Tab);
        QCOMPARE(w.panelsHidden(), 1);
        QTRY_VERIFY(!layers->isVisible());
        QVERIFY(!bar->isVisible());
        QTest::keyClick(canvas, Qt::Key_Tab);
        QCOMPARE(w.panelsHidden(), 0);
        QTRY_VERIFY(layers->isVisible());
        QVERIFY(bar->isVisible());
        QVERIFY(canvas->hasFocus());
        QTest::keyClick(canvas, Qt::Key_Backtab, Qt::ShiftModifier);
        QCOMPARE(w.panelsHidden(), 2);
        QTRY_VERIFY(!layers->isVisible());
        QVERIFY(bar->isVisible());
        QTest::keyClick(canvas, Qt::Key_Backtab, Qt::ShiftModifier);
        QCOMPARE(w.panelsHidden(), 0);
        QTRY_VERIFY(layers->isVisible());
        // Dans un champ de la barre d'options : pas de masquage
        w.setTool(Tool::Brush);
        QAbstractSpinBox* field = nullptr;
        for (QAbstractSpinBox* f : bar->findChildren<QAbstractSpinBox*>())
            if (f->isVisible() && f->isEnabled()) field = f;
        QVERIFY(field);
        field->setFocus();
        QTRY_VERIFY(field->hasFocus());
        QTest::keyClick(field, Qt::Key_Tab);
        QCOMPARE(w.panelsHidden(), 0);
    }

    void roundShapeCorners()
    {
        MainWindow w;
        auto* s = w.newDocument(160, 100, true)->session();
        auto* action = w.command(QStringLiteral("shape.roundCorners"));
        QVERIFY(action && !action->isEnabled());
        img::LiveShape live;
        live.rect = {105, 10, 40, 40};
        const int rect = s->newShapeLayer(img::livePath(live), {255, 0, 0, 255}, QStringLiteral("Rectangle"), {}, {}, true, live);
        QVERIFY(!action->isEnabled());
        const auto first = img::rectShape(5, 5, 40, 40), second = img::rectShape(55, 5, 40, 40);
        const int a = s->newShapeLayer(first, {255, 0, 0, 255}, QStringLiteral("Forme"));
        const int b = s->newShapeLayer(second, {0, 0, 255, 255}, QStringLiteral("Forme"));
        QVERIFY(action->isEnabled());
        auto* quick = w.findChild<QPushButton*>(QStringLiteral("shape.roundCorners"));
        QVERIFY(quick && quick->isEnabled());
        const auto path = [&](int i) { return s->doc().layer(i).vmask->path; };
        const auto select = [&] {
            s->doc().setActive(b);
            for (int i : {0, rect, a}) s->doc().setLayerSelected(i, true);
            s->layersChanged();
        };
        select();
        const int states = s->history().count();
        const QImage original = s->render();
        QImage rounded;
        const auto dialog = [&](bool accept) {
            QTimer::singleShot(0, &w, [&, accept] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* radius = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("cornerRadius"));
                auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
                QVERIFY(radius && preview && preview->isChecked());
                QCOMPARE(radius->minimum(), 1.);
                QCOMPARE(radius->maximum(), 10000.);
                QCOMPARE(radius->value(), 10.);
                QVERIFY(s->render() != original);
                QCOMPARE(path(a).subpaths[0].knots.size(), size_t(8));
                QCOMPARE(path(b).subpaths[0].knots.size(), size_t(8));
                QVERIFY(path(rect) == img::livePath(live));
                preview->setChecked(false);
                QCOMPARE(s->render(), original);
                radius->setValue(5.5);
                QCOMPARE(s->render(), original);
                preview->setChecked(true);
                rounded = s->render();
                QVERIFY(rounded != original);
                QCOMPARE(s->history().count(), states);
                if (accept) dlg->accept();
            });
        };
        dialog(false);
        quick->click();
        QCOMPARE(s->render(), original);
        QVERIFY(path(a) == first && path(b) == second);
        QCOMPARE(s->history().count(), states);
        dialog(true);
        action->trigger();
        QCOMPARE(s->render(), rounded);
        QCOMPARE(s->history().count(), states + 1);
        QVERIFY(img::liveShape(*s->doc().layer(rect).vmask));
        s->undo();
        QCOMPARE(s->render(), original);
        s->redo();
        QCOMPARE(s->render(), rounded);
        s->setLayerLocks(a, img::LockPixels);
        select();
        const int locked = s->history().count();
        QTimer::singleShot(0, &w, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            box->accept();
        });
        action->trigger();
        QCOMPARE(s->history().count(), locked);
        QCOMPARE(s->render(), rounded);
    }

    void combineShapes()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        const auto rect = [](double x, double y, double ww, double hh) {
            img::Path p;
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + ww, y), img::Knot::corner(x + ww, y + hh), img::Knot::corner(x, y + hh)};
            p.subpaths.push_back(sp);
            return p;
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto alpha = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const int a = s->newShapeLayer(rect(10, 10, 40, 40), {255, 0, 0, 255}, QStringLiteral("Rectangle"));
        const int b = s->newShapeLayer(rect(40, 20, 20, 20), {0, 0, 255, 255}, QStringLiteral("Rectangle"));
        QVERIFY(a >= 0 && b > a);
        const int layers = s->doc().layerCount();
        // Les deux calques sélectionnés : fusionnés dans le plus haut, qui garde son remplissage
        s->doc().setActive(b);
        s->doc().setLayerSelected(a, true);
        s->layersChanged();
        QTRY_VERIFY(w.command(QStringLiteral("layer.combineShapes.subtractFrontShape"))->isEnabled());
        s->doc().setLayerSelected(0, true); // un calque qui n'est pas une forme
        s->layersChanged();
        QTRY_VERIFY(!w.command(QStringLiteral("layer.combineShapes.subtractFrontShape"))->isEnabled());
        s->doc().setLayerSelected(0, false);
        s->layersChanged();
        QTRY_VERIFY(w.command(QStringLiteral("layer.combineShapes.subtractFrontShape"))->isEnabled());
        w.command(QStringLiteral("layer.combineShapes.subtractFrontShape"))->trigger();
        QCOMPARE(s->doc().layerCount(), layers - 1);
        QCOMPARE(label(), QStringLiteral("Soustraire la forme du premier plan"));
        const img::Layer& top = *s->doc().activeLayer();
        QVERIFY(top.shape);
        QCOMPARE(QString::fromStdString(top.name), QStringLiteral("Rectangle 2"));
        QCOMPARE(int(top.vmask->path.subpaths.size()), 2);
        QCOMPARE(int(top.vmask->path.subpaths[1].op), int(img::PathOp::Subtract));
        QCOMPARE(alpha(20, 20), QColor(0, 0, 255)); // remplissage du calque du haut
        QCOMPARE(alpha(45, 30), QColor(255, 255, 255)); // zone soustraite
        // Un seul calque : les quatre opérations sont grisées (PhotoCraft) ; la barre d'options change ses composants
        QTRY_VERIFY(!w.command(QStringLiteral("layer.combineShapes.unite"))->isEnabled());
        QVERIFY(s->combineShapes(img::PathOp::Combine, QStringLiteral("Réunir les formes")));
        QCOMPARE(int(s->doc().activeLayer()->vmask->path.subpaths[1].op), int(img::PathOp::Combine));
        QCOMPARE(alpha(45, 30), QColor(0, 0, 255));
        // Fusionner les composants (Opérations de tracé, hors du menu Calque comme dans PhotoCraft) : un seul contour, même surface.
        // En mode Forme : en mode Tracé, la forme active mais non choisie n'est pas visée
        w.tools().penShape = true;
        emit w.findChild<OptionsBar*>()->mergeComponentsRequested();
        QCOMPARE(label(), QStringLiteral("Fusionner les composants de forme"));
        QCOMPARE(int(s->doc().activeLayer()->vmask->path.subpaths.size()), 1);
        QCOMPARE(alpha(55, 30), QColor(0, 0, 255));
        QCOMPARE(alpha(55, 45), QColor(255, 255, 255));
        s->undo();
        s->undo();
        s->undo();
        QCOMPARE(s->doc().layerCount(), layers);
    }

    // Le même outil donne le sélecteur sur l'image et le menu des couleurs à côté (PhotoCraft #25107).
    void paintingPasteboard()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(100, 80, true);
        const QPoint global = canvas->mapToGlobal(canvas->rect().center());
        const auto reset = qScopeGuard([&] {
            w.setTool(Tool::Brush);
            w.contextChoice_ = QStringLiteral("Par défaut");
            emit canvas->contextMenuRequested(QPointF(-5, 40), global);
            w.contextChoice_.clear();
        });
        for (auto tool : {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::MixerBrush, Tool::CloneStamp, Tool::PatternStamp,
                          Tool::HistoryBrush, Tool::ArtHistoryBrush, Tool::Blur, Tool::Sharpen, Tool::Smudge, Tool::Dodge, Tool::Burn, Tool::Sponge}) {
            w.setTool(tool);
            w.contextChoice_ = QStringLiteral("Gris clair");
            emit canvas->contextMenuRequested(QPointF(100, 40), global);
            QVERIFY(!QApplication::activePopupWidget());
            QCOMPARE(canvas->pasteboard(), QColor(191, 191, 191));
            w.contextChoice_ = QStringLiteral("Noir");
            emit canvas->contextMenuRequested(QPointF(30, -0.5), global);
            QCOMPARE(canvas->pasteboard(), QColor(Qt::black));
            emit canvas->contextMenuRequested(QPointF(99.9, 79.9), global);
            auto* popup = QApplication::activePopupWidget();
            QVERIFY2(popup && popup->findChild<QTreeWidget*>(QStringLiteral("brushPresetList")), qPrintable(toolName(tool)));
            popup->close();
        }
        // Le Correcteur garde sa forme compacte, même hors de l’image.
        w.setTool(Tool::Healing);
        emit canvas->contextMenuRequested(QPointF(-5, 40), global);
        auto* compact = QApplication::activePopupWidget();
        QVERIFY(compact && compact->findChild<QWidget*>(QStringLiteral("compactBrush"))->isVisible());
        compact->close();
        w.contextChoice_.clear();
    }

    // Le menu de la bande de tête d'une colonne finit par les réglages de l'espace de travail et la page des Préférences
    // qui les porte (PhotoCraft #11405, #27840)
    void columnMenuPreferences()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        QSettings().remove(QStringLiteral("prefs/autoShowHiddenPanels"));
        const auto reset = qScopeGuard([] { QSettings().remove(QStringLiteral("prefs/autoShowHiddenPanels")); });
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 80, true);
        QWidget* header = nullptr;
        const auto shown = [&] {
            for (QWidget* h : w.findChildren<QWidget*>(QStringLiteral("columnHeader")))
                if (h->isVisible()) header = h;
            return header != nullptr;
        };
        QTRY_VERIFY(shown());
        const auto choose = [&](const QString& text) {
            bool found = false;
            QTimer::singleShot(0, &w, [&] {
                auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                if (!menu) return;
                for (QAction* a : menu->actions())
                    if (a->text() == text) {
                        found = true;
                        a->trigger();
                    }
                menu->close();
            });
            QContextMenuEvent e(QContextMenuEvent::Mouse, QPoint(5, 5), header->mapToGlobal(QPoint(5, 5)));
            QApplication::sendEvent(header, &e);
            return found;
        };
        QVERIFY(Preferences::load().autoShowHiddenPanels);
        QVERIFY(choose(QStringLiteral("Afficher automatiquement les panneaux masqués")));
        QVERIFY(!Preferences::load().autoShowHiddenPanels);
        QString page;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            watch.stop();
            if (auto* pages = dlg->findChild<QListWidget*>(QStringLiteral("preferencesPages"))) page = pages->currentItem()->text();
            dlg->reject();
        });
        watch.start(20);
        QVERIFY(choose(QStringLiteral("Options d'interface…")));
        QTRY_COMPARE(page, QStringLiteral("Espace de travail"));
        w.close();
    }

    // Panneaux masqués par Tab ou par le plein écran : le pointeur au bord les fait reparaître sur l'image, qui ne bouge pas
    void hiddenPanelsAtTheEdge()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        QSettings().remove(QStringLiteral("prefs/autoShowHiddenPanels"));
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        auto* layers = w.findChild<LayersPanel*>();
        auto* dm = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* dock = dm->findDockWidget(QStringLiteral("layers"));
        QTRY_VERIFY(layers->isVisible());
        const auto at = [&](int x, int y) { return w.mapToGlobal(QPoint(x, y)); };
        const auto place = [&] { return QRect(canvas->mapTo(&w, QPoint()), canvas->size()); };
        const auto seen = [&](QWidget* x) { // vraiment sous le pointeur, pas seulement ouvert
            const QWidget* hit = w.childAt(x->mapTo(&w, x->rect().center()));
            return hit && (hit == x || x->isAncestorOf(hit));
        };
        w.togglePanels(true);
        QVERIFY(!layers->isVisible() && !w.toolBox()->isVisible() && w.titleBar()->isVisible());
        QVERIFY(!dock->isClosed()); // masqué, pas fermé : la disposition enregistrée reste la bonne
        QWidget* page = w.findChild<QWidget*>(QStringLiteral("documentsPage"));
        QCOMPARE(page->x(), 10); // bords libres
        QCOMPARE(page->geometry().right(), w.width() - 11);
        QTest::qWait(30);
        const QRect image = place();
        // Bord droit : 0,65 s
        w.trackEdges(at(w.width() - 3, 400), 1000);
        w.trackEdges(at(w.width() - 3, 400), 1600);
        QVERIFY(!w.edgeShown(1));
        w.trackEdges(at(w.width() - 3, 400), 1650);
        QVERIFY(w.edgeShown(1));
        QTRY_VERIFY(seen(layers));
        QVERIFY(!w.toolBox()->isVisible());
        QCOMPARE(place(), image);
        QVERIFY(seen(canvas)); // au milieu, l'image reste sous le pointeur
        // Sur les panneaux, ils restent ; après les avoir quittés 0,85 s, ils se cachent
        w.trackEdges(layers->mapToGlobal(QPoint(40, 60)), 5000);
        QVERIFY(w.edgeShown(1));
        w.trackEdges(at(400, 400), 6000);
        w.trackEdges(at(400, 400), 6800);
        QVERIFY(w.edgeShown(1));
        w.trackEdges(at(400, 400), 6850);
        QVERIFY(!w.edgeShown(1) && !layers->isVisible());
        // Passer au bord sans s'y arrêter ne montre rien
        w.trackEdges(at(2, 400), 7000);
        w.trackEdges(at(300, 400), 7100);
        w.trackEdges(at(2, 400), 7800);
        QVERIFY(!w.edgeShown(0));
        // Bord gauche : les outils
        w.trackEdges(at(2, 400), 8500);
        QVERIFY(w.edgeShown(0));
        QVERIFY(w.toolBox()->isVisible() && !layers->isVisible());
        QCOMPARE(place(), image);
        w.togglePanels(true); // Tab rend tout
        QCOMPARE(w.panelsHidden(), 0);
        QTRY_VERIFY(seen(layers) && w.toolBox()->isVisible());
        QVERIFY(!w.edgeShown(0));
        QVERIFY(page->parentWidget() != &w);
        // Maj + Tab : les panneaux seuls, les outils restent
        w.togglePanels(false);
        QVERIFY(w.toolBox()->isVisible() && !layers->isVisible());
        QVERIFY(page->x() >= w.toolBox()->geometry().right());
        // Une commande qui demande un panneau les rend
        w.command(QStringLiteral("window.panel.channels"))->trigger();
        QCOMPARE(w.panelsHidden(), 0);
        QVERIFY(dm->findDockWidget(QStringLiteral("channels"))->isCurrentTab());
        dock->setAsCurrentTab();
        // Panneau flottant : il suit les autres
        ads::CDockWidget* color = dm->findDockWidget(QStringLiteral("color"));
        color->setFloating();
        auto* floating = color->dockContainer()->floatingWidget();
        QTRY_VERIFY(floating->isVisible());
        w.togglePanels(true);
        QVERIFY(!floating->isVisible() && !color->isClosed());
        w.togglePanels(true);
        QVERIFY(floating->isVisible());

        // Plein écran : tout l'écran à l'image ; Tab montre tout par-dessus, Maj + Tab les panneaux seuls
        w.setScreenMode(2);
        QTRY_COMPARE(page->geometry(), w.rect());
        QVERIFY(!w.titleBar()->isVisible() && !w.statusBar()->isVisible());
        w.trackEdges(at(w.width() - 1, 400), 20000);
        w.trackEdges(at(w.width() - 1, 400), 20650);
        QVERIFY(!w.edgeShown(1));
        w.trackEdges(at(w.width() - 1, 400), 20700); // 0,7 s de ce côté
        QVERIFY(w.edgeShown(1));
        QTRY_VERIFY(seen(layers));
        w.togglePanels(true);
        QVERIFY(w.titleBar()->isVisible() && w.toolBox()->isVisible() && layers->isVisible());
        QCOMPARE(page->geometry(), w.rect()); // toujours tout l'écran, sous les panneaux
        w.togglePanels(false);
        QVERIFY(w.titleBar()->isVisible() && !layers->isVisible());
        w.togglePanels(true);
        QVERIFY(!w.titleBar()->isVisible() && !layers->isVisible());
        w.togglePanels(false);
        QVERIFY(!w.titleBar()->isVisible() && layers->isVisible());
        // Les outils seuls à gauche peuvent toujours reparaître au bord.
        w.trackEdges(at(2, 400), 21000);
        w.trackEdges(at(2, 400), 21650);
        QVERIFY(w.edgeShown(0) && w.toolBox()->isVisible());
        w.setScreenMode(0);
        QTRY_VERIFY(seen(layers) && w.titleBar()->isVisible());

        // Préférence désactivée : rien au bord, et pas de bord libre
        Preferences p = Preferences::load();
        p.autoShowHiddenPanels = false;
        p.save();
        {
            MainWindow other;
            other.resize(1200, 800);
            other.show();
            QVERIFY(QTest::qWaitForWindowExposed(&other));
            other.newDocument(100, 80, true)->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            other.togglePanels(true);
            QCOMPARE(other.findChild<QWidget*>(QStringLiteral("documentsPage"))->x(), 0);
            other.trackEdges(other.mapToGlobal(QPoint(1199, 400)), 0);
            other.trackEdges(other.mapToGlobal(QPoint(1199, 400)), 5000);
            QVERIFY(!other.edgeShown(1));
            other.close();
        }
        p.autoShowHiddenPanels = true;
        p.save();
    }

    // Maj + Tab en plein écran : toutes les colonnes, même à gauche, sans la barre d'outils (PhotoCraft #28305).
    void fullScreenShiftTabDocks()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        QSettings().remove(QStringLiteral("prefs/autoShowHiddenPanels"));
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        auto* dm = w.findChild<ads::CDockManager*>();
        auto* left = dm->findDockWidget(QStringLiteral("paths"));
        auto* bottom = dm->findDockWidget(QStringLiteral("channels"));
        auto* right = dm->findDockWidget(QStringLiteral("layers"));
        dm->addDockWidget(ads::LeftDockWidgetArea, left);
        dm->addDockWidget(ads::BottomDockWidgetArea, bottom, dm->centralWidget()->dockAreaWidget());
        right->setAsCurrentTab();
        QTRY_VERIFY(left->isVisible() && bottom->isVisible() && right->isVisible());
        w.setScreenMode(2);
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        canvas->setFocus();
        auto* page = w.findChild<QWidget*>(QStringLiteral("documentsPage"));
        QTRY_COMPARE(page->geometry(), w.rect());
        QVERIFY(!left->isVisible() && !bottom->isVisible() && !right->isVisible());
        QTest::keyClick(canvas, Qt::Key_Backtab, Qt::ShiftModifier);
        QTRY_VERIFY(left->isVisible() && bottom->isVisible() && right->isVisible());
        QCOMPARE(page->geometry(), w.rect());
        QVERIFY(!w.toolBox()->isVisible());
        const QPoint edge = w.mapToGlobal(QPoint(2, w.height() / 2));
        w.trackEdges(edge, 1000);
        w.trackEdges(edge, 1650);
        QVERIFY(!w.edgeShown(0) && !w.toolBox()->isVisible());
        QTest::keyClick(canvas, Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(!left->isVisible() && !bottom->isVisible() && !right->isVisible());
        QVERIFY(!w.toolBox()->isVisible());
        w.setScreenMode(0);
    }

    // Affichage › Plein écran et le bouton de la barre d'outils annoncent comment en sortir ; la touche F non
    void fullScreenNotice()
    {
        const QString key = QStringLiteral("dialogs/fullScreenSkip");
        QSettings().remove(key);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 80, true);
        int asked = 0;
        // Un raccourci ne part que d'une fenêtre active : elle le redevient un peu après la boîte ou le changement de mode
        const auto pressF = [&] {
            w.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&w));
            QTest::keyClick(&w, Qt::Key_F);
        };
        const auto answer = [&](QMessageBox::StandardButton button, bool skip) {
            QTimer::singleShot(0, &w, [&, button, skip] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                ++asked;
                QVERIFY(box->text().contains(QStringLiteral("Tab")));
                box->checkBox()->setChecked(skip);
                box->button(button)->click();
            });
        };
        QAction* full = w.command(QStringLiteral("view.screenMode.fullScreen"));
        answer(QMessageBox::Cancel, true); // annulé : ni plein écran, ni « Ne plus afficher »
        full->trigger();
        QCOMPARE(asked, 1);
        QCOMPARE(w.screenMode(), 0);
        QVERIFY(!full->isChecked() && !QSettings().contains(key));
        auto* button = w.toolBox()->findChild<QToolButton*>(QStringLiteral("screenMode"));
        QVERIFY(button && button->isEnabled());
        QTest::mouseClick(button, Qt::LeftButton);
        QCOMPARE(w.screenMode(), 1);
        answer(QMessageBox::Ok, true);
        w.chooseScreenMode(2);
        QCOMPARE(asked, 2);
        QCOMPARE(w.screenMode(), 2);
        QVERIFY(QSettings().value(key).toBool());
        pressF();
        QCOMPARE(w.screenMode(), 0);
        full->trigger(); // plus de question
        QCOMPARE(w.screenMode(), 2);
        w.setScreenMode(0);
        resetWarningDialogs();
        QVERIFY(!QSettings().contains(key));
        pressF();
        pressF();
        QCOMPARE(w.screenMode(), 2);
        QCOMPARE(asked, 2);
        w.setScreenMode(0);
        // L'avis rendu a « Ne plus afficher » coché, une fois (PhotoCraft #32420)
        for (const bool restored : {true, false}) {
            QTimer::singleShot(0, &w, [&, restored] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                ++asked;
                QCOMPARE(box->checkBox()->isChecked(), restored);
                box->button(QMessageBox::Cancel)->click();
            });
            full->trigger();
            QVERIFY(!QSettings().contains(key));
        }
        QCOMPARE(asked, 4);
    }

    // Tous les documents flottants, hors du mode standard : l'actif prend toute la zone, puis chaque fenêtre revient
    void fullScreenFloating()
    {
        QSettings().setValue(QStringLiteral("dialogs/fullScreenSkip"), true);
        const auto notice = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/fullScreenSkip")); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        DocumentArea* area = w.documentArea();
        CanvasWidget* a = w.newDocument(300, 200, true);
        CanvasWidget* b = w.newDocument(200, 200, true);
        // Un document ancré : les fenêtres restent
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        QVERIFY(area->isFloating(b) && !area->isFloating(a));
        w.setScreenMode(1);
        QVERIFY(area->floatingFrame(b) && area->floatingFrame(b)->isVisible() && area->floatingFrame(b)->size() != area->size());
        w.setScreenMode(0);
        w.command(QStringLiteral("window.arrange.floatAllInWindows"))->trigger();
        QApplication::processEvents();
        QWidget *fa = area->floatingFrame(a), *fb = area->floatingFrame(b);
        QVERIFY(fa && fb && fa != fb);
        const QRect ra = fa->geometry(), rb = fb->geometry();
        const QSize sa = a->size(), sb = b->size();
        QCOMPARE(w.currentCanvas(), b);
        for (int mode : {1, 2}) {
            w.setScreenMode(mode);
            const auto alone = [&](QWidget* shown, QWidget* view, QWidget* hidden) {
                return shown->isVisible() && !hidden->isVisible() && view->mapTo(area, QPoint()) == QPoint() && view->size() == area->size() &&
                       !shown->findChild<QWidget*>(QStringLiteral("floatingTitle"))->isVisible();
            };
            QTRY_VERIFY(alone(fb, b, fa));
            QVERIFY(!area->floatingFrame(b) && area->isFloating(b));
            if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.grab().save(out + QStringLiteral("/plein-ecran-flottant-%1.png").arg(mode));
            area->tabs()->setCurrentIndex(area->indexOf(a));
            QCOMPARE(w.currentCanvas(), a);
            QTRY_VERIFY(alone(fa, a, fb));
            w.setScreenMode(0);
            QTRY_VERIFY(fa->isVisible() && fb->isVisible());
            QCOMPARE(area->floatingFrame(a), fa);
            QCOMPARE(fa->geometry(), ra);
            QCOMPARE(fb->geometry(), rb);
            QTRY_COMPARE(a->size(), sa);
            QTRY_COMPARE(b->size(), sb);
            QCOMPARE(w.currentCanvas(), a);
            area->tabs()->setCurrentIndex(area->indexOf(b));
        }
    }

    void screenModes()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        const auto* layers = w.findChild<LayersPanel*>();
        QVERIFY(layers);
        QTRY_VERIFY(layers->isVisible());
        QCOMPARE(w.screenMode(), 0);
        // Plein écran : ni menus, ni panneaux, ni barres, fond noir
        QSettings().setValue(QStringLiteral("dialogs/fullScreenSkip"), true); // l'annonce a son essai, fullScreenNotice
        const auto notice = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/fullScreenSkip")); });
        w.command(QStringLiteral("view.screenMode.fullScreen"))->trigger();
        QCOMPARE(w.screenMode(), 2);
        QVERIFY(w.command(QStringLiteral("view.screenMode.fullScreen"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("view.screenMode.standard"))->isChecked());
        QTRY_VERIFY(!layers->isVisible());
        QVERIFY(!w.titleBar()->isVisible());
        QCOMPARE(canvas->pasteboard(), QColor(Qt::black));
        // F : le suivant (retour au mode standard), qui rend les panneaux
        QTest::keyClick(&w, Qt::Key_F);
        QCOMPARE(w.screenMode(), 0);
        QTRY_VERIFY(layers->isVisible());
        QVERIFY(w.titleBar()->isVisible());
        QCOMPARE(canvas->pasteboard(), QColor(0x19, 0x19, 0x19));
        // Avec barre de menus : panneaux et menus restent, les onglets des documents disparaissent
        QTest::keyClick(&w, Qt::Key_F);
        QCOMPARE(w.screenMode(), 1);
        QVERIFY(w.titleBar()->isVisible() && layers->isVisible());
        // … ainsi que la barre d'état et les barres de défilement ; Échap y retire la sélection, sans quitter le mode
        // (PhotoCraft #31565, #31531)
        auto* scroll = canvas->findChild<QScrollBar*>(QStringLiteral("canvasHScroll"));
        QVERIFY(!w.statusBar()->isVisible() && !scroll->isVisible());
        w.setTool(Tool::Eyedropper); // Déplacement, le Lasso et les rectangles de sélection la gardent (PhotoCraft #28387, #33060, #34073)
        canvas->session()->selectAll();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(w.screenMode(), 1);
        QVERIFY(!canvas->session()->doc().hasSelection());
        // Maj+F : le précédent
        QTest::keyClick(&w, Qt::Key_F, Qt::ShiftModifier);
        QCOMPARE(w.screenMode(), 0);
        QVERIFY(w.statusBar()->isVisible() && scroll->isVisible());
        // Clic droit hors de l'image : la couleur du tour, une par mode d'écran (PhotoCraft)
        const auto choose = [&](const QString& label) {
            w.contextChoice_ = label;
            emit canvas->contextMenuRequested(QPointF(-5, -5), QPoint());
            w.contextChoice_.clear();
        };
        w.setTool(Tool::Brush);
        choose(QStringLiteral("Gris clair"));
        QCOMPARE(canvas->pasteboard(), QColor(191, 191, 191));
        w.setScreenMode(1);
        QCOMPARE(canvas->pasteboard(), QColor(25, 25, 25));
        choose(QStringLiteral("Gris moyen"));
        QCOMPARE(canvas->pasteboard(), QColor(98, 98, 98));
        w.setScreenMode(0);
        QCOMPARE(canvas->pasteboard(), QColor(191, 191, 191));
        // Un plan de travail a sa propre couleur ; Barre d'espace + F passe à la suivante
        QVERIFY(canvas->session()->makeArtboard(QRect(0, 0, 50, 40), QStringLiteral("Plan")) >= 0);
        QCOMPARE(canvas->pasteboard(), QColor(25, 25, 25));
        QTest::keyPress(canvas, Qt::Key_Space);
        QTest::keyClick(&w, Qt::Key_F);
        QTest::keyRelease(canvas, Qt::Key_Space);
        QCOMPARE(w.screenMode(), 0);
        QCOMPARE(canvas->pasteboard(), QColor(Qt::black));
        QCOMPARE(Preferences::load().pasteboard, (std::array<int, 4>{4, 3, 1, 1}));
        Preferences().save();
    }

    void legacyUndoShortcuts()
    {
        QSettings settings;
        settings.clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        const auto key = QStringLiteral("prefs/useLegacyUndoShortcuts");
        const auto change = [&](MainWindow& w, bool on) {
            bool warned = false;
            QTimer::singleShot(0, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("legacyUndoShortcuts"));
                QVERIFY(box && box->isChecked() != on);
                QTimer::singleShot(0, dlg, [&] {
                    auto* msg = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    QVERIFY(msg);
                    warned = msg->text().contains(QStringLiteral("prochain lancement"));
                    msg->accept();
                });
                box->click();
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
            QVERIFY(warned);
            QCOMPARE(settings.value(key).toBool(), on);
        };
        {
            MainWindow w;
            change(w, true);
            QCOMPARE(w.command(QStringLiteral("edit.undo"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+Z")));
            QCOMPARE(w.command(QStringLiteral("edit.toggleLastState"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+Alt+Z")));
        }
        {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* canvas = w.newDocument(60, 40, true);
            auto* s = canvas->session();
            w.activateWindow();
            canvas->setFocus();
            QTRY_VERIFY(w.isActiveWindow());
            auto* toggle = w.command(QStringLiteral("edit.toggleLastState"));
            auto* back = w.command(QStringLiteral("history.stepBackward"));
            auto* forward = w.command(QStringLiteral("history.stepForward"));
            QVERIFY(toggle && back && forward);
            QVERIFY(w.command(QStringLiteral("edit.undo"))->shortcut().isEmpty());
            QVERIFY(w.command(QStringLiteral("edit.redo"))->shortcut().isEmpty());
            QMenu* menu = nullptr;
            for (auto* object : toggle->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(object)) menu = m;
            QVERIFY(menu);
            QCOMPARE(menu->actions().mid(0, 3), QList<QAction*>({toggle, forward, back}));
            QTRY_VERIFY(!toggle->isEnabled());
            for (int i = 1; i <= 3; ++i) {
                s->doc().addLayer("Calque");
                s->layersChanged();
                s->commit(QStringLiteral("Calque %1").arg(i));
            }
            QTRY_COMPARE(toggle->text(), QStringLiteral("Annuler Calque 3"));
            QTest::keyClick(canvas, Qt::Key_Z, Qt::ControlModifier);
            QTRY_COMPARE(s->history().count(), 3);
            QTRY_COMPARE(toggle->text(), QStringLiteral("Rétablir Calque 3"));
            QVERIFY(!forward->isEnabled());
            QTest::keyClick(canvas, Qt::Key_Z, Qt::ControlModifier);
            QTRY_COMPARE(s->history().count(), 4);
            QTest::keyClick(canvas, Qt::Key_Z, Qt::ControlModifier | Qt::AltModifier);
            QTRY_COMPARE(s->history().index(), 2);
            QTRY_COMPARE(toggle->text(), QStringLiteral("Annuler le changement d’état"));
            back->trigger();
            QTRY_COMPARE(s->history().index(), 1);
            toggle->trigger();
            QTRY_COMPARE(s->history().index(), 3);
            QTRY_COMPARE(toggle->text(), QStringLiteral("Rétablir le changement d’état"));
            toggle->trigger();
            QTRY_COMPARE(s->history().index(), 1);
            QTRY_VERIFY(forward->isEnabled());
            QTest::keyClick(canvas, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QTRY_COMPARE(s->history().index(), 2);
            s->jumpTo(0);
            QTRY_COMPARE(toggle->text(), QStringLiteral("Rétablir Calque 1"));
            toggle->trigger();
            QTRY_COMPARE(s->history().index(), 1);
            QVERIFY(s->purgeHistory(true));
            QTRY_COMPARE(toggle->text(), QStringLiteral("Annuler l’effacement de l’historique"));
            toggle->trigger();
            QTRY_COMPARE(s->history().count(), 4);
            change(w, false);
            QCOMPARE(toggle->shortcut(), QKeySequence(QStringLiteral("Ctrl+Z")));
        }
        MainWindow normal;
        QCOMPARE(normal.command(QStringLiteral("edit.undo"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+Z")));
        QCOMPARE(normal.command(QStringLiteral("edit.redo"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+Z")));
    }

    void undoClearHistory()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(60, 40, true)->session();
        auto* panel = w.findChild<HistoryPanel*>();
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("historyList"));
        QVERIFY(list);
        for (int i = 0; i < 2; ++i) {
            s->doc().addLayer("Calque");
            s->layersChanged();
            s->commit(QStringLiteral("Nouveau calque"));
        }
        s->undo();
        s->setUnsaved(false);
        QTRY_COMPARE(list->count(), 4);
        const auto id = s->history().stateId(1);
        QSignalSpy pixels(s, &Session::pixelsChanged);
        QVERIFY(s->purgeHistory(true));
        QTRY_COMPARE(list->count(), 2);
        auto* undo = w.command(QStringLiteral("edit.undo"));
        auto* redo = w.command(QStringLiteral("edit.redo"));
        QTRY_VERIFY(undo->isEnabled() && !redo->isEnabled());
        QVERIFY(w.command(QStringLiteral("edit.purge.histories"))->isEnabled());
        undo->trigger();
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(s->history().index(), 1);
        QCOMPARE(s->history().stateId(1), id);
        QTRY_VERIFY(redo->isEnabled());
        QVERIFY(s->purgeHistory(true));
        w.command(QStringLiteral("edit.toggleLastState"))->trigger();
        QTRY_COMPARE(list->count(), 4);
        QVERIFY(!s->isModified());
        QCOMPARE(pixels.count(), 0);
        redo->trigger();
        QCOMPARE(s->doc().layerCount(), 3);
        QVERIFY(s->purgeHistory(true));
        QVERIFY(s->purgeHistory());
        QTRY_VERIFY(!undo->isEnabled() && !redo->isEnabled());
        QVERIFY(!w.command(QStringLiteral("edit.purge.histories"))->isEnabled());
    }

    void purge()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, title, act] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()); d && d->windowTitle() == title) {
                    timer->stop();
                    timer->deleteLater();
                    act(d);
                }
            });
            timer->start(10);
        };
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        for (int i = 0; i < 3; ++i) {
            s->doc().addLayer("Calque");
            s->layersChanged();
            s->commit(QStringLiteral("Nouveau calque"));
        }
        QCOMPARE(s->history().count(), 4);
        QTRY_VERIFY(w.command(QStringLiteral("edit.purge.undo"))->isEnabled());
        // Annuler : l'état d'avant disparaît ; la confirmation refusée ne change rien
        whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { box->reject(); });
        w.command(QStringLiteral("edit.purge.undo"))->trigger();
        QCOMPARE(s->history().count(), 4);
        whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { qobject_cast<QMessageBox*>(box)->button(QMessageBox::Ok)->click(); });
        w.command(QStringLiteral("edit.purge.undo"))->trigger();
        QCOMPARE(s->history().count(), 3);
        QCOMPARE(s->history().index(), 2);
        QCOMPARE(int(s->doc().layers().size()), 4);
        QVERIFY(!s->fadeable());
        // Historiques : seul l'état courant reste, Annuler est grisé
        whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { qobject_cast<QMessageBox*>(box)->button(QMessageBox::Ok)->click(); });
        w.command(QStringLiteral("edit.purge.histories"))->trigger();
        QCOMPARE(s->history().count(), 1);
        QCOMPARE(int(s->doc().layers().size()), 4);
        QTRY_VERIFY(!w.command(QStringLiteral("edit.purge.undo"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("edit.purge.histories"))->isEnabled());
        // Presse-papiers : une image copiée est oubliée
        QApplication::clipboard()->setImage(QImage(4, 4, QImage::Format_RGB32));
        QTRY_VERIFY(w.command(QStringLiteral("edit.purge.clipboard"))->isEnabled());
        whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { qobject_cast<QMessageBox*>(box)->button(QMessageBox::Ok)->click(); });
        w.command(QStringLiteral("edit.purge.clipboard"))->trigger();
        QTRY_VERIFY(!w.command(QStringLiteral("edit.purge.clipboard"))->isEnabled());
        // « Ne plus afficher », une fois accepté, vaut pour les autres purges (PhotoCraft #29699)
        const auto askAgain = qScopeGuard([] { QSettings().remove(QStringLiteral("purge/skipQuestion")); });
        for (const bool accept : {false, true}) {
            QApplication::clipboard()->setImage(QImage(4, 4, QImage::Format_RGB32));
            QTRY_VERIFY(w.command(QStringLiteral("edit.purge.clipboard"))->isEnabled());
            whenDialog(QStringLiteral("Imagine"), [accept](QDialog* d) {
                auto* box = qobject_cast<QMessageBox*>(d);
                box->checkBox()->setChecked(true);
                box->button(accept ? QMessageBox::Ok : QMessageBox::Cancel)->click();
            });
            w.command(QStringLiteral("edit.purge.clipboard"))->trigger();
            QCOMPARE(QSettings().value(QStringLiteral("purge/skipQuestion")).toBool(), accept);
        }
        s->doc().addLayer("Calque");
        s->commit(QStringLiteral("Nouveau calque"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.purge.histories"))->isEnabled());
        w.command(QStringLiteral("edit.purge.histories"))->trigger();
        QCOMPARE(s->history().count(), 1);
    }

    // Groupe : la transformation manuelle, les rotations et les symétries emportent tout son contenu, comme Photoshop
    void transformGroup()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Rouge en (10..30, 10..30) sur « Calque 1 », bleu en (40..60, 10..30) sur un autre calque, dans un groupe
        d.layer(0).pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->addLayer();
        d.activeLayer()->pixels.fillRect({40, 10, 20, 20}, {0, 0, 255, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Remplir"));
        d.setLayerSelected(0, true);
        s->groupSelected(QStringLiteral("Groupe 1"));
        QVERIFY(d.activeLayer()->group);
        const auto px = [&](int x, int y) { return s->render().pixelColor(x, y); };
        for (const char* id : {"edit.freeTransform", "edit.transform.flipHorizontal", "edit.transform.rotate180"})
            QTRY_VERIFY2(w.command(QLatin1String(id))->isEnabled(), id);
        QVERIFY(!w.command(QStringLiteral("edit.fill"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("edit.transform.warp"))->isEnabled()); // un calque à la fois (PhotoCraft #18500)
        // Symétrie horizontale du groupe : autour du centre du cadre commun (10..60), le rouge passe à droite
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QCOMPARE(px(50, 20), QColor(255, 0, 0));
        QCOMPARE(px(20, 20), QColor(0, 0, 255));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Symétrie axe horizontal"));
        s->undo();
        QCOMPARE(px(20, 20), QColor(255, 0, 0));
        // Transformation manuelle : le cadre est celui des deux calques ; échelle 2 autour du centre (35, 20)
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming() && s->transformingMany());
        TransformState& t = w.tools().transform;
        QCOMPARE(t.box, QRectF(10, 10, 50, 20));
        t.scaleX = t.scaleY = 2; // rouge : -15..25, bleu : 45..85
        canvas->commitTransform();
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Transformation manuelle"));
        QCOMPARE(px(5, 10), QColor(255, 0, 0));
        QCOMPARE(px(80, 25), QColor(0, 0, 255));
        QCOMPARE(px(35, 20).alpha(), 0);
        QVERIFY(d.layer(0).visible && d.layer(1).visible); // remis visibles
        // Annuler la transformation (Échap) : rien ne change
        s->undo();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(px(20, 20), QColor(255, 0, 0));
        QCOMPARE(px(50, 20), QColor(0, 0, 255));
        // Un calque verrouillé dans le groupe empêche la transformation (avec un message)
        d.layer(0).locks = img::LockPosition;
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(!canvas->isTransforming());
    }

    // L'aperçu d'une transformation montre les objets dynamiques sans leurs filtres, dans un groupe et parmi plusieurs
    // calques comme seuls ; la boîte garde le cadre filtré, la validation refait les filtres (PhotoCraft #25570)
    void transformSmartFilterPreview()
    {
        const QString skipKey = QStringLiteral("dialogs/transformFiltersSkip");
        QSettings().remove(skipKey);
        const auto forget = qScopeGuard([&] { QSettings().remove(skipKey); });
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Move);
        canvas->zoomActual();
        canvas->centerOn({100, 50});
        // Un carré rouge (20, 20, 40, 40) dans un objet dynamique, que son filtre remplace par du vert plus large
        s->addLayer();
        d.activeLayer()->pixels.fillRect({20, 20, 40, 40}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Carré"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const auto filter = [&](int layer, img::Rect to) {
            return s->editLayers([=](img::Document& doc) {
                return img::editSmartFilters(doc.layer(layer), doc.bounds(), [=](img::SmartObject& sm) {
                    img::SmartFilter f;
                    f.name = "Vert";
                    f.fn = [to](img::Plane& p, const img::Rect&, const img::Mask&) {
                        p.pixels.clear();
                        if (!to.empty()) p.pixels.fillRect(to.translated(-p.x, -p.y), {0, 255, 0, 255});
                        return img::Rect{0, 0, 200, 100};
                    };
                    sm.filters = {f};
                });
            }, QStringLiteral("Filtre"));
        };
        const int object = d.active();
        filter(object, {10, 10, 60, 60});
        QCOMPARE(d.layer(object).pixelAt(12, 12), (img::Rgba8{0, 255, 0, 255}));
        const auto shown = [&](double x, double y) { return canvas->grab().toImage().pixelColor(canvas->fromDoc({x + .5, y + .5}).toPoint()); };
        const auto red = [&](double x, double y) { const QColor c = shown(x, y); return c.red() > 200 && c.green() < 60; };
        const auto white = [&](double x, double y) { const QColor c = shown(x, y); return c.red() > 200 && c.green() > 200; };
        const auto green = [&](double x, double y) { const QColor c = shown(x, y); return c.red() < 60 && c.green() > 200; };
        const auto notice = [&] { return w.findChild<QMessageBox*>(QStringLiteral("transformFiltersNotice")); };
        const auto open = [&](const QString& starts) {
            QTRY_VERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            QVERIFY(canvas->isTransforming());
            QVERIFY2(notice(), qPrintable(QStringLiteral("%1 : %2 calques, avis %3").arg(starts).arg(s->transformMembers().size()).arg(int(s->transformFilterNotice()))));
            QCOMPARE(notice()->windowTitle(), QStringLiteral("Transformation manuelle"));
            QVERIFY2(notice()->text().startsWith(starts), qPrintable(notice()->text()));
            notice()->accept();
            QTRY_VERIFY(!notice());
        };
        TransformState& t = w.tools().transform;
        // Le filtre fixe son vert dans le document : à la validation il se refait, sans suivre la boîte
        const auto opened = [&](const QString& starts, QRectF frame) {
            const int at = s->history().index();
            open(starts);
            QCOMPARE(t.box, frame);
            QVERIFY(red(40, 40) && white(14, 40));
            t.x += 30;
            canvas->update();
            QVERIFY(red(75, 40) && white(25, 40));
            canvas->cancelTransform();
            QCOMPARE(s->history().index(), at);
            QVERIFY(green(14, 40) && green(40, 40));
            open(starts);
            t.x += 30;
            canvas->commitTransform();
            QCOMPARE(s->history().index(), at + 1);
            QCOMPARE(d.layer(object).smart->filters.size(), size_t(1));
            QVERIFY(green(14, 40));
            s->undo();
        };
        opened(QStringLiteral("Ce calque a"), QRectF(0, 0, 40, 40)); // seul : le cadre de son contenu
        // Avec un autre calque sélectionné
        s->addLayer();
        const int plain = d.active();
        QVERIFY(plain != object && d.layer(object).smart);
        d.activeLayer()->pixels.fillRect({150, 20, 20, 20}, {0, 0, 255, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Bleu"));
        s->setLayerSelection({object, plain}, plain);
        QCOMPARE(d.active(), plain);
        QCOMPARE(s->transformMembers(), (std::vector<int>{object, plain}));
        opened(QStringLiteral("Certains des calques"), QRectF(10, 10, 160, 60));
        // Dans un groupe, puis dans un groupe de ce groupe
        for (int level = 0; level < 2; ++level) {
            if (level == 0) s->setLayerSelection({object, plain}, plain); // annuler ne garde que le calque actif
            s->groupSelected(QStringLiteral("Groupe"));
            QVERIFY(d.activeLayer()->group && d.layer(object).smart);
            opened(QStringLiteral("Ce groupe contient"), QRectF(10, 10, 160, 60));
        }
        // Un filtre qui ne laisse rien ou qui envoie tout ailleurs : l'image montre la source, la boîte garde le cadre
        filter(object, {80, 70, 10, 10});
        open(QStringLiteral("Ce groupe contient"));
        QCOMPARE(t.box, QRectF(80, 20, 90, 60));
        QVERIFY(red(25, 40) && white(85, 75));
        canvas->cancelTransform();
        // Un objet masqué reste masqué, et la boîte garde son cadre
        s->setLayerVisible(object, false);
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        if (notice()) notice()->accept();
        QTRY_VERIFY(!notice());
        QCOMPARE(t.box, QRectF(80, 20, 90, 60));
        QVERIFY(white(40, 40));
        canvas->cancelTransform();
        s->setLayerVisible(object, true);
        // Plus rien du groupe après les filtres : la boîte entoure la source
        d.layer(plain).pixels.clear();
        s->pixelsChanged(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Effacer"));
        filter(object, {});
        open(QStringLiteral("Ce groupe contient"));
        QCOMPARE(t.box, QRectF(20, 20, 40, 40));
        QVERIFY(red(40, 40));
        canvas->cancelTransform();
        // « Ne plus afficher »
        QTRY_VERIFY(!notice());
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(notice() && notice()->checkBox());
        notice()->checkBox()->setChecked(true);
        notice()->accept();
        canvas->cancelTransform();
        QVERIFY(QSettings().value(skipKey).toBool());
        QTRY_VERIFY(!notice());
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming() && !notice());
        canvas->cancelTransform();
        // Une boîte ouverte par les commandes de transformation : l'avis attend le relâchement
        QSettings().remove(skipKey);
        filter(object, {10, 10, 60, 60});
        w.tools().move.transformControls = true;
        canvas->update();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(70, 70));
        QTest::mouseMove(canvas, at(80, 80));
        QTest::mouseMove(canvas, at(90, 90));
        QVERIFY(canvas->isTransforming() && !notice());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(90, 90));
        QVERIFY(notice());
        notice()->accept();
        canvas->cancelTransform();
        w.tools().move.transformControls = false;
    }

    // La boîte ouverte montre un calque par le profil du document, comme au repos (PhotoCraft #28956)
    void transformPreviewKeepsTheProfile()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        struct Case {
            img::ColorMode mode;
            int bits;
            const char* profile;
        };
        for (const Case& c : {Case{img::ColorMode::Cmyk, 8, "coated-fogra39"}, Case{img::ColorMode::Cmyk, 16, "coated-fogra39"}, Case{img::ColorMode::Cmyk, 8, nullptr},
                              Case{img::ColorMode::Rgb, 8, "adobe-rgb-compat"}, Case{img::ColorMode::Grayscale, 8, "dot-gain-20-compat"}, Case{img::ColorMode::Lab, 8, nullptr}}) {
            CanvasWidget* canvas = w.newDocument(400, 300, true);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            s->addLayer();
            d.activeLayer()->pixels.fillRect({100, 75, 200, 150}, {200, 60, 40, 255});
            d.activeLayer()->pixels.fillRect({150, 75, 60, 60}, {30, 90, 220, 255});
            if (c.mode != img::ColorMode::Rgb) QVERIFY(img::convertMode(d, c.mode, false, "Arrière-plan"));
            if (c.bits == 16) QVERIFY(img::convertDepth(d, img::SampleType::U16, false, "Arrière-plan", "Calque"));
            if (c.profile) {
                const auto icc = img::IccProfile::builtin(c.profile);
                QVERIFY2(icc && img::assignProfile(d, icc), c.profile);
            }
            s->notifyPixels(QRect(0, 0, 400, 300));
            s->commit(QStringLiteral("Mode"));
            d.setActive(1);
            canvas->zoomActual();
            canvas->centerOn({200, 150});
            const auto shown = [&](double dx) {
                const QImage view = canvas->grab().toImage();
                std::array<QColor, 2> out;
                const QPointF points[] = {{180.5, 100.5}, {260.5, 180.5}};
                for (size_t i = 0; i < 2; ++i) out[i] = view.pixelColor(canvas->fromDoc(points[i] + QPointF(dx, 0)).toPoint());
                return out;
            };
            const auto rest = shown(0);
            QVERIFY(rest[0] != rest[1]);
            const auto same = [&](double dx, const char* when) {
                const auto now = shown(dx);
                for (size_t i = 0; i < 2; ++i) {
                    const bool close = std::abs(now[i].red() - rest[i].red()) <= 2 && std::abs(now[i].green() - rest[i].green()) <= 2 && std::abs(now[i].blue() - rest[i].blue()) <= 2;
                    QVERIFY2(close, qPrintable(QStringLiteral("mode %1, %2 bits, %3, point %4 : %5 au lieu de %6")
                                                   .arg(int(c.mode)).arg(c.bits).arg(QLatin1String(when)).arg(i).arg(now[i].name(), rest[i].name())));
                }
            };
            TransformState& t = w.tools().transform;
            const auto box = [&](const char* what) {
                QVERIFY(canvas->beginTransform());
                same(0, what);
                t.x += 8;
                canvas->update();
                same(8, what);
                canvas->cancelTransform();
            };
            box("calque entier");
            QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Warp));
            for (auto& p : t.warp->mesh->points) p[0] += 8;
            canvas->warpChanged();
            same(8, "déformation");
            canvas->cancelTransform();
            QVERIFY(canvas->beginContentAwareScale());
            same(0, "échelle basée sur le contenu");
            canvas->cancelTransform();
            s->groupSelected(QStringLiteral("Groupe"));
            box("groupe");
            s->undo();
            d.setActive(1);
            s->combineSelection(img::Mask::rect(400, 300, {160, 80, 120, 120}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            box("pixels sélectionnés");
        }
    }

    // Edition › Transformation › Rotation avec une sélection : seuls les pixels sélectionnés tournent, et la sélection
    // les suit (Photoshop)
    void turnSelectedPixels()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({10, 10, 20, 10}, {255, 0, 0, 255}); // sélectionné : rouge 20 × 10
        d.layer(0).pixels.fillRect({60, 10, 10, 10}, {0, 0, 255, 255}); // hors sélection
        s->pixelsChanged(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Remplir"));
        s->combineSelection(img::Mask::rect(100, 60, {5, 5, 30, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        w.command(QStringLiteral("edit.transform.rotate90Cw"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rotation"));
        // Le cadre (10..30, 10..20) tourne autour de son centre (20, 15) : (15..25, 5..25)
        QCOMPARE(d.layer(0).pixelAt(15, 5), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(d.layer(0).pixelAt(24, 24), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(int(d.layer(0).pixelAt(11, 12).a), 0);
        QCOMPARE(int(d.layer(0).pixelAt(26, 12).a), 0);
        QCOMPARE(d.layer(0).pixelAt(65, 15), (img::Rgba8{0, 0, 255, 255})); // le reste ne bouge pas
        QVERIFY(d.hasSelection());
        QCOMPARE(int(d.selection().at(20, 3)), 255); // la sélection tourne aussi
        // Symétrie verticale : même chose, la sélection reste en place autour de son centre
        s->undo();
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QCOMPARE(d.layer(0).pixelAt(10, 10), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(d.layer(0).pixelAt(65, 15), (img::Rgba8{0, 0, 255, 255}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Symétrie axe horizontal"));
    }

    void stationarySelectionEdges()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 200, false);
        auto* s = c->session();
        w.setTool(Tool::Move);
        c->zoomActual();
        c->centerOn({160, 100});
        const int shape = s->newShapeLayer(img::rectShape(20, 20, 80, 90), {200, 30, 0, 255}, QStringLiteral("Rectangle"));
        s->combineSelection(img::Mask::rect(320, 200, {40, 35, 40, 55}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        const auto bounds = s->doc().selection().bounds();
        const auto edge = [&](bool visible) {
            auto extras = c->extras();
            extras.selectionEdges = visible;
            c->setExtras(extras);
            QImage overlay(c->size(), QImage::Format_ARGB32_Premultiplied);
            overlay.fill(Qt::transparent);
            QPainter p(&overlay);
            c->paintOverlay(p, c->rect());
            p.end();
            return overlay.copy(QRect(c->fromDoc({40, 62}).toPoint() - QPoint(5, 5), QSize(11, 11)));
        };
        const auto initial = edge(true);
        QVERIFY(initial != edge(false));
        QVERIFY(c->beginTransform());
        QVERIFY(!s->transformingSelection());
        w.tools().transform.x += 130;
        const auto stationary = edge(true);
        QVERIFY(stationary != edge(false));
        QTRY_VERIFY_WITH_TIMEOUT(edge(true) != stationary, 800);
        c->commitTransform();
        QCOMPARE(s->doc().selection().bounds(), bounds);
        QCOMPARE(s->doc().layer(shape).vmask->path.controlBounds()->at(0), 150.);
        s->undo();
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Warp));
        const auto warped = edge(true);
        QVERIFY(warped != edge(false));
        c->cancelTransform();
        QCOMPARE(s->doc().selection().bounds(), bounds);
    }

    void transformedSelectionEdges()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(300, 180, false);
        auto* s = canvas->session();
        w.setTool(Tool::Move);
        s->doc().layer(0).pixels.fillRect({0, 0, 300, 180}, {95, 140, 180, 255});
        s->pixelsChanged(s->docRect());
        s->combineSelection(img::Mask::rect(300, 180, {20, 40, 100, 90}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        s->combineSelection(img::Mask::rect(300, 180, {36, 57, 35, 44}), img::Mask::Op::Subtract, QStringLiteral("Trou"));
        const int history = s->history().index();
        const auto plain = s->render();
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        auto& t = w.tools().transform;
        const auto at = [&](QPointF v) { return canvas->viewRotation().map(canvas->fromDoc(v)).toPoint(); };
        const auto overlay = [&] {
            QImage image(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            canvas->paintOverlay(painter, canvas->rect());
            painter.end();
            return image;
        };
        const auto patch = [&](QPointF v) { return overlay().copy(QRect(at(v) - QPoint(5, 5), QSize(11, 11))); };
        const auto blank = [](const QImage& image) {
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    if (qAlpha(image.pixel(x, y))) return false;
            return true;
        };
        const auto edges = [&](bool show) {
            auto extras = canvas->extras();
            extras.selectionEdges = show;
            canvas->setExtras(extras);
        };
        edges(true);
        using Mode = CanvasWidget::TransformMode;
        QVERIFY(canvas->beginTransform(Mode::Free, true));
        QVERIFY(s->transformingOutline() && s->transformingSelection() && s->floatingImage().isNull());
        t.x += 130;
        t.y += 15;
        const QPointF edge(36, 78);
        const auto moved = t.map(edge);
        QVERIFY(blank(patch(edge)));
        QVERIFY(blank(patch(t.map({93, 65})))); // l'intérieur reste transparent
        const auto first = patch(moved);
        QVERIFY(!blank(first));
        QTRY_VERIFY_WITH_TIMEOUT(patch(moved) != first, 800);
        edges(false);
        QVERIFY(blank(patch(moved)));
        edges(true);
        t.angle = 21;
        t.scaleX = 1.15;
        canvas->setViewAngle(15);
        QVERIFY(!blank(patch(t.map(edge))));
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            canvas->grab().save(dir + QStringLiteral("/selection-transformee.png"));
        canvas->setViewAngle(0);
        QVERIFY(canvas->beginTransform(Mode::Distort));
        QVERIFY(t.quad);
        (*t.quad)[0] += QPointF(12, 3);
        QVERIFY(!blank(patch(t.map(edge))));
        QVERIFY(canvas->beginTransform(Mode::Warp));
        QVERIFY(t.warp && t.warp->mesh);
        t.warp->mesh->points[1][1] += 18;
        t.warp->mesh->points[5][0] += 14;
        canvas->warpChanged();
        const auto curved = t.map(edge);
        const auto on = patch(curved);
        edges(false);
        QVERIFY(on != patch(curved));
        edges(true);
        QVERIFY(canvas->beginTransform(Mode::Scale));
        QVERIFY(t.held && !t.warp);
        QVERIFY(!blank(patch(curved)));
        canvas->cancelTransform();
        QCOMPARE(s->history().index(), history);
        QCOMPARE(s->render(), plain);
        QCOMPARE(s->doc().selection().at(40, 70), uint8_t(0));
        QCOMPARE(s->doc().selection().at(80, 70), uint8_t(255));

        // La transformation des pixels sélectionnés emporte le même contour.
        QVERIFY(canvas->beginTransform(Mode::Free));
        QVERIFY(!s->transformingOutline() && s->transformingSelection());
        t.x += 100;
        const auto point = t.map(edge);
        const auto selected = patch(point);
        edges(false);
        QVERIFY(selected != patch(point));
        edges(true);
        canvas->commitTransform();
        QCOMPARE(s->doc().selection().at(140, 70), uint8_t(0));
        QCOMPARE(s->doc().selection().at(180, 70), uint8_t(255));
        s->undo();
        QCOMPARE(s->render(), plain);

        w.setTool(Tool::ContentAwareMove);
        QVERIFY(canvas->beginContentMoveBox({130, 15}));
        const auto dropped = patch(moved);
        QVERIFY(!blank(dropped));
        edges(false);
        QVERIFY(blank(patch(moved)));
        edges(true);
        canvas->cancelContentMoveBox();
        w.setTool(Tool::Move);
    }

    void transformSelection()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* cmd = w.command(QStringLiteral("select.transformSelection"));
        QTRY_VERIFY(!cmd->isEnabled());
        s->combineSelection(img::Mask::rect(200, 100, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QTRY_VERIFY(cmd->isEnabled());
        const img::Rgba8 before = d.layer(0).pixelAt(15, 15);
        cmd->trigger();
        QVERIFY(canvas->isTransforming() && s->transformingOutline());
        TransformState& t = w.tools().transform;
        QCOMPARE(t.box, QRectF(10, 10, 20, 20));
        t.scaleX = t.scaleY = 2; // autour du centre (20, 20) : 0..40
        canvas->commitTransform();
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Transformation manuelle de la sélection")); // PhotoCraft #31859
        QCOMPARE(int(d.selection().at(2, 2)), 255);
        QCOMPARE(int(d.selection().at(38, 38)), 255);
        QCOMPARE(int(d.selection().at(45, 20)), 0);
        QCOMPARE(d.layer(0).pixelAt(15, 15), before); // les pixels n'ont pas bougé
    }

    void guidesAndSnap()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = QPointF(a) + QPointF(b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, b);
        };
        // Ctrl+R : règles ; tirer de la règle de gauche donne un repère vertical
        w.command(QStringLiteral("view.rulers"))->trigger();
        QVERIFY(canvas->extras().rulers);
        drag(QPoint(8, at(0, 50).y()), at(50, 50));
        QCOMPARE(d.guides.size(), size_t(1));
        QVERIFY(d.guides[0].vertical);
        QCOMPARE(d.guides[0].position, 50.0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouveau repère"));
        // Règle du haut, Alt : orientation changée (vertical)
        drag(QPoint(at(120, 0).x(), 8), at(120, 40), Qt::AltModifier);
        QCOMPARE(d.guides.size(), size_t(2));
        QVERIFY(d.guides[1].vertical);
        QCOMPARE(d.guides[1].position, 120.0);
        // Un double-clic sur une règle ouvre ses préférences, sans repère de plus ; le coin n'en ouvre pas (PhotoCraft #26002)
        {
            QSignalSpy asked(canvas, &CanvasWidget::rulerPreferencesRequested);
            for (const QPoint& p : {QPoint(at(60, 0).x(), 8), QPoint(8, at(0, 60).y())}) {
                bool units = false;
                QTimer::singleShot(100, &w, [&] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if (!dlg) return;
                    auto* unit = dlg->findChild<QComboBox*>(QStringLiteral("typeUnit"));
                    units = unit && unit->isVisible();
                    dlg->reject();
                });
                const auto before = asked.size();
                QTest::mouseDClick(canvas, Qt::LeftButton, {}, p);
                QCOMPARE(asked.size(), before + 1);
                QTRY_VERIFY(units);
                QVERIFY(!QApplication::activeModalWidget());
                QCOMPARE(d.guides.size(), size_t(2));
            }
            QTest::mouseDClick(canvas, Qt::LeftButton, {}, QPoint(6, 6));
            QCOMPARE(asked.size(), qsizetype(2));
        }
        // Outil Déplacement : glisser un repère le déplace ; le ramener sur la règle le supprime
        w.setTool(Tool::Move);
        drag(at(50, 80), at(70, 80));
        QCOMPARE(d.guides[0].position, 70.0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer le repère"));
        drag(at(120, 80), QPoint(at(0, 80).x() < 16 ? 8 : 8, 8));
        QCOMPARE(d.guides.size(), size_t(1));
        // Magnétisme : le rectangle de sélection s'aimante au repère x = 70 (portée de 8 pixels d'écran)
        w.setTool(Tool::RectMarquee);
        drag(at(20, 20), at(68, 60));
        QCOMPARE(d.selection().bounds().x + d.selection().bounds().w, 70);
        // Sans magnétisme : la souris décide
        w.command(QStringLiteral("view.snap"))->trigger();
        QVERIFY(!w.command(QStringLiteral("view.snapTo.guides"))->isEnabled());
        // Les cibles choisies ont alors un tiret à la place de la coche ; les autres menus gardent la leur (PhotoCraft #23447)
        {
            const auto mark = [&](const char* id) {
                QMenu* menu = nullptr;
                for (QObject* o : w.command(QLatin1String(id))->associatedObjects())
                    if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
                if (!menu) return QImage();
                menu->ensurePolished();
                menu->adjustSize();
                const QRect row = menu->actionGeometry(w.command(QLatin1String(id)));
                return menu->grab(QRect(row.x(), row.y(), 22, row.height())).toImage().convertToFormat(QImage::Format_RGB32);
            };
            const auto inkRows = [](const QImage& image) { // hauteur de la marque
                int rows = 0;
                for (int y = 0; y < image.height(); ++y) {
                    bool any = false;
                    for (int x = 0; x < image.width(); ++x) any = any || qAbs(qGray(image.pixel(x, y)) - qGray(image.pixel(0, 0))) > 40;
                    rows += any;
                }
                return rows;
            };
            const QImage dash = mark("view.snapTo.guides");
            w.command(QStringLiteral("view.snap"))->trigger();
            const QImage check = mark("view.snapTo.guides");
            w.command(QStringLiteral("view.snap"))->trigger();
            if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) dash.save(out + QStringLiteral("/tiret.png")), check.save(out + QStringLiteral("/coche.png"));
            QVERIFY2(inkRows(dash) >= 1 && inkRows(dash) <= 3 && inkRows(check) > 4, qPrintable(QStringLiteral("%1 %2").arg(inkRows(dash)).arg(inkRows(check))));
            // Extras décoché : vérifier les marques sur deux lignes du même menu pendant l'Aperçu du motif.
            QAction* extras = w.command(QStringLiteral("view.extras"));
            QAction* pattern = w.command(QStringLiteral("view.patternPreview"));
            QVERIFY(extras->isChecked() && pattern->isEnabled());
            pattern->trigger();
            QVERIFY(pattern->isChecked());
            extras->trigger();
            QTRY_VERIFY(inkRows(mark("view.show.guides")) >= 1 && inkRows(mark("view.show.guides")) <= 3);
            QVERIFY(inkRows(mark("view.show.patternPreviewTileBounds")) > 4);
            QVERIFY(w.command(QStringLiteral("view.show.guides"))->isChecked());
            QVERIFY(w.command(QStringLiteral("view.show.patternPreviewTileBounds"))->isChecked());
            QVERIFY(inkRows(mark("view.show.selectionEdges")) <= 3);
            s->combineSelection(img::Mask::rect(200, 100, {10, 10, 25, 30}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
            QTRY_VERIFY(inkRows(mark("view.show.selectionEdges")) > 4);
            pattern->trigger();
            QTRY_VERIFY(inkRows(mark("view.show.guides")) >= 1 && inkRows(mark("view.show.guides")) <= 3);
            extras->trigger();
            QTRY_VERIFY(inkRows(mark("view.show.guides")) > 4);
        }
        s->deselect(); // un appui dans la sélection déplacerait son contour
        drag(at(20, 20), at(68, 60));
        QCOMPARE(d.selection().bounds().x + d.selection().bounds().w, 68);
        w.command(QStringLiteral("view.snap"))->trigger();
        // Nouvelle disposition de repères (calcul) puis Effacer les repères ; l'annulation les rend
        img::GuideLayout l;
        l.columns = 4;
        l.clear = true;
        std::string why;
        s->setGuides(*img::layoutGuides(l, d.bounds(), d.guides, why), QStringLiteral("Nouvelle disposition de repères"));
        QCOMPARE(d.guides.size(), size_t(5)); // 0, 50, 100, 150, 200 (colonnes sans gouttière)
        QVERIFY(w.command(QStringLiteral("view.clearGuides"))->isEnabled());
        w.command(QStringLiteral("view.clearGuides"))->trigger();
        QVERIFY(d.guides.empty());
        QCOMPARE(s->history().label(s->history().index()), std::string("Effacer tous les repères"));
        s->undo();
        QCOMPARE(d.guides.size(), size_t(5));
        // Choisir un repère (outil Déplacement) puis Effacer les repères sélectionnés
        w.setTool(Tool::Move);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 70));
        QCOMPARE(canvas->selectedGuides().size(), size_t(1));
        QVERIFY(w.command(QStringLiteral("view.clearSelectedGuides"))->isEnabled());
        const int beforeClicks = s->history().index();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, at(100, 70));
        QCOMPARE(canvas->selectedGuides(), (std::vector<int>{1, 2}));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, at(50, 70));
        QCOMPARE(canvas->selectedGuides(), (std::vector<int>{2}));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(150, 70));
        QCOMPARE(canvas->selectedGuides(), (std::vector<int>{2, 3}));
        QCOMPARE(s->history().index(), beforeClicks);
        QVERIFY(w.command(QStringLiteral("view.editSelectedGuides"))->isEnabled());
        w.command(QStringLiteral("view.clearSelectedGuides"))->trigger();
        QCOMPARE(d.guides.size(), size_t(3));
        QVERIFY(canvas->selectedGuides().empty());
        QVERIFY(!w.command(QStringLiteral("view.editSelectedGuides"))->isEnabled());
        s->undo();
        QCOMPARE(d.guides.size(), size_t(5));
        // Alt + clic : le repère change de sens à la même position et reste choisi ; avec Ctrl aussi, plus aucun ne l'est (PhotoCraft #29718)
        for (const bool ctrl : {false, true}) {
            const int step = s->history().index();
            QTest::mouseClick(canvas, Qt::LeftButton, ctrl ? Qt::AltModifier | Qt::ControlModifier : Qt::KeyboardModifiers(Qt::AltModifier), at(50, 30));
            QCOMPARE(s->history().index(), step + 1);
            QVERIFY(!d.guides[1].vertical && d.guides[1].position == 50.0);
            QCOMPARE(canvas->selectedGuides(), ctrl ? std::vector<int>{} : std::vector<int>{1});
            s->undo();
            QVERIFY(d.guides[1].vertical);
        }
        // Ctrl + glisser reste un déplacement, y compris depuis un autre outil.
        drag(at(100, 70), at(110, 70), Qt::ControlModifier);
        QCOMPARE(d.guides[2].position, 110.0);
        w.setTool(Tool::RectMarquee);
        drag(at(110, 70), at(100, 70), Qt::ControlModifier);
        QCOMPARE(d.guides[2].position, 100.0);
        w.setTool(Tool::Move);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 70));
        w.command(QStringLiteral("view.clearSelectedGuides"))->trigger();
        QCOMPARE(d.guides.size(), size_t(4));
        // Verrouiller les repères : plus de déplacement
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(d.guides[1].position, 70));
        QVERIFY(!canvas->selectedGuides().empty());
        w.command(QStringLiteral("view.lockGuides"))->trigger();
        QVERIFY(canvas->selectedGuides().empty()); // un repère verrouillé n'est plus sélectionné (PhotoCraft #29716)
        const double before = d.guides[1].position;
        drag(at(before, 70), at(before + 20, 70));
        QCOMPARE(d.guides[1].position, before);
        w.command(QStringLiteral("view.lockGuides"))->trigger();
        // Après un déplacement, le calque déplacé redevient une cible du magnétisme (un repère tiré s'aimante à lui,
        // PhotoCraft #25450)
        {
            const std::vector<img::Guide> keep = d.guides;
            d.guides.clear();
            w.command(QStringLiteral("select.deselect"))->trigger();
            s->addLayer();
            d.activeLayer()->pixels.fillRect({130, 20, 20, 20}, {255, 0, 0, 255});
            drag(at(140, 30), at(150, 30));
            QCOMPARE(img::contentBounds(*d.activeLayer()).x, 140);
            const double nearEdge = 160 - 2 / canvas->zoom();
            QCOMPARE(canvas->snapPoint({nearEdge, 5}).x(), 160.0);
            s->undo();
            s->undo();
            s->undo();
            QVERIFY(d.hasSelection());
            d.guides = keep;
        }
        // Grille : affichée, et le magnétisme s'y aimante (pas de 2 cm à 72 ppi ÷ 4 subdivisions ≈ 14,2 px, PhotoCraft fd2395f654)
        w.command(QStringLiteral("view.show.grid"))->trigger();
        QVERIFY(canvas->extras().grid);
        w.command(QStringLiteral("view.clearGuides"))->trigger();
        const QPointF snapped = canvas->snapPoint({29, 29});
        QVERIFY2(std::abs(snapped.x() - 2 / 2.54 * 72 / 4 * 2) < 0.01, qPrintable(QString::number(snapped.x())));
        // La grille suit la résolution du document ; une longueur entière à l'arrondi près tombe sur le pixel (3f1c418d27)
        Preferences grid;
        grid.gridEvery = 1;
        QCOMPARE(grid.gridPixels(100, 635), 250.0);
        grid.gridUnit = 3;
        grid.gridEvery = 12.7;
        QCOMPARE(grid.gridPixels(100, 96), 48.0);
        grid.gridUnit = 4;
        QVERIFY(std::abs(grid.gridPixels(100, 144) - 25.4) < 1e-9);
        // Traits d'un pixel : principale pleine, subdivision un pixel sur deux, bord gauche plus sombre (e5d168a774)
        canvas->zoomTo(1.0, QPointF(canvas->rect().center()));
        {
            const QImage shot = canvasView(canvas);
            const QPoint o = canvas->fromDoc({0, 0}).toPoint();
            const int dpr = int(shot.devicePixelRatio());
            const auto px = [&](int x, int y) { return shot.pixelColor((o.x() + x) * dpr, (o.y() + y) * dpr); };
            QCOMPARE(px(0, 5), QColor(86, 86, 86));
            QCOMPARE(px(56, 5), QColor(130, 130, 130)); // 2 cm
            QCOMPARE(px(56, 6), QColor(130, 130, 130));
            QVERIFY((px(14, 5) == QColor(195, 195, 195)) != (px(14, 6) == QColor(195, 195, 195)));
        }
        // Tranches d'après les repères : 1 repère vertical et 1 horizontal → 4 tranches
        s->setGuides({{true, 80, std::nullopt}, {false, 30, std::nullopt}}, QStringLiteral("Repères"));
        w.setTool(Tool::Slice);
        QPushButton* fromGuides = nullptr;
        for (QPushButton* b : w.findChildren<QPushButton*>(QStringLiteral("slicesFromGuides")))
            if (b->isVisible()) fromGuides = b;
        QVERIFY(fromGuides && fromGuides->isEnabled());
        fromGuides->click();
        QCOMPARE(d.slices.size(), size_t(4));
        QCOMPARE(d.slices[3].rect, (img::Rect{80, 30, 120, 70}));
        // Extras (Ctrl+H) cache la grille
        w.command(QStringLiteral("view.extras"))->trigger();
        QVERIFY(!canvas->extras().grid);
        w.command(QStringLiteral("view.extras"))->trigger();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            s->setGuides(*img::layoutGuides(l, d.bounds(), {}, why), QString());
            QApplication::processEvents();
            w.grab().save(dir + QStringLiteral("/reperes.png"));
        }
    }

    void backgroundVectorMask()
    {
        MainWindow w;
        Session* s = w.newDocument(24, 18, true)->session();
        const auto hide = w.command(QStringLiteral("layer.vectorMask.hideAll"));
        QVERIFY(s->doc().activeLayer()->background && hide->isEnabled());
        hide->trigger();
        const auto* masked = s->doc().activeLayer();
        QVERIFY(!masked->background && masked->vmask && masked->vmask->inverted);
        s->undo();
        QVERIFY(s->doc().activeLayer()->background && !s->doc().activeLayer()->vmask);
        s->addLayer();
        s->setActiveLayer(0);
        s->selectLayerRange(1, {0, 1});
        QVERIFY(!hide->isEnabled());
    }

    void moveAlign()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Trois carrés sur trois calques
        const auto square = [&](int x, int y) {
            s->addLayer();
            std::vector<uint8_t> px(10 * 10 * 4, 255);
            d.activeLayer()->pixels.writeRect({x, y, 10, 10}, px.data(), 40);
            s->commit(QStringLiteral("Carré"));
            return d.active();
        };
        const int a = square(0, 0), b = square(40, 30), c = square(100, 60);
        for (const char* edge : {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges", "horizontally", "vertically"})
            QVERIFY(!w.command(QStringLiteral("layer.distribute.") + QLatin1String(edge))->icon().isNull());
        QCOMPARE(w.command(QStringLiteral("layer.delete"))->text(), QStringLiteral("Calque"));
        // Un troisième calque lié suffit, sauf si sa position est verrouillée (#30479).
        d.layer(a).link = d.layer(c).link = 1;
        s->setActiveLayer(a);
        s->selectLayerRange(b, {a, b});
        QCOMPARE(w.command(QStringLiteral("layer.delete"))->text(), QStringLiteral("Calques"));
        QVERIFY(w.command(QStringLiteral("layer.distribute.leftEdges"))->isEnabled());
        d.layer(c).locks = img::LockPosition;
        QVERIFY(!s->canDistribute());
        d.layer(c).locks = 0;
        d.layer(a).link = d.layer(c).link = 0;
        s->setActiveLayer(c);
        // Un seul calque : grisé sans sélection, aligné sur elle sinon (PhotoCraft #18442) ; la répartition demande trois calques
        QTRY_VERIFY(!w.command(QStringLiteral("layer.align.rightEdges"))->isEnabled());
        s->combineSelection(img::Mask::rect(200, 100, {0, 0, 200, 100}), img::Mask::Op::Replace, QStringLiteral("Tout sélectionner"));
        QTRY_VERIFY(w.command(QStringLiteral("layer.align.rightEdges"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("layer.distribute.leftEdges"))->isEnabled());
        w.command(QStringLiteral("layer.align.rightEdges"))->trigger();
        QCOMPARE(img::contentBounds(d.layer(c)).x, 190);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Aligner les bords droits"));
        s->deselect();
        // Trois calques choisis : bouton « Aligner les bords supérieurs » de la barre de l'outil Déplacement
        s->setActiveLayer(a);
        s->selectLayerRange(c, {a, b, c});
        w.setTool(Tool::Move);
        QToolButton* top = nullptr;
        for (QToolButton* t : w.findChildren<QToolButton*>(QStringLiteral("moveAlign0")))
            if (t->isVisible()) top = t;
        QVERIFY(top && top->isEnabled());
        top->click();
        QCOMPARE(img::contentBounds(d.layer(b)).y, 0);
        QCOMPARE(img::contentBounds(d.layer(c)).y, 0);
        // Répartir les centres horizontaux : centres 5, 45, 195 → 5, 100, 195
        w.command(QStringLiteral("layer.distribute.horizontalCenters"))->trigger();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Répartir les centres horizontaux")); // PhotoCraft #30485
        QCOMPARE(img::contentBounds(d.layer(b)).x, 95);
        // Sélection automatique : un clic sur le carré a rend son calque actif et le glisse
        s->setActiveLayer(c);
        QCheckBox* autoSel = nullptr;
        for (QCheckBox* t : w.findChildren<QCheckBox*>(QStringLiteral("moveAutoSelect")))
            if (t->isVisible()) autoSel = t;
        QVERIFY(autoSel);
        autoSel->setChecked(true);
        QVERIFY(w.tools().move.autoSelect);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(5, 5));
        QCOMPARE(d.active(), a);
        // Ailleurs que sur un pixel : rien ne change
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 80));
        QCOMPARE(d.active(), a);
        autoSel->setChecked(false);
        // Ctrl + clic : sélection automatique le temps du clic
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, at(195, 5));
        QCOMPARE(d.active(), c);
        // Options de transf. : une poignée lance la transformation manuelle
        QCheckBox* controls = nullptr;
        for (QCheckBox* t : w.findChildren<QCheckBox*>(QStringLiteral("moveTransformControls")))
            if (t->isVisible()) controls = t;
        QVERIFY(controls);
        controls->setChecked(true);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(200, 10));
        QTest::mouseMove(canvas, at(205, 10));
        QVERIFY(canvas->isTransforming());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(205, 10));
        canvas->cancelTransform();
        // Position verrouillée : refus avec un message, rien ne bouge
        d.layer(b).locks = img::LockPosition;
        s->setActiveLayer(a);
        s->selectLayerRange(c, {a, b, c});
        QString why;
        QVERIFY(!s->alignLayers(0, &why));
        QVERIFY(why.contains(QStringLiteral("verrouillé")));
    }

    // Plume : un appui sur le dernier point efface sa tangente de sortie, un glisser la retire seule ; Alt saisit aussi la
    // tangente du point précédent, seule ; un clic ferme sur un sommet
    void penLastPointAndPreviousHandle()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::Pen);
        w.tools().penShape = false;
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers m = {}) {
            QTest::mousePress(c, Qt::LeftButton, m, a);
            QMouseEvent e(QEvent::MouseMove, b, c->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, m);
            QApplication::sendEvent(c, &e);
            QTest::mouseRelease(c, Qt::LeftButton, m, b);
            QTest::qWait(QApplication::doubleClickInterval() + 20);
        };
        const auto knots = [&]() -> const std::vector<img::Knot>& { return s->paths().front().path.subpaths.front().knots; };
        using P = img::PathPoint;
        drag(at(60, 100), at(80, 60));
        drag(at(160, 100), at(180, 140));
        QCOMPARE(knots().size(), size_t(2));
        const img::Knot second = knots()[1];
        QVERIFY(second.smooth && second.out == (P{180, 140}) && second.in == (P{140, 60}));
        // Alt + glisser sur la sortie du premier point
        const img::Knot first = knots()[0];
        drag(at(80, 60), at(90, 50), Qt::AltModifier);
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(knots().size(), size_t(2));
        QCOMPARE(knots()[0].out, (P{90, 50}));
        QCOMPARE(knots()[0].in, first.in);
        QVERIFY(!knots()[0].smooth && knots()[1] == second);
        // Clic sur le dernier point
        int step = s->history().index();
        drag(at(160, 100), at(161, 100));
        QCOMPARE(knots().size(), size_t(2));
        QVERIFY(knots()[1].out == knots()[1].anchor && knots()[1].in == second.in && !knots()[1].smooth);
        QCOMPARE(s->history().index(), step + 1);
        // Encore une fois : plus rien à effacer, pas d'étape
        drag(at(160, 100), at(160, 100));
        QCOMPARE(s->history().index(), step + 1);
        // Un glisser retire la sortie seule ; le tracé continue
        drag(at(160, 100), at(200, 90));
        QVERIFY(knots()[1].out == (P{200, 90}) && knots()[1].in == second.in && !knots()[1].smooth);
        drag(at(240, 160), at(240, 160));
        QCOMPARE(knots().size(), size_t(3));
        drag(at(60, 100), at(60, 100));
        QVERIFY(s->paths().front().path.subpaths.front().closed);
        QVERIFY(knots()[0].in == knots()[0].anchor && knots()[0].out == (P{90, 50}));
    }
};

static const UiTestsIn<UiTest06> registered;

#include "test_06.moc"
