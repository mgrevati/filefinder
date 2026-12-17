# filefinder — FileMind: Intelligent File Management & Knowledge Discovery System

**FileMind** (`filefinder`) is an intelligent file management and knowledge discovery backend written in **C11** with **SQLite3**, **OpenSSL SHA-256**, **libmicrohttpd**, and custom **Data Structures & Algorithms**, built to power a **React.js** frontend over a clean **REST/JSON** API.

Instead of relying solely on filenames and rigid manual folders, FileMind indexes metadata and document contents, detects exact file duplicates via cryptographic DNA, maps relationships across files using graphs, recovers files from partial memory clues, and protects user data with preview-before-execute workflows, undo/redo stacks, and a controlled Smart Recycle Bin.

---

## Key Features (16 Core Modules)

| # | Module | What It Does | Implementation |
|---|---|---|---|
| 1 | **File Scanner & Indexer** | Recursively walks user-approved directories via a task queue, skips unchanged files (size + `mtime`), tracks live scan status | [scanner.c](FileMind/backend/src/services/scanner.c) |
| 2 | **Smart Universal Search** | Filter by filename, extension, keyword, category, size range, and modification dates; Trie filename autocomplete + Hash Table lookup | [search.c](FileMind/backend/src/services/search.c) |
| 3 | **Automatic File Categorisation** | Classifies into 8 categories (`Documents`, `PDFs`, `Images`, `Videos`, `Audio`, `Source Code`, `Archives`, `Other Files`) using magic-byte signatures & extensions | [categorisation.c](FileMind/backend/src/services/categorisation.c) |
| 4 | **File DNA (Duplicate Detection)** | Streaming 64 KB OpenSSL `EVP_sha256()` hashing, exact duplicate grouping, and storage savings calculation (never auto-deletes) | [hashing.c](FileMind/backend/src/services/hashing.c) |
| 5 | **Smart Folder Organiser** | Recommends `Category/YYYY-MM` or `Category/ext` layouts, generates a non-destructive preview, and executes only after `approved: true` | [organiser.c](FileMind/backend/src/services/organiser.c) |
| 6 | **Storage Intelligence Dashboard** | Total files/bytes, category breakdowns, duplicate savings, Max-Heap largest files, recently modified & frequently accessed files | [storage.c](FileMind/backend/src/services/storage.c) |
| 7 | **Content-Based Search** | Extracts & searches text inside plain-text, source code, and PDF files while rejecting binary payloads; extensible extractor registry | [content_search.c](FileMind/backend/src/services/content_search.c) |
| 8 | **Related File Discovery** | Builds a weighted similarity graph from shared tags, folders/categories, and project bundles; explores via **BFS** and **DFS** | [relationships.c](FileMind/backend/src/services/relationships.c) |
| 9 | **Lost Context Recovery** | Multi-factor relevance scoring using Levenshtein fuzzy filename matching, keywords, type, approximate size, date range, and topic | [recovery.c](FileMind/backend/src/services/recovery.c) |
| 10 | **File Time Machine** | Chronological metadata snapshots (`CREATED`, `MODIFIED`, `MOVED`, `DELETED`, `RESTORED`, `MISSING`) clearly marked as metadata history | [history.c](FileMind/backend/src/services/history.c) |
| 11 | **Undo / Redo Engine** | Stack-backed reversal and re-application of file operations (`MOVE`, `ORGANISE`, `TRASH`) with path & existence validation | [operations.c](FileMind/backend/src/services/operations.c) |
| 12 | **Smart Recycle Bin** | Controlled `.filemind_trash/` quarantine, conflict detection on restore, and permanent purge only with explicit `confirm: true` | [recycle_bin.c](FileMind/backend/src/services/recycle_bin.c) |
| 13 | **Priority File Management** | Priority levels (`1` Low – `4` Critical) ordered via Max-Heap alongside access count tracking | [priority.c](FileMind/backend/src/services/priority.c) |
| 14 | **Missing File Detector** | Verifies indexed paths against disk, marks missing files without losing historical metadata, and detects reappearances | [missing.c](FileMind/backend/src/services/missing.c) |
| 15 | **Project Bundle Generator** | Groups related files into virtual collections stored in SQLite (manual or auto-generated) without moving original files | [project_bundle.c](FileMind/backend/src/services/project_bundle.c) |
| 16 | **Storage Cleanup Simulator** | Estimates reclaimable space from duplicates & large files, produces an itemized preview, and moves approved duplicates to the Recycle Bin | [cleanup.c](FileMind/backend/src/services/cleanup.c) |

