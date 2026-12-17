# FileMind C Backend (Phases 1–9 Complete Guide)

FileMind is a modular **C11** intelligent file management and knowledge discovery backend powered by **SQLite3**, **OpenSSL SHA-256**, **libmicrohttpd**, custom **Data Structures & Algorithms**, and a **REST/JSON** interface designed for **React.js**.

---

## 1. Dependencies & Installation

| Dependency | Purpose | Ubuntu / Debian | macOS (Homebrew) | Windows (MSYS2 / MinGW-w64) |
|---|---|---|---|---|
| `gcc` & `make` | C11 compilation | `sudo apt install build-essential` | `xcode-select --install` | `pacman -S mingw-w64-ucrt-x86_64-gcc make` |
| `sqlite3` (`libsqlite3-dev`) | Embedded relational DB | `sudo apt install sqlite3 libsqlite3-dev` | `brew install sqlite` | `pacman -S mingw-w64-ucrt-x86_64-sqlite3` |
| `openssl` (`libssl-dev`) | Streaming EVP SHA-256 | `sudo apt install libssl-dev` | `brew install openssl` | `pacman -S mingw-w64-ucrt-x86_64-openssl` |
| `libmicrohttpd` | Embedded REST HTTP server | `sudo apt install libmicrohttpd-dev` | `brew install libmicrohttpd` | `pacman -S mingw-w64-ucrt-x86_64-libmicrohttpd` |

> **Windows Note:** Open the **MSYS2 UCRT64** shell (or ensure `ucrt64\bin` is on your `PATH`), then run `make` and `make test`.

---

## 2. Compilation, Database Setup & Execution (Phase 9)

```bash
cd FileMind/backend

# 1. Initialize SQLite database (also performed automatically on server startup)
make init-db

# 2. Build the REST API server
make

# 3. Run the automated C test suite
make test

# 4. Start the backend server on http://127.0.0.1:8080
make run
```

### Direct GCC Compilation (without Make)
```bash
gcc -std=c11 -Wall -Wextra -O2 -Iinclude \
  src/main.c src/database/*.c src/models/*.c src/datastructures/*.c \
  src/services/*.c src/controllers/*.c src/routes/*.c src/utils/*.c \
  -o bin/filemind_server -lsqlite3 -lcrypto -lmicrohttpd -lm
```

---

## 3. REST API Documentation & CORS Configuration (Phase 8)

### CORS Configuration
Every response from `src/routes/api_server.c` automatically sets:
- `Access-Control-Allow-Origin: *`
- `Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS`
- `Access-Control-Allow-Headers: Content-Type, Authorization`
- `Content-Type: application/json; charset=utf-8`

Preflight `OPTIONS` requests return `204 No Content`.

### Consistent JSON Envelopes
- **Success**:
  ```json
  { "success": true, "message": "...", "data": { ... } }
  ```
- **Error**:
  ```json
  { "success": false, "message": "...", "error": "..." }
  ```

### Complete Endpoint Reference

