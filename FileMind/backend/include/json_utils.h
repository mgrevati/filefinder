#ifndef FILEMIND_JSON_UTILS_H
#define FILEMIND_JSON_UTILS_H

#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    FM_JSON_NULL = 0,
    FM_JSON_BOOL,
    FM_JSON_NUMBER,
    FM_JSON_STRING,
    FM_JSON_ARRAY,
    FM_JSON_OBJECT
} FmJsonType;

typedef struct FmJsonValue FmJsonValue;

typedef struct {
    char        *key;
    FmJsonValue *value;
} FmJsonPair;

struct FmJsonValue {
    FmJsonType type;
    union {
        bool   bool_val;
        double num_val;
        char  *str_val;
        struct {
            FmJsonValue **items;
            size_t        count;
            size_t        cap;
        } arr;
        struct {
            FmJsonPair *pairs;
            size_t      count;
            size_t      cap;
        } obj;
    } u;
};

/* Parser & Lifecycle */
FmJsonValue *fm_json_parse(const char *json_text);
void         fm_json_free(FmJsonValue *val);

/* Object / Array Accessors */
const FmJsonValue *fm_json_obj_get(const FmJsonValue *obj, const char *key);
const char        *fm_json_obj_get_str(const FmJsonValue *obj, const char *key, const char *def_val);
int64_t            fm_json_obj_get_i64(const FmJsonValue *obj, const char *key, int64_t def_val);
double             fm_json_obj_get_double(const FmJsonValue *obj, const char *key, double def_val);
bool               fm_json_obj_get_bool(const FmJsonValue *obj, const char *key, bool def_val);

/* Builder Helpers (safe escaping into FmStrBuf) */
bool fm_json_append_escaped(FmStrBuf *sb, const char *str);
bool fm_json_kv_str(FmStrBuf *sb, const char *key, const char *val, bool trailing_comma);
bool fm_json_kv_i64(FmStrBuf *sb, const char *key, int64_t val, bool trailing_comma);
bool fm_json_kv_double(FmStrBuf *sb, const char *key, double val, bool trailing_comma);
bool fm_json_kv_bool(FmStrBuf *sb, const char *key, bool val, bool trailing_comma);

/* Consistent API Response Envelopes */
char *fm_json_ok(const char *message, const char *data_json_object);
char *fm_json_err(const char *message, const char *error_detail);

#endif /* FILEMIND_JSON_UTILS_H */
