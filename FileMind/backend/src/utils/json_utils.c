#include "json_utils.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *p;
} JsonCursor;

static void skip_ws(JsonCursor *c) {
    while (*c->p && isspace((unsigned char)*c->p)) {
        c->p++;
    }
}

static FmJsonValue *parse_value(JsonCursor *c, int depth);

static char *parse_string_raw(JsonCursor *c) {
    if (*c->p != '"') return NULL;
    c->p++;
    FmStrBuf sb;
    if (!fm_strbuf_init(&sb, 32)) return NULL;

    while (*c->p && *c->p != '"') {
        if (*c->p == '\\') {
            c->p++;
            switch (*c->p) {
                case '"':  fm_strbuf_append_char(&sb, '"'); break;
                case '\\': fm_strbuf_append_char(&sb, '\\'); break;
                case '/':  fm_strbuf_append_char(&sb, '/'); break;
                case 'b':  fm_strbuf_append_char(&sb, '\b'); break;
                case 'f':  fm_strbuf_append_char(&sb, '\f'); break;
                case 'n':  fm_strbuf_append_char(&sb, '\n'); break;
                case 'r':  fm_strbuf_append_char(&sb, '\r'); break;
                case 't':  fm_strbuf_append_char(&sb, '\t'); break;
                case 'u': {
                    unsigned int cp = 0;
                    if (sscanf(c->p + 1, "%4x", &cp) == 1) {
                        fm_strbuf_append_char(&sb, (char)(cp & 0xFF));
                        c->p += 4;
                    }
                    break;
                }
                default:
                    fm_strbuf_free(&sb);
                    return NULL;
            }
            c->p++;
        } else {
            fm_strbuf_append_char(&sb, *c->p);
            c->p++;
        }
    }
    if (*c->p != '"') {
        fm_strbuf_free(&sb);
        return NULL;
    }
    c->p++;
    return sb.data;
}

static FmJsonValue *parse_array(JsonCursor *c, int depth) {
    if (*c->p != '[') return NULL;
    c->p++;
    FmJsonValue *v = (FmJsonValue *)fm_calloc(1, sizeof(FmJsonValue));
    if (!v) return NULL;
    v->type = FM_JSON_ARRAY;

    skip_ws(c);
    if (*c->p == ']') {
        c->p++;
        return v;
    }

    while (*c->p) {
        FmJsonValue *item = parse_value(c, depth + 1);
        if (!item) {
            fm_json_free(v);
            return NULL;
        }
        if (v->u.arr.count == v->u.arr.cap) {
            size_t ncap = v->u.arr.cap == 0 ? 4 : v->u.arr.cap * 2;
            FmJsonValue **narr = (FmJsonValue **)fm_realloc(v->u.arr.items, ncap * sizeof(FmJsonValue *));
            if (!narr) {
                fm_json_free(item);
                fm_json_free(v);
                return NULL;
            }
            v->u.arr.items = narr;
            v->u.arr.cap = ncap;
        }
        v->u.arr.items[v->u.arr.count++] = item;
        skip_ws(c);
        if (*c->p == ',') {
            c->p++;
            skip_ws(c);
        } else if (*c->p == ']') {
            c->p++;
            return v;
        } else {
            fm_json_free(v);
            return NULL;
        }
    }
    fm_json_free(v);
    return NULL;
}

static FmJsonValue *parse_object(JsonCursor *c, int depth) {
    if (*c->p != '{') return NULL;
    c->p++;
    FmJsonValue *v = (FmJsonValue *)fm_calloc(1, sizeof(FmJsonValue));
    if (!v) return NULL;
    v->type = FM_JSON_OBJECT;

    skip_ws(c);
    if (*c->p == '}') {
        c->p++;
        return v;
    }

    while (*c->p) {
        skip_ws(c);
        char *key = parse_string_raw(c);
        if (!key) {
            fm_json_free(v);
            return NULL;
        }
        skip_ws(c);
        if (*c->p != ':') {
            fm_free((void **)&key);
            fm_json_free(v);
            return NULL;
        }
        c->p++;
        FmJsonValue *val = parse_value(c, depth + 1);
        if (!val) {
            fm_free((void **)&key);
            fm_json_free(v);
            return NULL;
        }
        if (v->u.obj.count == v->u.obj.cap) {
            size_t ncap = v->u.obj.cap == 0 ? 4 : v->u.obj.cap * 2;
            FmJsonPair *np = (FmJsonPair *)fm_realloc(v->u.obj.pairs, ncap * sizeof(FmJsonPair));
            if (!np) {
                fm_free((void **)&key);
                fm_json_free(val);
                fm_json_free(v);
                return NULL;
            }
            v->u.obj.pairs = np;
            v->u.obj.cap = ncap;
        }
        v->u.obj.pairs[v->u.obj.count].key = key;
        v->u.obj.pairs[v->u.obj.count].value = val;
        v->u.obj.count++;

        skip_ws(c);
        if (*c->p == ',') {
            c->p++;
        } else if (*c->p == '}') {
            c->p++;
            return v;
        } else {
            fm_json_free(v);
            return NULL;
        }
    }
    fm_json_free(v);
    return NULL;
}

