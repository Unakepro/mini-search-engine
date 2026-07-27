# Stage 3: Saved Index with CRC32

Saved-index storage was introduced in format v1. The measurements in this report use format v2,
which added a CRC32 checksum to the saved file.

| Item | Value |
|---|---|
| Platform | macOS, arm64 |
| Build | Release, Apple Clang 17, C++20 |
| Corpus seed | `1592598566` |
| Runs | 5 warm-ups, 30 measured runs |
| Load mode | Warm file cache |

Each run builds the index from the corpus, saves it, and loads it again. A validation query checks
document IDs, scores, and snippets after loading. `Build/load` is the build median divided by the
load median.

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks medium --warmup 5 --iterations 30
```

| Profile | Documents | Corpus | Index | Build median | Save median | Load median | Build/load |
|---|---:|---:|---:|---:|---:|---:|---:|
| Small | 100 | 1 MiB | 1,189,769 B | 14.135 ms | 5.293 ms | 3.717 ms | 3.803x |
| Medium | 1,000 | 10 MiB | 11,887,041 B | 143.271 ms | 48.132 ms | 38.531 ms | 3.718x |

The historical v2 file includes a CRC32 checksum. Its save path does not include the current
durable-save work. See [Current version](saved_index_with_checks.md) for current-format measurements.
