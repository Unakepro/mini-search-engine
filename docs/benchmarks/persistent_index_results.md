# Persistent Index Benchmark Results

This report records historical measurements of the checksum-protected persistent-index format
introduced in commit `fb17d9a`. It compares loading a saved version 2 index with rebuilding the same
index from an in-memory document corpus. A later section records a historical single-pass
checksum-loading optimization; the current loader deliberately uses separate checksum-validation and
semantic-parsing passes so corrupt input is rejected before large index allocations.

These numbers predate Unicode analyzer version 1 and index format version 3. The current benchmark
executable writes v3 indexes and labels them `analyzer v1`; rerun it before using these historical
v2 measurements for capacity or latency decisions.

## Environment

| Item | Value |
|---|---|
| Date | 2026-07-23 |
| Machine | MacBook Air |
| CPU | Apple M2, 8 cores |
| Memory | 8 GB |
| Operating system | macOS 15.5, arm64 |
| Compiler | Apple Clang 17.0.0 (`clang-1700.0.13.5`) |
| CMake | 3.30.5 |
| Language mode | C++20 |
| Build flags | `-O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` |

## Methodology

- Build preset: `benchmarks` (`Release`, tests disabled).
- Corpus seed: `1592598566`.
- Small and medium profiles use the existing deterministic benchmark corpus.
- Each indexing, save, and load measurement uses 5 unmeasured warm-ups followed by 30 measured
  iterations.
- The recorded save timing includes the historical validation, serialization, writing, and close
  path; that implementation did not force durable storage with `fsync`. The current benchmark also
  includes temporary-file synchronization, descriptor-relative rename, and parent-directory
  synchronization, so newly collected save times are not directly comparable to this table.
- Load timing includes reading, validation, allocation, and reconstruction of searchable state. It
  does not include a query.
- After every load, the benchmark runs the common-term validation query and checks document IDs,
  scores, and snippets against results from the original in-memory index.
- Rebuild/load ratio is `median indexing time / median load time`. A larger value means loading is
  faster.
- Repeated reads benefit from the operating system's filesystem cache, so load results represent
  warm steady-state latency rather than cold-start disk latency.
- Profiles were run sequentially and the benchmark executable was built with at most two parallel
  jobs.

Commands:

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks medium --warmup 5 --iterations 30
```

## Summary

| Profile | Documents | Corpus size | Index size | Index overhead | Build median | Save median | Load median | Rebuild/load |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Small | 100 | 1,048,576 B | 1,189,769 B | 13.5% | 14.135 ms | 5.293 ms | 3.717 ms | 3.803x |
| Medium | 1,000 | 10,485,760 B | 11,887,041 B | 13.4% | 143.271 ms | 48.132 ms | 38.531 ms | 3.718x |

## Version 2 Load Results

### Small Profile

- Corpus checksum: `14541368005858451630`
- Validation results: 10
- Result checksum: `8678831921566605427`

| Minimum | Median | p95 | Maximum |
|---:|---:|---:|---:|
| 3.674 ms | 3.717 ms | 3.934 ms | 3.958 ms |

### Medium Profile

- Corpus checksum: `1050486705856590834`
- Validation results: 10
- Result checksum: `8240600474058497992`

| Minimum | Median | p95 | Maximum |
|---:|---:|---:|---:|
| 37.933 ms | 38.531 ms | 39.180 ms | 39.221 ms |

## Interpretation

- Loading the version 2 persistent index is approximately 3.7–3.8 times faster than rebuilding it
  for both measured profiles.
- Index size scales linearly with the corpus in these profiles and is approximately 13.4–13.5%
  larger than the source body text. The file also contains document metadata, document lengths,
  vocabulary terms, and postings.
- The loaded index produces the same validation rankings, scores, and snippets as the index built
  directly from the corpus.
- The recorded save latency is substantially lower than build latency, but it is not a durability
  measurement because the historical implementation did not force the operating system to flush
  data to physical storage. The current save measurement does include the durability operations
  described above.

## Checksum-Protected Format History

Index format version 2 added a four-byte CRC32 checksum. Version 3 retains that checksum unchanged
and adds a checksummed analyzer-version field. The current loader first checks the logical file-size
limit, streams over the serialized payload to validate the stored CRC32, and only then rewinds and
parses documents, terms, and postings under the configured resource limits. File size, both passes,
and all seeks use one retained file descriptor, so an atomic pathname replacement cannot mix two
index inodes. This two-pass order prevents a checksum-invalid file from driving large semantic
allocations. The measurements above are retained as historical results and were not rerun after
either the restored loading order or the v3 migration.

## Historical Single-Pass Checksum Loading Experiment

At the time of this experiment, the loader was changed from a checksum pass followed by a parsing
pass to calculating CRC32 inside the bounded parser. That removed one file pass, but it also deferred
checksum rejection until after semantic fields had begun allocating memory. The current
resource-limited loader therefore uses two passes again: integrity validation first, semantic
allocation second.

The medium profile was measured again with the same seed, Release build, 5 warm-ups, and 30
iterations:

| Metric | Before | Single pass | Change |
|---|---:|---:|---:|
| Warm load v2 | 38.531 ms | 33.906 ms | 1.136x faster |
| Rebuild/load v2 | 3.718x | 4.229x | 13.7% higher |

In this historical single-pass run, version 2 load ranged from `33.656 ms` to `34.847 ms`, with a
`34.660 ms` p95. Rankings, scores, and snippets remained unchanged.
