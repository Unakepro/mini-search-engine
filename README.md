# Mini Search Engine

A small local search engine written in C++20. It can search `.md` and `.txt` files, show short
snippets, and save its index for later use.

[![CI](https://github.com/Unakepro/mini-search-engine/actions/workflows/ci.yml/badge.svg)](https://github.com/Unakepro/mini-search-engine/actions/workflows/ci.yml)

## Requirements

- macOS or Linux
- CMake 3.24 or newer
- C and C++20 compiler toolchains
- Git and network access during the first configure so CMake can fetch pinned dependencies

## Quick Start

Build the project:

```bash
cmake --preset dev
cmake --build --preset dev --parallel 2
```

For an optimized production build without test targets or the Catch2 dependency:

```bash
cmake --preset release
cmake --build --preset release --parallel 2
```

Run a search:

```bash
./build/dev/search_engine --docs ./data/docs --query "graph shortest path" --top 5
```

Run with benchmark timing:

```bash
./build/dev/search_engine --docs ./data/docs --query "database index query" --top 5 --benchmark
```

Save the index:

```bash
./build/dev/search_engine --docs ./data/docs --save-index ./data/search.mse
```

Search with the saved index:

```bash
./build/dev/search_engine --index ./data/search.mse --query "database index query" --top 5
```

The first command reads the documents and creates `search.mse`. The second command opens that file
directly, so it does not need to build the index again.

## Example Output

```text
Mini Search Engine started

Loaded documents 20 in 4.77588 ms

Indexing time: 17.947 ms

Query time: 0.865958 ms
Results: 3

shortest_paths.md 9.7478
# Shortest Paths Shortest path algorithms find a minimum-cost route through a graph. The cost ...

graph_algorithms.md 8.22432
... standard tool for finding an unweighted shortest path. Depth-first search follows a branch until it cannot continue ...
```

## Features

- Loads `.md` and `.txt` files from folders and subfolders
- Analyzes valid UTF-8 with versioned Unicode normalization and case folding
- Builds an inverted index, which connects words to documents
- Gives matching documents a BM25 score
- Shows the best results with exact-token snippets capped at 160 bytes
- Saves and loads the search index
- Checks saved index files before using them
- Escapes terminal control characters when displaying untrusted text
- Provides CLI and benchmark timing output
- Includes CTest unit tests and GitHub Actions CI

## How It Works

```text
Read Files -> Find Words -> Build Index -> Score Matches -> Show Results
```

The program reads Markdown and text files from a folder. It splits their text into words and
remembers which documents contain each word.

When you search, the program gives every matching document a score. It shows the documents with the
highest scores and a short piece of matching text. Snippets use the same analyzed tokens as indexing
and querying, and their 160-byte limit includes omission markers. Visible terminal escapes can use
up to four printable bytes per snippet byte, so rendered snippets remain bounded at 640 bytes.

The built index can be saved to one file. That file also stores the document text needed for search
results and snippets. Loading it is faster than reading and indexing all documents again. Document
discovery rejects symbolic links. A saved index must use the `.mse` extension and may replace an
existing file only when that file is already a valid index. Terminal escaping is applied only while
rendering paths, titles, snippets, and errors; stored document and index bytes are not changed.

## Unicode Text Analysis

Analyzer version 1 uses [utf8proc](https://github.com/JuliaStrings/utf8proc) 2.11.3, pinned to the
immutable upstream commit `e5e799221b45bbb90f5fdc5c69b6b8dfbf017e78`. utf8proc was selected
because it is a maintained, compact C library with deterministic Unicode character properties,
Unicode 17.0 data, normalization, and locale-independent case folding. It is distributed under the
MIT license and includes Unicode-derived data under the terms reproduced in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

The same analyzer is used for document indexing, queries, and snippet token matching:

- Analyzed document bodies and queries must be valid UTF-8. Persisted document bodies and index
  terms are validated again while loading. An invalid sequence is rejected with an error that
  identifies its byte offset; invalid bytes are never replaced, ignored, or partially indexed.
  Filesystem path and title metadata are not analyzed and may contain platform-native bytes.
- Terms use Unicode `NFKC_Casefold`, making canonically equivalent composed and decomposed spellings
  equal and applying locale-independent full case folding. Compatibility characters may also
  normalize to the same term. Distinct diacritics, such as `café` and `cafè`, remain distinct.
- Unicode letters, numbers, and combining marks form searchable text. ASCII `+`, `#`, and `_`
  remain token characters so existing technical terms such as `C++`, `C#`, and `node_id` continue
  to work.
- CJK text uses a character-unigram policy: each Han, Hiragana, Katakana, Bopomofo, or Hangul
  character is a term, and a multi-character query is analyzed into those character terms. This
  intentionally provides character matching rather than dictionary-based word segmentation.
- The existing noise filter still removes non-CJK terms containing only one letter, number, or
  technical character. The decision is now based on Unicode characters rather than UTF-8 byte
  count; CJK unigrams are the documented exception.
- Each analyzed token retains the byte range of the corresponding original UTF-8 source. Snippets
  therefore select normalized matches while displaying the unchanged original spelling.

These rules are part of analyzer version 1, rather than ambient process locale, and changing them
requires a new analyzer version. Index format version 3 stores the analyzer version in its
checksummed header. The loader rejects a different format or analyzer version with an instruction
to rebuild; postings created with incompatible token semantics are never loaded. Version 1 and
version 2 index files are not migrated in place. Remove or move the old `.mse` file, then rebuild it
from the source corpus with `--docs ... --save-index ...`.

Corpus and per-document limits count original UTF-8 bytes. The term limit applies to each source
normalization span and to the complete normalized term. Analysis rejects limit violations rather
than truncating text.

## Index Commit and Durability

Saving writes and synchronizes a private sibling temporary file, atomically publishes it with
`renameat`, and then synchronizes the parent directory. New index files use mode `0600`. An existing
destination is replaced only after it has been validated as an index.

The library exposes four `IndexSaveState` values:

- `not_committed`: publication was not attempted;
- `commit_unknown`: the rename failed ambiguously, as can happen on network filesystems;
- `committed_not_durable`: the new file is visible, but directory synchronization failed;
- `committed_and_durable`: publication and synchronization succeeded.

Use an output directory that untrusted users cannot modify during a save. The persistence backend
targets macOS and Linux; filesystems without directory `fsync` support report
`committed_not_durable`.

## Resource Limits

Document loading, index construction, saving, and index loading use one `ResourceLimits`
configuration. The defaults are named constants in the source and are intentionally above the
largest bundled benchmark profile while still bounding aggregate work:

| Limit | Default | What it bounds |
|---|---:|---|
| Documents | 1,000,000 | Number of retained source documents |
| Document body | 256 MiB | Bytes in one document body |
| Total corpus | 1 GiB | Sum of all retained document-body bytes |
| Serialized index | 2 GiB | Complete logical `.mse` file, including its CRC32 |
| Unique terms | 1,000,000 | Distinct analyzed terms in the index |
| Total postings | 10,000,000 | Document-term posting records across all terms |
| Tokens per text | 1,000,000 | Searchable token occurrences in one document or query |
| Total tokens | 25,000,000 | Searchable token occurrences across the corpus |
| Metadata | 256 MiB | All document paths and titles, plus each unique term once |
| Document path | 1 MiB | Bytes in one stored document path |
| Document title | 1 MiB | Bytes in one stored document title |
| Term | 1 MiB | Bytes in one normalization span and its complete normalized stored term |

Counters use checked arithmetic. The first value above a limit is rejected with an error naming the
limit, configured value, and observed value. Library callers can supply smaller limits to document
loading, index construction, saving, and index loading.

For version 3 indexes, the logical file size is checked before reading the payload. CRC32 is then
validated in a bounded streaming pass before the loader rewinds and performs semantic allocations.
This protects allocation decisions from accidentally corrupted length and count fields; CRC32 is
not an authenticity check, so semantic parsing still applies every configured resource limit.

## Benchmark Mode

`--benchmark` prints:

- document or index loading time;
- indexing time when using `--docs`;
- index saving time when using `--save-index`;
- query time;
- number of results.

Query time includes ranking and snippet generation.

## Benchmark Harness

The separate benchmark uses the same generated documents on every run. This makes different runs
easier to compare:

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks large --warmup 5 --iterations 30 --cold-load
```

Profiles:

- `small`: 100 documents, 1 MiB;
- `medium`: 1,000 documents, 10 MiB;
- `large`: 10,000 documents, 100 MiB.

The benchmark runs a few warm-ups before measuring. It checks that search results stay the same. It
also measures index build, save, and load time.

Historical measurements are kept in [docs/benchmarks](docs/benchmarks).

## Sample Corpus

`data/docs` contains 20 Markdown documents across algorithms, systems, databases, networking, security, and machine learning.

The corpus uses overlapping technical vocabulary, such as cache, index, query, replication, latency, memory, ranking, and retrieval, so BM25 ranking can be demonstrated with realistic queries.

Example queries:

```bash
./build/dev/search_engine --docs ./data/docs --query "cache consistency" --top 5 --benchmark
./build/dev/search_engine --docs ./data/docs --query "database index query" --top 5 --benchmark
./build/dev/search_engine --docs ./data/docs --query "vector search embeddings" --top 5 --benchmark
```

## Testing

```bash
ctest --preset dev
```

Tests cover document loading, tokenization, ranking, snippets, index saving and loading, bad index
files, and CLI commands.

## Limitations

- No phrase search yet
- No `AND` or `OR` queries yet
- Simple snippet generation
- CJK analysis uses character unigrams rather than language-specific dictionary segmentation
- No stemming, lemmatization, locale-specific casing, or confusable-character folding

## License

This project is available under the [MIT License](LICENSE).
