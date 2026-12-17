#include "categorisation.h"
#include "utils.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool ext_in_list(const char *ext, const char **list) {
    if (!ext || ext[0] == '\0') return false;
    for (size_t i = 0; list[i] != NULL; i++) {
        if (fm_strcasecmp(ext, list[i]) == 0) return true;
    }
    return false;
}

static FmCategoryId detect_by_magic_bytes(const char *path, const char *ext) {
    if (!path) return FM_CAT_OTHER;
    FILE *fp = fopen(path, "rb");
    if (!fp) return FM_CAT_OTHER;

    unsigned char hdr[32];
    memset(hdr, 0, sizeof(hdr));
    size_t n = fread(hdr, 1, sizeof(hdr), fp);
    fclose(fp);
    if (n < 4) return FM_CAT_OTHER;

    /* PDF: "%PDF-" */
    if (n >= 5 && memcmp(hdr, "%PDF-", 5) == 0) {
        return FM_CAT_PDFS;
    }
    /* PNG: 89 50 4E 47 */
    if (hdr[0] == 0x89 && hdr[1] == 0x50 && hdr[2] == 0x4E && hdr[3] == 0x47) {
        return FM_CAT_IMAGES;
    }
    /* JPEG: FF D8 FF */
    if (hdr[0] == 0xFF && hdr[1] == 0xD8 && hdr[2] == 0xFF) {
        return FM_CAT_IMAGES;
    }
    /* GIF: GIF8 */
    if (memcmp(hdr, "GIF8", 4) == 0) {
        return FM_CAT_IMAGES;
    }
    /* BMP: BM */
    if (hdr[0] == 'B' && hdr[1] == 'M' && ext && fm_strcasecmp(ext, "bmp") == 0) {
        return FM_CAT_IMAGES;
    }
    /* RIFF container: WEBP (Images), WAVE (Audio), AVI (Videos) */
    if (n >= 12 && memcmp(hdr, "RIFF", 4) == 0) {
        if (memcmp(hdr + 8, "WEBP", 4) == 0) return FM_CAT_IMAGES;
        if (memcmp(hdr + 8, "WAVE", 4) == 0) return FM_CAT_AUDIO;
        if (memcmp(hdr + 8, "AVI ", 4) == 0) return FM_CAT_VIDEOS;
    }
    /* MP3 (ID3) / FLAC / OGG */
    if (memcmp(hdr, "ID3", 3) == 0) return FM_CAT_AUDIO;
    if (memcmp(hdr, "fLaC", 4) == 0) return FM_CAT_AUDIO;
    if (memcmp(hdr, "OggS", 4) == 0) return FM_CAT_AUDIO;
    /* MP4 / MOV / M4A ftyp */
    if (n >= 12 && memcmp(hdr + 4, "ftyp", 4) == 0) {
        if (ext && fm_strcasecmp(ext, "m4a") == 0) return FM_CAT_AUDIO;
        return FM_CAT_VIDEOS;
    }
    /* Matroska / WebM: 1A 45 DF A3 */
    if (hdr[0] == 0x1A && hdr[1] == 0x45 && hdr[2] == 0xDF && hdr[3] == 0xA3) {
        return FM_CAT_VIDEOS;
    }
    /* ZIP / OOXML documents */
    if (hdr[0] == 0x50 && hdr[1] == 0x4B && (hdr[2] == 0x03 || hdr[2] == 0x05 || hdr[2] == 0x07)) {
        static const char *ooxml[] = {"docx", "xlsx", "pptx", "odt", "ods", "odp", NULL};
        if (ext_in_list(ext, ooxml)) return FM_CAT_DOCUMENTS;
        return FM_CAT_ARCHIVES;
    }
    /* RAR / 7z / GZIP / BZIP2 / XZ */
    if (memcmp(hdr, "Rar!", 4) == 0) return FM_CAT_ARCHIVES;
    if (n >= 6 && hdr[0] == 0x37 && hdr[1] == 0x7A && hdr[2] == 0xBC && hdr[3] == 0xAF) return FM_CAT_ARCHIVES;
    if (hdr[0] == 0x1F && hdr[1] == 0x8B) return FM_CAT_ARCHIVES;
    if (memcmp(hdr, "BZh", 3) == 0) return FM_CAT_ARCHIVES;

    return FM_CAT_OTHER;
}

