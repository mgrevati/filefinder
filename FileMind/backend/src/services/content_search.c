#include "content_search.h"
#include "json_utils.h"
#include "platform.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CONTENT_BYTES (2 * 1024 * 1024)
#define MAX_CUSTOM_EXTRACTORS 32

typedef struct {
    char                 ext[32];
    char                 format_name[32];
    FmContentExtractorFn fn;
} CustomExtractorEntry;

static CustomExtractorEntry g_extractors[MAX_CUSTOM_EXTRACTORS];
static size_t               g_extractor_count = 0;

void fm_content_results_init(FmContentSearchResults *res) {
    if (!res) return;
    res->items = NULL;
    res->count = 0;
    res->cap = 0;
}

void fm_content_results_free(FmContentSearchResults *res) {
    if (!res) return;
    fm_free((void **)&res->items);
    res->count = 0;
    res->cap = 0;
}

bool fm_content_register_extractor(const char *extension, const char *format_name,
                                   FmContentExtractorFn fn) {
    if (!extension || !format_name || !fn || g_extractor_count >= MAX_CUSTOM_EXTRACTORS) {
        return false;
    }
    fm_strlcpy(g_extractors[g_extractor_count].ext, extension, sizeof(g_extractors[0].ext));
    fm_strtolower(g_extractors[g_extractor_count].ext);
    fm_strlcpy(g_extractors[g_extractor_count].format_name, format_name,
               sizeof(g_extractors[0].format_name));
    g_extractors[g_extractor_count].fn = fn;
    g_extractor_count++;
    return true;
}

static bool is_buffer_readable_text(const unsigned char *buf, size_t len) {
    if (len == 0) return true;
    size_t check_len = len > 4096 ? 4096 : len;
    size_t non_printable = 0;
    for (size_t i = 0; i < check_len; i++) {
        unsigned char c = buf[i];
        if (c == 0) return false; /* Binary NUL byte rejected */
        if (c < 0x20 && c != '\n' && c != '\r' && c != '\t') {
            non_printable++;
        }
    }
    return (non_printable * 20) <= check_len; /* <= 5% control chars */
}

static bool extract_plain_text(const char *path, FmStrBuf *out_text) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0) {
        fclose(fp);
        return false;
    }
    size_t to_read = (size_t)sz;
    if (to_read > MAX_CONTENT_BYTES) to_read = MAX_CONTENT_BYTES;

    unsigned char *buf = (unsigned char *)fm_malloc(to_read + 1);
    if (!buf) {
        fclose(fp);
        return false;
    }
    size_t rd = fread(buf, 1, to_read, fp);
    fclose(fp);
    buf[rd] = '\0';

    if (!is_buffer_readable_text(buf, rd)) {
        fm_free((void **)&buf);
        return false;
    }

    bool ok = fm_strbuf_append_n(out_text, (const char *)buf, rd);
    fm_free((void **)&buf);
    return ok;
}

/* Safe PDF text extractor: reads uncompressed text objects BT..ET & literal (...) strings */
static bool extract_pdf_text(const char *path, FmStrBuf *out_text) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 5) { fclose(fp); return false; }

    size_t to_read = (size_t)sz;
    if (to_read > MAX_CONTENT_BYTES) to_read = MAX_CONTENT_BYTES;

    unsigned char *buf = (unsigned char *)fm_malloc(to_read + 1);
    if (!buf) { fclose(fp); return false; }
    size_t rd = fread(buf, 1, to_read, fp);
    fclose(fp);
    buf[rd] = '\0';

    if (rd < 5 || memcmp(buf, "%PDF-", 5) != 0) {
        fm_free((void **)&buf);
        return false;
    }

    bool in_text_block = false;
    for (size_t i = 0; i < rd; i++) {
        if (!in_text_block && i + 2 < rd && buf[i] == 'B' && buf[i + 1] == 'T' &&
            (i == 0 || isspace(buf[i - 1])) && isspace(buf[i + 2])) {
            in_text_block = true;
            i += 2;
            continue;
        }
        if (in_text_block && i + 2 <= rd && buf[i] == 'E' && buf[i + 1] == 'T' &&
            (i == 0 || isspace(buf[i - 1])) && (i + 2 == rd || isspace(buf[i + 2]))) {
            in_text_block = false;
            fm_strbuf_append_char(out_text, '\n');
            i += 2;
            continue;
        }
        if (in_text_block && buf[i] == '(') {
            i++;
            int paren_depth = 1;
            size_t start_len = out_text->len;
            while (i < rd && paren_depth > 0) {
                unsigned char c = buf[i];
                if (c == '\\' && i + 1 < rd) {
                    i++;
                    unsigned char esc = buf[i];
                    if (esc == 'n') fm_strbuf_append_char(out_text, '\n');
                    else if (esc == 'r') fm_strbuf_append_char(out_text, ' ');
                    else if (esc == 't') fm_strbuf_append_char(out_text, ' ');
                    else if (isprint(esc)) fm_strbuf_append_char(out_text, (char)esc);
                } else if (c == '(') {
                    paren_depth++;
                    fm_strbuf_append_char(out_text, '(');
                } else if (c == ')') {
                    paren_depth--;
                    if (paren_depth > 0) fm_strbuf_append_char(out_text, ')');
                } else if (isprint(c)) {
                    fm_strbuf_append_char(out_text, (char)c);
                }
                i++;
            }
            if (out_text->len > start_len) {
                fm_strbuf_append_char(out_text, ' ');
            }
        }
    }

    fm_free((void **)&buf);
    return out_text->len > 0;
}

