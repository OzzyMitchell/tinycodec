import argparse
from collections import Counter
from hashlib import file_digest, sha256
import json
from pathlib import Path
import platform
import subprocess

from PIL import Image, __version__ as pillow_version


HERE = Path(__file__).resolve().parent
MANIFEST_SHA256 = "72329137d289eb74de1be8471a1f5a691352868d42d092c2519d73ccadd7da27"
CODECS = ("TCOM", "QOI", "QOIR", "fpng", "Zing", "libpng effort 1")


def digest(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest()


def read_manifest(corpus):
    source = (corpus / "manifest.jsonl").read_bytes()
    if sha256(source).hexdigest() != MANIFEST_SHA256:
        raise ValueError("The 640-image manifest does not match the benchmark archive")
    images = [json.loads(line) for line in source.splitlines()]
    categories = Counter(image["category"] for image in images)
    if len(images) != 640 or len(categories) != 32 or set(categories.values()) != {20}:
        raise ValueError("Expected 20 images in each of 32 categories")
    return images


def measure(worker, corpus, image, index, cpu):
    path = corpus / image["path"]
    if digest(path) != image["sha256"]:
        raise ValueError(f"File hash mismatch for {image['path']}")
    with Image.open(path) as source:
        mode = "RGBA" if "A" in source.getbands() or "transparency" in source.info else "RGB"
        raster = source.convert(mode)
        raw = raster.tobytes()
    channels = len(mode)
    if (raster.width, raster.height, channels) != (image["width"], image["height"], image["channels"]) or (
        sha256(raw).hexdigest() != image["raw_sha256"]
    ):
        raise ValueError(f"Decoded raster does not match the manifest for {image['path']}")

    args = [str(worker), str(raster.width), str(raster.height), str(channels), str(index % len(CODECS)), str(cpu)]
    result = subprocess.run(args, input=raw, capture_output=True)
    if result.returncode:
        raise RuntimeError(f"{image['path']} — {result.stderr.decode(errors='replace').strip()}")
    timings = {}
    for line in result.stdout.decode().splitlines():
        name, size, encode, decode = line.split("\t")
        values = [int(size), int(encode), int(decode)]
        if name not in CODECS or name in timings or min(values) <= 0:
            raise ValueError(f"Invalid timing row for {image['path']}")
        timings[name] = dict(zip(("bytes", "encode_ns", "decode_ns"), values))
    if set(timings) != set(CODECS):
        raise ValueError(f"Missing codec measurements for {image['path']}")
    return {
        "path": image["path"], "category": image["category"], "channels": channels,
        "pixels": raster.width * raster.height, "codecs": timings,
    }


def summarize(images):
    pixels = sum(image["pixels"] for image in images)
    codecs = {}
    for name in CODECS:
        values = [image["codecs"][name] for image in images]
        size = sum(value["bytes"] for value in values)
        encode = sum(value["encode_ns"] for value in values)
        decode = sum(value["decode_ns"] for value in values)
        codecs[name] = {
            "bytes": size, "encode_ns": encode, "decode_ns": decode,
            "encode_mpps": pixels * 1000 / encode, "decode_mpps": pixels * 1000 / decode,
        }
    return {"images": len(images), "pixels": pixels, "codecs": codecs}


def markdown(results):
    lines = [
        "# TCOM on the 640-image benchmark", "",
        "Single-threaded in-memory timing on the 640-image TinyCodec corpus. Each codec decoded every raster byte exactly.",
        "TCOM is the verified scalar C build. Zing is stock Zing. fpng uses single-pass encoding.", "",
    ]
    for name, group in results.items():
        lines += [f"## {name} · {group['images']:,} images", "",
                  "| Codec | Compressed MB | Encode MP/s | Decode MP/s |", "| --- | ---: | ---: | ---: |"]
        for codec, row in group["codecs"].items():
            lines.append(f"| {codec} | {row['bytes'] / 1e6:,.3f} | {row['encode_mpps']:,.1f} | {row['decode_mpps']:,.1f} |")
        lines.append("")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description="Benchmark six codecs on the 640-image TinyCodec corpus.")
    parser.add_argument("corpus", type=Path, nargs="?", help="Extracted 640-image corpus folder")
    parser.add_argument("--worker", type=Path, default=HERE.parent / "build/tcom-benchmark.exe")
    parser.add_argument("--output", type=Path, default=HERE.parent / "build/benchmark-640")
    parser.add_argument("--cpu", type=int, default=2, help="Logical CPU index (default 2)")
    args = parser.parse_args()
    if not args.worker.is_file():
        parser.error("Build tcom-benchmark using the instructions in README.md.")
    corpus = args.corpus or Path(input("Extracted 640-image corpus folder: ").strip().strip('"'))
    if not corpus.is_dir():
        parser.error(f"Corpus folder does not exist: {corpus}")
    worker = args.worker.resolve()
    images = []
    for index, image in enumerate(read_manifest(corpus)):
        images.append(measure(worker, corpus, image, index, args.cpu))
        if (index + 1) % 40 == 0:
            print(f"Checked {index + 1}/640 images", flush=True)

    results = {
        "Combined": summarize(images),
        "RGB": summarize([image for image in images if image["channels"] == 3]),
        "RGBA": summarize([image for image in images if image["channels"] == 4]),
    }
    categories = {
        name: summarize([image for image in images if image["category"] == name])
        for name in sorted({image["category"] for image in images})
    }
    args.output.mkdir(parents=True, exist_ok=True)
    metadata = {
        "manifest_sha256": MANIFEST_SHA256, "worker_sha256": digest(worker),
        "host": platform.platform(), "logical_cpu": args.cpu, "pillow_version": pillow_version,
        "exact_roundtrips": len(images) * len(CODECS),
    }
    report = markdown(results)
    (args.output / "results-640.md").write_text(report, encoding="utf-8")
    (args.output / "results-640.json").write_text(
        json.dumps({"run": metadata, "results": results, "categories": categories}, indent=2) + "\n", encoding="utf-8"
    )
    (args.output / "measurements-640.jsonl").write_text(
        "".join(json.dumps(image) + "\n" for image in images), encoding="utf-8"
    )
    print(report)
    print(f"Reports saved in {args.output.resolve()}")


if __name__ == "__main__":
    main()
