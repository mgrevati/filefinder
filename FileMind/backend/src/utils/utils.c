#define _POSIX_C_SOURCE 200809L
#include "utils.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE      *g_log_fp    = NULL;
static FmLogLevel g_log_level = FM_LOG_INFO;
static uint64_t   g_uid_seq   = 0;

bool fm_log_init(const char *log_file_path, FmLogLevel min_level) {
    g_log_level = min_level;
    if (g_log_fp) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
    if (log_file_path && log_file_path[0] != '\0') {
        g_log_fp = fopen(log_file_path, "a");
        if (!g_log_fp) {
            fprintf(stderr, "[WARN] Unable to open log file: %s\n", log_file_path);
            return false;
        }
    }
    return true;
}

void fm_log_close(void) {
    if (g_log_fp) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
}

void fm_log_msg(FmLogLevel level, const char *module, const char *fmt, ...) {
    if (level < g_log_level || !fmt) return;

    static const char *labels[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    time_t now = time(NULL);
    struct tm tm_buf;
#ifdef _WIN32
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);

    const char *mod = module ? module : "CORE";
    va_list args;

    if (g_log_fp) {
        fprintf(g_log_fp, "[%s] [%s] [%s] ", ts, labels[level], mod);
        va_start(args, fmt);
        vfprintf(g_log_fp, fmt, args);
        va_end(args);
        fprintf(g_log_fp, "\n");
        fflush(g_log_fp);
    }

    if (level >= FM_LOG_WARN) {
        fprintf(stderr, "[%s] [%s] [%s] ", ts, labels[level], mod);
        va_start(args, fmt);
        vfprintf(stderr, fmt, args);
        va_end(args);
        fprintf(stderr, "\n");
    }
}

void *fm_malloc(size_t size) {
    if (size == 0) size = 1;
    void *ptr = malloc(size);
    if (!ptr) {
        FM_LOGE("MEM", "malloc failed for %zu bytes", size);
    }
    return ptr;
}

void *fm_calloc(size_t count, size_t size) {
    if (count == 0) count = 1;
    if (size == 0) size = 1;
    void *ptr = calloc(count, size);
    if (!ptr) {
        FM_LOGE("MEM", "calloc failed for %zu x %zu bytes", count, size);
    }
    return ptr;
}

void *fm_realloc(void *ptr, size_t size) {
    if (size == 0) size = 1;
    void *new_ptr = realloc(ptr, size);
    if (!new_ptr) {
        FM_LOGE("MEM", "realloc failed for %zu bytes", size);
    }
    return new_ptr;
}

char *fm_strdup(const char *str) {
    if (!str) return NULL;
    size_t len = strlen(str);
    char *copy = (char *)fm_malloc(len + 1);
    if (!copy) return NULL;
    memcpy(copy, str, len + 1);
    return copy;
}

char *fm_strndup(const char *str, size_t n) {
    if (!str) return NULL;
    size_t len = 0;
    while (len < n && str[len] != '\0') {
        len++;
    }
    char *copy = (char *)fm_malloc(len + 1);
    if (!copy) return NULL;
    memcpy(copy, str, len);
    copy[len] = '\0';
    return copy;
}

void fm_free(void **ptr) {
    if (ptr && *ptr) {
        free(*ptr);
        *ptr = NULL;
    }
}

