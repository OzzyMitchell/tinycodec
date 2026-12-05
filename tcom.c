#include <stddef.h>
#include <stdint.h>

enum { block = 32, header = 16, magic = 0x4d4f4354 };
static const uint8_t zero[block];
static const uint64_t high = UINT64_C(0x8080808080808080);

static void copy(uint8_t *out, const uint8_t *in, size_t size)
{
    for (; size >= 8; size -= 8, out += 8, in += 8) {
        __builtin_memcpy(out, in, 8);
    }
    for (size_t i = 0; i < size; ++i)
        out[i] = in[i];
}

static uint64_t load(const uint8_t *in, unsigned size)
{
    uint64_t word = 0;
    copy((uint8_t *)&word, in, size);
    return word;
}

static void store(uint8_t *out, uint32_t value, unsigned size)
{
    for (unsigned i = 0; i < size; ++i)
        out[i] = (uint8_t)(value >> (8 * i));
}

static unsigned match(const uint8_t *a, const uint8_t *b, unsigned size)
{
    unsigned at = 0;
    for (; size - at >= 8; at += 8) {
        uint64_t diff = load(a + at, 8) ^ load(b + at, 8);
        if (diff)
            return at + (unsigned)__builtin_ctzll(diff) / 8;
    }
    while (at < size && a[at] == b[at])
        ++at;
    return at;
}

static inline __attribute__((always_inline)) unsigned run_code(unsigned run, unsigned kind)
{
    return 16 * run + kind;
}

static inline __attribute__((always_inline))
unsigned gated_match(const uint8_t *p, const uint8_t *reference, unsigned limit, uint64_t first)
{
    if (first != load(reference, 8))
        return 0;
    unsigned suffix = match(p + 8, reference + 8, limit - 8);
    return 8 + suffix;
}

static unsigned run_tag(const uint8_t *p, const uint8_t *above, size_t size, unsigned period)
{
    unsigned limit = size < 4095 ? (unsigned)size : 4095;
    uint64_t first = load(p, 8);
    unsigned up = above != NULL ? gated_match(p, above, limit, first) : 0;
    if (up < 24 && period) {
        unsigned left = gated_match(p, p - period, limit, first);
        if (left > up)
            return run_code(left, 14);
    }
    return up ? run_code(up, 15) : 0;
}

static void repeat(uint8_t *out, unsigned period, unsigned size)
{
    for (unsigned ready = period; size; ready *= 2) {
        unsigned take = size < ready ? size : ready;
        copy(out, out - ready, take);
        out += take;
        size -= take;
    }
}

static uint64_t lanes(uint64_t a, uint64_t b, int decode)
{
    if (decode)
        return ((a & ~high) + (b & ~high)) ^ ((a ^ b) & high);
    return ((a | high) - (b & ~high)) ^ ((a ^ b ^ high) & high);
}

// multiply to move bytes 0, 3 and 6 into bytes 4, 5 and 6
static uint64_t gather3(uint64_t value)
{
    return ((value & (0xff0000ff0000ffULL)) * (0x100010001ULL) >> 32) & 0xffffff;
}

static uint64_t spread3(uint64_t value)
{
    return (value & 255) | ((value & 0xff00) << 16) | ((value & 0xff0000) << 32);
}

static void transpose_rgb(uint64_t *words, int decode)
{
    uint64_t a = words[0], b = words[1], c = words[2];
    if (decode) {
        words[0] = spread3(a) | (spread3(b) << 8) | (spread3(c) << 16);
        words[1] = spread3(c >> 16) | (spread3(a >> 24) << 8) | (spread3(b >> 24) << 16);
        words[2] = spread3(b >> 40) | (spread3(c >> 40) << 8) | (spread3(a >> 48) << 16);
    } else {
        words[0] = gather3(a) | (gather3(b >> 8) << 24) | (gather3(c >> 16) << 48);
        words[1] = gather3(a >> 8) | (gather3(b >> 16) << 24) | (gather3(c) << 40);
        words[2] = gather3(a >> 16) | (gather3(b) << 16) | (gather3(c >> 8) << 40);
    }
}

