# Persistent Index Benchmark Results

This report measures the versioned persistent-index implementation introduced in commit
`49bf039`. It compares loading a saved index with rebuilding the same index from an in-memory
document corpus.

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
- Save timing includes validation, serialization, writing, and closing the index file. It does not
  force durable storage with `fsync`.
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
| Small | 100 | 1,048,576 B | 1,189,765 B | 13.5% | 24.814 ms | 3.451 ms | 1.377 ms | 18.024x |
| Medium | 1,000 | 10,485,760 B | 11,887,037 B | 13.4% | 244.308 ms | 30.702 ms | 14.113 ms | 17.311x |

## Raw Results

### Small Profile

- Corpus checksum: `14541368005858451630`
- Validation results: 10
- Result checksum: `8678831921566605427`

| Operation | Minimum | Median | p95 | Maximum |
|---|---:|---:|---:|---:|
| Build | 24.452 ms | 24.814 ms | 39.488 ms | 40.520 ms |
| Save | 3.106 ms | 3.451 ms | 3.843 ms | 3.920 ms |
| Load | 1.364 ms | 1.377 ms | 1.446 ms | 1.522 ms |

### Medium Profile

- Corpus checksum: `1050486705856590834`
- Validation results: 10
- Result checksum: `8240600474058497992`

| Operation | Minimum | Median | p95 | Maximum |
|---|---:|---:|---:|---:|
| Build | 243.342 ms | 244.308 ms | 245.577 ms | 245.917 ms |
| Save | 18.431 ms | 30.702 ms | 33.275 ms | 34.838 ms |
| Load | 13.576 ms | 14.113 ms | 14.575 ms | 14.617 ms |

## Interpretation

- Loading the persistent index is approximately 17–18 times faster than rebuilding it for both
  measured profiles.
- Index size scales linearly with the corpus in these profiles and is approximately 13.4–13.5%
  larger than the source body text. The file also contains document metadata, document lengths,
  vocabulary terms, and postings.
- The loaded index produces the same validation rankings, scores, and snippets as the index built
  directly from the corpus.
- Save latency is substantially lower than build latency, but it is not a durability measurement
  because the benchmark does not force the operating system to flush data to physical storage.
