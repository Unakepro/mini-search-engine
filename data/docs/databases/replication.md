# Replication

Replication keeps copies of data on multiple machines. The copies may improve availability, reduce read latency, increase throughput, or protect against storage failure. Databases, distributed caches, file systems, and search indexes all use replication, but they choose different consistency contracts depending on the cost of stale data.

Synchronous replication waits for multiple replicas before acknowledging a write. This gives stronger durability and makes failover safer, but it adds latency because the write path includes network round trips. Asynchronous replication acknowledges the primary write first and ships changes later. That improves write throughput, but a replica can lag behind and return an older value to a read query.

Leader-based replication sends writes through a primary node, then streams changes to followers. It is simple to reason about, although the leader can become a bottleneck. Multi-leader and leaderless designs spread write availability across nodes, but conflict detection and resolution become part of the application model. A shopping cart, document editor, and transaction ledger have very different tolerance for conflicts.

Search systems often replicate immutable index segments. Once a segment is built, replicas can copy it and serve queries without coordinating every read. The challenge is publishing a new index generation consistently. A user should not see snippets from one generation and ranking metadata from another. Versioned manifests help replicas move from old to new storage safely.

Replication lag must be observable. Operators need to know the age of the last applied write, queue depth, failed transfers, and whether a replica is safe for reads. A low-latency replica that is minutes behind can be worse than a slower primary if the query requires fresh data. Good systems expose both performance and consistency so callers can choose the right read path.
