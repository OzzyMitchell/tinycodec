#include "tcom.h"

#include <array>
#include <charconv>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include <fcntl.h>
#include <io.h>
#include <windows.h>

#define QOI_IMPLEMENTATION
#define QOI_NO_STDIO
#include <qoi/qoi.h>
#include <qoir/qoir.h>
#include <fpng/fpng.h>
#include <zing/zing.h>

extern "C" size_t bench_png1(const uint8_t *, size_t, uint8_t *, size_t, unsigned *, int);

struct Image {
    unsigned width, height, channels;
    std::vector<uint8_t> bytes;
};

struct Buffer {
    const uint8_t *data = nullptr;
    size_t size = 0;
    std::unique_ptr<void, decltype(&std::free)> allocation{nullptr, std::free};
};

template <typename Encode, typename Decode>
bool measure(const char *label, const Image &image, Encode encode, Decode decode, size_t header = 0)
{
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    Buffer encoded = encode();
    const auto encoded_at = Clock::now();
    if (!encoded.size || !encoded.data)
        return false;
    const auto decode_start = Clock::now();
    Buffer decoded = decode(encoded);
    const auto decoded_at = Clock::now();
    if (!decoded.data || decoded.size != image.bytes.size() ||
        std::memcmp(decoded.data, image.bytes.data(), decoded.size) != 0)
        return false;

    const auto encode_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(encoded_at - start).count();
    const auto decode_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(decoded_at - decode_start).count();
    std::printf("%s\t%zu\t%lld\t%lld\n", label, encoded.size + header,
                static_cast<long long>(encode_ns), static_cast<long long>(decode_ns));
    return true;
}

using BufferedCodec = decltype(bench_png1);

bool measure_buffered(const char *label, BufferedCodec codec, const Image &image,
                      std::vector<uint8_t> &packet, std::vector<uint8_t> &pixels)
{
    return measure(label, image, [&] {
        unsigned dims[]{image.width, image.height, image.channels};
        const size_t size = codec(image.bytes.data(), image.bytes.size(), packet.data(), packet.size(), dims, 0);
        return Buffer{packet.data(), size};
    }, [&](const Buffer &encoded) {
        unsigned dims[3]{};
        const size_t size = codec(encoded.data, encoded.size, pixels.data(), pixels.size(), dims, 1);
        if (dims[0] != image.width || dims[1] != image.height || dims[2] != image.channels)
            return Buffer{};
        return Buffer{pixels.data(), size};
    });
}

bool measure_qoi(const Image &image)
{
    const auto channels = static_cast<unsigned char>(image.channels);
    const qoi_desc description{image.width, image.height, channels, QOI_SRGB};
    return measure("QOI", image, [&] {
        int size = 0;
        void *output = qoi_encode(image.bytes.data(), &description, &size);
        Buffer buffer{static_cast<uint8_t *>(output), static_cast<size_t>(size)};
        buffer.allocation.reset(output);
        return buffer;
    }, [&](const Buffer &encoded) {
        if (encoded.size > INT_MAX)
            return Buffer{};
        qoi_desc found{};
        void *output = qoi_decode(encoded.data, static_cast<int>(encoded.size), &found, channels);
        Buffer buffer{static_cast<uint8_t *>(output), image.bytes.size()};
        buffer.allocation.reset(output);
        if (found.width != image.width || found.height != image.height || found.channels != channels)
            return Buffer{};
        return buffer;
    });
}

bool measure_qoir(const Image &image)
{
    const qoir_pixel_format format = image.channels == 3 ? QOIR_PIXEL_FORMAT__RGB : QOIR_PIXEL_FORMAT__RGBA_NONPREMUL;
    const size_t stride = size_t{image.width} * image.channels;
    return measure("QOIR", image, [&] {
        const qoir_pixel_buffer input{{format, image.width, image.height},
                                      const_cast<uint8_t *>(image.bytes.data()), stride};
        auto result = qoir_encode(&input, nullptr);
        Buffer buffer{result.dst_ptr, result.status_message ? 0 : result.dst_len};
        buffer.allocation.reset(result.owned_memory);
        return buffer;
    }, [&](const Buffer &encoded) {
        qoir_decode_options options{};
        options.pixfmt = format;
        auto result = qoir_decode(encoded.data, encoded.size, &options);
        const auto &pixels = result.dst_pixbuf;
        Buffer buffer{pixels.data, image.bytes.size()};
        buffer.allocation.reset(result.owned_memory);
        if (result.status_message || pixels.pixcfg.width_in_pixels != image.width ||
            pixels.pixcfg.height_in_pixels != image.height || pixels.pixcfg.pixfmt != format ||
            pixels.stride_in_bytes != stride)
            return Buffer{};
        return buffer;
    });
}

