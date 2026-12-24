#include "jpegreader.h"

#include "core/nativepixels.h"
#include "core/parallel.h"

#include <QFile>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include <algorithm>
#include <climits>
#include <csetjmp>
#include <cstdio>
#include <jpeglib.h>

namespace imageio {

uint64_t availableMemory()
{
#ifdef Q_OS_WIN
    MEMORYSTATUSEX stats{};
    stats.dwLength = sizeof(stats);
    if (GlobalMemoryStatusEx(&stats)) return stats.ullAvailPhys;
#elif defined(Q_OS_LINUX)
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    for (const QByteArray& line : f.readAll().split('\n'))
        if (line.startsWith("MemAvailable:")) return line.mid(13).simplified().split(' ').value(0).toULongLong() * 1024;
#endif
    return 0;
}

namespace {
// libjpeg signale les erreurs par rappel. Les seuls appels pouvant remonter à setjmp
// sont isolés ici, sans traverser un destructeur C++ ni terminer le processus.
struct Decoder {
    jpeg_decompress_struct jpeg{};
    jpeg_error_mgr errors{};
    std::jmp_buf jump;

    bool header(const QByteArray& bytes)
    {
        jpeg.err = jpeg_std_error(&errors);
        jpeg.client_data = this;
        errors.error_exit = [](j_common_ptr c) { std::longjmp(static_cast<Decoder*>(c->client_data)->jump, 1); };
        errors.output_message = [](j_common_ptr) {};
        if (setjmp(jump)) return false;
        jpeg_create_decompress(&jpeg);
        jpeg_mem_src(&jpeg, reinterpret_cast<const unsigned char*>(bytes.constData()), static_cast<unsigned long>(bytes.size()));
        return jpeg_read_header(&jpeg, TRUE) == JPEG_HEADER_OK;
    }

    bool start()
    {
        if (setjmp(jump)) return false;
        return jpeg_start_decompress(&jpeg);
    }

    bool read(unsigned char* out, int lines)
    {
        if (setjmp(jump)) return false;
        const size_t stride = static_cast<size_t>(jpeg.output_width) * jpeg.output_components;
        for (int i = 0; i < lines; ++i) {
            JSAMPROW row = out + static_cast<size_t>(i) * stride;
            if (jpeg_read_scanlines(&jpeg, &row, 1) != 1) return false;
        }
        return true;
    }

    bool finish()
    {
        if (setjmp(jump)) return false;
        return jpeg_finish_decompress(&jpeg);
    }

    ~Decoder() { jpeg_destroy_decompress(&jpeg); }
};
} // namespace

JpegRead readJpegBands(const QByteArray& data, img::Document& doc, const std::string& background, const img::IccProfilePtr& profile, uint64_t budget)
{
    if (static_cast<uint64_t>(data.size()) > ULONG_MAX) return JpegRead::UseQt;
    Decoder decoder;
    if (!decoder.header(data)) return JpegRead::UseQt;
    auto& jpeg = decoder.jpeg;
    if (jpeg.data_precision != 8 || jpeg.arith_code) return JpegRead::UseQt;
    const bool gray = jpeg.jpeg_color_space == JCS_GRAYSCALE;
    const bool cmyk = jpeg.jpeg_color_space == JCS_CMYK || jpeg.jpeg_color_space == JCS_YCCK;
    if (!gray && !cmyk && jpeg.jpeg_color_space != JCS_RGB && jpeg.jpeg_color_space != JCS_YCbCr) return JpegRead::UseQt;
    const int w = static_cast<int>(jpeg.image_width), h = static_cast<int>(jpeg.image_height);
    const int channels = gray ? 1 : cmyk ? 4 : 3;
    using namespace img;
    const int across = (w + kTile - 1) / kTile, down = (h + kTile - 1) / kTile;
    const uint64_t samples = static_cast<uint64_t>(across) * down * kTile * kTile;
    const uint64_t band = static_cast<uint64_t>(w) * kTile * channels;
    // Hors RVB 8 bits, une tuile conserve ses valeurs natives et une copie de son aperçu.
    uint64_t needed = samples * (gray || cmyk ? 8 + channels + 1 : 4) + band;
    // Un JPEG progressif ou à composantes en plusieurs passes : libjpeg garde tous ses coefficients, sur 16 bits, jusqu'à la fin
    if (jpeg_has_multiple_scans(&jpeg))
        for (int c = 0; c < jpeg.num_components; ++c) {
            const auto blocks = [](uint64_t side, int factor, int most) { return (side * factor + 8 * most - 1) / (8 * most) + most; };
            needed += blocks(jpeg.image_width, jpeg.comp_info[c].h_samp_factor, jpeg.max_h_samp_factor) *
                      blocks(jpeg.image_height, jpeg.comp_info[c].v_samp_factor, jpeg.max_v_samp_factor) * DCTSIZE2 * sizeof(JCOEF);
        }
    if (needed > budget) return JpegRead::TooLarge;
    jpeg.out_color_space = gray ? JCS_GRAYSCALE : cmyk ? JCS_CMYK : JCS_RGB;
    if (!decoder.start() || jpeg.output_components != channels || jpeg.output_width != jpeg.image_width || jpeg.output_height != jpeg.image_height)
        return JpegRead::Invalid;

    Document result(w, h);
    result.color.format.mode = gray ? ColorMode::Grayscale : cmyk ? ColorMode::Cmyk : ColorMode::Rgb;
    if (profile && profile->space() == (gray ? IccSpace::Gray : cmyk ? IccSpace::Cmyk : IccSpace::Rgb)) result.color.setProfile(profile);
    result.addLayer(background);
    Layer& layer = result.layer(0);
    layer.background = true;
    if (gray || cmyk) layer.pixels.setColor(std::make_shared<const DocumentColor>(result.color));
    std::vector<uint8_t> rows(static_cast<size_t>(band));
    PlainTiles plain;
    for (int ty = 0; ty < down; ++ty) {
        const int height = std::min(kTile, h - ty * kTile);
        if (!decoder.read(rows.data(), height)) return JpegRead::Invalid;
        std::vector<std::shared_ptr<Tile>> tiles(static_cast<size_t>(across));
        parallelFor(tiles.size(), [&](size_t column) {
            const int tx = static_cast<int>(column);
            const int width = std::min(kTile, w - tx * kTile);
            std::shared_ptr<Tile> tile;
            std::shared_ptr<NativePixels> native;
            if (gray || cmyk) native = std::make_shared<NativePixels>(result.color.format);
            else tile = std::make_shared<Tile>();
            for (int y = 0; y < height; ++y) {
                const auto* src = rows.data() + (static_cast<size_t>(y) * w + tx * kTile) * channels;
                auto* dst = native ? native->at(0, y) : tile->px.data() + static_cast<size_t>(y) * kTile * 4;
                for (int x = 0; x < width; ++x) {
                    for (int c = 0; c < channels; ++c) {
                        *dst++ = cmyk && jpeg.saw_Adobe_marker ? 255 - *src : *src;
                        ++src;
                    }
                    *dst++ = 255;
                }
            }
            if (native) tile = tileFromNative(std::move(native), result.color);
            tiles[column] = std::move(tile);
        });
        for (int tx = 0; tx < across; ++tx) layer.pixels.setTile(tx, ty, plain.shared(std::move(tiles[static_cast<size_t>(tx)])));
    }
    if (!decoder.finish()) return JpegRead::Invalid;
    doc = std::move(result);
    return JpegRead::Read;
}

} // namespace imageio
