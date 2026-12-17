# FileMind Backend Architecture (Phase 1)

## 1. Architectural Overview

FileMind's backend is built in **C11** using a layered, **MVC-inspired modular architecture**:

```
React.js Frontend (HTTP/JSON + CORS)
        │
        ▼
[ Routes Layer ]        src/routes/api_router.c, api_server.c (libmicrohttpd)
        │
        ▼
[ Controllers Layer ]   src/controllers/*.c  (request validation, JSON envelopes, HTTP codes)
        │
        ▼
[ Services Layer ]      src/services/*.c     (scanner, hashing, categorisation, search,
        │                                     content extraction, graph discovery, recovery,
        │                                     organiser, undo/redo, recycle bin, cleanup)
        ├──► [ Data Structures Layer ]  src/datastructures/*.c  (Array, Lists, Stack, Queue,
        │                                                        HashTable, Trie, AVL, Heap, Graph)
        ▼
[ Models & DB Layer ]   src/models/*.c + src/database/database.c (SQLite3 prepared statements)
        │
        ▼
[ Utilities & OS ]      src/utils/*.c (platform FS abstraction, path security, JSON, logging)
```

### Key Architectural Principles
1. **Strict Separation of Concerns**: `main.c` only initializes configuration, logging, SQLite, in-memory indexes, and starts/stops the HTTP server. No business logic lives in `main.c` or route handlers.
2. **In-Memory DSA + Persistent SQLite Hybrid**: SQLite provides ACID durability, relational queries, and prepared-statement safety; custom C data structures accelerate runtime autocomplete (`Trie`), O(1) path/ID lookup (`HashTable`), sorted indexing (`AVLTree` + binary search), top-K queries (`Heap`), scanning (`Queue`), access recency (`DoublyLinkedList`), operation reversal (`Stack`), and relationship traversal (`Graph` + BFS/DFS).
3. **Security & Non-Destructive Defaults**:
   - All filesystem paths are canonicalized and verified against user-approved root directories (`utils_is_path_approved`) to prevent path traversal (`..`) and symlink escapes.
   - Destructive or mutating workflows (organiser, cleanup simulator, permanent recycle-bin deletion) require a preview step followed by explicit `approved`/`confirm` flags.
4. **Streaming & Incremental Processing**: SHA-256 hashing reads files in 64 KB chunks via OpenSSL `EVP_sha256()`, and directory scanning skips files whose `size` and `modified_at` match SQLite metadata.

---

## 2. Complete Directory Structure

```text
FileMind/
└── backend/
    ├── include/
    │   ├── api.h               # HTTP server lifecycle, router dispatch, controller signatures
    │   ├── categorisation.h    # Extension + magic-byte file classification
    │   ├── cleanup.h           # Smart Storage Cleanup Simulator (preview & approved execution)
    │   ├── content_search.h    # Modular text/PDF extractor and content search service
    │   ├── database.h          # SQLite3 connection pool/handle, schema init, transaction helpers
    │   ├── datastructures.h    # Umbrella include for all DSA headers
    │   ├── dsa_array.h         # Dynamic array & binary search
    │   ├── dsa_avl.h           # AVL balanced search tree
    │   ├── dsa_graph.h         # Adjacency-list graph with BFS & DFS
    │   ├── dsa_hashtable.h     # Separate-chaining hash table
    │   ├── dsa_heap.h          # Min/Max binary heap
    │   ├── dsa_list.h          # Singly & Doubly linked lists
    │   ├── dsa_queue.h         # FIFO queue for scan tasks & BFS
    │   ├── dsa_stack.h         # LIFO stack for undo/redo & DFS
    │   ├── dsa_trie.h          # Prefix Trie for filename autocomplete
    │   ├── file_model.h        # Structs & SQLite CRUD for files, hashes, categories, tags
    │   ├── hashing.h           # OpenSSL EVP SHA-256 streaming & duplicate detection
    │   ├── history.h           # File Time Machine metadata snapshots & activity history
    │   ├── json_utils.h        # Pure C11 JSON builder and recursive-descent JSON parser
    │   ├── missing.h           # Missing File Detector & move reconciliation
    │   ├── operations.h        # Undo/Redo stack service & persistent file_operations log
    │   ├── organiser.h         # Smart Folder Organiser (analysis, preview, approved execute)
    │   ├── platform.h          # Cross-platform FS, path canonicalization, locking, timestamps
    │   ├── priority.h          # Priority File Management & access frequency tracking
    │   ├── project_bundle.h    # Virtual Project Bundle generator & CRUD
    │   ├── recovery.h          # Lost Context Recovery fuzzy/multi-factor ranking
    │   ├── recycle_bin.h       # Controlled Smart Recycle Bin, restore & conflict detection
    │   ├── relationships.h     # Related File Discovery via Graph + BFS/DFS
    │   ├── scanner.h           # Recursive & queue-based directory scanner + incremental indexer
    │   ├── search.h            # Smart Universal Search (Trie, HashTable, AVL, filters)
    │   ├── storage.h           # Storage Intelligence Dashboard & largest-file heaps
    │   └── utils.h             # Safe memory helpers, logging, string helpers, path security
    ├── src/
    │   ├── main.c
    │   ├── database/
    │   │   └── database.c
    │   ├── models/
    │   │   └── file_model.c
    │   ├── datastructures/
    │   │   ├── dsa_array.c
    │   │   ├── dsa_list.c
    │   │   ├── dsa_stack.c
    │   │   ├── dsa_queue.c
    │   │   ├── dsa_hashtable.c
    │   │   ├── dsa_trie.c
    │   │   ├── dsa_avl.c
    │   │   ├── dsa_heap.c
    │   │   └── dsa_graph.c
    │   ├── services/
    │   │   ├── scanner.c
    │   │   ├── categorisation.c
    │   │   ├── hashing.c
    │   │   ├── search.c
    │   │   ├── content_search.c
    │   │   ├── relationships.c
    │   │   ├── recovery.c
    │   │   ├── storage.c
    │   │   ├── history.c
    │   │   ├── priority.c
    │   │   ├── missing.c
    │   │   ├── project_bundle.c
    │   │   ├── organiser.c
    │   │   ├── operations.c
    │   │   ├── recycle_bin.c
    │   │   └── cleanup.c
    │   ├── controllers/
    │   │   ├── file_controller.c
    │   │   ├── intelligence_controller.c
    │   │   └── operations_controller.c
    │   ├── routes/
    │   │   ├── api_router.c
    │   │   └── api_server.c
    │   └── utils/
    │       ├── utils.c
    │       ├── platform.c
    │       └── json_utils.c
    ├── database/
    │   └── schema.sql
    ├── tests/
    │   ├── sample_files/
    │   ├── test_runner.c
    │   └── test_suite.h
    ├── logs/
    ├── docs/
    │   └── ARCHITECTURE.md
    ├── Makefile
    ├── README.md
    └── .gitignore
```

