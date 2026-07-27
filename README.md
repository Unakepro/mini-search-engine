# Mini Search Engine

[![CI](https://github.com/Unakepro/mini-search-engine/actions/workflows/ci.yml/badge.svg)](https://github.com/Unakepro/mini-search-engine/actions/workflows/ci.yml)

Mini Search Engine is a small local search program written in C++20. Give it a folder with Markdown
or text files, enter a query, and it returns the best matching documents with short excerpts.

It can also save its search index to a `.mse` file. The next search can load that file instead of
reading and indexing the documents again.

## What You Need

- macOS or Linux
- CMake 3.24 or newer
- A C and C++ compiler with C++20 support
- Git and internet access for the first CMake configure step

The first build downloads the project's pinned dependencies. Later builds use the local CMake cache.

## Build It

For development, including tests:

```bash
cmake --preset dev
cmake --build --preset dev --parallel 2
```

For a smaller optimized build without test targets:

```bash
cmake --preset release
cmake --build --preset release --parallel 2
```

The program is then available as `./build/dev/search_engine` or
`./build/release/search_engine`.

## First Search

The repository includes example documents in `data/docs`.

```bash
./build/dev/search_engine \
  --docs ./data/docs \
  --query "graph shortest path" \
  --top 5
```

`--docs` points to a folder. The program finds `.md` and `.txt` files in that folder and its
subfolders, builds an index in memory, searches it, and prints up to five results.

Example output:

```text
Results: 3

shortest_paths.md 9.7478
# Shortest Paths Shortest path algorithms find a minimum-cost route through a graph. The cost ...

graph_algorithms.md 8.22432
... standard tool for finding an unweighted shortest path. Depth-first search follows a branch ...
```

## Main Modes

### Search a Folder

Use this when the source files are available and you want to build the index now.

```bash
./build/dev/search_engine \
  --docs ./my-documents \
  --query "database index" \
  --top 10
```

### Save an Index

Use this to prepare a `.mse` index file for later searches. A query is optional here.

```bash
./build/dev/search_engine \
  --docs ./my-documents \
  --save-index ./my-documents.mse
```

You can save and search in one command:

```bash
./build/dev/search_engine \
  --docs ./my-documents \
  --save-index ./my-documents.mse \
  --query "database index" \
  --top 10
```

### Search a Saved Index

Use this when the documents have not changed and the `.mse` file already exists.

```bash
./build/dev/search_engine \
  --index ./my-documents.mse \
  --query "database index" \
  --top 10
```

The program loads the stored index and does not scan the document folder again.

### See Timings

Add `--benchmark` to any search or save command.

```bash
./build/dev/search_engine \
  --docs ./data/docs \
  --query "cache consistency" \
  --top 5 \
  --benchmark
```

It prints document loading, indexing, index saving when used, query time, and result count.

## Command Reference

```text
--docs <folder>       Read .md and .txt files from a folder
--index <file>        Load an existing .mse index
--save-index <file>   Save an index to a .mse file; requires --docs
--query <text>        Text to search for
--top <1-1000>        Maximum results to return; default: 10
--benchmark           Print timings
--help                Show all command options
```

Choose exactly one input: `--docs` or `--index`. A normal search needs `--query`.

## What Happens Inside

```text
Files -> Text analysis -> Search index -> Ranked results -> Short snippets
```

1. The program reads `.md` and `.txt` files.
2. It turns their text into searchable terms and creates an inverted index: a map from terms to
   documents.
3. A query is analyzed in the same way.
4. Matching documents are ranked with BM25.
5. The best results are selected and shown with a short relevant excerpt.

The program uses Unicode-aware case folding and normalization, so equivalent Unicode spellings can
match. It supports common technical terms such as `C++`, `C#`, and `node_id`. For CJK text, it
searches one character at a time rather than using a language dictionary.

## Saved Indexes and Checks

A saved index contains the text and search data needed to show results later. Current `.mse` files
are checked before use:

- file size and configured limits are checked;
- a CRC32 checksum is verified before index data is allocated;
- the analyzer and file-format versions must match;
- extra trailing bytes are rejected.

Saving uses a temporary file and atomic replacement, so a completed save does not expose a
partially written index. If the document text or the program's text-analysis rules change, rebuild
the index from the source folder.

Old index formats are not migrated automatically. Create a new index with `--docs` and
`--save-index` when the program asks you to rebuild.

## Limits and Input Rules

- Only `.md` and `.txt` documents are loaded.
- Symbolic links are not followed during document discovery.
- Searchable document text and queries must be valid UTF-8.
- `--top` accepts values from 1 to 1,000.
- The loader applies limits to document count, document size, total corpus size, terms, postings,
  and index-file size. Invalid or oversized input is rejected with an error.

Terminal control characters are escaped when text is printed, so document contents cannot change the
terminal through their output.

## Run Tests

```bash
ctest --preset dev
```

The test suite covers document loading, text analysis, ranking, snippets, command-line validation,
saved indexes, damaged index files, and resource limits.

## Run the Benchmark Suite

The standalone benchmark uses generated documents and repeats each operation after warm-ups.

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2

./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks medium --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks large --warmup 5 --iterations 30 --cold-load
```

Profiles:

| Profile | Documents | Text size |
|---|---:|---:|
| `small` | 100 | 1 MiB |
| `medium` | 1,000 | 10 MiB |
| `large` | 10,000 | 100 MiB |

## Development Stages and Measurements

The reports record the project's path from a basic search to the current saved-index format.
Numbers were collected at different stages, so they are reference data rather than a direct
comparison between every row.

| Stage | Change | Report |
|---|---|---|
| 1 | Full sorting and snippets for every match | [Baseline search](docs/benchmarks/search_baseline.md) |
| 2 | `partial_sort` and snippets only for returned results | [`partial_sort`](docs/benchmarks/partial_sort.md) |
| 3 | Saved index with CRC32, historical format v2 | [Saved index](docs/benchmarks/saved_index.md) |
| 4 | Current saved index with file checks and durable saving | [Saved index with checks](docs/benchmarks/saved_index_with_checks.md) |

## License and Dependencies

This project is available under the [MIT License](LICENSE). It uses
[utf8proc](https://github.com/JuliaStrings/utf8proc) for Unicode text analysis. License information
for bundled third-party material is in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