static void transpose(uint64_t *words, unsigned n, int decode)
{
    if (n == 1)
        return;
    if (n == 3) {
        transpose_rgb(words, decode);
        return;
    }
    uint8_t bytes[block], *source = (uint8_t *)words;
    for (unsigned c = 0; c < n; ++c)
        for (unsigned i = 0; i < 8; ++i) {
            unsigned pixel = i * n + c, plane = c * 8 + i;
            bytes[decode ? pixel : plane] = source[decode ? plane : pixel];
        }
    copy((uint8_t *)words, bytes, n * 8);
}

static void color(uint64_t *words, unsigned n, int decode)
{
    if (n >= 3) {
        words[0] = lanes(words[0], words[1], decode);
        words[2] = lanes(words[2], words[1], decode);
    }
}

static unsigned width(uint64_t word)
{
    uint64_t magnitude = word ^ (((word & high) >> 7) * 255);
    magnitude |= magnitude >> 32;
    magnitude |= magnitude >> 16;
    unsigned folded = (uint8_t)(magnitude | (magnitude >> 8));
    return folded ? 33u - (unsigned)__builtin_clz(folded) : word != 0;
}

// one row per bit width. keep every other group of 4, 2 or 1 bytes in place
static const uint64_t masks[7][3] = {
    {0xf, 0x300000003, 0x1000100010001},
    {0xff, 0xf0000000f, 0x3000300030003},
    {0xfff, 0x3f0000003f, 0x7000700070007},
    {0xffff, 0xff000000ff, 0xf000f000f000f},
    {0xfffff, 0x3ff000003ff, 0x1f001f001f001f},
    {0xffffff, 0xfff00000fff, 0x3f003f003f003f},
    {0xfffffff, 0x3fff00003fff, 0x7f007f007f007f}
};

static uint64_t fields(uint64_t word, unsigned bits, int decode)
{
    if (!bits || bits == 8)
        return word;
    unsigned gap = 8 - bits;
    uint64_t half = masks[bits - 1][0], pairs = masks[bits - 1][1], even = masks[bits - 1][2];
    if (!decode) {
        word &= even | (even << 8);
        word = (word & even) | ((word & ~even) >> gap);
        word = (word & pairs) | ((word & ~pairs) >> (2 * gap));
        return (word & half) | ((word & ~half) >> (4 * gap));
    }
    word &= ((1ULL) << (8 * bits)) - 1;
    word = (word & half) | ((word & ~half) << (4 * gap));
    word = (word & pairs) | ((word & ~pairs) << (2 * gap));
    word = (word & even) | ((word & ~even) << gap);
    return word | (((word >> (bits - 1)) & (high >> 7)) * (256u - (1u << bits)));
}

static inline __attribute__((always_inline))
void plane_fields(uint8_t *wire, uint64_t *residual, unsigned tag, unsigned n, int decode, int wide)
{
    for (unsigned i = 0; i < n; ++i) {
        unsigned bits = tag & 15;
        if (decode) {
            residual[i] = bits ? fields(wide ? load(wire, 8) : load(wire, bits), bits, 1) : 0;
        } else if (bits) {
            uint64_t word = fields(residual[i], bits, 0);
            copy(wire, (const uint8_t *)&word, wide ? 8 : bits);
        }
        wire += bits;
        tag >>= 4;
    }
}

static inline __attribute__((always_inline)) unsigned
packet(uint8_t *wire, size_t size, uint8_t *pixels, const uint8_t *above, unsigned tag, int decode, unsigned n)
{
    uint64_t residual[4];
    if (decode && (tag & ((tag & 0x7777) + 0x7777) & 0x8888))
        return 0;
    if (tag >> (4 * n))
        return 0;
    if (!decode) {
        for (unsigned i = 0; i < n; ++i)
            residual[i] = lanes(load(pixels + i * 8, 8), load(above + i * 8, 8), 0);
        transpose(residual, n, 0);
        color(residual, n, 0);
        for (unsigned i = 0; i < n; ++i)
            tag |= width(residual[i]) << (4 * i);
    }
    unsigned pairs = (tag & 0xf0f) + ((tag >> 4) & 0xf0f);
    unsigned bytes = 2 + ((pairs + (pairs >> 8)) & 255);
    if (bytes > size)
        return 0;
    if (!decode)
        store(wire, tag, 2);
    int wide = size - bytes >= 7;
    wire += 2;
    plane_fields(wire, residual, tag, n, decode, wide);
    if (decode) {
        color(residual, n, 1);
        transpose(residual, n, 1);
        for (unsigned i = 0; i < n; ++i) {
            uint64_t word = lanes(residual[i], load(above + i * 8, 8), 1);
            copy(pixels + i * 8, (const uint8_t *)&word, 8);
        }
    }
    return bytes;
}

