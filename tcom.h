#ifndef TCOM_H
#define TCOM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// dims holds width, height and channels
// keep input, output and dims separate
// use 0 for encode. when decoding, pass a null output to get the raster size
// returns the number of bytes written, the raster size for a query, or 0 on failure
size_t tcom_words(const uint8_t *input, size_t size, uint8_t *output, size_t capacity,
                  unsigned dims[3], int decode);

#ifdef __cplusplus
}
#endif

#endif