bool measure_fpng(const Image &image)
{
    std::vector<uint8_t> packet, pixels;
    return measure("fpng", image, [&] {
        if (!fpng::fpng_encode_image_to_memory(image.bytes.data(), image.width, image.height, image.channels, packet, 0))
            return Buffer{};
        return Buffer{packet.data(), packet.size()};
    }, [&](const Buffer &encoded) {
        if (encoded.size > UINT32_MAX)
            return Buffer{};
        uint32_t width = 0, height = 0, channels = 0;
        const int result = fpng::fpng_decode_memory(encoded.data, static_cast<uint32_t>(encoded.size),
                                                    pixels, width, height, channels, image.channels);
        if (result != fpng::FPNG_DECODE_SUCCESS || width != image.width || height != image.height ||
            channels != image.channels)
            return Buffer{};
        return Buffer{pixels.data(), pixels.size()};
    });
}

bool measure_zing(const Image &image, ZING_Context *context, std::vector<uint8_t> &packet,
                  std::vector<uint8_t> &pixels)
{
    const auto raw_size = static_cast<uint32_t>(image.bytes.size());
    const auto stride = image.width * image.channels;
    return measure("Zing", image, [&] {
        const ZING_ImageData source{{const_cast<uint8_t *>(image.bytes.data()), raw_size, raw_size},
                                    1, image.channels, image.width, image.height, stride};
        ZING_Buffer output{packet.data(), 0, static_cast<uint32_t>(packet.size())};
        if (ZING_compress_into(context, &source, &output) != ZING_OK)
            return Buffer{};
        return Buffer{output.data, output.bytes};
    }, [&](const Buffer &encoded) {
        ZING_Buffer input{packet.data(), static_cast<uint32_t>(encoded.size), static_cast<uint32_t>(packet.size())};
        ZING_ImageData output{{pixels.data(), 0, raw_size}, 1, image.channels, image.width, image.height, stride};
        if (!ZING_decompress_into(context, input, &output) || output.width_pixels != image.width ||
            output.height_pixels != image.height || output.channels != image.channels || output.bytes_per_channel != 1)
            return Buffer{};
        return Buffer{output.buffer.data, output.buffer.bytes};
    }, 8); // count 8 bytes for the dimensions kept outside the stream
}

bool parse(const char *text, unsigned &value)
{
    const char *end = text + std::strlen(text);
    const auto result = std::from_chars(text, end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

int main(int argc, char **argv)
{
    Image image{};
    unsigned first = 0, cpu = 0;
    if (argc != 6 || !parse(argv[1], image.width) || !parse(argv[2], image.height) ||
        !parse(argv[3], image.channels) || !parse(argv[4], first) || !parse(argv[5], cpu) ||
        !image.width || !image.height || (image.channels != 3 && image.channels != 4) || cpu >= sizeof(DWORD_PTR) * 8) {
        std::fputs("Usage: tcom-benchmark width height channels first-codec logical-cpu\n", stderr);
        return 1;
    }

    constexpr size_t overhead = 4096;
    constexpr size_t max_raw = (UINT32_MAX - overhead) / 2;
    if (image.width > max_raw / image.height / image.channels ||
        !SetProcessAffinityMask(GetCurrentProcess(), DWORD_PTR{1} << cpu) ||
        _setmode(_fileno(stdin), _O_BINARY) == -1) {
        std::fputs("Invalid image size, unavailable logical CPU, or could not open binary stdin\n", stderr);
        return 1;
    }
    const size_t raw_size = size_t{image.width} * image.height * image.channels;
    image.bytes.resize(raw_size);
    if (std::fread(image.bytes.data(), 1, raw_size, stdin) != raw_size) {
        std::fputs("Incomplete raster\n", stderr);
        return 1;
    }

    fpng::fpng_init();
    if (!fpng::fpng_cpu_supports_sse41()) {
        std::fputs("fpng needs SSE4.1 and PCLMUL for this benchmark\n", stderr);
        return 1;
    }
    std::unique_ptr<ZING_Context, decltype(&ZING_destroy_context)> context{ZING_create_context(), ZING_destroy_context};
    if (!context || !ZING_reserve_scratch(context.get(), static_cast<uint32_t>(raw_size))) {
        std::fputs("Could not allocate Zing scratch buffers\n", stderr);
        return 1;
    }
    std::vector<uint8_t> packet(2 * raw_size + overhead), pixels(raw_size);
    constexpr std::array labels{"TCOM", "QOI", "QOIR", "fpng", "Zing", "libpng effort 1"};
    for (size_t slot = 0; slot < labels.size(); ++slot) {
        const size_t codec = (slot + first) % labels.size();
        bool exact = false;
        switch (codec) {
        case 0: exact = measure_buffered(labels[codec], tcom_words, image, packet, pixels); break;
        case 1: exact = measure_qoi(image); break;
        case 2: exact = measure_qoir(image); break;
        case 3: exact = measure_fpng(image); break;
        case 4: exact = measure_zing(image, context.get(), packet, pixels); break;
        case 5: exact = measure_buffered(labels[codec], bench_png1, image, packet, pixels); break;
        }
        if (!exact) {
            std::fprintf(stderr, "%s failed the exact round trip\n", labels[codec]);
            return 1;
        }
    }
    return 0;
}
