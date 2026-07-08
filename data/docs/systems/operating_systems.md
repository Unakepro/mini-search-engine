# Operating Systems

An operating system manages hardware resources and provides a controlled environment for programs. It schedules CPU time, isolates processes, manages memory, exposes file systems, and coordinates network devices. Search engines, database servers, and distributed cache nodes all depend on these services even when their application code rarely mentions them directly.

Process scheduling affects latency and throughput. A service that handles many queries may use threads, event loops, or worker pools, but the kernel still decides when each runnable task receives CPU time. Preemption prevents one task from monopolizing the machine, while priority and affinity settings can reduce jitter for performance-sensitive workloads. Context switches are necessary, but they are not free because they disturb CPU cache state.

The virtual memory system gives every process an isolated address space. Page tables translate virtual addresses to physical memory, and protection bits prevent accidental writes to read-only regions. When physical memory is scarce, the operating system may reclaim pages from caches or move inactive pages to storage. That can turn a fast retrieval workload into a slow one if the active index no longer fits in memory.

Device and file abstractions make storage and networking usable through stable interfaces. A program can issue reads, writes, and socket operations without controlling the hardware directly. The kernel buffers data, enforces permissions, and reports errors. For high-throughput systems, details such as asynchronous I/O, batching, and zero-copy transfer can matter as much as the algorithm above them.

Operating systems also provide observability. Metrics such as CPU utilization, page faults, disk queue depth, open file count, and network retransmissions help explain why a query or benchmark changed speed. Good engineers read these signals together rather than assuming every slowdown belongs to application code.