static FmJsonValue *parse_value(JsonCursor *c, int depth) {
    if (depth > 64) return NULL;
    skip_ws(c);
    char ch = *c->p;
    if (ch == '\0') return NULL;
    if (ch == '{') return parse_object(c, depth);
    if (ch == '[') return parse_array(c, depth);
    if (ch == '"') {
        char *s = parse_string_raw(c);
        if (!s) return NULL;
        FmJsonValue *v = (FmJsonValue *)fm_calloc(1, sizeof(FmJsonValue));
        if (!v) { fm_free((void **)&s); return NULL; }
        v->type = FM_JSON_STRING;
        v->u.str_val = s;
        return v;
    }
    if (strncmp(c->p, "true", 4) == 0) {
        c->p += 4;
        FmJsonValue *v = (FmJsonValue *)fm_calloc(1, sizeof(FmJsonValue));
        if (!v) return NULL;
        v->type = FM_JSON_BOOL;
        v->u.bool_val = true;
        return v;
    }
    if (strncmp(c->p, "false", 5) == 0) {
        c->p += 5;
        FmJsonValue *v = (FmJsonValue *)fm_calloc(1, sizeof(FmJsonValue));
        if (!v) return NULL;
        v->type = FM_JSON_BOOL;
        v->u.bool_val = false;
        return v;
    }
    if (strncmp(c->p, "null", 4) == 0) {
        c->p += 4;
        FmJsonValue *v = (FmJsonValue *)fm_calloc(1, sizeof(FmJsonValue));
        if (!v) return NULL;
        v->type = FM_JSON_NULL;
        return v;
    }
    if (ch == '-' || isdigit((unsigned char)ch)) {
        char *end = NULL;
        double num = strtod(c->p, &end);
        if (end == c->p) return NULL;
        c->p = end;
        FmJsonValue *v = (FmJsonValue *)fm_calloc(1, sizeof(FmJsonValue));
        if (!v) return NULL;
        v->type = FM_JSON_NUMBER;
        v->u.num_val = num;
        return v;
    }
    return NULL;
}

FmJsonValue *fm_json_parse(const char *json_text) {
    if (!json_text) return NULL;
    JsonCursor c = {json_text};
    FmJsonValue *root = parse_value(&c, 0);
    if (!root) return NULL;
    skip_ws(&c);
    if (*c.p != '\0') {
        fm_json_free(root);
        return NULL;
    }
    return root;
}

void fm_json_free(FmJsonValue *val) {
    if (!val) return;
    switch (val->type) {
        case FM_JSON_STRING:
            fm_free((void **)&val->u.str_val);
            break;
        case FM_JSON_ARRAY:
            for (size_t i = 0; i < val->u.arr.count; i++) {
                fm_json_free(val->u.arr.items[i]);
            }
            fm_free((void **)&val->u.arr.items);
            break;
        case FM_JSON_OBJECT:
            for (size_t i = 0; i < val->u.obj.count; i++) {
                fm_free((void **)&val->u.obj.pairs[i].key);
                fm_json_free(val->u.obj.pairs[i].value);
            }
            fm_free((void **)&val->u.obj.pairs);
            break;
        default:
            break;
    }
    fm_free((void **)&val);
}

const FmJsonValue *fm_json_obj_get(const FmJsonValue *obj, const char *key) {
    if (!obj || obj->type != FM_JSON_OBJECT || !key) return NULL;
    for (size_t i = 0; i < obj->u.obj.count; i++) {
        if (strcmp(obj->u.obj.pairs[i].key, key) == 0) {
            return obj->u.obj.pairs[i].value;
        }
    }
    return NULL;
}

const char *fm_json_obj_get_str(const FmJsonValue *obj, const char *key, const char *def_val) {
    const FmJsonValue *v = fm_json_obj_get(obj, key);
    if (v && v->type == FM_JSON_STRING && v->u.str_val) {
        return v->u.str_val;
    }
    return def_val;
}