---

## Architecture & Data Structures

The backend follows a modular **MVC-inspired architecture** detailed in [ARCHITECTURE.md](FileMind/backend/docs/ARCHITECTURE.md):

- **Routes & Server** (`src/routes/`): `libmicrohttpd` HTTP daemon with CORS headers + HTTP-independent router dispatch.
- **Controllers** (`src/controllers/`): Input validation, JSON response envelopes (`{"success", "message", "data" | "error"}`), and HTTP status codes.
- **Services** (`src/services/`): Core indexing, hashing, search, graph discovery, recovery, organisation, and cleanup logic.
- **Models & Database** (`src/models/`, `src/database/`): SQLite3 parameterized prepared statements backed by [schema.sql](FileMind/backend/database/schema.sql) (18 tables + indexes).
- **Custom Data Structures** (`src/datastructures/`):
  - Dynamic Array + Binary Search (`dsa_array.c`)
  - Singly & Doubly Linked Lists (`dsa_list.c`)
  - LIFO Stack (`dsa_stack.c`) & FIFO Queue (`dsa_queue.c`)
  - Separate-Chaining Hash Table (`dsa_hashtable.c`)
  - Prefix Trie (`dsa_trie.c`)
  - Self-Balancing AVL Tree (`dsa_avl.c`)
  - Min/Max Binary Heap (`dsa_heap.c`)
  - Weighted Adjacency-List Graph with BFS & DFS (`dsa_graph.c`)
- **Utilities & Security** (`src/utils/`): Cross-platform filesystem abstraction, path-traversal prevention, approved-root enforcement, pure C11 JSON parser/builder, and structured logging.

---

## Project Layout

```text
filefinder/
├── README.md
├── .gitignore
└── FileMind/
    └── backend/
        ├── docs/ARCHITECTURE.md       # Detailed architecture & ER design
        ├── database/schema.sql        # SQLite3 schema (18 tables, indexes, FKs)
        ├── include/                   # 32 modular C11 headers
        ├── src/
        │   ├── main.c                 # CLI flags, signal handling, server startup
        │   ├── database/              # SQLite connection, transactions, approved roots
        │   ├── models/                # Prepared-statement CRUD & JSON serialization
        │   ├── datastructures/        # 9 custom C DSA modules
        │   ├── services/              # All 16 FileMind service modules
        │   ├── controllers/           # File, Intelligence & Operations controllers
        │   ├── routes/                # Router dispatch & libmicrohttpd CORS server
        │   └── utils/                 # Platform FS, JSON, logging & safe strings
        ├── tests/
        │   ├── test_runner.c          # Automated C unit & integration test suite
        │   └── sample_files/          # Sample TXT, PDF, duplicate & C files
        ├── logs/
        ├── Makefile
        └── README.md                  # Full API reference, React examples & setup
```

---

## Quick Start

### Prerequisites
- `gcc` (C11) & `make`
- `sqlite3` (`libsqlite3-dev`)
- `openssl` (`libssl-dev` / `libcrypto`)
- `libmicrohttpd` (`libmicrohttpd-dev`)

On Windows, install these via **MSYS2 (UCRT64)**:
```bash
pacman -S mingw-w64-ucrt-x86_64-gcc make mingw-w64-ucrt-x86_64-sqlite3 mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-libmicrohttpd
```

### Build, Test & Run
```bash
cd FileMind/backend
make init-db   # Creates database/filemind.db from database/schema.sql
make           # Compiles bin/filemind_server
make test      # Compiles and runs the C test suite
make run       # Starts the REST API on http://127.0.0.1:8080
```

See [FileMind/backend/README.md](FileMind/backend/README.md) for the complete REST endpoint reference, React.js `fetch`/Axios client snippets, and troubleshooting guide.

---

## Safety Guarantees

- **Approved Directories Only**: Scans and file moves are restricted to directories explicitly registered in `approved_roots`, with canonical path checking and symlink-escape protection.
- **Preview Before Execution**: Smart Folder Organiser and Storage Cleanup Simulator generate database-backed previews first and refuse execution without `"approved": true`.
- **Non-Destructive Defaults**: Duplicates are never auto-deleted, and deletions route to the reversible Smart Recycle Bin unless permanent purge is explicitly confirmed (`confirm=true`).
