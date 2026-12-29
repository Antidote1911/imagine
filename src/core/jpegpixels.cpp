#include "jpegpixels.h"
#include "imagefile.h"
#include "rastercodecs.h"

#include <algorithm>
#include <climits>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <jpeglib.h>

namespace img {
namespace {

// Chaque bande possède son en-tête et reprend éventuellement les tables communes de l'image.
// Aucun objet à détruire entre un appel à libjpeg et le point de reprise en cas d'erreur.
struct Decoder {
    jpeg_decompress_struct jpeg{};
    jpeg_error_mgr errors{};
    std::jmp_buf jump;

    ~Decoder() { jpeg_destroy_decompress(&jpeg); }

    bool read(std::span<const uint8_t> data, std::span<const uint8_t> tables, int width, int height,
              int channels, bool ycbcr, std::span<uint8_t> pixels, RasterImage* frame = nullptr)
    {
        jpeg.err = jpeg_std_error(&errors);
        jpeg.client_data = this;
        errors.error_exit = [](j_common_ptr c) { std::longjmp(static_cast<Decoder*>(c->client_data)->jump, 1); };
        errors.output_message = [](j_common_ptr) {};
        if (setjmp(jump)) return false;
        jpeg_create_decompress(&jpeg);
        if (!tables.empty()) {
            jpeg_mem_src(&jpeg, tables.data(), static_cast<unsigned long>(tables.size()));
            if (jpeg_read_header(&jpeg, FALSE) != JPEG_HEADER_TABLES_ONLY) return false;
        }
        jpeg_mem_src(&jpeg, data.data(), static_cast<unsigned long>(data.size()));
        if (jpeg_read_header(&jpeg, TRUE) != JPEG_HEADER_OK || jpeg.image_width != unsigned(width) ||
            jpeg.image_height != unsigned(height) || jpeg.num_components != channels || jpeg.data_precision != 8) return false;
        // Dans un TIFF, c'est PhotometricInterpretation qui départage RVB et YCbCr.
        // Les encres CMJN sont déjà dans le sens du TIFF (0 pour le papier).
        const auto color = channels == 1 ? JCS_GRAYSCALE : channels == 4 ? JCS_CMYK : JCS_RGB;
        if (frame) {
            if (jpeg.progressive_mode || jpeg.arith_code) return false;
            // Une image DICOM peut annoncer RVB alors que le JPEG porte un marqueur JFIF.
            // Sans indication dans le flux, retenir le modèle décrit par le fichier.
            if (channels == 3 && !jpeg.saw_JFIF_marker && !jpeg.saw_Adobe_marker &&
                !(jpeg.comp_info[0].component_id == 'R' && jpeg.comp_info[1].component_id == 'G' &&
                  jpeg.comp_info[2].component_id == 'B'))
                jpeg.jpeg_color_space = ycbcr ? JCS_YCbCr : JCS_RGB;
            const auto layout = channels == 1 ? RasterImage::Layout::Gray : RasterImage::Layout::Rgb;
            if (!frame->allocate(width, height, layout, RasterImage::Sample::U8)) return false;
            pixels = frame->data;
        } else {
            jpeg.jpeg_color_space = ycbcr ? JCS_YCbCr : color;
        }
        jpeg.out_color_space = color;
        // Photoshop répète chaque échantillon de magenta et de jaune dans ses TIFF CMJN
        // sous-échantillonnés. L'interpolation de libjpeg y introduirait des franges.
        if (channels == 4) jpeg.do_fancy_upsampling = FALSE;
        if (!jpeg_start_decompress(&jpeg) || jpeg.output_components != channels ||
            jpeg.output_width != unsigned(width) || jpeg.output_height != unsigned(height)) return false;
        while (jpeg.output_scanline < jpeg.output_height) {
            JSAMPROW row = pixels.data() + size_t(jpeg.output_scanline) * width * channels;
            if (jpeg_read_scanlines(&jpeg, &row, 1) != 1) return false;
        }
        return jpeg_finish_decompress(&jpeg) && !errors.num_warnings;
    }

    bool small(std::span<const uint8_t> data, int longSide, SmallJpeg& out, bool grey)
    {
        jpeg.err = jpeg_std_error(&errors);
        jpeg.client_data = this;
        errors.error_exit = [](j_common_ptr c) { std::longjmp(static_cast<Decoder*>(c->client_data)->jump, 1); };
        errors.output_message = [](j_common_ptr) {};
        if (setjmp(jump)) return false;
        jpeg_create_decompress(&jpeg);
        jpeg_save_markers(&jpeg, JPEG_APP0 + 2, 0xFFFF);
        jpeg_mem_src(&jpeg, data.data(), static_cast<unsigned long>(data.size()));
        if (jpeg_read_header(&jpeg, TRUE) != JPEG_HEADER_OK || jpeg.data_precision != 8) return false;
        out.grey = jpeg.num_components == 1;
        if (jpeg.num_components != 3 && !(grey && out.grey)) return false;
        if (uint64_t(jpeg.image_width) * jpeg.image_height > 256ull * 1024 * 1024) return false;
        jpeg.out_color_space = JCS_RGB;
        while (jpeg.scale_denom < 8 && std::max(jpeg.image_width, jpeg.image_height) / (jpeg.scale_denom * 2) >= unsigned(longSide)) jpeg.scale_denom *= 2;
        if (JOCTET* icc = nullptr; jpeg_read_icc_profile(&jpeg, &icc, &iccSize)) {
            out.icc.assign(icc, icc + iccSize);
            std::free(icc);
        }
        if (!jpeg_start_decompress(&jpeg) || jpeg.output_components != 3) return false;
        out.width = int(jpeg.output_width), out.height = int(jpeg.output_height);
        out.rgb.resize(size_t(out.width) * size_t(out.height) * 3);
        while (jpeg.output_scanline < jpeg.output_height) {
            JSAMPROW row = out.rgb.data() + size_t(jpeg.output_scanline) * size_t(out.width) * 3;
            if (jpeg_read_scanlines(&jpeg, &row, 1) != 1) return false;
        }
        return jpeg_finish_decompress(&jpeg);
    }
    unsigned iccSize = 0;
};

struct Encoder {
    jpeg_compress_struct jpeg{};
    jpeg_error_mgr errors{};
    std::jmp_buf jump;
    unsigned char* output = nullptr;
    unsigned long size = 0;

