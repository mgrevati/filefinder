#ifndef FILEMIND_UTILS_H
#define FILEMIND_UTILS_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>

#define FM_MAX_PATH 1024
#define FM_MAX_NAME 256
#define FM_MAX_ERR  512

typedef enum {
    FM_LOG_DEBUG = 0,
    FM_LOG_INFO  = 1,
    FM_LOG_WARN  = 2,
    FM_LOG_ERROR = 3
} FmLogLevel;

/* Logging */
bool fm_log_init(const char *log_file_path, FmLogLevel min_level);
void fm_log_close(void);
void fm_log_msg(FmLogLevel level, const char *module, const char *fmt, ...);

#define FM_LOGD(mod, ...) fm_log_msg(FM_LOG_DEBUG, mod, __VA_ARGS__)
#define FM_LOGI(mod, ...) fm_log_msg(FM_LOG_INFO,  mod, __VA_ARGS__)
#define FM_LOGW(mod, ...) fm_log_msg(FM_LOG_WARN,  mod, __VA_ARGS__)
#define FM_LOGE(mod, ...) fm_log_msg(FM_LOG_ERROR, mod, __VA_ARGS__)

/* Safe memory allocation helpers */
void *fm_malloc(size_t size);
void *fm_calloc(size_t count, size_t size);
void *fm_realloc(void *ptr, size_t size);
char *fm_strdup(const char *str);
char *fm_strndup(const char *str, size_t n);
void  fm_free(void **ptr);

/* Safe string utilities */
void   fm_strlcpy(char *dst, const char *src, size_t dst_size);
void   fm_strlcat(char *dst, const char *src, size_t dst_size);
int    fm_strcasecmp(const char *a, const char *b);
int    fm_strncasecmp(const char *a, const char *b, size_t n);
char  *fm_strcasestr(const char *haystack, const char *needle);
void   fm_strtolower(char *str);
void   fm_trim(char *str);
bool   fm_str_is_empty(const char *str);
size_t fm_levenshtein(const char *s1, const char *s2);

/* Path & Security utilities */
bool fm_extract_filename(const char *path, char *out_name, size_t out_size);
bool fm_extract_extension(const char *filename, char *out_ext, size_t out_size);
bool fm_extract_parent_dir(const char *path, char *out_parent, size_t out_size);
bool fm_join_path(const char *dir, const char *name, char *out_path, size_t out_size);
bool fm_has_path_traversal(const char *path);
bool fm_is_subpath(const char *parent_canonical, const char *child_canonical);

/* Unique ID generation */
void fm_generate_uid(const char *prefix, char *out_uid, size_t out_size);

/* Dynamic string buffer */
typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} FmStrBuf;

bool fm_strbuf_init(FmStrBuf *sb, size_t initial_cap);
bool fm_strbuf_append(FmStrBuf *sb, const char *str);
bool fm_strbuf_append_n(FmStrBuf *sb, const char *str, size_t n);
bool fm_strbuf_append_char(FmStrBuf *sb, char c);
bool fm_strbuf_appendf(FmStrBuf *sb, const char *fmt, ...);
void fm_strbuf_free(FmStrBuf *sb);

#endif /* FILEMIND_UTILS_H */
