# NanoKV

**NanoKV** is an LSM-tree-based key-value storage engine built from scratch in C++20. It supports multi-level isolation for concurrent transactions and is partly compatible with the Redis RESP protocol.

NanoKV is a fork of [**Toni-LSM**](https://github.com/Vanilla-Beauty/tiny-lsm) by [Vanilla-Beauty](https://github.com/Vanilla-Beauty/tiny-lsm), an educational LSM-tree implementation that walks through the full stack from SkipList → MemTable → SST → Compaction → WAL. This fork inherits that educational foundation and focuses on building out a more complete **transaction and concurrency control** layer on top.

---

## Features

- **LSM-Tree Storage Engine**: SkipList-based MemTable, SST with block cache, leveled compaction, Bloom filter, WAL recovery
- **MVCC** (Multi-Version Concurrency Control): each record carries a transaction id; iterators filter by snapshot visibility
- **Isolation Levels**:
  - `READ_UNCOMMITTED` — see uncommitted changes from other transactions
  - `READ_COMMITTED` — only see committed data, refresh on each read
  - `REPEATABLE_READ` — consistent snapshot, repeatable reads, write-skew detection, and **automatic rollback on conflict**
- **Write-Write Conflict Detection**: Repeatable Read transactions detect conflicts at commit time and abort with a clear failure signal
- **Redis RESP Protocol**: partial Redis compatibility — can be used as a drop-in `redis-server` replacement for basic commands
- **Python SDK**: interact with NanoKV from Python via pybind11
- **Configurable**: TOML-based configuration for memtable size, block size, cache parameters, and more

---

## Building

The project uses [xmake](https://xmake.io/):

```bash
xmake          # build all targets
xmake run example        # run example program
xmake run test_lsm       # run LSM engine tests
xmake run test_transaction  # run transaction tests
xmake run test_redis     # run Redis-compatibility tests
```

---

## Usage

### Basic KV Operations

```cpp
#include <lsm/engine.h>
using namespace tiny_lsm;

LSM lsm("data_dir");

lsm.put("key1", "value1");
auto val = lsm.get("key1");        // std::optional<std::string>
lsm.remove("key2");

// Iterate all key-value pairs
for (auto it = lsm.begin(0); it != lsm.end(); ++it) {
    std::cout << it->first << ": " << it->second << std::endl;
}
```

### Transactions

```cpp
// Start a Repeatable Read transaction
auto txn = lsm.begin_tran(IsolationLevel::REPEATABLE_READ);

txn->put("key", "value1");
txn->put("key2", "value2");

// Read within the transaction — consistent snapshot
auto val = txn->get("key");

// Commit — returns false if write-write conflict detected
bool ok = txn->commit();
if (!ok) {
    // Conflict: another transaction modified data we read
    // The transaction is automatically rolled back
}
```

### Isolation Level Comparison

| Level | Dirty Read | Non-Repeatable Read | Phantom | Write-Conflict Detection |
|-------|-----------|---------------------|---------|-------------------------|
| Read Uncommitted | Possible | Possible | Possible | No |
| Read Committed | Prevented | Possible | Possible | No |
| Repeatable Read | Prevented | Prevented | Possible | Yes |

### As a Redis Server

```bash
xmake run server
redis-cli -h 127.0.0.1 -p 6379
```

Basic Redis commands (SET, GET, HSET, HGET, LPUSH, etc.) are supported. See the [Redis wrapper source](src/redis_wrapper/redis_wrapper.cpp) for details.

---

## Project Structure

```
include/
  lsm/engine.h         — LSM engine and public API
  lsm/transaction.h    — MVCC transaction manager and context
  memtable/memtable.h  — SkipList-backed in-memory table
  sst/sst.h            — Sorted String Table
  wal/wal.h            — Write-Ahead Log
  block/block.h        — Data block format
  skiplist/skiplist.h  — Lock-free SkipList
src/                   — Implementation files
test/                  — Unit tests (Google Test)
server/                — Redis-protocol server
sdk/                   — Python SDK
```

---

## Acknowledgments

NanoKV is based on [**Toni-LSM**](https://github.com/Vanilla-Beauty/tiny-lsm) by [Vanilla-Beauty](https://github.com/Vanilla-Beauty/tiny-lsm), a step-by-step LSM-tree educational project. The original project provides a carefully designed lab series covering the fundamentals of LSM-tree storage engines. This fork extends the original by adding MVCC, multiple isolation levels, and write-write conflict handling on top of that solid foundation.

Also inspired by:
- [mini-lsm](https://github.com/skyzh/mini-lsm)
- [tinykv](https://github.com/talent-plan/tinykv)
- [LevelDB](https://github.com/google/leveldb)

---

## License

MIT License. See [LICENSE](LICENSE) for details.