static bool is_plain_text_ext(const char *ext) {
    if (!ext || ext[0] == '\0') return false;
    static const char *exts[] = {
        "txt", "md", "markdown", "csv", "log", "json", "xml", "yaml", "yml",
        "c", "h", "cpp", "hpp", "py", "js", "jsx", "ts", "tsx", "html", "css",
        "sql", "sh", "ps1", "ini", "cfg", "conf", "tex", "rtf", NULL
    };
    for (size_t i = 0; exts[i] != NULL; i++) {
        if (fm_strcasecmp(ext, exts[i]) == 0) return true;
    }
    return false;
}

static int64_t count_words(const char *text) {
    if (!text) return 0;
    int64_t words = 0;
    bool in_word = false;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (isalnum(*p)) {
            if (!in_word) { words++; in_word = true; }
        } else {
            in_word = false;
        }
    }
    return words;
}

bool fm_content_index_file(FmDatabase *db, int64_t file_id, const char *path, const char *extension) {
    if (!db || !db->conn || file_id <= 0 || !path) return false;

    char ext[32] = {0};
    if (extension && extension[0]) {
        fm_strlcpy(ext, extension, sizeof(ext));
        fm_strtolower(ext);
    } else {
        fm_extract_extension(path, ext, sizeof(ext));
    }

    FmStrBuf text;
    if (!fm_strbuf_init(&text, 512)) return false;

    char format[32] = {0};
    bool extracted = false;

    for (size_t i = 0; i < g_extractor_count; i++) {
        if (strcmp(g_extractors[i].ext, ext) == 0) {
            fm_strlcpy(format, g_extractors[i].format_name, sizeof(format));
            extracted = g_extractors[i].fn(path, &text);
            break;
        }
    }

    if (!extracted) {
        if (strcmp(ext, "pdf") == 0) {
            fm_strlcpy(format, "PDF", sizeof(format));
            extracted = extract_pdf_text(path, &text);
        } else if (is_plain_text_ext(ext)) {
            fm_strlcpy(format, "TEXT", sizeof(format));
            extracted = extract_plain_text(path, &text);
        }
    }

    if (!extracted || text.len == 0) {
        fm_strbuf_free(&text);
        return false;
    }

    int64_t wc = count_words(text.data);
    const char *sql =
        "INSERT INTO extracted_content (file_id, format, content_text, word_count, extracted_at) "
        "VALUES (?, ?, ?, ?, ?) "
        "ON CONFLICT(file_id) DO UPDATE SET format = excluded.format, "
        "content_text = excluded.content_text, word_count = excluded.word_count, "
        "extracted_at = excluded.extracted_at;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) {
        fm_strbuf_free(&text);
        return false;
    }
    sqlite3_bind_int64(stmt, 1, file_id);
    sqlite3_bind_text(stmt, 2, format, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, text.data, (int)text.len, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 4, wc);
    sqlite3_bind_int64(stmt, 5, fm_platform_now_sec());
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    fm_strbuf_free(&text);
    return rc == SQLITE_DONE;
}

static void build_snippet(const char *content, const char *query, char *out_snip, size_t out_size) {
    if (!content || !out_snip || out_size == 0) return;
    out_snip[0] = '\0';
    const char *hit = query && query[0] ? fm_strcasestr(content, query) : content;
    if (!hit) hit = content;

    size_t offset = (size_t)(hit - content);
    size_t start = offset > 60 ? offset - 60 : 0;
    size_t copy_len = out_size - 1;
    if (copy_len > 240) copy_len = 240;

    size_t j = 0;
    if (start > 0 && j + 3 < out_size) {
        out_snip[j++] = '.'; out_snip[j++] = '.'; out_snip[j++] = '.';
    }
    for (size_t i = start; content[i] != '\0' && j + 1 < copy_len; i++) {
        char c = content[i];
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        out_snip[j++] = c;
    }
    out_snip[j] = '\0';
}

