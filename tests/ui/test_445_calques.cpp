#include "common.h"

#include "../../src/core/colormode.h"
#include "../../src/core/effects.h"
#include "../../src/core/fileformat.h"
#include "../../src/core/layermask.h"
#include "../../src/core/psd/psd.h"
#include "../../src/core/zip.h"
#include "../../src/ui/imageio.h"
#include "../../src/ui/krafile.h"
#include "../../src/ui/opentype.h"
#include "../../src/ui/psdfiles.h"

#include <zlib.h>

// Effets d'un groupe, transformations calculées à part, noms des polices et fichiers imbriqués, lot 445
class UiTest445Calques : public UiTests {
    Q_OBJECT

    static img::Effect plainEffect(img::FxKind kind, float size)
    {
        img::Effect e = img::defaultEffect(kind);
        e.enabled = true;
        e.size = size;
        return e;
    }

    static std::shared_ptr<const img::LayerStyle> style(img::Effect e)
    {
        img::LayerStyle s;
        s.items = {std::move(e)};
        return std::make_shared<const img::LayerStyle>(std::move(s));
    }

    static std::vector<uint8_t> flat(const img::Document& d)
    {
        std::vector<uint8_t> all(static_cast<size_t>(d.width()) * static_cast<size_t>(d.height()) * 4);
        d.composite(d.bounds(), all.data(), static_cast<std::ptrdiff_t>(d.width()) * 4);
        return all;
    }

    static QByteArray gzip(const QByteArray& data)
    {
        z_stream z{};
        deflateInit2(&z, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY);
        QByteArray out(static_cast<qsizetype>(deflateBound(&z, static_cast<uLong>(data.size()))) + 32, Qt::Uninitialized);
        z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.constData()));
        z.avail_in = static_cast<uInt>(data.size());
        z.next_out = reinterpret_cast<Bytef*>(out.data());
        z.avail_out = static_cast<uInt>(out.size());
        deflate(&z, Z_FINISH);
        out.resize(static_cast<qsizetype>(z.total_out));
        deflateEnd(&z);
        return out;
    }

    static void save(const QString& path, const QByteArray& data)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // L'ombre d'un groupe suit ses calques avec leurs effets : le contour extérieur d'un calque porte la sienne (PhotoCraft #3274)
    void groupEffectsFollowTheirChildrens445()
    {
        for (const bool deep : {false, true})
            for (const bool nested : {false, true}) {
                img::Document d(600, 200);
                d.addLayer("Carré");
                d.layer(0).pixels.fillRect({60, 60, 40, 40}, {200, 40, 40, 255});
                img::Effect stroke = plainEffect(img::FxKind::Stroke, 20);
                stroke.position = img::StrokePosition::Outside;
                d.layer(0).style = style(stroke);
                d.groupLayers(0, 0, "Groupe");
                if (nested) d.groupLayers(1, 1, "Dehors");
                img::Effect shadow = plainEffect(img::FxKind::DropShadow, 0);
                shadow.distance = 300;
                shadow.angle = 180;
                shadow.globalLight = false;
                d.layer(d.layerCount() - 1).style = style(shadow);
                if (deep) QVERIFY(img::convertDepth(d, img::SampleType::U16, false, "Fond", "Fusion"));
                const std::vector<uint8_t> all = flat(d);
                const auto alpha = [&](int x, int y) { return int(all[static_cast<size_t>(y * 600 + x) * 4 + 3]); };
                QCOMPARE(alpha(45, 80), 255); // le contour
                QVERIFY(alpha(380, 80) > 0);  // l'ombre du carré
                QCOMPARE(alpha(345, 80), alpha(380, 80)); // et celle de son contour
                QCOMPARE(alpha(415, 80), alpha(380, 80));
                QCOMPARE(alpha(335, 80), 0);
                QCOMPARE(alpha(425, 80), 0);
                QVERIFY(d.hasContent({410, 70, 5, 5}));
                for (int y = 0; y < 200; y += 50)
                    for (int x = 0; x < 600; x += 50) {
                        std::vector<uint8_t> part(50 * 50 * 4);
                        d.composite({x, y, 50, 50}, part.data(), 200);
                        for (int r = 0; r < 50; ++r)
                            QVERIFY(!std::memcmp(part.data() + r * 200, all.data() + static_cast<size_t>((y + r) * 600 + x) * 4, 200));
                    }
            }
    }};

static const UiTestsIn<UiTest445Calques> registered;
#include "test_445_calques.moc"
