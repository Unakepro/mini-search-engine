# Stage 1: Baseline Search

This is the search benchmark before top-k selection was optimized.

| Item | Value |
|---|---|
| Source revision | `a48a2087cc7054e33e5dab27dd165707af2ad76a` |
| Platform | macOS, arm64 |
| Build | Release, Apple Clang 17, C++20 |
| Corpus seed | `1592598566` |
| Runs | 5 warm-ups, 30 measured runs |

The search path sorted every matching result and built a snippet for every match before keeping the
requested top-k results. Times below are median query latency. Result checksums matched on every
run.

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks medium --warmup 5 --iterations 30
```

## Small Profile

100 documents, 1 MiB of text. Index build median: `15.454 ms`.

| Query | Top 1 | Top 10 | Top 100 |
|---|---:|---:|---:|
| Rare (1%) | 0.018 ms | 0.018 ms | 0.018 ms |
| Moderate (10%) | 0.177 ms | 0.179 ms | 0.178 ms |
| Common (100%) | 1.817 ms | 1.861 ms | 1.797 ms |
| Multi-term | 2.511 ms | 2.529 ms | 2.498 ms |
| No match | 0.000 ms | 0.000 ms | 0.000 ms |

## Medium Profile

1,000 documents, 10 MiB of text. Index build median: `154.245 ms`.

| Query | Top 1 | Top 10 | Top 100 |
|---|---:|---:|---:|
| Rare (1%) | 0.179 ms | 0.176 ms | 0.177 ms |
| Moderate (10%) | 1.848 ms | 1.952 ms | 1.888 ms |
| Common (100%) | 18.921 ms | 18.066 ms | 18.079 ms |
| Multi-term | 25.936 ms | 25.999 ms | 26.623 ms |
| No match | 0.000 ms | 0.000 ms | 0.000 ms |
