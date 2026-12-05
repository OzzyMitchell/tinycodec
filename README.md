# TinyCodec

A very fast, tiny lossless image codec.

Formally verified using CBMC, Why3, and Frama-C WP for exact losslessness and buffer safety.

## CLI

Use `pack` to encode and `unpack` to decode. `unpack` decodes into a PNG by default.

```text
tcom pack image.png
tcom unpack image.tcom
```

The CLI supports PNG, BMP, PNM/PAM, and QOI. Give `unpack` an output filename to choose the format by extension.

The Windows CMake build uses `clang-cl`, libpng, and zlib. [Build instructions](benchmarks/benchmarks.md#build)

## Benchmarks

Drop the extracted 640 image folder onto `benchmark.cmd`, or open it and paste the path. fpng requires SSE4.1 and PCLMUL. [Download the ZIP (487 MB)](https://github.com/OzzyMitchell/tinycodec/releases/download/Benchmark-640-images/tinycodec-benchmark-640.zip) · [Benchmark instructions](benchmarks/benchmarks.md#run-the-640-image-benchmark)

Both comparisons used a Ryzen 9 9950X3D with one thread and one repetition per image.

### 640 image set

There are 20 images in each of the 32 categories, covering photographs, textures, scanned maps, manuscripts, transparent icons, UI controls, and pixel art. This set totals 1.108 gigapixels.

| Codec | Total size (MB) | Encode (s) | Encode (MP/s) | Decode (s) | Decode (MP/s) |
| --- | ---: | ---: | ---: | ---: | ---: |
| TCOM | 1405.03 | 2.56 | 433.12 | 1.78 | 622.53 |
| Reference QOI (`qoi.h`) | 1685.70 | 5.87 | 188.88 | 4.93 | 224.69 |
| QOIR | 1565.47 | 5.44 | 203.84 | 5.30 | 209.23 |
| fpng single pass | 1850.09 | 3.16 | 350.81 | 5.91 | 187.55 |
| Zing | 1228.41 | 6.26 | 177.05 | 2.04 | 544.16 |
| libpng level 1 | 1543.76 | 44.72 | 24.78 | 13.22 | 83.81 |

### 17,660 images

The full corpus totals 21.63 gigapixels across 32 categories, including photos, textures, aerial imagery, UI, scans, and graphics.

| Codec | Total size (GB) | Encode (s) | Encode (MP/s) | Decode (s) | Decode (MP/s) |
| --- | ---: | ---: | ---: | ---: | ---: |
| TCOM | 14.431 | 26.74 | 808.78 | 19.66 | 1100.07 |
| Reference QOI (`qoi.h`) | 17.605 | 80.66 | 268.14 | 64.37 | 335.97 |
| QOIR | 16.056 | 71.30 | 303.31 | 70.08 | 308.60 |
| fpng single pass | 19.643 | 55.29 | 391.15 | 75.24 | 287.46 |
| Zing | 12.242 | 53.63 | 403.28 | 24.20 | 893.76 |
| libpng level 1 | 15.628 | 544.52 | 39.72 | 144.87 | 149.29 |

Copyright 2026 Ozzy M. Licensed under [Apache 2.0](LICENSE).