int64_t fm_json_obj_get_i64(const FmJsonValue *obj, const char *key, int64_t def_val) {
    const FmJsonValue *v = fm_json_obj_get(obj, key);
    if (v && v->type == FM_JSON_NUMBER) {
        return (int64_t)v->u.num_val;
    }
    return def_val;
}

double fm_json_obj_get_double(const FmJsonValue *obj, const char *key, double def_val) {
    const FmJsonValue *v = fm_json_obj_get(obj, key);
    if (v && v->type == FM_JSON_NUMBER) {
        return v->u.num_val;
    }
    return def_val;
}

bool fm_json_obj_get_bool(const FmJsonValue *obj, const char *key, bool def_val) {
    const FmJsonValue *v = fm_json_obj_get(obj, key);
    if (v && v->type == FM_JSON_BOOL) {
        return v->u.bool_val;
    }
    return def_val;
}

bool fm_json_append_escaped(FmStrBuf *sb, const char *str) {
    if (!sb) return false;
    if (!str) str = "";
    if (!fm_strbuf_append_char(sb, '"')) return false;
    for (const unsigned char *p = (const unsigned char *)str; *p; p++) {
        switch (*p) {
            case '"':  fm_strbuf_append(sb, "\\\""); break;
            case '\\': fm_strbuf_append(sb, "\\\\"); break;
            case '\b': fm_strbuf_append(sb, "\\b"); break;
            case '\f': fm_strbuf_append(sb, "\\f"); break;
            case '\n': fm_strbuf_append(sb, "\\n"); break;
            case '\r': fm_strbuf_append(sb, "\\r"); break;
            case '\t': fm_strbuf_append(sb, "\\t"); break;
            default:
                if (*p < 0x20) {
                    fm_strbuf_appendf(sb, "\\u%04x", (unsigned int)*p);
                } else {
                    fm_strbuf_append_char(sb, (char)*p);
                }
                break;
        }
    }
    return fm_strbuf_append_char(sb, '"');
}

bool fm_json_kv_str(FmStrBuf *sb, const char *key, const char *val, bool trailing_comma) {
    if (!fm_json_append_escaped(sb, key)) return false;
    if (!fm_strbuf_append_char(sb, ':')) return false;
    if (!fm_json_append_escaped(sb, val ? val : "")) return false;
    if (trailing_comma && !fm_strbuf_append_char(sb, ',')) return false;
    return true;
}

bool fm_json_kv_i64(FmStrBuf *sb, const char *key, int64_t val, bool trailing_comma) {
    if (!fm_json_append_escaped(sb, key)) return false;
    if (!fm_strbuf_appendf(sb, ":%lld", (long long)val)) return false;
    if (trailing_comma && !fm_strbuf_append_char(sb, ',')) return false;
    return true;
}

bool fm_json_kv_double(FmStrBuf *sb, const char *key, double val, bool trailing_comma) {
    if (!fm_json_append_escaped(sb, key)) return false;
    if (!fm_strbuf_appendf(sb, ":%.4f", val)) return false;
    if (trailing_comma && !fm_strbuf_append_char(sb, ',')) return false;
    return true;
}

bool fm_json_kv_bool(FmStrBuf *sb, const char *key, bool val, bool trailing_comma) {
    if (!fm_json_append_escaped(sb, key)) return false;
    if (!fm_strbuf_appendf(sb, ":%s", val ? "true" : "false")) return false;
    if (trailing_comma && !fm_strbuf_append_char(sb, ',')) return false;
    return true;
}

char *fm_json_ok(const char *message, const char *data_json_object) {
    FmStrBuf sb;
    if (!fm_strbuf_init(&sb, 256)) return NULL;
    fm_strbuf_append(&sb, "{\"success\":true,\"message\":");
    fm_json_append_escaped(&sb, message ? message : "OK");
    fm_strbuf_append(&sb, ",\"data\":");
    fm_strbuf_append(&sb, (data_json_object && data_json_object[0]) ? data_json_object : "{}");
    fm_strbuf_append_char(&sb, '}');
    return sb.data;
}

char *fm_json_err(const char *message, const char *error_detail) {
    FmStrBuf sb;
    if (!fm_strbuf_init(&sb, 256)) return NULL;
    fm_strbuf_append(&sb, "{\"success\":false,\"message\":");
    fm_json_append_escaped(&sb, message ? message : "Request failed");
    fm_strbuf_append(&sb, ",\"error\":");
    fm_json_append_escaped(&sb, error_detail ? error_detail : "Unknown error");
    fm_strbuf_append_char(&sb, '}');
    return sb.data;
}