| Method | Endpoint | Description |
|---|---|---|
| `GET` | `/api/health` | Service health & in-memory index count |
| `GET` | `/api/roots` | List approved root directories |
| `POST` | `/api/roots` | Register an approved directory (`{"root_path":"...","label":"..."}`) |
| `POST` | `/api/scan` | Scan a directory (`{"path":"...","approve":true,"compute_hashes":true,"extract_content":true}`) |
| `GET` | `/api/scan/status` | Retrieve latest scan progress & counts |
| `GET` | `/api/files` | List indexed files (`?status=ACTIVE&category=PDFs&limit=50&offset=0`) |
| `GET` | `/api/files/:id` | Get file metadata, tags & increment access count |
| `DELETE` | `/api/files/:id` | Move file to Smart Recycle Bin (non-destructive) |
| `GET` | `/api/search` | Universal filtered search (`?filename=&extension=&keyword=&category=&min_size=&max_size=&modified_after=&modified_before=`) |
| `GET` | `/api/search/suggestions` | Trie filename autocomplete (`?prefix=rep&limit=10`) |
| `GET` | `/api/content/search` | Search inside extracted text/PDF contents (`?q=architecture`) |
| `GET` | `/api/duplicates` | Duplicate DNA groups & potential savings |
| `GET` | `/api/categories` | Category-wise file counts & storage usage |
| `GET` | `/api/storage/dashboard` | Full Storage Intelligence Dashboard |
| `GET` | `/api/storage/largest` | Top-N largest files (`?limit=20`) |
| `GET` | `/api/files/:id/related` | Graph discovery (`?mode=BFS\|DFS&depth=2`) |
| `POST` | `/api/recovery/context` | Lost Context Recovery ranked search |
| `GET` | `/api/history` | Global File Time Machine metadata timeline |
| `GET` | `/api/history/:id` | File-specific metadata timeline |
| `POST` | `/api/organiser/preview` | Preview folder organisation (`{"target_root":"...","strategy":"CATEGORY_DATE"}`) |
| `POST` | `/api/organiser/execute` | Execute approved plan (`{"plan_uid":"...","approved":true}`) |
| `POST` | `/api/operations/undo` | Undo last file operation via Stack |
| `POST` | `/api/operations/redo` | Redo undone operation via Stack |
| `GET` | `/api/recycle-bin` | List files in Smart Recycle Bin |
| `POST` | `/api/recycle-bin/restore` | Restore item (`{"bin_id":1,"rename_on_conflict":false}`) |
| `DELETE` | `/api/recycle-bin/:id` | Permanent purge (`?confirm=true` required) |
| `POST` | `/api/files/:id/priority` | Set file priority (`{"priority_level":4,"note":"Critical"}`) |
| `GET` | `/api/files/priority` | List priority files ordered via Max-Heap |
| `GET` | `/api/files/missing` | Detect missing files on disk & preserve metadata |
| `POST` | `/api/project-bundles` | Create virtual project bundle |
| `GET` | `/api/project-bundles` | List project bundles |
| `GET` | `/api/project-bundles/:id` | Get bundle details & files |
| `POST` | `/api/project-bundles/:id/files` | Add file to bundle (`{"file_id":1}`) |
| `DELETE` | `/api/project-bundles/:id/files/:file_id` | Remove file from bundle |
| `POST` | `/api/project-bundles/auto-generate` | Auto-generate virtual bundles |
| `POST` | `/api/cleanup/preview` | Simulate storage cleanup (`{"large_threshold_bytes":10485760}`) |
| `POST` | `/api/cleanup/execute` | Execute approved cleanup (`{"plan_uid":"...","approved":true}`) |

---

## 4. React.js Integration Examples

```javascript
// src/api/filemindClient.js
const API_BASE = "http://127.0.0.1:8080/api";

export async function scanDirectory(path) {
  const res = await fetch(`${API_BASE}/scan`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ path, approve: true, compute_hashes: true, extract_content: true }),
  });
  return res.json();
}

export async function autocompleteFiles(prefix) {
  const res = await fetch(`${API_BASE}/search/suggestions?prefix=${encodeURIComponent(prefix)}`);
  return res.json();
}

export async function previewAndExecuteOrganiser(targetRoot, approved = false) {
  const preview = await fetch(`${API_BASE}/organiser/preview`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ target_root: targetRoot, strategy: "CATEGORY_DATE" }),
  }).then((r) => r.json());

  if (!approved || !preview.success) return preview;

  return fetch(`${API_BASE}/organiser/execute`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ plan_uid: preview.data.plan_uid, approved: true }),
  }).then((r) => r.json());
}
```

With **Axios**:
```javascript
import axios from "axios";

const api = axios.create({ baseURL: "http://127.0.0.1:8080/api" });

export const getDashboard = () => api.get("/storage/dashboard").then((r) => r.data);
export const recoverContext = (criteria) => api.post("/recovery/context", criteria).then((r) => r.data);
export const undoLastOp = () => api.post("/operations/undo").then((r) => r.data);
```

---

## 5. Troubleshooting Guide

- **`microhttpd.h: No such file or directory`**: Install `libmicrohttpd-dev` (Linux), `libmicrohttpd` (macOS), or `mingw-w64-ucrt-x86_64-libmicrohttpd` (MSYS2).
- **`openssl/evp.h` missing on macOS**: Pass `-I$(brew --prefix openssl)/include -L$(brew --prefix openssl)/lib` to `CFLAGS` / `LDFLAGS`.
- **`Directory is not in approved_roots` (403)**: Register the folder first via `POST /api/roots` or pass `"approve": true` to `POST /api/scan`.
- **`Explicit user approval required` (400)**: Both `/api/organiser/execute` and `/api/cleanup/execute` require `"approved": true`, and `DELETE /api/recycle-bin/:id` requires `confirm=true`.
- **Conflict on Restore (409)**: Pass `"rename_on_conflict": true` to `POST /api/recycle-bin/restore` to restore alongside the existing file safely.
