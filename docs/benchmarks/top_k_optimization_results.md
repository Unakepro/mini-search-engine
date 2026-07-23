# Top-K Optimization Results

This report compares the [pre-optimization baseline](pre_optimization_baseline.md) with two search
pipeline improvements:

- `std::partial_sort` selects and orders only the requested top-k results instead of fully sorting
  every match.
- Snippets are generated only after top-k selection, so discarded matches do not pay the snippet
  construction cost.

## Methodology

- Benchmarked commit: `52cdbac`.
- The hardware, operating system, compiler, build flags, corpus seed, and measurement method match
  the recorded baseline.
- The optimized Release benchmark was built with at most two parallel jobs.
- Small and medium profiles were run sequentially with 5 warm-ups and 30 measured iterations.
- All 46 correctness tests passed before the benchmark runs.
- Corpus checksums, result counts, and result checksums are identical to the baseline.
- Speedup is calculated as `baseline median / optimized median`. A larger value is better.
- Speedups are approximate because the benchmark prints median latency to three decimal places.
- No-match timings are below the report's three-decimal precision, so their speedup is not
  measurable.

Commands:

```bash
cmake --preset dev
cmake --build --preset dev --parallel 2
ctest --preset dev
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks medium --warmup 5 --iterations 30
```

## Median Query Latency

### Small Profile

| Scenario | Top-k | Baseline | Optimized | Speedup | Latency reduction |
|---|---:|---:|---:|---:|---:|
| Rare (1%) | 1 | 0.018 ms | 0.017 ms | 1.06x | 5.6% |
| Rare (1%) | 10 | 0.018 ms | 0.017 ms | 1.06x | 5.6% |
| Rare (1%) | 100 | 0.018 ms | 0.017 ms | 1.06x | 5.6% |
| Moderate (10%) | 1 | 0.177 ms | 0.017 ms | 10.41x | 90.4% |
| Moderate (10%) | 10 | 0.179 ms | 0.165 ms | 1.08x | 7.8% |
| Moderate (10%) | 100 | 0.178 ms | 0.165 ms | 1.08x | 7.3% |
| Common (100%) | 1 | 1.817 ms | 0.022 ms | 82.59x | 98.8% |
| Common (100%) | 10 | 1.861 ms | 0.169 ms | 11.01x | 90.9% |
| Common (100%) | 100 | 1.797 ms | 1.681 ms | 1.07x | 6.5% |
| Multi-term | 1 | 2.511 ms | 0.024 ms | 104.63x | 99.0% |
| Multi-term | 10 | 2.529 ms | 0.178 ms | 14.21x | 93.0% |
| Multi-term | 100 | 2.498 ms | 2.274 ms | 1.10x | 9.0% |
| No match (0%) | 1 | 0.000 ms | 0.000 ms | n/a | n/a |
| No match (0%) | 10 | 0.000 ms | 0.000 ms | n/a | n/a |
| No match (0%) | 100 | 0.000 ms | 0.000 ms | n/a | n/a |

### Medium Profile

| Scenario | Top-k | Baseline | Optimized | Speedup | Latency reduction |
|---|---:|---:|---:|---:|---:|
| Rare (1%) | 1 | 0.179 ms | 0.017 ms | 10.53x | 90.5% |
| Rare (1%) | 10 | 0.176 ms | 0.165 ms | 1.07x | 6.2% |
| Rare (1%) | 100 | 0.177 ms | 0.165 ms | 1.07x | 6.8% |
| Moderate (10%) | 1 | 1.848 ms | 0.022 ms | 84.00x | 98.8% |
| Moderate (10%) | 10 | 1.952 ms | 0.170 ms | 11.48x | 91.3% |
| Moderate (10%) | 100 | 1.888 ms | 1.680 ms | 1.12x | 11.0% |
| Common (100%) | 1 | 18.921 ms | 0.066 ms | 286.68x | 99.7% |
| Common (100%) | 10 | 18.066 ms | 0.214 ms | 84.42x | 98.8% |
| Common (100%) | 100 | 18.079 ms | 1.726 ms | 10.47x | 90.5% |
| Multi-term | 1 | 25.936 ms | 0.076 ms | 341.26x | 99.7% |
| Multi-term | 10 | 25.999 ms | 0.231 ms | 112.55x | 99.1% |
| Multi-term | 100 | 26.623 ms | 1.859 ms | 14.32x | 93.0% |
| No match (0%) | 1 | 0.000 ms | 0.000 ms | n/a | n/a |
| No match (0%) | 10 | 0.000 ms | 0.000 ms | n/a | n/a |
| No match (0%) | 100 | 0.000 ms | 0.000 ms | n/a | n/a |

## Optimized Raw Results

### Small Profile

- Documents: 100
- Corpus bytes: 1,048,576
- Corpus checksum: `14541368005858451630`
- Generation time: 7.958 ms

Indexing:

| Minimum | Median | p95 | Maximum | Validation results | Result checksum |
|---:|---:|---:|---:|---:|---:|
| 13.963 ms | 14.247 ms | 14.444 ms | 14.649 ms | 10 | `8678831921566605427` |

Queries:

