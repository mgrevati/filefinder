#define _POSIX_C_SOURCE 200809L
#include "platform.h"
#include "utils.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <sys/stat.h>

struct FmFileLock {
    HANDLE handle;
};

bool fm_platform_canonicalize_path(const char *path, char *out_canonical, size_t out_size) {
    if (!path || !out_canonical || out_size == 0) return false;
    char tmp[FM_MAX_PATH];
    if (!_fullpath(tmp, path, sizeof(tmp))) {
        return false;
    }
    size_t len = strlen(tmp);
    while (len > 3 && (tmp[len - 1] == '\\' || tmp[len - 1] == '/')) {
        tmp[--len] = '\0';
    }
    fm_strlcpy(out_canonical, tmp, out_size);
    return true;
}

bool fm_platform_stat(const char *path, FmFileStat *out_stat) {
    if (!path || !out_stat) return false;
    memset(out_stat, 0, sizeof(*out_stat));

    DWORD attrs = GetFileAttributesA(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    out_stat->exists = true;
    out_stat->is_symlink = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    out_stat->is_dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out_stat->is_file = !out_stat->is_dir;
    out_stat->readable = (_access(path, 4) == 0);
    out_stat->writable = (_access(path, 2) == 0) && ((attrs & FILE_ATTRIBUTE_READONLY) == 0);

    struct _stat64 st;
    if (_stat64(path, &st) == 0) {
        out_stat->size_bytes  = (int64_t)st.st_size;
        out_stat->created_at  = (int64_t)st.st_ctime;
        out_stat->modified_at = (int64_t)st.st_mtime;
        out_stat->accessed_at = (int64_t)st.st_atime;
    }
    return true;
}

bool fm_platform_file_exists(const char *path) {
    FmFileStat st;
    return fm_platform_stat(path, &st) && st.exists && st.is_file;
}

bool fm_platform_dir_exists(const char *path) {
    FmFileStat st;
    return fm_platform_stat(path, &st) && st.exists && st.is_dir;
}

bool fm_platform_mkdir_p(const char *dir_path) {
    if (!dir_path || dir_path[0] == '\0') return false;
    char tmp[FM_MAX_PATH];
    fm_strlcpy(tmp, dir_path, sizeof(tmp));
    size_t len = strlen(tmp);
    for (size_t i = 0; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            if (i == 0) continue;
            if (i == 2 && tmp[1] == ':') continue;
            char saved = tmp[i];
            tmp[i] = '\0';
            if (!fm_platform_dir_exists(tmp)) {
                if (!CreateDirectoryA(tmp, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
                    return false;
                }
            }
            tmp[i] = saved;
        }
    }
    if (!fm_platform_dir_exists(tmp)) {
        if (!CreateDirectoryA(tmp, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
            return false;
        }
    }
    return true;
}

bool fm_platform_move_file(const char *src_path, const char *dst_path, char *err_buf, size_t err_size) {
    if (!src_path || !dst_path) return false;
    char parent[FM_MAX_PATH];
    if (fm_extract_parent_dir(dst_path, parent, sizeof(parent))) {
        fm_platform_mkdir_p(parent);
    }
    if (fm_platform_file_exists(dst_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Destination already exists: %s", dst_path);
        return false;
    }
    if (!MoveFileExA(src_path, dst_path, MOVEFILE_COPY_ALLOWED)) {
        if (err_buf) snprintf(err_buf, err_size, "MoveFileExA failed (err=%lu)", (unsigned long)GetLastError());
        return false;
    }
    return true;
}

bool fm_platform_delete_file(const char *path, char *err_buf, size_t err_size) {
    if (!path) return false;
    if (!DeleteFileA(path)) {
        if (err_buf) snprintf(err_buf, err_size, "DeleteFileA failed (err=%lu)", (unsigned long)GetLastError());
        return false;
    }
    return true;
}

bool fm_platform_list_dir(const char *dir_path, FmDirWalkCb cb, void *user_data) {
    if (!dir_path || !cb) return false;
    char pattern[FM_MAX_PATH];
    if (!fm_join_path(dir_path, "*", pattern, sizeof(pattern))) return false;

    WIN32_FIND_DATAA ffd;
    HANDLE hFind = FindFirstFileA(pattern, &ffd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return false;
    }
    do {
        if (strcmp(ffd.cFileName, ".") == 0 || strcmp(ffd.cFileName, "..") == 0) {
            continue;
        }
        FmDirEntry entry;
        memset(&entry, 0, sizeof(entry));
        fm_strlcpy(entry.name, ffd.cFileName, sizeof(entry.name));
        entry.is_dir = (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        entry.is_symlink = (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        cb(&entry, user_data);
    } while (FindNextFileA(hFind, &ffd) != 0);

    FindClose(hFind);
    return true;
}

FmFileLock *fm_platform_lock_file(const char *path, bool exclusive) {
    if (!path) return NULL;
    HANDLE h = CreateFileA(path,
                           exclusive ? (GENERIC_READ | GENERIC_WRITE) : GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL,
                           OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL,
                           NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;

    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    DWORD flags = exclusive ? (LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY) : LOCKFILE_FAIL_IMMEDIATELY;
    if (!LockFileEx(h, flags, 0, MAXDWORD, MAXDWORD, &ov)) {
        CloseHandle(h);
        return NULL;
    }
    FmFileLock *lock = (FmFileLock *)fm_malloc(sizeof(FmFileLock));
    if (!lock) {
        CloseHandle(h);
        return NULL;
    }
    lock->handle = h;
    return lock;
}

void fm_platform_unlock_file(FmFileLock *lock) {
    if (!lock) return;
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    UnlockFileEx(lock->handle, 0, MAXDWORD, MAXDWORD, &ov);
    CloseHandle(lock->handle);
    fm_free((void **)&lock);
}

#else /* POSIX (Linux / macOS) */

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

struct FmFileLock {
    int fd;
};

bool fm_platform_canonicalize_path(const char *path, char *out_canonical, size_t out_size) {
    if (!path || !out_canonical || out_size == 0) return false;
    char resolved[PATH_MAX];
    if (realpath(path, resolved) != NULL) {
        fm_strlcpy(out_canonical, resolved, out_size);
        return true;
    }
    /* Fallback for non-existent destination paths: resolve parent directory */
    char parent[FM_MAX_PATH], name[FM_MAX_NAME];
    if (!fm_extract_parent_dir(path, parent, sizeof(parent)) ||
        !fm_extract_filename(path, name, sizeof(name))) {
        return false;
    }
    if (realpath(parent, resolved) == NULL) {
        return false;
    }
    return fm_join_path(resolved, name, out_canonical, out_size);
}

bool fm_platform_stat(const char *path, FmFileStat *out_stat) {
    if (!path || !out_stat) return false;
    memset(out_stat, 0, sizeof(*out_stat));

    struct stat lst;
    if (lstat(path, &lst) != 0) {
        return false;
    }
    out_stat->exists = true;
    out_stat->is_symlink = S_ISLNK(lst.st_mode);

    struct stat st;
    if (out_stat->is_symlink) {
        if (stat(path, &st) != 0) {
            st = lst;
        }
    } else {
        st = lst;
    }

    out_stat->is_dir = S_ISDIR(st.st_mode);
    out_stat->is_file = S_ISREG(st.st_mode);
    out_stat->size_bytes = (int64_t)st.st_size;
    out_stat->created_at = (int64_t)st.st_ctime;
    out_stat->modified_at = (int64_t)st.st_mtime;
    out_stat->accessed_at = (int64_t)st.st_atime;
    out_stat->readable = (access(path, R_OK) == 0);
    out_stat->writable = (access(path, W_OK) == 0);
    return true;
}

bool fm_platform_file_exists(const char *path) {
    FmFileStat st;
    return fm_platform_stat(path, &st) && st.exists && st.is_file;
}

bool fm_platform_dir_exists(const char *path) {
    FmFileStat st;
    return fm_platform_stat(path, &st) && st.exists && st.is_dir;
}

bool fm_platform_mkdir_p(const char *dir_path) {
    if (!dir_path || dir_path[0] == '\0') return false;
    char tmp[FM_MAX_PATH];
    fm_strlcpy(tmp, dir_path, sizeof(tmp));
    size_t len = strlen(tmp);
    for (size_t i = 1; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (!fm_platform_dir_exists(tmp)) {
                if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
            }
            tmp[i] = '/';
        }
    }
    if (!fm_platform_dir_exists(tmp)) {
        if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
    }
    return true;
}

static bool fm_copy_and_unlink(const char *src, const char *dst, char *err_buf, size_t err_size) {
    FILE *in = fopen(src, "rb");
    if (!in) {
        if (err_buf) snprintf(err_buf, err_size, "Cannot open source: %s", strerror(errno));
        return false;
    }
    FILE *out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        if (err_buf) snprintf(err_buf, err_size, "Cannot open destination: %s", strerror(errno));
        return false;
    }
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            fclose(in);
            fclose(out);
            unlink(dst);
            if (err_buf) snprintf(err_buf, err_size, "Write failed during cross-device move");
            return false;
        }
    }
    fclose(in);
    fclose(out);
    if (unlink(src) != 0) {
        if (err_buf) snprintf(err_buf, err_size, "Unlink failed after copy: %s", strerror(errno));
        return false;
    }
    return true;
}

bool fm_platform_move_file(const char *src_path, const char *dst_path, char *err_buf, size_t err_size) {
    if (!src_path || !dst_path) return false;
    char parent[FM_MAX_PATH];
    if (fm_extract_parent_dir(dst_path, parent, sizeof(parent))) {
        fm_platform_mkdir_p(parent);
    }
    if (fm_platform_file_exists(dst_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Destination already exists: %s", dst_path);
        return false;
    }
    if (rename(src_path, dst_path) == 0) {
        return true;
    }
    if (errno == EXDEV) {
        return fm_copy_and_unlink(src_path, dst_path, err_buf, err_size);
    }
    if (err_buf) snprintf(err_buf, err_size, "rename failed: %s", strerror(errno));
    return false;
}

bool fm_platform_delete_file(const char *path, char *err_buf, size_t err_size) {
    if (!path) return false;
    if (unlink(path) != 0) {
        if (err_buf) snprintf(err_buf, err_size, "unlink failed: %s", strerror(errno));
        return false;
    }
    return true;
}

bool fm_platform_list_dir(const char *dir_path, FmDirWalkCb cb, void *user_data) {
    if (!dir_path || !cb) return false;
    DIR *dir = opendir(dir_path);
    if (!dir) return false;

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        FmDirEntry entry;
        memset(&entry, 0, sizeof(entry));
        fm_strlcpy(entry.name, ent->d_name, sizeof(entry.name));

        char full[FM_MAX_PATH];
        if (fm_join_path(dir_path, ent->d_name, full, sizeof(full))) {
            FmFileStat st;
            if (fm_platform_stat(full, &st)) {
                entry.is_dir = st.is_dir;
                entry.is_symlink = st.is_symlink;
            }
        }
        cb(&entry, user_data);
    }
    closedir(dir);
    return true;
}

FmFileLock *fm_platform_lock_file(const char *path, bool exclusive) {
    if (!path) return NULL;
    int fd = open(path, exclusive ? O_RDWR : O_RDONLY);
    if (fd < 0) return NULL;
    int op = (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB;
    if (flock(fd, op) != 0) {
        close(fd);
        return NULL;
    }
    FmFileLock *lock = (FmFileLock *)fm_malloc(sizeof(FmFileLock));
    if (!lock) {
        close(fd);
        return NULL;
    }
    lock->fd = fd;
    return lock;
}

void fm_platform_unlock_file(FmFileLock *lock) {
    if (!lock) return;
    flock(lock->fd, LOCK_UN);
    close(lock->fd);
    fm_free((void **)&lock);
}

#endif

int64_t fm_platform_now_sec(void) {
    return (int64_t)time(NULL);
}

void fm_platform_format_ym(int64_t epoch_sec, char *out_ym, size_t out_size) {
    if (!out_ym || out_size == 0) return;
    time_t t = (time_t)epoch_sec;
    struct tm tm_buf;
#ifdef _WIN32
    localtime_s(&tm_buf, &t);
#else
    localtime_r(&t, &tm_buf);
#endif
    strftime(out_ym, out_size, "%Y-%m", &tm_buf);
}

void fm_platform_format_iso(int64_t epoch_sec, char *out_iso, size_t out_size) {
    if (!out_iso || out_size == 0) return;
    time_t t = (time_t)epoch_sec;
    struct tm tm_buf;
#ifdef _WIN32
    gmtime_s(&tm_buf, &t);
#else
    gmtime_r(&t, &tm_buf);
#endif
    strftime(out_iso, out_size, "%Y-%m-%dT%H:%M:%SZ", &tm_buf);
}
