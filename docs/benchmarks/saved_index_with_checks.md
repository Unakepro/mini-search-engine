# Current version: Saved Index with File Checks

The current saved-index format adds these operations:

- Store the text-analyzer version in the index header.
- Check the file size and configured limits before parsing.
- Verify CRC32 before allocating index data.
- Reject trailing bytes and incompatible analyzer versions.
- Save through a temporary file, replace the destination atomically, and synchronize the file and
  directory.

| Item | Value |
|---|---|
| Platform | macOS, arm64 |
| Build | Release, Apple Clang 17, C++20 |
| Corpus seed | `1592598566` |
| Runs | 5 warm-ups, 30 measured runs |
| Current index format | 3, analyzer version 1 |

Each load was validated against a search from the in-memory index. `Build/load` is the build median
divided by the warm-load median. The large profile also measures a load that bypasses the normal
macOS file cache.

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks medium --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks large --warmup 5 --iterations 30 --cold-load
```

| Profile | Documents | Corpus | Index | Build median | Save median | Warm load median | Build/load |
|---|---:|---:|---:|---:|---:|---:|---:|
| Small | 100 | 1 MiB | 1,189,773 B | 20.743 ms | 19.988 ms | 9.019 ms | 2.300x |
| Medium | 1,000 | 10 MiB | 11,887,045 B | 206.339 ms | 158.750 ms | 90.582 ms | 2.278x |
| Large | 10,000 | 100 MiB | 118,880,189 B | 2137.103 ms | 1633.808 ms | 920.720 ms | 2.321x |

| Large-profile load mode | Median |
|---|---:|
| Warm file cache | 920.720 ms |
| Bypass normal file cache | 926.021 ms |

These measurements are from the current format. They are not directly comparable to Stage 3 save
and load timings because the implementation and file format changed.
