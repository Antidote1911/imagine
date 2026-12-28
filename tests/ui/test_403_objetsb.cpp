#include "common.h"

// Règles reprises de PhotoCraft : couleur choisie et calques de texte ou de forme, règle, Pièce, repères des JPEG, coréen
class UiTest403ObjetsB : public UiTests {
    Q_OBJECT

    static int addText(Session* s, const char* what)
    {
        img::TextContent t;
        t.text = what;
        t.size = 24;
        t.color = {0, 1, 0};
        t.m = {1, 0, 0, 1, 20, 60};
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    static QColor textColor(const Session* s, int i)
    {
        const auto& c = s->doc().layer(i).text->color;
        return QColor::fromRgbF(c[0], c[1], c[2]);
    }
    static QColor fillColor(const Session* s, int i)
    {
        const auto& c = s->doc().layer(i).fill->color;
        return QColor::fromRgbF(c[0], c[1], c[2]);
    }

private slots:
    // Rotation › Paramétrée reprend l'angle qui redresse la ligne de la Règle (PhotoCraft #660, #12035)
    void rotationStartsFromRuler()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(500, 400, true);
        c->zoomActual();
        c->centerOn({250, 200});
        double angle = -1;
        bool clockwise = false;
        const auto open = [&] {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                angle = dlg->findChild<QDoubleSpinBox*>()->value();
                clockwise = dlg->findChildren<QRadioButton*>()[0]->isChecked();
                dlg->reject();
            });
            w.command(QStringLiteral("image.rotation.arbitrary"))->trigger();
        };
        open();
        QCOMPARE(angle, 0.);
        QVERIFY(clockwise);
        const auto measure = [&](QPointF from, QPointF to) {
            w.setTool(Tool::Ruler);
            QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc(from).toPoint());
            QTest::mouseMove(c, c->fromDoc((from + to) / 2).toPoint());
            QTest::mouseMove(c, c->fromDoc(to).toPoint());
            QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc(to).toPoint());
        };
        measure({100, 100}, {400, 300});
        QVERIFY(c->ruler());
        open();
        QVERIFY2(std::abs(angle - 33.69) < 0.3 && !clockwise, qPrintable(QString::number(angle)));
        measure({100, 350}, {400, 300}); // dans l'autre sens, loin de la première ligne
        open();
        QVERIFY2(std::abs(angle - 9.46) < 0.3 && clockwise, qPrintable(QString::number(angle)));
        w.currentSession()->setUnsaved(false);
    }

    // Pièce : la suite du geste est dite après le tracé, et après un clic sans glisser (PhotoCraft #1715)
    void patchTellsNextStep()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::Patch);
        QStringList told;
        connect(c, &CanvasWidget::message, &w, [&](const QString& t) { told << t; });
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, {}, at(60, 60));
        for (const QPoint p : {at(120, 60), at(120, 120), at(60, 120)}) QTest::mouseMove(c, p);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(60, 120));
        QVERIFY(c->session()->doc().hasSelection());
        const QString hint = QStringLiteral("Faites maintenant glisser la sélection sur une autre zone.");
        QCOMPARE(told, QStringList{hint});
        const int history = c->session()->history().index();
        QTest::mouseClick(c, Qt::LeftButton, {}, at(80, 100));
        QCOMPARE(told, (QStringList{hint, hint}));
        QCOMPARE(c->session()->history().index(), history);
        c->session()->setUnsaved(false);
    }

    // Un JPEG de Photoshop garde ses repères, et deux résolutions différentes se disent (PhotoCraft #7300, #1018)
    void jpegGuidesAndResolutions()
    {
        QTemporaryDir dir;
        QImage image(40, 30, QImage::Format_RGB32);
        image.fill(Qt::gray);
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(image.save(&buffer, "JPG"));
        QVERIFY(jpeg.mid(6, 4) == "JFIF");
        jpeg[13] = 1; // ppp : 300 sur 150
        jpeg[14] = 1, jpeg[15] = 44, jpeg[16] = 0, jpeg[17] = char(150);
        QByteArray data;
        QDataStream out(&data, QIODevice::WriteOnly);
        out << quint32(1) << quint32(576) << quint32(576) << quint32(2);
        out << quint32(12 * 32) << quint8(0) << quint32(7 * 32 + 16) << quint8(1);
        QByteArray body("Photoshop 3.0\0", 14), other("8BIM\x04\x0a\0\0\0\0\0\x01\x07\0", 14);
        QByteArray size;
        QDataStream(&size, QIODevice::WriteOnly) << quint32(data.size());
        body += other + QByteArray("8BIM\x04\x08\0\0", 8) + size + data;
        QByteArray segment("\xff\xed", 2);
        segment += char((body.size() + 2) >> 8);
        segment += char((body.size() + 2) & 255);
        jpeg.insert(20, segment + body);
        const QString path = dir.filePath(QStringLiteral("a.jpg"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(jpeg) == jpeg.size());
        file.close();
        img::Document doc(1, 1);
        QString error;
        QStringList warnings;
        QVERIFY2(imageio::read(path, {}, doc, error, nullptr, &warnings), qPrintable(error));
        QCOMPARE(doc.guides.size(), size_t(2));
        QVERIFY(doc.guides[0].vertical && doc.guides[0].position == 12);
        QVERIFY(!doc.guides[1].vertical && doc.guides[1].position == 7.5);
        QCOMPARE(doc.resolution, 300.);
        QCOMPARE(warnings.size(), 1);
        QVERIFY(warnings[0].contains(QStringLiteral("150,00")) && warnings[0].contains(QStringLiteral("300,00")));
    }

    // Un paragraphe coréen passe à la ligne entre deux mots ; un mot plus long que la ligne s'y coupe quand même (PhotoCraft #5959)
    void koreanBreaksBetweenWords()
    {
        img::TextContent t;
        t.family = QFontInfo(QFont()).family().toStdString();
        t.text = "나는 오늘 아침에 도서관에서 재미있는 책을 읽었습니다 그리고 집으로 돌아왔습니다";
        t.size = 20;
        t.box = true;
        const QString text = QString::fromStdString(t.text);
        for (const bool vertical : {false, true})
            for (const bool justified : {false, true})
                for (double room = 190; room < 400; room += 13) {
                    t.vertical = vertical;
                    t.justify = justified ? img::TextContent::Justify::LastLeft : img::TextContent::Justify::None;
                    t.boxW = vertical ? 500 : room;
                    t.boxH = vertical ? room : 500;
                    const auto info = layoutText(t);
                    int at = 0;
                    for (const auto& l : info->lines) {
                        QCOMPARE(l.start, at); // aucun caractère perdu ni répété
                        at = l.end;
                        if (at < text.size()) QVERIFY2(text[at - 1] == QLatin1Char(' '), qPrintable(QStringLiteral("%1 à %2, vertical %3").arg(room).arg(at).arg(vertical)));
                    }
                    QCOMPARE(at, int(text.size()));
                    QVERIFY(info->lines.size() > 1);
                }
        t.vertical = false;
        t.text = "가나다라마바사아자차카타파하";
        t.boxW = 100;
        const auto info = layoutText(t);
        QVERIFY(info->lines.size() > 1);
        QVERIFY(info->lines[0].end > 2);
    }
};

static const UiTestsIn<UiTest403ObjetsB> registered;

#include "test_403_objetsb.moc"