    ~Encoder()
    {
        jpeg_destroy_compress(&jpeg);
        std::free(output);
    }

    bool write(std::span<const uint8_t> pixels, int width, int height, int channels, int quality)
    {
        jpeg.err = jpeg_std_error(&errors);
        jpeg.client_data = this;
        errors.error_exit = [](j_common_ptr c) { std::longjmp(static_cast<Encoder*>(c->client_data)->jump, 1); };
        errors.output_message = [](j_common_ptr) {};
        if (setjmp(jump)) return false;
        jpeg_create_compress(&jpeg);
        jpeg_mem_dest(&jpeg, &output, &size);
        jpeg.image_width = width;
        jpeg.image_height = height;
        jpeg.input_components = channels;
        jpeg.in_color_space = channels == 1 ? JCS_GRAYSCALE : channels == 4 ? JCS_CMYK : JCS_RGB;
        jpeg_set_defaults(&jpeg);
        jpeg_set_quality(&jpeg, jpegQualityPercent(quality), TRUE);
        // Le TIFF décrit les composantes. Les encres du CMJN restent dans le sens du TIFF.
        jpeg.write_Adobe_marker = FALSE;
        jpeg.write_JFIF_header = FALSE;
        // Photoshop et libtiff interpolent différemment la chrominance des TIFF 4:2:0.
        // Garder les trois composantes à pleine résolution, même aux faibles qualités.
        if (channels == 3) jpeg.comp_info[0].h_samp_factor = jpeg.comp_info[0].v_samp_factor = 1;
        jpeg_start_compress(&jpeg, TRUE); // chaque bande emporte ses propres tables
        while (jpeg.next_scanline < jpeg.image_height) {
            JSAMPROW row = const_cast<JSAMPROW>(pixels.data() + size_t(jpeg.next_scanline) * width * channels);
            if (jpeg_write_scanlines(&jpeg, &row, 1) != 1) return false;
        }
        jpeg_finish_compress(&jpeg);
        return size && !errors.num_warnings;
    }
};

} // namespace

bool decodeDicomJpeg(std::span<const uint8_t> data, int width, int height, int channels, bool ycbcr,
                     RasterImage& frame)
{
    if (data.empty() || data.size() > ULONG_MAX || width <= 0 || height <= 0 ||
        width > JPEG_MAX_DIMENSION || height > JPEG_MAX_DIMENSION || (channels != 1 && channels != 3)) return false;
    Decoder decoder;
    return decoder.read(data, {}, width, height, channels, ycbcr, {}, &frame);
}

bool decodeSmallJpeg(std::span<const uint8_t> data, int longSide, SmallJpeg& out, bool grey)
{
    if (data.empty() || data.size() > ULONG_MAX) return false;
    Decoder decoder;
    return decoder.small(data, longSide, out, grey);
}

bool supportsTiffJpeg(PixelFormat format, int width)
{
    return width > 0 && width <= JPEG_MAX_DIMENSION && format.sample == SampleType::U8 &&
           (format.mode == ColorMode::Grayscale || format.mode == ColorMode::Rgb || format.mode == ColorMode::Cmyk);
}

std::vector<uint8_t> encodeTiffJpeg(std::span<const uint8_t> pixels, int width, int height,
                                    int channels, int quality)
{
    if (width <= 0 || height <= 0 || width > JPEG_MAX_DIMENSION || height > JPEG_MAX_DIMENSION ||
        (channels != 1 && channels != 3 && channels != 4) || pixels.size() != size_t(width) * height * channels) return {};
    Encoder encoder;
    if (!encoder.write(pixels, width, height, channels, quality)) return {};
    return {encoder.output, encoder.output + encoder.size};
}

bool decodeTiffJpeg(std::span<const uint8_t> data, std::span<const uint8_t> tables, int width, int height,
                    int channels, bool ycbcr, std::span<uint8_t> pixels)
{
    if (data.empty() || data.size() > ULONG_MAX || tables.size() > ULONG_MAX || width <= 0 || height <= 0 ||
        width > JPEG_MAX_DIMENSION || height > JPEG_MAX_DIMENSION || (channels != 1 && channels != 3 && channels != 4) ||
        (ycbcr && channels != 3) || pixels.size() != size_t(width) * height * channels) return false;
    Decoder decoder;
    return decoder.read(data, tables, width, height, channels, ycbcr, pixels);
}

} // namespace img