FmCategoryId fm_categorise_file(const char *path, const char *extension) {
    char ext[32] = {0};
    if (extension && extension[0]) {
        fm_strlcpy(ext, extension, sizeof(ext));
        fm_strtolower(ext);
    } else if (path) {
        fm_extract_extension(path, ext, sizeof(ext));
    }

    /* Check file signature first */
    FmCategoryId sig_cat = detect_by_magic_bytes(path, ext);
    if (sig_cat != FM_CAT_OTHER) {
        return sig_cat;
    }

    static const char *pdf_exts[]  = {"pdf", NULL};
    static const char *doc_exts[]  = {"txt", "md", "markdown", "doc", "docx", "rtf", "odt",
                                      "xls", "xlsx", "csv", "ppt", "pptx", "tex", "log", NULL};
    static const char *img_exts[]  = {"png", "jpg", "jpeg", "gif", "bmp", "svg", "webp",
                                      "tiff", "tif", "ico", "heic", NULL};
    static const char *vid_exts[]  = {"mp4", "mkv", "avi", "mov", "wmv", "flv", "webm", "m4v", NULL};
    static const char *aud_exts[]  = {"mp3", "wav", "flac", "aac", "ogg", "m4a", "wma", "opus", NULL};
    static const char *code_exts[] = {"c", "h", "cpp", "hpp", "cc", "py", "js", "jsx", "ts", "tsx",
                                      "java", "go", "rs", "rb", "php", "cs", "swift", "kt",
                                      "html", "css", "scss", "json", "xml", "yaml", "yml",
                                      "sql", "sh", "bash", "ps1", "bat", "mk", "makefile", NULL};
    static const char *arc_exts[]  = {"zip", "tar", "gz", "tgz", "bz2", "xz", "rar", "7z", "iso", NULL};

    if (ext_in_list(ext, pdf_exts))  return FM_CAT_PDFS;
    if (ext_in_list(ext, doc_exts))  return FM_CAT_DOCUMENTS;
    if (ext_in_list(ext, img_exts))  return FM_CAT_IMAGES;
    if (ext_in_list(ext, vid_exts))  return FM_CAT_VIDEOS;
    if (ext_in_list(ext, aud_exts))  return FM_CAT_AUDIO;
    if (ext_in_list(ext, code_exts)) return FM_CAT_SOURCE_CODE;
    if (ext_in_list(ext, arc_exts))  return FM_CAT_ARCHIVES;

    /* Handle Makefile / README without extension */
    if (path) {
        char fname[FM_MAX_NAME];
        if (fm_extract_filename(path, fname, sizeof(fname))) {
            if (fm_strcasecmp(fname, "Makefile") == 0 ||
                fm_strcasecmp(fname, "CMakeLists.txt") == 0 ||
                fm_strcasecmp(fname, "Dockerfile") == 0) {
                return FM_CAT_SOURCE_CODE;
            }
            if (fm_strcasecmp(fname, "README") == 0 ||
                fm_strcasecmp(fname, "LICENSE") == 0) {
                return FM_CAT_DOCUMENTS;
            }
        }
    }

    return FM_CAT_OTHER;
}

bool fm_categorise_extract_auto_tags(FmDatabase *db, int64_t file_id,
                                     const char *filename, const char *category_name) {
    if (!db || file_id <= 0 || !filename) return false;

    if (category_name && category_name[0]) {
        fm_model_add_tag(db, file_id, category_name, "AUTO");
    }

    char buf[FM_MAX_NAME];
    fm_strlcpy(buf, filename, sizeof(buf));
    char *dot = strrchr(buf, '.');
    if (dot && dot != buf) {
        fm_model_add_tag(db, file_id, dot + 1, "AUTO");
        *dot = '\0';
    }

    char token[64];
    size_t tlen = 0;
    for (size_t i = 0; ; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (isalnum(c)) {
            if (tlen + 1 < sizeof(token)) {
                token[tlen++] = (char)tolower(c);
            }
        } else {
            if (tlen >= 2) {
                token[tlen] = '\0';
                fm_model_add_tag(db, file_id, token, "AUTO");
            }
            tlen = 0;
            if (c == '\0') break;
        }
    }
    return true;
}
