# Stage 2: `partial_sort` and Deferred Snippets

This run changed the search path in two places:

- `std::partial_sort` selects only the requested top-k results.
- Snippets are built after selection, only for returned results.

| Item | Value |
|---|---|
| Source revision | `52cdbac` |
| Platform | macOS, arm64 |
| Build | Release, Apple Clang 17, C++20 |
| Corpus seed | `1592598566` |
| Runs | 5 warm-ups, 30 measured runs |

The corpus and query scenarios match [Stage 1](search_baseline.md). Times are median query
latency. Result checksums matched the baseline.

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks medium --warmup 5 --iterations 30
```

## Small Profile

100 documents, 1 MiB of text.

| Query | Top-k | Before | After |
|---|---:|---:|---:|
| Rare (1%) | 1 | 0.018 ms | 0.017 ms |
| Rare (1%) | 10 | 0.018 ms | 0.017 ms |
| Rare (1%) | 100 | 0.018 ms | 0.017 ms |
| Moderate (10%) | 1 | 0.177 ms | 0.017 ms |
| Moderate (10%) | 10 | 0.179 ms | 0.165 ms |
| Moderate (10%) | 100 | 0.178 ms | 0.165 ms |
| Common (100%) | 1 | 1.817 ms | 0.022 ms |
| Common (100%) | 10 | 1.861 ms | 0.169 ms |
| Common (100%) | 100 | 1.797 ms | 1.681 ms |
| Multi-term | 1 | 2.511 ms | 0.024 ms |
| Multi-term | 10 | 2.529 ms | 0.178 ms |
| Multi-term | 100 | 2.498 ms | 2.274 ms |
| No match | 1 | 0.000 ms | 0.000 ms |
| No match | 10 | 0.000 ms | 0.000 ms |
| No match | 100 | 0.000 ms | 0.000 ms |

## Medium Profile

1,000 documents, 10 MiB of text.

| Query | Top-k | Before | After |
|---|---:|---:|---:|
| Rare (1%) | 1 | 0.179 ms | 0.017 ms |
| Rare (1%) | 10 | 0.176 ms | 0.165 ms |
| Rare (1%) | 100 | 0.177 ms | 0.165 ms |
| Moderate (10%) | 1 | 1.848 ms | 0.022 ms |
| Moderate (10%) | 10 | 1.952 ms | 0.170 ms |
| Moderate (10%) | 100 | 1.888 ms | 1.680 ms |
| Common (100%) | 1 | 18.921 ms | 0.066 ms |
| Common (100%) | 10 | 18.066 ms | 0.214 ms |
| Common (100%) | 100 | 18.079 ms | 1.726 ms |
| Multi-term | 1 | 25.936 ms | 0.076 ms |
| Multi-term | 10 | 25.999 ms | 0.231 ms |
| Multi-term | 100 | 26.623 ms | 1.859 ms |
| No match | 1 | 0.000 ms | 0.000 ms |
| No match | 10 | 0.000 ms | 0.000 ms |
| No match | 100 | 0.000 ms | 0.000 ms |