typedef struct {
    unsigned bytes, span;
} WordRecord;

static inline __attribute__((always_inline)) unsigned round_run(unsigned run, unsigned channels)
{
    return run - run % channels;
}

static inline __attribute__((always_inline))
WordRecord record(uint8_t *wire, size_t available, uint8_t *pixels, const uint8_t *above, size_t remaining,
                  unsigned channels, unsigned step, int decode, unsigned period)
{
    unsigned tag = decode ? (unsigned)load(wire, 2) : run_tag(pixels, above, remaining, period);
    // 14 repeats the pixel to the left. 15 copies from the row above
    unsigned kind = tag % 16, bytes = 2, run = step;
    if (kind < 14) {
        const uint8_t *reference = above == NULL ? zero : above;
        if (decode && channels == 3)
            bytes = packet(wire, available, pixels, reference, tag, 1, 3);
        else if (decode && channels == 4)
            bytes = packet(wire, available, pixels, reference, tag, 1, 4);
        else if (channels == 4)
            bytes = packet(wire, available, pixels, reference, tag, 0, 4);
        else
            bytes = packet(wire, available, pixels, reference, tag, decode, channels);
    } else {
        run = tag / 16;
        if (!decode) {
            run = round_run(run, channels);
            tag = run_code(run, kind);
            store(wire, tag, 2);
        } else if (run == 0 || run > remaining || (kind == 14 ? period == 0 : above == NULL)) {
            return (WordRecord){0, 0};
        } else if (kind == 14) {
            repeat(pixels, period, run);
        } else {
            copy(pixels, above, run);
        }
    }
    return (WordRecord){bytes, run};
}

// keep input, output and dims separate
// when decoding, pass a null output to get the raster size
size_t tcom_words(const uint8_t *input, size_t size, uint8_t *output, size_t capacity, unsigned *dims, int decode)
{
    if (!input || !dims)
        return 0;
    if (decode) {
        if (size < header || load(input, 4) != magic)
            return 0;
        for (unsigned i = 0; i < 3; ++i)
            dims[i] = (unsigned)load(input + 4 + 4 * i, 4);
    }
    unsigned channels = dims[2];
    size_t row_bytes, raster_bytes;
    if (!dims[0] || !dims[1] || channels - 1 > 3 || __builtin_mul_overflow((size_t)dims[0], channels, &row_bytes) ||
        __builtin_mul_overflow(row_bytes, dims[1], &raster_bytes))
        return 0;
    const size_t row = row_bytes, raster = raster_bytes;
    if (!output)
        return decode ? raster : 0;
    if (decode ? capacity < raster : size != raster || capacity < header)
        return 0;
    if (!decode) {
        store(output, magic, 4);
        for (unsigned i = 0; i < 3; ++i)
            store(output + 4 + 4 * i, dims[i], 4);
    }
    unsigned step = 8 * channels;
    size_t pos = header;
    for (unsigned y = 0; y < dims[1]; ++y) {
        for (size_t x = 0; x < row;) {
            uint8_t *pixels = (decode ? output : (uint8_t *)input) + y * row + x;
            const uint8_t *above = y ? pixels - row : NULL;
            uint8_t *wire = (decode ? (uint8_t *)input : output) + pos;
            size_t available = (decode ? size : capacity) - pos;
            if (row - x < step) {
                if (available < row - x)
                    return 0;
                copy(decode ? pixels : wire, decode ? wire : pixels, row - x);
                pos += row - x;
                break;
            }
            if (available < 2)
                return 0;
            unsigned period = x >= channels ? channels : 0;
            WordRecord next = record(wire, available, pixels, above, row - x, channels, step, decode, period);
            if (!next.bytes)
                return 0;
            pos += next.bytes;
            x += next.span;
        }
    }
    return decode ? (pos == size ? raster : 0) : pos;
}