---

## 3. Database Design (SQLite3)

All tables use `INTEGER PRIMARY KEY AUTOINCREMENT`, strict `FOREIGN KEY` constraints (`PRAGMA foreign_keys = ON`), `UNIQUE` constraints where appropriate, Unix epoch `INTEGER` timestamps, and targeted indexes:

| Table | Purpose | Key Relationships / Indexes |
|---|---|---|
| `approved_roots` | User-approved scan root directories | `UNIQUE(root_path)` |
| `file_categories` | Pre-seeded 8 canonical categories | `UNIQUE(name)` |
| `files` | Master indexed file metadata, status (`ACTIVE`/`MISSING`/`TRASHED`), access stats | `UNIQUE(path)`, `UNIQUE(file_uid)`, FK → `file_categories(id)`; indexes on `filename`, `extension`, `category_id`, `size_bytes`, `modified_at`, `status` |
| `file_hashes` | SHA-256 hex digest per file | `UNIQUE(file_id)`, FK → `files(id) ON DELETE CASCADE`; index on `sha256_hash` |
| `file_tags` | Keywords/tags attached to files | `UNIQUE(file_id, tag)`, FK → `files(id) ON DELETE CASCADE`; index on `tag` |
| `extracted_content` | Extracted plain-text/PDF document contents | `UNIQUE(file_id)`, FK → `files(id) ON DELETE CASCADE` |
| `file_relationships` | Weighted similarity edges (`SHARED_KEYWORD`, `SAME_CATEGORY`, `CONTENT_SIMILAR`, `SAME_BUNDLE`) | `UNIQUE(source_file_id, target_file_id, relation_type)`, FKs → `files(id) ON DELETE CASCADE` |
| `scan_history` | Audit & live progress of directory scans | Indexes on `started_at`, `status` |
| `file_history` | Time Machine metadata-only snapshots (`is_metadata_only = 1`) | FK → `files(id) ON DELETE CASCADE`; indexes on `file_id`, `recorded_at` |
| `file_operations` | Reversible operation journal (`MOVE`, `ORGANISE`, `RENAME`, `TRASH`, `RESTORE`) with `undone` flag | FK → `files(id) ON DELETE SET NULL`; index on `created_at`, `undone` |
| `recycle_bin` | Controlled trash records (`original_path`, `trash_path`, `restored`) | FK → `files(id) ON DELETE CASCADE`; index on `restored` |
| `priority_files` | Important files with `priority_level` (1–4) and notes | `UNIQUE(file_id)`, FK → `files(id) ON DELETE CASCADE`; index on `priority_level` |
| `project_bundles` | Virtual project collections | `UNIQUE(name)` |
| `project_bundle_files` | Many-to-many mapping of files into bundles (no disk moves) | `PRIMARY KEY(bundle_id, file_id)`, FKs → `project_bundles(id)`, `files(id)` |
| `organise_plans` / `organise_plan_items` | Previewed organisation plans awaiting explicit approval | FK → `organise_plans(id) ON DELETE CASCADE`, `files(id) ON DELETE CASCADE` |
| `cleanup_plans` / `cleanup_plan_items` | Previewed cleanup plans awaiting explicit approval | FK → `cleanup_plans(id) ON DELETE CASCADE`, `files(id) ON DELETE CASCADE` |