| Scenario | Top-k | Results | Minimum | Median | p95 | Maximum | Checksum |
|---|---:|---:|---:|---:|---:|---:|---:|
| Rare (1%) | 1 | 1 | 0.017 ms | 0.017 ms | 0.017 ms | 0.017 ms | `5475495443260783928` |
| Rare (1%) | 10 | 1 | 0.017 ms | 0.017 ms | 0.017 ms | 0.040 ms | `5475495443260783928` |
| Rare (1%) | 100 | 1 | 0.017 ms | 0.017 ms | 0.017 ms | 0.017 ms | `5475495443260783928` |
| Moderate (10%) | 1 | 1 | 0.017 ms | 0.017 ms | 0.019 ms | 0.020 ms | `10283944598234012492` |
| Moderate (10%) | 10 | 10 | 0.165 ms | 0.165 ms | 0.178 ms | 0.181 ms | `535459877824057519` |
| Moderate (10%) | 100 | 10 | 0.164 ms | 0.165 ms | 0.198 ms | 0.228 ms | `535459877824057519` |
| Common (100%) | 1 | 1 | 0.022 ms | 0.022 ms | 0.022 ms | 0.022 ms | `861580533446243035` |
| Common (100%) | 10 | 10 | 0.169 ms | 0.169 ms | 0.186 ms | 0.187 ms | `8678831921566605427` |
| Common (100%) | 100 | 100 | 1.641 ms | 1.681 ms | 1.795 ms | 1.803 ms | `9733271783302279570` |
| Multi-term | 1 | 1 | 0.024 ms | 0.024 ms | 0.024 ms | 0.048 ms | `134588743289638872` |
| Multi-term | 10 | 10 | 0.178 ms | 0.178 ms | 0.181 ms | 0.193 ms | `16191529562770126768` |
| Multi-term | 100 | 100 | 2.221 ms | 2.274 ms | 2.412 ms | 2.418 ms | `12448387548215888374` |
| No match (0%) | 1 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match (0%) | 10 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match (0%) | 100 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |

### Medium Profile

- Documents: 1,000
- Corpus bytes: 10,485,760
- Corpus checksum: `1050486705856590834`
- Generation time: 44.168 ms

Indexing:

| Minimum | Median | p95 | Maximum | Validation results | Result checksum |
|---:|---:|---:|---:|---:|---:|
| 142.863 ms | 149.770 ms | 167.374 ms | 202.818 ms | 10 | `8240600474058497992` |

Queries:

| Scenario | Top-k | Results | Minimum | Median | p95 | Maximum | Checksum |
|---|---:|---:|---:|---:|---:|---:|---:|
| Rare (1%) | 1 | 1 | 0.017 ms | 0.017 ms | 0.017 ms | 0.017 ms | `8750604123228878317` |
| Rare (1%) | 10 | 10 | 0.164 ms | 0.165 ms | 0.166 ms | 0.187 ms | `16009534206119764971` |
| Rare (1%) | 100 | 10 | 0.164 ms | 0.165 ms | 0.201 ms | 0.287 ms | `16009534206119764971` |
| Moderate (10%) | 1 | 1 | 0.022 ms | 0.022 ms | 0.022 ms | 0.022 ms | `4742618589790493155` |
| Moderate (10%) | 10 | 10 | 0.170 ms | 0.170 ms | 0.182 ms | 0.197 ms | `15046332011572184125` |
| Moderate (10%) | 100 | 100 | 1.652 ms | 1.680 ms | 1.795 ms | 1.830 ms | `7999154777966747064` |
| Common (100%) | 1 | 1 | 0.066 ms | 0.066 ms | 0.074 ms | 0.083 ms | `3283324484661384647` |
| Common (100%) | 10 | 10 | 0.213 ms | 0.214 ms | 0.226 ms | 0.238 ms | `8240600474058497992` |
| Common (100%) | 100 | 100 | 1.692 ms | 1.726 ms | 1.837 ms | 1.892 ms | `4709998746524455106` |
| Multi-term | 1 | 1 | 0.075 ms | 0.076 ms | 0.076 ms | 0.076 ms | `3436457656499036169` |
| Multi-term | 10 | 10 | 0.231 ms | 0.231 ms | 0.248 ms | 0.254 ms | `7300255462954838349` |
| Multi-term | 100 | 100 | 1.825 ms | 1.859 ms | 1.940 ms | 1.992 ms | `2002705697090577416` |
| No match (0%) | 1 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match (0%) | 10 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |
| No match (0%) | 100 | 0 | 0.000 ms | 0.000 ms | 0.000 ms | 0.000 ms | `14695981039346656037` |

## Interpretation

- The optimization has the greatest effect when many documents match but only a small top-k is
  requested. Medium-profile multi-term top-1 improved by 341.26x and common top-1 by 286.68x.
- Improvements remain large at top-k 10: 112.55x for the medium multi-term query and 84.42x for
  the medium common query.
- Top-k 100 gains are smaller when only 100 documents match because all snippets are still needed.
  Broad medium queries still improve by 10.47x to 14.32x because only 100 of up to 1,000 matching
  documents require snippets.
- Rare queries and small result sets change little when the requested limit includes every match,
  which is expected.
- Indexing is outside the optimized code path. Its median changed from 15.454 ms to 14.247 ms for
  small and from 154.245 ms to 149.770 ms for medium; these small differences should be treated as
  run-to-run noise rather than an indexing improvement.
