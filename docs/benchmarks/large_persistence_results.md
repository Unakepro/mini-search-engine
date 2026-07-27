# Large Persistent Index Benchmark

This report records the large persistence benchmark after adding bounded index reads, durable
atomic saves, and an optional cold-load measurement.

The measurements are historical format-v2 results. They predate Unicode analyzer version 1 and
index format version 3; the current benchmark writes v3 indexes and reports the analyzer version in
its load labels. Rerun the benchmark before using these values for current capacity planning.

## Environment

| Item | Value |
|---|---|
| Date | 2026-07-23 |
| Machine | MacBook Air |
| CPU | Apple M2, 8 cores |
| Memory | 8 GB |
| Operating system | macOS 15.5, arm64 |
| Build | `benchmarks` preset, Release |
| Corpus seed | `1592598566` |

## Method

- The large profile contains 10,000 documents and exactly 100 MiB of body text.
- Every operation used 5 warm-ups followed by 30 measured runs.
- The saved version 2 index includes its CRC32 checksum.
- Save time includes validation, serialization, checksum generation, `F_FULLFSYNC` of the temporary
  file, atomic replacement, and synchronization of the parent directory. The current implementation
  performs those operations through one exclusively created temporary-file descriptor and one
  retained parent-directory descriptor, pins validated source and destination inodes through
  `renameat`, and reports post-commit durability failures separately; these historical timings
  predate that descriptor-rooted rewrite and were not remeasured.
- Warm loads use the operating system's filesystem cache.
- Cold loads use macOS `F_GLOBAL_NOCACHE` for the index file. This bypasses normal file caching
  without clearing the complete system cache.
- Every loaded index is checked against the original index for document IDs, scores, and snippets.
- The benchmark ran sequentially. The executable was built with at most two parallel jobs.

Commands:

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks large --warmup 5 --iterations 30 --cold-load
```

## Corpus and Index

| Documents | Corpus size | Index size | Index overhead | Corpus checksum |
|---:|---:|---:|---:|---:|
| 10,000 | 104,857,600 B | 118,880,185 B | 13.373% | `11663378089639337142` |

The validation query returned 10 results with checksum `17483127189650298159`.

## Persistence Results

| Operation | Minimum | Median | p95 | Maximum |
|---|---:|---:|---:|---:|
| Build | 1432.608 ms | 1455.921 ms | 1610.580 ms | 1648.359 ms |
| Durable save v2 | 484.840 ms | 523.977 ms | 574.912 ms | 594.804 ms |
| Warm load v2, CRC32 | 386.911 ms | 393.022 ms | 435.329 ms | 436.141 ms |
| Cold load v2, CRC32 | 394.687 ms | 611.259 ms | 1598.829 ms | 1646.543 ms |

| Comparison | Result |
|---|---:|
| Rebuild / warm v2 load | 3.704x |
| Rebuild / cold v2 load | 2.382x |
| Cold / warm v2 load | 1.555x |

Cold-load latency varies much more than warm-load latency, but its median is still below half of the
median rebuild time. Durable save is also faster than rebuilding the index.

## Query Results

| Scenario | Top-k | Results | Minimum | Median | p95 | Maximum | Checksum |
|---|---:|---:|---:|---:|---:|---:|---:|
| Rare | 1 | 1 | 0.022 ms | 0.022 ms | 0.022 ms | 0.022 ms | `8847534122714032986` |
| Rare | 10 | 10 | 0.170 ms | 0.170 ms | 0.198 ms | 0.247 ms | `2348011045855666357` |
| Rare | 100 | 100 | 1.647 ms | 1.676 ms | 1.791 ms | 1.803 ms | `16922595075054635716` |
| Medium | 1 | 1 | 0.065 ms | 0.066 ms | 0.077 ms | 0.080 ms | `18263368897089945604` |
| Medium | 10 | 10 | 0.215 ms | 0.220 ms | 0.240 ms | 0.247 ms | `11369584874884092181` |
| Medium | 100 | 100 | 1.702 ms | 1.723 ms | 1.817 ms | 1.918 ms | `11410017589493904675` |
| Common | 1 | 1 | 0.480 ms | 0.486 ms | 0.530 ms | 0.616 ms | `6407546037387930228` |
| Common | 10 | 10 | 0.634 ms | 0.652 ms | 0.715 ms | 0.733 ms | `17483127189650298159` |
| Common | 100 | 100 | 2.113 ms | 2.159 ms | 2.218 ms | 2.248 ms | `3999330609229814252` |
| Multi-term | 1 | 1 | 0.580 ms | 0.589 ms | 0.638 ms | 0.668 ms | `17499082445686139394` |
| Multi-term | 10 | 10 | 0.747 ms | 0.790 ms | 0.936 ms | 1.136 ms | `3738672959450807659` |
| Multi-term | 100 | 100 | 2.337 ms | 2.376 ms | 2.537 ms | 2.556 ms | `8342141638537443295` |
| No match | 1 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match | 10 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match | 100 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
