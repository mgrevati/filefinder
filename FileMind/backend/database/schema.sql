-- FileMind SQLite3 Database Schema
-- Enables foreign key integrity and WAL concurrency mode
PRAGMA foreign_keys = ON;
PRAGMA journal_mode = WAL;

-- 1. User-approved directories for scanning & file operations
CREATE TABLE IF NOT EXISTS approved_roots (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    root_path   TEXT NOT NULL UNIQUE,
    label       TEXT NOT NULL DEFAULT '',
    created_at  INTEGER NOT NULL
);

-- 2. File Categories (pre-seeded canonical categories)
CREATE TABLE IF NOT EXISTS file_categories (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    name        TEXT NOT NULL UNIQUE,
    description TEXT NOT NULL DEFAULT ''
);

INSERT OR IGNORE INTO file_categories (id, name, description) VALUES
    (1, 'Documents',   'Text documents, spreadsheets, presentations, and markdown'),
    (2, 'PDFs',        'Portable Document Format files'),
    (3, 'Images',      'Raster and vector image files'),
    (4, 'Videos',      'Video recordings and media containers'),
    (5, 'Audio',       'Audio recordings and music files'),
    (6, 'Source Code', 'Programming source files, headers, scripts, and configs'),
    (7, 'Archives',    'Compressed archives and disk packages'),
    (8, 'Other Files', 'Unclassified or binary files');

