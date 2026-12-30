#include "common.h"

#include "core/zip.h"
#include "krafile.h"
#include "psdfiles.h"

#include <QLocale>
#include <QTranslator>

// Lot 480 : formats Krita et RAW, lectures hors du fil de la fenêtre
class UiTest480Fichiers : public UiTests {
    Q_OBJECT

    // Un document Krita d'un calque, dont chaque tuile couvre tile × tile pixels bleus, et son pixel par défaut
    static QByteArray krita(int w, int h, int tile, const std::vector<std::pair<int, int>>& at, bool filled = false)
    {
        std::string head = "VERSION 2\nTILEWIDTH " + std::to_string(tile) + "\nTILEHEIGHT " + std::to_string(tile) + "\nPIXELSIZE 4\nDATA " + std::to_string(at.size()) + "\n";
        std::vector<uint8_t> tiles(head.begin(), head.end()), raw{0};
        for (int i = 0; i < tile * tile; ++i) raw.insert(raw.end(), {255, 0, 0, 255});
        for (const auto& [x, y] : at) {
            const std::string l = std::to_string(x) + "," + std::to_string(y) + ",LZF," + std::to_string(raw.size()) + "\n";
            tiles.insert(tiles.end(), l.begin(), l.end());
            tiles.insert(tiles.end(), raw.begin(), raw.end());
        }
        const std::string mime = "application/x-krita", doc = "<DOC><IMAGE name=\"e\" width=\"" + std::to_string(w) + "\" height=\"" + std::to_string(h) +
            "\" colorspacename=\"RGBA\"><layers><layer nodetype=\"paintlayer\" name=\"a\" filename=\"l\" colorspacename=\"RGBA\"/></layers></IMAGE></DOC>";
        img::ZipWriter z;
        z.add("mimetype", {mime.begin(), mime.end()}, true);
        z.add("maindoc.xml", {doc.begin(), doc.end()});
        z.add("e/layers/l", tiles);
        if (filled) z.add("e/layers/l.defaultpixel", {0, 255, 0, 255});
        const std::vector<uint8_t> file = z.finish();
        return QByteArray(reinterpret_cast<const char*>(file.data()), qsizetype(file.size()));
    }

private slots:
    // Les messages du format Krita se cherchent dans le contexte « Krita » : ils y sont traduits
    void kritaMessagesAreTranslated()
    {
        QTranslator english;
        QVERIFY(english.load(QStringLiteral(":/i18n/imagine_en.qm")));
        for (const char* text : {"en-tête de fichier de tuiles abîmé", "les calques décodés dépassent les %1 qu'Imagine peut prendre en ce moment sur cet ordinateur"})
            QVERIFY2(!english.translate("Krita", text).isEmpty(), text);
    }

    // Le canevas et les calques de plus d'un Gio s'ouvrent : la mémoire décide, et le refus dit combien
    void kritaReadsWhatMemoryAllows()
    {
        const auto reset = qScopeGuard([] { psdfiles::setReadBudget(0); });
        img::Document doc;
        QString error;
        psdfiles::setReadBudget(uint64_t(2) << 30);
        QVERIFY2(krafile::decode(krita(20000, 15000, 64, {{0, 0}, {19936, 14912}}), doc, error), qPrintable(error));
        QCOMPARE(doc.width(), 20000);
        QCOMPARE(doc.layer(0).pixelAt(19940, 14920), (img::Rgba8{0, 0, 255, 255}));
        // Deux tuiles du document, à 4 octets par pixel en 8 bits
        const QByteArray two = krita(1000, 800, 64, {{0, 0}, {512, 512}});
        psdfiles::setReadBudget(2 * 256 * 256 * 4);
        QVERIFY2(krafile::decode(two, doc, error), qPrintable(error));
        psdfiles::setReadBudget(2 * 256 * 256 * 4 - 1);
        QVERIFY(!krafile::decode(two, doc, error));
        QVERIFY2(error.contains(QStringLiteral("qu'Imagine peut prendre")) && error.contains(QLocale().formattedDataSize(2 * 256 * 256 * 4 - 1)), qPrintable(error));
        // Le pixel par défaut remplit toute l'image, et compte aussi
        const QByteArray filled = krita(1000, 800, 64, {{0, 0}}, true);
        psdfiles::setReadBudget(1000 * 800 * 4);
        QVERIFY(!krafile::decode(filled, doc, error));
        psdfiles::setReadBudget(1000 * 800 * 4 + 256 * 256 * 4);
        QVERIFY2(krafile::decode(filled, doc, error), qPrintable(error));
        QCOMPARE(doc.layer(0).pixelAt(999, 799), (img::Rgba8{0, 255, 0, 255}));
        QCOMPARE(doc.layer(0).pixelAt(10, 10), (img::Rgba8{0, 0, 255, 255}));
    }
};

static const UiTestsIn<UiTest480Fichiers> registered;
#include "test_480_fichiers.moc"
