# File Systems

A file system organizes persistent storage into files, directories, metadata, and allocation structures. Applications see a path and a byte stream, but the file system must translate that request into blocks on a device while preserving permissions, crash recovery rules, and naming semantics. Search engines rely on file systems for document corpora, inverted index segments, logs, and benchmark output.

Metadata is as important as file contents. The system tracks size, timestamps, ownership, access bits, and the mapping between logical offsets and physical blocks. Directory indexes make name lookup efficient when a folder contains many files. Journaling or copy-on-write designs record enough information to recover after a crash without leaving the storage image inconsistent.

Read and write patterns shape performance. Sequential scans are friendly to disks and SSD prefetching. Random reads across many small files can add latency through seek time, metadata lookup, and page cache misses. A search engine often stores postings in large immutable segment files because compact sequential data is easier to cache and verify than thousands of tiny fragments.

The operating system page cache sits between file data and application memory. A repeated query may seem faster not because the index algorithm changed, but because the relevant pages are already resident. This is useful, but it can confuse benchmarks unless warm and cold runs are measured separately.

Durability requires explicit care. A successful write to a process buffer is not always a durable write to storage. Databases and transaction logs use flushing, checksums, and ordered writes to ensure that committed state survives power loss. File systems provide the foundation, while applications define the consistency they need.
