# Pre-Optimization Benchmark Baseline

This baseline captures search performance before top-k selection and snippet generation are
optimized. It is tied to the exact source revision below so the same scenarios can be rerun after
the implementation changes.

## Environment

| Item | Value |
|---|---|
| Benchmarked commit | `a48a2087cc7054e33e5dab27dd165707af2ad76a` |
| Machine | MacBook Air|
| CPU | Apple M2, 8 cores|
| Memory | 8 GB |
| Operating system | macOS 15.5, arm64 |
| Compiler | Apple Clang 17.0.0 (`clang-1700.0.13.5`) |
| CMake | 3.30.5 |
| Language mode | C++20 |
| Build flags | `-O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` |

## Methodology

- Build preset: `benchmarks` (`Release`, tests disabled).
- Corpus seed: `1592598566`.
- Corpus generation is deterministic and occurs in memory.
- Each indexing and query case uses 5 unmeasured warm-ups followed by 30 measured iterations.
- Reported p95 values use the nearest-rank definition.
- Checksums verify that results remain identical.
- Query timing includes tokenization, BM25 scoring, result construction, snippet generation, full
  sorting, and top-k truncation. It doesn't include table formatting and terminal output.

Commands:

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks medium --warmup 5 --iterations 30
```

### Query Scenarios

Profile names describe corpus size, while scenario names describe how frequently the query matches:

- **Rare (1%)**: the benchmark word `rareterm` is deliberately inserted into 1% of documents.
- **Moderate (10%)**: the benchmark word `mediumterm` is deliberately inserted into 10% of
  documents.
- **Common (100%)**: the benchmark word `commonterm` is deliberately inserted into every document.
- **Multi-term**: a broad query containing three terms from the generated vocabulary.
- **No match (0%)**: the benchmark word `missingterm` is never inserted into the corpus.

These benchmark-only words provide exact, repeatable match counts independent of the randomly
generated document text. For example, `mediumterm` always matches exactly 100 documents in the
1,000-document medium profile.

`Top-k` is the maximum number of results returned, so the Results column can be smaller than the
number of matching documents. For example, a 10% query matches 100 documents in the medium profile,
but top-k 10 returns only the 10 highest-ranked results.

## Small Profile

- Documents: 100
- Corpus bytes: 1,048,576
- Corpus checksum: `14541368005858451630`
- Generation time: 3.545 ms

### Indexing

| Minimum | Median | p95 | Maximum | Validation results | Result checksum |
|---:|---:|---:|---:|---:|---:|
| 15.164 ms | 15.454 ms | 15.824 ms | 16.439 ms | 10 | `8678831921566605427` |

### Queries

| Scenario | Top-k | Results | Minimum | Median | p95 | Maximum | Checksum |
|---|---:|---:|---:|---:|---:|---:|---:|
| Rare (1%) | 1 | 1 | 0.018 ms | 0.018 ms | 0.021 ms | 0.022 ms | `5475495443260783928` |
| Rare (1%) | 10 | 1 | 0.017 ms | 0.018 ms | 0.024 ms | 0.024 ms | `5475495443260783928` |
| Rare (1%) | 100 | 1 | 0.018 ms | 0.018 ms | 0.018 ms | 0.019 ms | `5475495443260783928` |
| Moderate (10%) | 1 | 1 | 0.171 ms | 0.177 ms | 0.185 ms | 0.189 ms | `10283944598234012492` |
| Moderate (10%) | 10 | 10 | 0.173 ms | 0.179 ms | 0.247 ms | 0.358 ms | `535459877824057519` |
| Moderate (10%) | 100 | 10 | 0.172 ms | 0.178 ms | 0.207 ms | 0.208 ms | `535459877824057519` |
| Common (100%) | 1 | 1 | 1.764 ms | 1.817 ms | 2.134 ms | 2.169 ms | `861580533446243035` |
| Common (100%) | 10 | 10 | 1.774 ms | 1.861 ms | 2.260 ms | 2.280 ms | `8678831921566605427` |
| Common (100%) | 100 | 100 | 1.772 ms | 1.797 ms | 2.106 ms | 2.113 ms | `9733271783302279570` |
| Multi-term | 1 | 1 | 2.441 ms | 2.511 ms | 2.881 ms | 2.895 ms | `134588743289638872` |
| Multi-term | 10 | 10 | 2.431 ms | 2.529 ms | 2.845 ms | 2.989 ms | `16191529562770126768` |
| Multi-term | 100 | 100 | 2.283 ms | 2.498 ms | 2.813 ms | 2.991 ms | `12448387548215888374` |
| No match (0%) | 1 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match (0%) | 10 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match (0%) | 100 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |

## Medium Profile

- Documents: 1,000
- Corpus bytes: 10,485,760
- Corpus checksum: `1050486705856590834`
- Generation time: 34.056 ms

### Indexing

| Minimum | Median | p95 | Maximum | Validation results | Result checksum |
|---:|---:|---:|---:|---:|---:|
| 152.949 ms | 154.245 ms | 189.019 ms | 191.075 ms | 10 | `8240600474058497992` |

### Queries

| Scenario | Top-k | Results | Minimum | Median | p95 | Maximum | Checksum |
|---|---:|---:|---:|---:|---:|---:|---:|
| Rare (1%) | 1 | 1 | 0.176 ms | 0.179 ms | 0.323 ms | 0.959 ms | `8750604123228878317` |
| Rare (1%) | 10 | 10 | 0.172 ms | 0.176 ms | 0.214 ms | 0.333 ms | `16009534206119764971` |
| Rare (1%) | 100 | 10 | 0.175 ms | 0.177 ms | 0.284 ms | 0.344 ms | `16009534206119764971` |
| Moderate (10%) | 1 | 1 | 1.802 ms | 1.848 ms | 2.980 ms | 3.049 ms | `4742618589790493155` |
| Moderate (10%) | 10 | 10 | 1.813 ms | 1.952 ms | 16.042 ms | 22.860 ms | `15046332011572184125` |
| Moderate (10%) | 100 | 100 | 1.810 ms | 1.888 ms | 2.246 ms | 2.315 ms | `7999154777966747064` |
| Common (100%) | 1 | 1 | 17.974 ms | 18.921 ms | 28.558 ms | 43.799 ms | `3283324484661384647` |
| Common (100%) | 10 | 10 | 17.887 ms | 18.066 ms | 19.712 ms | 19.837 ms | `8240600474058497992` |
| Common (100%) | 100 | 100 | 17.912 ms | 18.079 ms | 24.937 ms | 25.197 ms | `4709998746524455106` |
| Multi-term | 1 | 1 | 25.347 ms | 25.936 ms | 44.941 ms | 52.932 ms | `3436457656499036169` |
| Multi-term | 10 | 10 | 25.535 ms | 25.999 ms | 27.277 ms | 27.838 ms | `7300255462954838349` |
| Multi-term | 100 | 100 | 25.538 ms | 26.623 ms | 27.873 ms | 28.176 ms | `2002705697090577416` |
| No match (0%) | 1 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match (0%) | 10 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match (0%) | 100 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |

## Baseline Observations

- Indexing median scales almost exactly with corpus size: 15.454 ms at 1 MiB and 154.245 ms at
  10 MiB.
- Common and multi-term query medians also scale approximately linearly with corpus size.
- For broad queries, reducing top-k from 100 to 1 does not materially reduce median latency. The
  current implementation still generates every snippet and fully sorts every match before
  truncating results.
- Several medium-profile p95 and maximum values show scheduler or system-load outliers. The report
  preserves them rather than selecting only favorable runs; medians remain the primary comparison
  metric.
- Values displayed as `0.000 ms` are below the report's three-decimal millisecond precision and do
  not mean that the operation took literally zero time.
