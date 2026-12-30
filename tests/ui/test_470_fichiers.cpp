#include "common.h"

#include "core/parallel.h"
#include "core/zip.h"
#include "imageio.h"
#include "orafile.h"

#include <QImageReader>

// En-têtes abîmés, OpenRaster écrit sur plusieurs fils, Réduction du bruit d'un .atn
class UiTest470Fichiers : public UiTests {
    Q_OBJECT

private slots:
    // Un BMP de 50 Ko qui annonce 8 388 758 pixels sur une rangée prenait 8 Gio de tuiles
    void oneRowOfMillionsIsRefused()
    {
        QByteArray file(54 + 4000, '\x55');
        const auto put = [&](int at, quint32 v, int n) {
            for (int i = 0; i < n; ++i) file[at + i] = char(v >> 8 * i);
        };
        file[0] = 'B', file[1] = 'M';
        put(2, quint32(file.size()), 4), put(6, 0, 4), put(10, 54, 4), put(14, 40, 4);
        put(18, 0x800096, 4), put(22, 1, 4), put(26, 1, 2), put(28, 24, 2);
        put(30, 0, 4), put(34, 4000, 4), put(38, 2835, 4), put(42, 2835, 4), put(46, 0, 4), put(50, 0, 4);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.bmp"));
        QVERIFY(writeFile(path, file));
        QCOMPARE(QImageReader(path).size(), QSize(0x800096, 1));
        img::Document doc;
        QString error;
        QVERIFY(!imageio::read(path, {}, doc, error));
        QCOMPARE(error, QStringLiteral("Image trop grande."));
        put(18, 1300, 4); // la même image à une taille honnête
        QVERIFY(writeFile(path, file));
        QVERIFY(imageio::read(path, {}, doc, error) && doc.width() == 1300);
    }
};

static const UiTestsIn<UiTest470Fichiers> registered;
#include "test_470_fichiers.moc"
