#include "jpegwriter.h"

#include "core/exif.h"

#include <algorithm>
#include <array>
#include <csetjmp>
#include <cstdio>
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
    // Le fichier part par morceaux dans le puits
    jpeg_destination_mgr destination{};
    const img::FileSink* sink = nullptr;
    std::vector<JOCTET> output;
    uint64_t written = 0;
    img::FlatImage band;
    std::vector<JSAMPLE> row;
    QByteArray comment, exif;

    ~Encoder() { jpeg_destroy_compress(&jpeg); }

    bool send(size_t n)
    {
        const bool ok = !n || sink->write(written, {output.data(), n});
        written += n;
        destination.next_output_byte = output.data();
        destination.free_in_buffer = output.size();
        return ok;
    }
    static Encoder& of(j_compress_ptr c) { return *static_cast<Encoder*>(c->client_data); }

    bool run(const img::FlatBands& image, const img::FileSink& to, const WriteOptions& options)
    {
        const img::FlatImage& f = image.head;
        const int step = img::bandRows(f), n = f.format.colors();
        sink = &to;
        output.resize(size_t{1} << 18);
        row.resize(size_t(f.width) * f.format.colors());
        if (!options.comment.isEmpty()) comment = "Copyright: " + options.comment.toUtf8();
        if (const std::vector<uint8_t> density = img::densityExif(f.dpi); n == 4 && options.exif.isEmpty() && !density.empty())
            exif = QByteArray("Exif\0\0", 6) + QByteArray(reinterpret_cast<const char*>(density.data()), qsizetype(density.size()));
        jpeg.err = jpeg_std_error(&errors);
        jpeg.client_data = this;
        errors.error_exit = [](j_common_ptr c) { std::longjmp(static_cast<Encoder*>(c->client_data)->jump, 1); };
        errors.output_message = [](j_common_ptr) {};
        if (setjmp(jump)) return false;
        jpeg_create_compress(&jpeg);
        destination.init_destination = [](j_compress_ptr c) { of(c).send(0); };
        destination.empty_output_buffer = [](j_compress_ptr c) -> boolean {
            if (!of(c).send(of(c).output.size())) std::longjmp(of(c).jump, 1);
            return TRUE;
        };
        destination.term_destination = [](j_compress_ptr c) {
            if (!of(c).send(of(c).output.size() - of(c).destination.free_in_buffer)) std::longjmp(of(c).jump, 1);
        };
        jpeg.dest = &destination;
        jpeg.image_width = f.width;
        jpeg.image_height = f.height;
        jpeg.input_components = n;
        jpeg.in_color_space = n == 1 ? JCS_GRAYSCALE : n == 4 ? JCS_CMYK : JCS_RGB;
        jpeg_set_defaults(&jpeg);
        if (n == 4) jpeg_set_colorspace(&jpeg, JCS_YCCK);
        jpeg_set_quality(&jpeg, std::clamp(options.quality, 1, 100), TRUE);
        for (int t = 0; options.jpegRows && t < 2; ++t) {
            unsigned table[DCTSIZE2];
            for (int i = 0; i < DCTSIZE2; ++i) table[i] = (*options.jpegRows)[size_t(t)][size_t(std::max(i / DCTSIZE, i % DCTSIZE))];
            jpeg_add_quant_table(&jpeg, t, table, 100, TRUE);
        }
        if (f.dpi > 0) {
            jpeg.density_unit = 1;
            jpeg.X_density = jpeg.Y_density = UINT16(std::clamp(f.dpi + .5, 1., 65535.));
        }
        // La chrominance passe de 4:2:0 à 4:4:4 entre les crans 6 et 7, sauf demande de l'appelant.
        const bool full = options.jpegFullChroma.value_or(img::jpegQualityStep(options.quality) > 6);
        for (int i = 0; i < n; ++i) {
            const int factor = n > 1 && (i == 0 || i == 3) && !full ? 2 : 1;
            jpeg.comp_info[i].h_samp_factor = jpeg.comp_info[i].v_samp_factor = factor;
        }
        jpeg.optimize_coding = options.jpegFormat != JpegFormat::Baseline;
        if (options.jpegFormat == JpegFormat::Progressive) progression.setup(jpeg, std::clamp(options.jpegScans, 3, 5));
        else if (options.jpegRestarts) jpeg.restart_in_rows = 1;
        jpeg_start_compress(&jpeg, TRUE);
        // Sans bloc JFIF en CMJN, la résolution va dans un bloc EXIF (PhotoCraft #8008)
        if (n == 4 && !exif.isEmpty()) jpeg_write_marker(&jpeg, JPEG_APP0 + 1, reinterpret_cast<const JOCTET*>(exif.constData()), unsigned(exif.size()));
        if (!comment.isEmpty())
            jpeg_write_marker(&jpeg, JPEG_COM, reinterpret_cast<const JOCTET*>(comment.constData()), unsigned(std::min<qsizetype>(65533, comment.size())));
        while (jpeg.next_scanline < jpeg.image_height) {
            const int y = int(jpeg.next_scanline), at = y % step;
            if (!at && !image.rows(y, std::min(step, f.height - y), band)) return false;
            const auto* src = band.at(size_t(at) * f.width);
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

bool encodeJpeg(const img::FlatBands& image, const img::FileSink& sink, const WriteOptions& options)
{
    const img::FlatImage& f = image.head;
    if (f.width <= 0 || f.height <= 0 || f.width > JPEG_MAX_DIMENSION || f.height > JPEG_MAX_DIMENSION || f.format.sample != img::SampleType::U8) return false;
    Encoder encoder;
    return encoder.run(image, sink, options);
}

} // namespace imageio
