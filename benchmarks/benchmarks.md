# TinyCodec benchmarks

## Build

From the TinyCodec folder, use an x64 Visual Studio Developer shell with Clang, CMake, Ninja, libpng, and zlib. CMake caches the pinned QOI and stb sources on the first build. The buffer API is in [tcom.h](../tcom.h).

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_BUILD_TYPE=Release
cmake --build build --target tcom
```

If CMake needs help finding libpng and zlib, set `CMAKE_PREFIX_PATH` to their install prefix. For the standalone library bundle, use `PNG_LIBRARY` and `ZLIB_LIBRARY` for the library files and `PNG_PNG_INCLUDE_DIR` and `ZLIB_INCLUDE_DIR` for the headers.

## Run the 640-image benchmark

Extract `tinycodec-benchmark-640-v1.zip` and use Python 3.11 or newer with Pillow. The benchmark needs a stock Zing checkout with its submodules. The parent folder is used by default. Set `TCOM_ZING_ROOT` at configure time to use another checkout. The benchmark build also fetches pinned QOIR and fpng sources. fpng needs SSE4.1 and PCLMUL.

```powershell
cmake -S . -B build -DTCOM_BUILD_BENCHMARK=ON
cmake --build build --target tcom-benchmark
.\benchmark.cmd "C:\path\to\tinycodec-benchmark-640-v1"
```

The runner checks the corpus manifest, rotates codec order, and times one encode and decode per codec per image in memory. It verifies each decoded raster byte for byte. Zing sizes include eight bytes for the image dimensions. The default logical CPU is 2. Pass `--cpu` to choose another one. The runner saves Markdown tables, category totals, and per-image timings in `build/benchmark-640/`.

## Results

All 3,840 round trips passed on the 640-image corpus. The run used Clang 22.1.4, libpng 1.6.58, zlib 1.3.2, and Pillow 12.3.0. The 17,660-image table uses the recorded full-corpus measurements. TCOM is the verified scalar C build, and Zing is stock Zing.

[640 image set](../README.md#640-image-set) · [17,660 images](../README.md#17660-images)
