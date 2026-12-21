#include "jpegwriter.h"

#include <algorithm>
#include <array>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <jpeglib.h>

namespace imageio {
namespace {

// Un balayage du dialogue comporte une ou plusieurs passes JPEG. Les coefficients
// continus (DC) sont groupés, les autres (AC) ont une passe par composante.
// Ordre observé sur les sorties gris, RVB et CMJN de Photoshop 28.1.
struct Progression {
    std::array<jpeg_scan_info, 18> passes{};
    int count = 0;

    void setup(jpeg_compress_struct& jpeg, int scans)
    {
        const int n = jpeg.num_components;
        const auto dc = [&](int high, int low) {
            auto& pass = passes[count++];
            pass.comps_in_scan = n;
            for (int c = 0; c < n; ++c) pass.component_index[c] = c;
            pass.Ah = high;
            pass.Al = low;
        };
        const auto ac = [&](int first, int last, int high, int low, bool lumaFirst) {
            const int order[] = {1, 2, 0, 3};
            const int luma[] = {0, 3, 1, 2};
            for (int i = 0; i < 4; ++i) {
                const int c = lumaFirst ? luma[i] : order[i];
                if (c >= n) continue;
                auto& pass = passes[count++];
                pass.comps_in_scan = 1;
                pass.component_index[0] = c;
                pass.Ss = first;
                pass.Se = last;
                pass.Ah = high;
                pass.Al = low;
            }
        };
        dc(0, scans == 5 ? 1 : 0);
        ac(1, 5, 0, scans - 3, scans == 5);
        ac(6, 63, 0, scans - 3, false);
        if (scans == 5) {
            ac(1, 63, 2, 1, true);
            dc(1, 0);
        }
        if (scans >= 4) ac(1, 63, 1, 0, scans == 5);
        jpeg.scan_info = passes.data();
        jpeg.num_scans = count;
    }
};

// Les erreurs de libjpeg reviennent à setjmp sans traverser de destructeur C++.
// Les tampons, les tables et le compresseur appartiennent à l'appelant de run().
struct Encoder {
    jpeg_compress_struct jpeg{};
    jpeg_error_mgr errors{};
    std::jmp_buf jump;
    Progression progression;
    unsigned char* output = nullptr;
    unsigned long size = 0;
    std::vector<JSAMPLE> row;
    QByteArray comment;

    ~Encoder()
    {
        jpeg_destroy_compress(&jpeg);
        std::free(output);
    }

    bool run(const img::FlatImage& f, const WriteOptions& options)
    {
        row.resize(size_t(f.width) * f.format.colors());
        if (!options.comment.isEmpty()) comment = "Copyright: " + options.comment.toUtf8();
        jpeg.err = jpeg_std_error(&errors);
        jpeg.client_data = this;
        errors.error_exit = [](j_common_ptr c) { std::longjmp(static_cast<Encoder*>(c->client_data)->jump, 1); };
        errors.output_message = [](j_common_ptr) {};
        if (setjmp(jump)) return false;
        const int n = f.format.colors();
        jpeg_create_compress(&jpeg);
        jpeg_mem_dest(&jpeg, &output, &size);
        jpeg.image_width = f.width;
        jpeg.image_height = f.height;
        jpeg.input_components = n;
        jpeg.in_color_space = n == 1 ? JCS_GRAYSCALE : n == 4 ? JCS_CMYK : JCS_RGB;
        jpeg_set_defaults(&jpeg);
        if (n == 4) jpeg_set_colorspace(&jpeg, JCS_YCCK);
        jpeg_set_quality(&jpeg, std::clamp(options.quality, 1, 100), TRUE);
        if (f.dpi > 0) {
            jpeg.density_unit = 1;
            jpeg.X_density = jpeg.Y_density = UINT16(std::clamp(f.dpi + .5, 1., 65535.));
        }
        // La chrominance passe de 4:2:0 à 4:4:4 entre les crans 6 et 7.
        for (int i = 0; i < n; ++i) {
            const int factor = n > 1 && (i == 0 || i == 3) && img::jpegQualityStep(options.quality) <= 6 ? 2 : 1;
            jpeg.comp_info[i].h_samp_factor = jpeg.comp_info[i].v_samp_factor = factor;
        }
        jpeg.optimize_coding = options.jpegFormat != JpegFormat::Baseline;
        if (options.jpegFormat == JpegFormat::Progressive) progression.setup(jpeg, std::clamp(options.jpegScans, 3, 5));
        else jpeg.restart_in_rows = 1;
        jpeg_start_compress(&jpeg, TRUE);
        if (!comment.isEmpty())
            jpeg_write_marker(&jpeg, JPEG_COM, reinterpret_cast<const JOCTET*>(comment.constData()), unsigned(std::min<qsizetype>(65533, comment.size())));
        while (jpeg.next_scanline < jpeg.image_height) {
            const auto* src = f.at(size_t(jpeg.next_scanline) * f.width);
            auto* dst = row.data();
            for (int x = 0; x < f.width; ++x, src += n + 1, dst += n) {
                // Dans un JPEG Adobe, les encres sont inversées (255 pour le papier).
                if (n == 4) {
                    for (int c = 0; c < 4; ++c) dst[c] = 255 - src[c];
                } else std::memcpy(dst, src, n);
            }
            JSAMPROW p = row.data();
            if (jpeg_write_scanlines(&jpeg, &p, 1) != 1) return false;
        }
        jpeg_finish_compress(&jpeg);
        return true;
    }
};

} // namespace

QByteArray encodeJpeg(const img::FlatImage& f, const WriteOptions& options)
{
    if (f.width <= 0 || f.height <= 0 || f.width > JPEG_MAX_DIMENSION || f.height > JPEG_MAX_DIMENSION ||
        f.format.sample != img::SampleType::U8 || f.px.size() != f.pixels() * f.format.pixelBytes()) return {};
    Encoder encoder;
    if (!encoder.run(f, options)) return {};
    return {reinterpret_cast<const char*>(encoder.output), qsizetype(encoder.size)};
}

} // namespace imageio