bool fm_content_search(FmDatabase *db, const char *query, int limit, FmContentSearchResults *out_res) {
    if (!db || !db->conn || !query || query[0] == '\0' || !out_res) return false;
    if (limit <= 0) limit = 50;

    const char *sql =
        "SELECT f.id, f.file_uid, f.filename, f.extension, f.path, f.parent_dir, "
        "f.size_bytes, f.category_id, COALESCE(c.name, 'Other Files'), f.created_at, "
        "f.modified_at, f.accessed_at, f.indexed_at, f.last_verified_at, "
        "f.access_count, f.is_symlink, f.status, COALESCE(h.sha256_hash, ''), "
        "ec.format, ec.word_count, ec.content_text "
        "FROM extracted_content ec "
        "JOIN files f ON ec.file_id = f.id "
        "LEFT JOIN file_categories c ON f.category_id = c.id "
        "LEFT JOIN file_hashes h ON f.id = h.file_id "
        "WHERE f.status = 'ACTIVE' AND ec.content_text LIKE ? COLLATE NOCASE "
        "ORDER BY f.modified_at DESC LIMIT ?;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;

    char like_q[260];
    snprintf(like_q, sizeof(like_q), "%%%s%%", query);
    sqlite3_bind_text(stmt, 1, like_q, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, limit);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        if (out_res->count == out_res->cap) {
            size_t ncap = out_res->cap == 0 ? 16 : out_res->cap * 2;
            FmContentSearchHit *nh = (FmContentSearchHit *)fm_realloc(
                out_res->items, ncap * sizeof(FmContentSearchHit));
            if (!nh) break;
            out_res->items = nh;
            out_res->cap = ncap;
        }
        FmContentSearchHit *hit = &out_res->items[out_res->count];
        memset(hit, 0, sizeof(*hit));
        hit->file.id = sqlite3_column_int64(stmt, 0);
        fm_strlcpy(hit->file.file_uid, (const char *)sqlite3_column_text(stmt, 1), sizeof(hit->file.file_uid));
        fm_strlcpy(hit->file.filename, (const char *)sqlite3_column_text(stmt, 2), sizeof(hit->file.filename));
        fm_strlcpy(hit->file.extension, (const char *)sqlite3_column_text(stmt, 3), sizeof(hit->file.extension));
        fm_strlcpy(hit->file.path, (const char *)sqlite3_column_text(stmt, 4), sizeof(hit->file.path));
        fm_strlcpy(hit->file.parent_dir, (const char *)sqlite3_column_text(stmt, 5), sizeof(hit->file.parent_dir));
        hit->file.size_bytes = sqlite3_column_int64(stmt, 6);
        hit->file.category_id = sqlite3_column_int(stmt, 7);
        fm_strlcpy(hit->file.category_name, (const char *)sqlite3_column_text(stmt, 8), sizeof(hit->file.category_name));
        hit->file.created_at = sqlite3_column_int64(stmt, 9);
        hit->file.modified_at = sqlite3_column_int64(stmt, 10);
        hit->file.accessed_at = sqlite3_column_int64(stmt, 11);
        hit->file.indexed_at = sqlite3_column_int64(stmt, 12);
        hit->file.last_verified_at = sqlite3_column_int64(stmt, 13);
        hit->file.access_count = sqlite3_column_int64(stmt, 14);
        hit->file.is_symlink = sqlite3_column_int(stmt, 15) != 0;
        fm_strlcpy(hit->file.status, (const char *)sqlite3_column_text(stmt, 16), sizeof(hit->file.status));
        fm_strlcpy(hit->file.sha256_hash, (const char *)sqlite3_column_text(stmt, 17), sizeof(hit->file.sha256_hash));

        fm_strlcpy(hit->format, (const char *)sqlite3_column_text(stmt, 18), sizeof(hit->format));
        hit->word_count = sqlite3_column_int64(stmt, 19);
        const char *txt = (const char *)sqlite3_column_text(stmt, 20);
        build_snippet(txt, query, hit->snippet, sizeof(hit->snippet));
        out_res->count++;
    }
    sqlite3_finalize(stmt);
    return true;
}

bool fm_content_results_to_json(const FmContentSearchResults *res, FmStrBuf *sb) {
    if (!res || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "total", (int64_t)res->count, true);
    fm_strbuf_append(sb, "\"results\":[");
    for (size_t i = 0; i < res->count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_strbuf_append(sb, "\"file\":");
        fm_model_file_to_json(&res->items[i].file, sb);
        fm_strbuf_append_char(sb, ',');
        fm_json_kv_str(sb, "format", res->items[i].format, true);
        fm_json_kv_i64(sb, "word_count", res->items[i].word_count, true);
        fm_json_kv_str(sb, "snippet", res->items[i].snippet, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
