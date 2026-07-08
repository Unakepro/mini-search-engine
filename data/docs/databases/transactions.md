# Transactions

A transaction groups several operations into a single unit of work. The classic goals are atomicity, consistency, isolation, and durability. Atomicity means all changes commit or none do. Consistency means committed data obeys declared rules. Isolation controls what concurrent transactions can observe. Durability means committed changes survive crashes and storage failures.

Isolation levels define the tradeoff between concurrency and surprising reads. Read committed prevents a transaction from seeing uncommitted writes, but repeated reads may return different values. Repeatable read provides a steadier view of rows already read. Serializable isolation makes concurrent transactions behave as if they ran one at a time, which is easier to reason about but often more expensive.

Databases implement isolation with locks, multiversion concurrency control, or a combination of both. Locks protect records or ranges from conflicting changes. MVCC keeps multiple versions so readers can proceed without blocking writers. Snapshot timestamps, visibility rules, and cleanup of old versions all affect memory usage and query latency.

Durability usually relies on a write-ahead log. The database records intended changes in an append-only log before applying them to data pages. After a crash, recovery replays committed changes and discards incomplete work. Replication can add another layer of durability by copying the log to another machine, but synchronous replication increases commit latency.

Transactions matter outside traditional databases too. A search system that updates documents, index metadata, and result invalidation records needs a clear commit boundary. Without one, a query might observe a new document in storage but not in the index, or an obsolete result after a permissions change.