-- 3. Master Indexed Files Table
CREATE TABLE IF NOT EXISTS files (
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    file_uid         TEXT NOT NULL UNIQUE,
    filename         TEXT NOT NULL,
    extension        TEXT NOT NULL DEFAULT '',
    path             TEXT NOT NULL UNIQUE,
    parent_dir       TEXT NOT NULL,
    size_bytes       INTEGER NOT NULL DEFAULT 0,
    category_id      INTEGER NOT NULL DEFAULT 8,
    created_at       INTEGER NOT NULL DEFAULT 0,
    modified_at      INTEGER NOT NULL DEFAULT 0,
    accessed_at      INTEGER NOT NULL DEFAULT 0,
    indexed_at       INTEGER NOT NULL DEFAULT 0,
    last_verified_at INTEGER NOT NULL DEFAULT 0,
    access_count     INTEGER NOT NULL DEFAULT 0,
    is_symlink       INTEGER NOT NULL DEFAULT 0,
    status           TEXT NOT NULL DEFAULT 'ACTIVE' CHECK (status IN ('ACTIVE', 'MISSING', 'TRASHED')),
    FOREIGN KEY (category_id) REFERENCES file_categories(id) ON UPDATE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_files_filename    ON files(filename);
CREATE INDEX IF NOT EXISTS idx_files_extension   ON files(extension);
CREATE INDEX IF NOT EXISTS idx_files_category    ON files(category_id);
CREATE INDEX IF NOT EXISTS idx_files_size        ON files(size_bytes);
CREATE INDEX IF NOT EXISTS idx_files_modified    ON files(modified_at);
CREATE INDEX IF NOT EXISTS idx_files_status      ON files(status);
CREATE INDEX IF NOT EXISTS idx_files_parent_dir  ON files(parent_dir);

-- 4. SHA-256 File Hashes (File DNA)
CREATE TABLE IF NOT EXISTS file_hashes (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    file_id     INTEGER NOT NULL UNIQUE,
    sha256_hash TEXT NOT NULL,
    hashed_at   INTEGER NOT NULL,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_file_hashes_sha256 ON file_hashes(sha256_hash);

-- 5. File Tags / Keywords
CREATE TABLE IF NOT EXISTS file_tags (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    file_id     INTEGER NOT NULL,
    tag         TEXT NOT NULL,
    source      TEXT NOT NULL DEFAULT 'AUTO',
    created_at  INTEGER NOT NULL,
    UNIQUE(file_id, tag),
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_file_tags_tag     ON file_tags(tag);
CREATE INDEX IF NOT EXISTS idx_file_tags_file_id ON file_tags(file_id);

-- 6. Extracted Searchable Text Content
CREATE TABLE IF NOT EXISTS extracted_content (
    id             INTEGER PRIMARY KEY AUTOINCREMENT,
    file_id        INTEGER NOT NULL UNIQUE,
    format         TEXT NOT NULL,
    content_text   TEXT NOT NULL,
    word_count     INTEGER NOT NULL DEFAULT 0,
    extracted_at   INTEGER NOT NULL,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_extracted_content_file ON extracted_content(file_id);

-- 7. File Relationships Graph Edges
CREATE TABLE IF NOT EXISTS file_relationships (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    source_file_id  INTEGER NOT NULL,
    target_file_id  INTEGER NOT NULL,
    relation_type   TEXT NOT NULL,
    weight          REAL NOT NULL DEFAULT 1.0,
    reason          TEXT NOT NULL DEFAULT '',
    updated_at      INTEGER NOT NULL,
    UNIQUE(source_file_id, target_file_id, relation_type),
    FOREIGN KEY (source_file_id) REFERENCES files(id) ON DELETE CASCADE,
    FOREIGN KEY (target_file_id) REFERENCES files(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_rel_source ON file_relationships(source_file_id);
CREATE INDEX IF NOT EXISTS idx_rel_target ON file_relationships(target_file_id);

-- 8. Scan History & Progress
CREATE TABLE IF NOT EXISTS scan_history (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    root_path       TEXT NOT NULL,
    status          TEXT NOT NULL DEFAULT 'RUNNING' CHECK (status IN ('IDLE', 'RUNNING', 'COMPLETED', 'FAILED')),
    files_scanned   INTEGER NOT NULL DEFAULT 0,
    files_added     INTEGER NOT NULL DEFAULT 0,
    files_updated   INTEGER NOT NULL DEFAULT 0,
    files_skipped   INTEGER NOT NULL DEFAULT 0,
    dirs_scanned    INTEGER NOT NULL DEFAULT 0,
    error_message   TEXT NOT NULL DEFAULT '',
    started_at      INTEGER NOT NULL,
    completed_at    INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_scan_history_started ON scan_history(started_at DESC);

-- 9. File Time Machine (Metadata Snapshots Only - NOT File Content Backups)
CREATE TABLE IF NOT EXISTS file_history (
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    file_id          INTEGER NOT NULL,
    event_type       TEXT NOT NULL,
    old_path         TEXT NOT NULL DEFAULT '',
    new_path         TEXT NOT NULL DEFAULT '',
    old_filename     TEXT NOT NULL DEFAULT '',
    new_filename     TEXT NOT NULL DEFAULT '',
    size_bytes       INTEGER NOT NULL DEFAULT 0,
    modified_at      INTEGER NOT NULL DEFAULT 0,
    sha256_hash      TEXT NOT NULL DEFAULT '',
    is_metadata_only INTEGER NOT NULL DEFAULT 1,
    note             TEXT NOT NULL DEFAULT 'Metadata snapshot (not a file content backup)',
    recorded_at      INTEGER NOT NULL,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_file_history_file ON file_history(file_id, recorded_at DESC);

-- 10. Reversible File Operations Log (Undo/Redo Journal)
CREATE TABLE IF NOT EXISTS file_operations (
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    batch_id         TEXT NOT NULL DEFAULT '',
    file_id          INTEGER,
    operation_type   TEXT NOT NULL CHECK (operation_type IN ('MOVE', 'ORGANISE', 'RENAME', 'TRASH', 'RESTORE')),
    original_path    TEXT NOT NULL,
    destination_path TEXT NOT NULL,
    undone           INTEGER NOT NULL DEFAULT 0,
    created_at       INTEGER NOT NULL,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE SET NULL
);

CREATE INDEX IF NOT EXISTS idx_file_ops_created ON file_operations(created_at DESC);
CREATE INDEX IF NOT EXISTS idx_file_ops_batch   ON file_operations(batch_id);

-- 11. Smart Recycle Bin
CREATE TABLE IF NOT EXISTS recycle_bin (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    file_id         INTEGER NOT NULL,
    original_path   TEXT NOT NULL,
    trash_path      TEXT NOT NULL UNIQUE,
    size_bytes      INTEGER NOT NULL DEFAULT 0,
    reason          TEXT NOT NULL DEFAULT '',
    deleted_at      INTEGER NOT NULL,
    restored        INTEGER NOT NULL DEFAULT 0,
    restored_at     INTEGER NOT NULL DEFAULT 0,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_recycle_bin_restored ON recycle_bin(restored);

-- 12. Priority Files
CREATE TABLE IF NOT EXISTS priority_files (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    file_id         INTEGER NOT NULL UNIQUE,
    priority_level  INTEGER NOT NULL DEFAULT 2 CHECK (priority_level BETWEEN 1 AND 4),
    note            TEXT NOT NULL DEFAULT '',
    updated_at      INTEGER NOT NULL,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_priority_level ON priority_files(priority_level DESC);

-- 13. Virtual Project Bundles
CREATE TABLE IF NOT EXISTS project_bundles (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    name            TEXT NOT NULL UNIQUE,
    description     TEXT NOT NULL DEFAULT '',
    topic_keywords  TEXT NOT NULL DEFAULT '',
    is_auto         INTEGER NOT NULL DEFAULT 0,
    created_at      INTEGER NOT NULL,
    updated_at      INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS project_bundle_files (
    bundle_id       INTEGER NOT NULL,
    file_id         INTEGER NOT NULL,
    added_at        INTEGER NOT NULL,
    PRIMARY KEY (bundle_id, file_id),
    FOREIGN KEY (bundle_id) REFERENCES project_bundles(id) ON DELETE CASCADE,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);

-- 14. Smart Folder Organiser Previews (Requires Explicit User Approval)
CREATE TABLE IF NOT EXISTS organise_plans (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    plan_uid        TEXT NOT NULL UNIQUE,
    target_root     TEXT NOT NULL,
    strategy        TEXT NOT NULL DEFAULT 'CATEGORY_DATE',
    status          TEXT NOT NULL DEFAULT 'PENDING' CHECK (status IN ('PENDING', 'EXECUTED', 'CANCELLED')),
    created_at      INTEGER NOT NULL,
    executed_at     INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS organise_plan_items (
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    plan_id          INTEGER NOT NULL,
    file_id          INTEGER NOT NULL,
    source_path      TEXT NOT NULL,
    destination_path TEXT NOT NULL,
    category_name    TEXT NOT NULL,
    executed         INTEGER NOT NULL DEFAULT 0,
    FOREIGN KEY (plan_id) REFERENCES organise_plans(id) ON DELETE CASCADE,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);

-- 15. Smart Storage Cleanup Simulator Previews (Requires Explicit User Approval)
CREATE TABLE IF NOT EXISTS cleanup_plans (
    id                   INTEGER PRIMARY KEY AUTOINCREMENT,
    plan_uid             TEXT NOT NULL UNIQUE,
    potential_savings    INTEGER NOT NULL DEFAULT 0,
    status               TEXT NOT NULL DEFAULT 'PENDING' CHECK (status IN ('PENDING', 'EXECUTED', 'CANCELLED')),
    created_at           INTEGER NOT NULL,
    executed_at          INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS cleanup_plan_items (
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    plan_id          INTEGER NOT NULL,
    file_id          INTEGER NOT NULL,
    file_path        TEXT NOT NULL,
    size_bytes       INTEGER NOT NULL DEFAULT 0,
    reason           TEXT NOT NULL,
    recommended_act  TEXT NOT NULL DEFAULT 'MOVE_TO_BIN',
    executed         INTEGER NOT NULL DEFAULT 0,
    FOREIGN KEY (plan_id) REFERENCES cleanup_plans(id) ON DELETE CASCADE,
    FOREIGN KEY (file_id) REFERENCES files(id) ON DELETE CASCADE
);