void fm_strlcpy(char *dst, const char *src, size_t dst_size) {
    if (!dst || dst_size == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    while (i + 1 < dst_size && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

void fm_strlcat(char *dst, const char *src, size_t dst_size) {
    if (!dst || !src || dst_size == 0) return;
    size_t dlen = strlen(dst);
    if (dlen >= dst_size) return;
    fm_strlcpy(dst + dlen, src, dst_size - dlen);
}

int fm_strcasecmp(const char *a, const char *b) {
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int fm_strncasecmp(const char *a, const char *b, size_t n) {
    if (n == 0) return 0;
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    for (size_t i = 0; i < n; i++) {
        int ca = tolower((unsigned char)a[i]);
        int cb = tolower((unsigned char)b[i]);
        if (ca != cb || a[i] == '\0' || b[i] == '\0') {
            return ca - cb;
        }
    }
    return 0;
}

char *fm_strcasestr(const char *haystack, const char *needle) {
    if (!haystack || !needle) return NULL;
    if (*needle == '\0') return (char *)haystack;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; p++) {
        if (fm_strncasecmp(p, needle, nlen) == 0) {
            return (char *)p;
        }
    }
    return NULL;
}

void fm_strtolower(char *str) {
    if (!str) return;
    for (; *str; str++) {
        *str = (char)tolower((unsigned char)*str);
    }
}

void fm_trim(char *str) {
    if (!str || *str == '\0') return;
    char *start = str;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }
    if (start != str) {
        memmove(str, start, strlen(start) + 1);
    }
    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }
}

bool fm_str_is_empty(const char *str) {
    if (!str) return true;
    while (*str) {
        if (!isspace((unsigned char)*str)) return false;
        str++;
    }
    return true;
}

size_t fm_levenshtein(const char *s1, const char *s2) {
    if (!s1) s1 = "";
    if (!s2) s2 = "";
    size_t m = strlen(s1);
    size_t n = strlen(s2);
    if (m == 0) return n;
    if (n == 0) return m;
    if (m > 256) m = 256;
    if (n > 256) n = 256;

    size_t *prev = (size_t *)fm_calloc(n + 1, sizeof(size_t));
    size_t *curr = (size_t *)fm_calloc(n + 1, sizeof(size_t));
    if (!prev || !curr) {
        fm_free((void **)&prev);
        fm_free((void **)&curr);
        return m > n ? m : n;
    }

    for (size_t j = 0; j <= n; j++) prev[j] = j;

    for (size_t i = 1; i <= m; i++) {
        curr[0] = i;
        int c1 = tolower((unsigned char)s1[i - 1]);
        for (size_t j = 1; j <= n; j++) {
            int c2 = tolower((unsigned char)s2[j - 1]);
            size_t cost = (c1 == c2) ? 0 : 1;
            size_t del = prev[j] + 1;
            size_t ins = curr[j - 1] + 1;
            size_t sub = prev[j - 1] + cost;
            size_t min_v = del < ins ? del : ins;
            if (sub < min_v) min_v = sub;
            curr[j] = min_v;
        }
        memcpy(prev, curr, (n + 1) * sizeof(size_t));
    }

    size_t res = prev[n];
    fm_free((void **)&prev);
    fm_free((void **)&curr);
    return res;
}

bool fm_extract_filename(const char *path, char *out_name, size_t out_size) {
    if (!path || !out_name || out_size == 0) return false;
    const char *last_fwd = strrchr(path, '/');
    const char *last_bck = strrchr(path, '\\');
    const char *sep = last_fwd > last_bck ? last_fwd : last_bck;
    const char *name = sep ? (sep + 1) : path;
    fm_strlcpy(out_name, name, out_size);
    return out_name[0] != '\0';
}

bool fm_extract_extension(const char *filename, char *out_ext, size_t out_size) {
    if (!filename || !out_ext || out_size == 0) return false;
    out_ext[0] = '\0';
    const char *base = filename;
    const char *s1 = strrchr(filename, '/');
    const char *s2 = strrchr(filename, '\\');
    if (s1 || s2) base = (s1 > s2 ? s1 : s2) + 1;

    const char *dot = strrchr(base, '.');
    if (!dot || dot == base || *(dot + 1) == '\0') {
        return false;
    }
    fm_strlcpy(out_ext, dot + 1, out_size);
    fm_strtolower(out_ext);
    return true;
}

bool fm_extract_parent_dir(const char *path, char *out_parent, size_t out_size) {
    if (!path || !out_parent || out_size == 0) return false;
    const char *last_fwd = strrchr(path, '/');
    const char *last_bck = strrchr(path, '\\');
    const char *sep = last_fwd > last_bck ? last_fwd : last_bck;
    if (!sep) {
        fm_strlcpy(out_parent, ".", out_size);
        return true;
    }
    size_t len = (size_t)(sep - path);
    if (len == 0) {
        fm_strlcpy(out_parent, "/", out_size);
        return true;
    }
#ifdef _WIN32
    if (len == 2 && path[1] == ':') {
        if (out_size < 4) return false;
        out_parent[0] = path[0];
        out_parent[1] = ':';
        out_parent[2] = '\\';
        out_parent[3] = '\0';
        return true;
    }
#endif
    if (len >= out_size) len = out_size - 1;
    memcpy(out_parent, path, len);
    out_parent[len] = '\0';
    return true;
}

bool fm_join_path(const char *dir, const char *name, char *out_path, size_t out_size) {
    if (!dir || !name || !out_path || out_size == 0) return false;
    size_t dlen = strlen(dir);
    while (dlen > 0 && (dir[dlen - 1] == '/' || dir[dlen - 1] == '\\')) {
        dlen--;
    }
#ifdef _WIN32
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    if (dlen == 0) {
        int n = snprintf(out_path, out_size, "%c%s", sep, name);
        return n > 0 && (size_t)n < out_size;
    }
    int n = snprintf(out_path, out_size, "%.*s%c%s", (int)dlen, dir, sep, name);
    return n > 0 && (size_t)n < out_size;
}

bool fm_has_path_traversal(const char *path) {
    if (!path) return true;
    if (strstr(path, "..") != NULL) {
        const char *p = path;
        while ((p = strstr(p, "..")) != NULL) {
            bool left_ok = (p == path) || (*(p - 1) == '/' || *(p - 1) == '\\');
            bool right_ok = (p[2] == '\0') || (p[2] == '/' || p[2] == '\\');
            if (left_ok && right_ok) return true;
            p += 2;
        }
    }
    return false;
}

bool fm_is_subpath(const char *parent_canonical, const char *child_canonical) {
    if (!parent_canonical || !child_canonical) return false;
    size_t plen = strlen(parent_canonical);
    size_t clen = strlen(child_canonical);
    while (plen > 1 && (parent_canonical[plen - 1] == '/' || parent_canonical[plen - 1] == '\\')) {
        plen--;
    }
    if (clen < plen) return false;
#ifdef _WIN32
    if (fm_strncasecmp(parent_canonical, child_canonical, plen) != 0) return false;
#else
    if (strncmp(parent_canonical, child_canonical, plen) != 0) return false;
#endif
    if (clen == plen) return true;
    return child_canonical[plen] == '/' || child_canonical[plen] == '\\';
}

void fm_generate_uid(const char *prefix, char *out_uid, size_t out_size) {
    if (!out_uid || out_size == 0) return;
    g_uid_seq++;
    uint64_t now = (uint64_t)time(NULL);
    const char *pfx = (prefix && prefix[0]) ? prefix : "fm";
    snprintf(out_uid, out_size, "%s_%llu_%llu",
             pfx,
             (unsigned long long)now,
             (unsigned long long)g_uid_seq);
}

bool fm_strbuf_init(FmStrBuf *sb, size_t initial_cap) {
    if (!sb) return false;
    if (initial_cap < 64) initial_cap = 64;
    sb->data = (char *)fm_malloc(initial_cap);
    if (!sb->data) return false;
    sb->data[0] = '\0';
    sb->len = 0;
    sb->cap = initial_cap;
    return true;
}

static bool fm_strbuf_ensure(FmStrBuf *sb, size_t extra) {
    if (sb->len + extra + 1 <= sb->cap) return true;
    size_t new_cap = sb->cap * 2;
    while (new_cap < sb->len + extra + 1) {
        new_cap *= 2;
    }
    char *np = (char *)fm_realloc(sb->data, new_cap);
    if (!np) return false;
    sb->data = np;
    sb->cap = new_cap;
    return true;
}

bool fm_strbuf_append_n(FmStrBuf *sb, const char *str, size_t n) {
    if (!sb || (!str && n > 0)) return false;
    if (!fm_strbuf_ensure(sb, n)) return false;
    if (n > 0) {
        memcpy(sb->data + sb->len, str, n);
        sb->len += n;
    }
    sb->data[sb->len] = '\0';
    return true;
}

bool fm_strbuf_append(FmStrBuf *sb, const char *str) {
    if (!str) return true;
    return fm_strbuf_append_n(sb, str, strlen(str));
}

bool fm_strbuf_append_char(FmStrBuf *sb, char c) {
    return fm_strbuf_append_n(sb, &c, 1);
}

bool fm_strbuf_appendf(FmStrBuf *sb, const char *fmt, ...) {
    if (!sb || !fmt) return false;
    va_list args, args_copy;
    va_start(args, fmt);
    va_copy(args_copy, args);
    int needed = vsnprintf(NULL, 0, fmt, args);
    va_end(args);
    if (needed < 0) {
        va_end(args_copy);
        return false;
    }
    if (!fm_strbuf_ensure(sb, (size_t)needed)) {
        va_end(args_copy);
        return false;
    }
    vsnprintf(sb->data + sb->len, (size_t)needed + 1, fmt, args_copy);
    va_end(args_copy);
    sb->len += (size_t)needed;
    return true;
}

void fm_strbuf_free(FmStrBuf *sb) {
    if (!sb) return;
    fm_free((void **)&sb->data);
    sb->len = 0;
    sb->cap = 0;
}
