#define QOIR_IMPLEMENTATION
#include <qoir/qoir.h>

#include <png.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    const uint8_t *in;
    uint8_t *out;
    size_t size, at;
} PngBuffer;

static void read_bytes(png_structp codec, png_bytep bytes, size_t count)
{
    PngBuffer *buffer = png_get_io_ptr(codec);
    if (count > buffer->size - buffer->at)
        png_error(codec, "input truncated");
    memcpy(bytes, buffer->in + buffer->at, count);
    buffer->at += count;
}

static void write_bytes(png_structp codec, png_bytep bytes, size_t count)
{
    PngBuffer *buffer = png_get_io_ptr(codec);
    if (count > buffer->size - buffer->at)
        png_error(codec, "output full");
    memcpy(buffer->out + buffer->at, bytes, count);
    buffer->at += count;
}

static size_t encode(const uint8_t *input, size_t size, uint8_t *output, size_t capacity, unsigned *dims)
{
    unsigned width = dims[0], height = dims[1], channels = dims[2];
    size_t row = (size_t)width * channels;
    if (!width || !height || (channels != 3 && channels != 4) || row > size / height || row * height != size)
        return 0;
    png_structp codec = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!codec)
        return 0;
    png_infop info = png_create_info_struct(codec);
    if (!info || setjmp(png_jmpbuf(codec))) {
        png_destroy_write_struct(&codec, &info);
        return 0;
    }
    PngBuffer buffer = { .out = output, .size = capacity };
    png_set_write_fn(codec, &buffer, write_bytes, NULL);
    png_set_IHDR(codec, info, width, height, 8, channels == 4 ? PNG_COLOR_TYPE_RGBA : PNG_COLOR_TYPE_RGB,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_set_compression_level(codec, 1);
    png_set_filter(codec, PNG_FILTER_TYPE_BASE, PNG_ALL_FILTERS);
    png_write_info(codec, info);
    for (unsigned y = 0; y < height; ++y)
        png_write_row(codec, input + y * row);
    png_write_end(codec, info);
    png_destroy_write_struct(&codec, &info);
    return buffer.at;
}

static size_t decode(const uint8_t *input, size_t size, uint8_t *output, size_t capacity, unsigned *dims)
{
    png_structp codec = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!codec)
        return 0;
    png_infop info = png_create_info_struct(codec);
    if (!info || setjmp(png_jmpbuf(codec))) {
        png_destroy_read_struct(&codec, &info, NULL);
        return 0;
    }
    PngBuffer buffer = { .in = input, .size = size };
    png_set_read_fn(codec, &buffer, read_bytes);
    png_read_info(codec, info);
    unsigned width = png_get_image_width(codec, info), height = png_get_image_height(codec, info);
    unsigned channels = png_get_channels(codec, info);
    int color = png_get_color_type(codec, info);
    size_t row = png_get_rowbytes(codec, info);
    if (!width || !height || (color != PNG_COLOR_TYPE_RGB && color != PNG_COLOR_TYPE_RGBA) ||
        png_get_bit_depth(codec, info) != 8 || png_get_interlace_type(codec, info) != PNG_INTERLACE_NONE ||
        row != (size_t)width * channels || row > capacity / height)
        png_error(codec, "unexpected layout");
    for (unsigned y = 0; y < height; ++y)
        png_read_row(codec, output + y * row, NULL);
    png_read_end(codec, info);
    png_destroy_read_struct(&codec, &info, NULL);
    dims[0] = width;
    dims[1] = height;
    dims[2] = channels;
    return row * height;
}

size_t bench_png1(const uint8_t *input, size_t size, uint8_t *output, size_t capacity, unsigned *dims, int reading)
{
    return reading ? decode(input, size, output, capacity, dims) : encode(input, size, output, capacity, dims);
}
