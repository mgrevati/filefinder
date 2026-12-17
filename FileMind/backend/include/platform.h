#ifndef FILEMIND_PLATFORM_H
#define FILEMIND_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define FM_PATH_SEP '\\'
#else
#define FM_PATH_SEP '/'
#endif

typedef struct {
    bool     exists;
    bool     is_dir;
    bool     is_file;
    bool     is_symlink;
    int64_t  size_bytes;
    int64_t  created_at;
    int64_t  modified_at;
    int64_t  accessed_at;
    bool     readable;
    bool     writable;
} FmFileStat;

typedef struct {
    char name[256];
    bool is_dir;
    bool is_symlink;
} FmDirEntry;

typedef void (*FmDirWalkCb)(const FmDirEntry *entry, void *user_data);

/* Filesystem & Path Abstraction */
bool fm_platform_canonicalize_path(const char *path, char *out_canonical, size_t out_size);
bool fm_platform_stat(const char *path, FmFileStat *out_stat);
bool fm_platform_file_exists(const char *path);
bool fm_platform_dir_exists(const char *path);
bool fm_platform_mkdir_p(const char *dir_path);
bool fm_platform_move_file(const char *src_path, const char *dst_path, char *err_buf, size_t err_size);
bool fm_platform_delete_file(const char *path, char *err_buf, size_t err_size);
bool fm_platform_list_dir(const char *dir_path, FmDirWalkCb cb, void *user_data);

/* File locking (advisory) */
typedef struct FmFileLock FmFileLock;
FmFileLock *fm_platform_lock_file(const char *path, bool exclusive);
void        fm_platform_unlock_file(FmFileLock *lock);

/* Time helpers */
int64_t fm_platform_now_sec(void);
void    fm_platform_format_ym(int64_t epoch_sec, char *out_ym, size_t out_size);
void    fm_platform_format_iso(int64_t epoch_sec, char *out_iso, size_t out_size);

#endif /* FILEMIND_PLATFORM_H */
