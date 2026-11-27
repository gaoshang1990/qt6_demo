#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "utils_filesystem.h"

#ifdef _WIN32
#  include <windows.h>
#  include <io.h>
#  include <direct.h>
#  include <sys/stat.h>
#  define PATH_SEPARATOR     '\\'
#  define PATH_SEPARATOR_STR "\\"
#  define UTIL_FILENO        _fileno /* MSVC 上 fileno 已被标记弃用 */
#else
#  include <unistd.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <dirent.h>
#  define PATH_SEPARATOR     '/'
#  define PATH_SEPARATOR_STR "/"
#  define UTIL_FILENO        fileno
#endif

/* 目录句柄结构体 */
struct UtilDirImpl {
#ifdef _WIN32
    HANDLE           handle;
    WIN32_FIND_DATAW findData;
    char             utf8Filename[MAX_PATH * 3 + 1];
    bool             available;
#else
    DIR* handle;
#endif
};

/* ===========================================
 * 文件操作接口实现 - 兼容 hal_file.h
 * =========================================== */

/**
 * @brief Open a file.
 * @param pathName The file to open.
 * @param readWrite Whether to open the file for reading and writing.
 */
UtilFile file_open(const char* pathName, bool readWrite)
{
    if (pathName == NULL)
        return NULL;

    const char* mode = readWrite ? "wb" : "rb";
    return (UtilFile)fopen(pathName, mode);
}

/**
 * @brief Read from a file.
 * @param handle The file handle.
 * @param buffer The buffer to read into.
 * @param maxSize The maximum number of bytes to read.
 */
size_t file_read(UtilFile handle, uint8_t* buffer, size_t maxSize)
{
    if (handle == NULL || buffer == NULL)
        return 0;

    return fread(buffer, 1, maxSize, (FILE*)handle);
}

/**
 * @brief Write to a file.
 * @param handle The file handle.
 * @param buffer The buffer to write from.
 * @param size The number of bytes to write.
 */
size_t file_write(UtilFile handle, uint8_t* buffer, size_t size)
{
    if (handle == NULL || buffer == NULL)
        return 0;

    return fwrite(buffer, 1, size, (FILE*)handle);
}

/**
 * @brief Flush file buffer.
 * @param handle The file handle.
 */
int file_flush(UtilFile handle)
{
    if (handle == NULL)
        return -1;

    return fflush((FILE*)handle);
}

/**
 * @brief Close a file.
 * @param handle The file handle.
 */
void file_close(UtilFile handle)
{
    if (handle != NULL) {
        fclose((FILE*)handle);
    }
}

/**
 * @brief Get file information.
 * @param filename The file name.
 * @param fileSize Pointer to store file size.
 * @param lastModificationTimestamp Pointer to store last modification timestamp.
 */
bool file_info(const char* filename, uint32_t* fileSize, uint64_t* lastModificationTimestamp)
{
    if (filename == NULL)
        return false;

#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA fad;

    if (GetFileAttributesExA(filename, GetFileExInfoStandard, &fad) == 0)
        return false;

    if (lastModificationTimestamp != NULL) {
        FILETIME              lastModTime = fad.ftLastWriteTime;
        uint64_t              now;
        static const uint64_t DIFF_TO_UNIXTIME = 11644473600000LL;

        now = (LONGLONG)lastModTime.dwLowDateTime + ((LONGLONG)(lastModTime.dwHighDateTime) << 32LL);
        *lastModificationTimestamp = (now / 10000LL) - DIFF_TO_UNIXTIME;
    }

    if (fileSize != NULL)
        *fileSize = (uint32_t)fad.nFileSizeLow;
#else
    struct stat fileStats;

    if (stat(filename, &fileStats) == -1)
        return false;

    if (lastModificationTimestamp != NULL)
        *lastModificationTimestamp = (uint64_t)(fileStats.st_mtime) * 1000LL;

    if (fileSize != NULL)
        *fileSize = fileStats.st_size;
#endif

    return true;
}

/**
 * @brief Delete a file.
 * @param filename The file name.
 */
bool file_delete(const char* filename)
{
    if (filename == NULL)
        return false;

    return (remove(filename) == 0);
}

/**
 * @brief Rename a file.
 * @param oldFilename The old file name.
 * @param newFilename The new file name.
 */
bool file_rename(const char* oldFilename, const char* newFilename)
{
    if (oldFilename == NULL || newFilename == NULL)
        return false;

    return (rename(oldFilename, newFilename) == 0);
}

/* ===========================================
 * 目录操作接口实现 - 兼容 hal_file.h
 * =========================================== */

/**
 * @brief Open a directory.
 * @param directoryName The directory name.
 */
UtilDir file_open_dir(const char* directoryName)
{
    if (directoryName == NULL)
        return NULL;

    UtilDir dirHandle = (UtilDir)calloc(1, sizeof(struct UtilDirImpl));
    if (dirHandle == NULL)
        return NULL;

#ifdef _WIN32
    char  fullPath[MAX_PATH + 1]        = {0};
    WCHAR unicodeFullPath[MAX_PATH + 1] = {0};

    /* snprintf always terminates and is bounded. The previous
     * strncpy + strncat pair could leave fullPath unterminated, and strncat
     * then walks it with strlen, reading past the buffer. */
    snprintf(fullPath, sizeof(fullPath), "%s\\*", directoryName);

    /* convert UTF-8 path name to WCHAR */
    if (0 == MultiByteToWideChar(CP_UTF8, 0, fullPath, -1, unicodeFullPath, MAX_PATH)) {
        free(dirHandle);
        return NULL;
    }

    dirHandle->handle = FindFirstFileW(unicodeFullPath, &(dirHandle->findData));

    if (dirHandle->handle != INVALID_HANDLE_VALUE) {
        dirHandle->available = true;

        /* convert WCHAR to UTF-8 */
        WideCharToMultiByte(
            CP_UTF8, 0, dirHandle->findData.cFileName, -1, dirHandle->utf8Filename, (MAX_PATH * 3) + 1, NULL, NULL);
    }
    else {
        free(dirHandle);
        return NULL;
    }
#else
    dirHandle->handle = opendir(directoryName);
    if (dirHandle->handle == NULL) {
        free(dirHandle);
        return NULL;
    }
#endif

    return dirHandle;
}

#ifdef _WIN32
static char* _next_directory_entry(UtilDir directory, bool* isDirectory)
{
    if (directory->available == false) {
        /* The first entry was already read back by file_open_dir */
        if (FindNextFileW(directory->handle, &(directory->findData)) == 0)
            return NULL;

        /* convert WCHAR to UTF-8 */
        WideCharToMultiByte(
            CP_UTF8, 0, directory->findData.cFileName, -1, directory->utf8Filename, (MAX_PATH * 3) + 1, NULL, NULL);
    }
    else {
        directory->available = false;
    }

    if (isDirectory != NULL)
        *isDirectory = (directory->findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

    return directory->utf8Filename;
}
#endif

/**
 * @brief Read directory entry.
 * @param directory The directory handle.
 * @param isDirectory Pointer to store whether the entry is a directory. May be NULL.
 * @note  Returns a pointer into the directory handle's internal buffer, which is
 *        overwritten by the next call. Copy the string out if you need to keep it.
 */
char* file_read_dir(UtilDir directory, bool* isDirectory)
{
    if (directory == NULL)
        return NULL;

    /* Loop instead of recursing when skipping "." and "..": a directory holding
     * many "." / ".." entries would otherwise recurse once per entry and can
     * exhaust the stack. */
    for (;;) {
#ifdef _WIN32
        char* fileName = _next_directory_entry(directory, isDirectory);

        if (fileName == NULL)
            return NULL;

        if (strcmp(fileName, ".") == 0 || strcmp(fileName, "..") == 0)
            continue;

        return fileName;
#else
        struct dirent* dir = readdir(directory->handle);

        if (dir == NULL)
            return NULL;

        if (strcmp(dir->d_name, ".") == 0 || strcmp(dir->d_name, "..") == 0)
            continue;

        if (isDirectory != NULL)
            *isDirectory = (dir->d_type == DT_DIR);

        return dir->d_name;
#endif
    }
}

/**
 * @brief Close a directory.
 * @param directory The directory handle.
 */
void file_close_dir(UtilDir directory)
{
    if (directory == NULL)
        return;

#ifdef _WIN32
    FindClose(directory->handle);
#else
    closedir(directory->handle);
#endif

    free(directory);
}

/* ===========================================
 * 扩展的文件操作接口实现
 * =========================================== */

/**
 * @brief Read all content from a file.
 * @param path The file path.
 * @return File content (caller should free) or NULL on error.
 */
const char* file_content(const char* path)
{
    if (path == NULL)
        return NULL;

    FILE* fp = fopen(path, "rb");
    if (fp == NULL)
        return NULL;

    if (0 != fseek(fp, 0, SEEK_END)) {
        fclose(fp);
        return NULL;
    }

    /* ftell fails on non-seekable input, returning -1. Guarding here matters:
     * -1 converted to size_t becomes SIZE_MAX, and fread would be asked to
     * read SIZE_MAX bytes. */
    const long file_size = ftell(fp);
    if (file_size < 0) {
        fclose(fp);
        return NULL;
    }

    char* content = (char*)malloc((size_t)file_size + 1);
    if (content == NULL) {
        fclose(fp);
        return NULL;
    }

    memset(content, 0, (size_t)file_size + 1);

    if (0 != fseek(fp, 0, SEEK_SET)) {
        free(content);
        fclose(fp);
        return NULL;
    }

    /* Terminate at the actual number of bytes read: a short read leaves the
     * remainder zeroed by memset, so this is just being explicit */
    const size_t read_len = fread(content, 1, (size_t)file_size, fp);

    fclose(fp);

    content[read_len] = '\0';

    return content;
}

/**
 * @brief Check if a path exists.
 * @note  Detects both files and directories. Use it when you need to know
 *        "does this path exist at all" (e.g. mkdir -p pre-checks).
 * @note  Do NOT use it to decide "is this an openable file": file_exist()
 *        does not return true for directories, this one does.
 */
bool path_exist(const char* path)
{
    if (path == NULL || path[0] == '\0')
        return false;

#ifdef _WIN32
    return (_access(path, 0) == 0);
#else
    return (access(path, 0) == 0);
#endif
}

/**
 * @brief Check if a file exists.
 * @note  Opens with fopen internally, so it returns false for directories.
 *        See the note on path_exist().
 */
bool file_exist(const char* path)
{
    if (path == NULL || path[0] == '\0')
        return false;

    FILE* fp = fopen(path, "rb");
    if (fp == NULL)
        return false;

    fclose(fp);
    return true;
}

/**
 * @brief Get file size.
 * @param path The file path.
 */
int file_size(const char* path)
{
    if (path == NULL)
        return -1;

    struct stat statbuf;
    if (stat(path, &statbuf) < 0)
        return -1;

    return statbuf.st_size;
}

/**
 * @brief Get file size by file descriptor.
 * @param fd The file descriptor.
 */
int file_size_fd(int fd)
{
    struct stat statbuf;
    if (fstat(fd, &statbuf) < 0)
        return -1;

    return statbuf.st_size;
}

/**
 * @brief Get file size by FILE pointer.
 * @param fp The FILE pointer.
 */
int file_size_fp(FILE* fp)
{
    if (fp == NULL)
        return -1;

    return file_size_fd(UTIL_FILENO(fp));
}

/**
 * @brief Create a multi-level directory (like "mkdir -p").
 * @param dir The directory path
 * @retval 0  Success, including the case where the directory already exists
 * @retval -1 Parameter is NULL, out of memory, or mkdir failed
 * @note  The buffer is allocated to match the input length, so arbitrarily
 *        long paths are handled correctly. The previous fixed 256-byte buffer
 *        got read and written out of bounds once the path exceeded it.
 */
int mkdir_m(const char* dir)
{
    if (dir == NULL)
        return -1;

    const size_t len = strlen(dir);
    if (len == 0)
        return 0;

    /* Copy the whole path in, then truncate progressively to build each level */
    char* dir_tmp = (char*)malloc(len + 1);
    if (dir_tmp == NULL)
        return -1;

    memcpy(dir_tmp, dir, len + 1);

    int ret = 0;

    for (size_t i = 0; i <= len; i++) {
        if (dir_tmp[i] != '\\' && dir_tmp[i] != '/' && dir_tmp[i] != '\0')
            continue;

        const char saved = dir_tmp[i];
        dir_tmp[i]        = '\0';

        /* Skip empty segments: leading / trailing or duplicated separators */
        if (dir_tmp[0] != '\0' && !path_exist(dir_tmp)) {
#ifdef _WIN32
            const int rc = _mkdir(dir_tmp);
#else
            const int rc = mkdir(dir_tmp, 0755);
#endif
            /* Re-check on failure: the directory may have appeared concurrently,
             * in which case creating it "successfully" is not an error */
            if (rc != 0 && !path_exist(dir_tmp)) {
                printf("mkdir_m: mkdir[%s] failed\n", dir_tmp);
                ret = -1;
            }
        }

        dir_tmp[i] = saved;

        if (ret != 0)
            break;
    }

    free(dir_tmp);

    return ret;
}

/* ===========================================
 * 高级文件操作接口实现
 * =========================================== */

/**
 * @brief Copy a file.
 * @param src Source file path.
 * @param dst Destination file path.
 */
bool util_file_copy(const char* src, const char* dst)
{
    if (src == NULL || dst == NULL)
        return false;

    const char* content = file_content(src);
    if (content == NULL)
        return false;

    int src_size = file_size(src);
    if (src_size < 0) {
        free((void*)content);
        return false;
    }

    UtilFile handle = file_open(dst, true);
    if (handle == NULL) {
        free((void*)content);
        return false;
    }

    size_t written = file_write(handle, (uint8_t*)content, src_size);
    file_flush(handle);
    file_close(handle);

    free((void*)content);

    return (written == (size_t)src_size);
}

/**
 * @brief Move a file.
 * @param src Source file path.
 * @param dst Destination file path.
 */
bool util_file_move(const char* src, const char* dst)
{
    if (src == NULL || dst == NULL)
        return false;

    return file_rename(src, dst);
}

/**
 * @brief Join multiple path components (variadic).
 * @param first The first path component. Followed by additional `const char*`
 * arguments and terminated by a NULL pointer.
 * @return Joined path (caller should free) or NULL on error.
 */
char* util_path_join(const char* first, ...)
{
    if (first == NULL)
        return NULL;

    /* First pass: calculate required length */
    size_t total_len    = 0; /* excluding terminating null */
    bool   first_iter   = true;
    bool   prev_end_sep = false;

    va_list     ap;
    const char* part = NULL;

    va_start(ap, first);
    part = first;
    while (part != NULL) {
        size_t len = strlen(part);

        if (!first_iter) {
            bool cur_starts_sep = (len > 0 && (part[0] == '/' || part[0] == '\\'));
            if (!prev_end_sep && !cur_starts_sep) {
                total_len += 1; /* add separator */
            }
        }

        total_len += len;

        prev_end_sep = (len > 0 && (part[len - 1] == '/' || part[len - 1] == '\\'));
        first_iter   = false;

        part = va_arg(ap, const char*);
    }
    va_end(ap);

    /* allocate buffer (+1 for terminating NUL) */
    char* result = (char*)malloc(total_len + 1);
    if (result == NULL)
        return NULL;

    /* Second pass: build string by writing directly to buffer */
    char* dst    = result;
    first_iter   = true;
    prev_end_sep = false;

    va_start(ap, first);
    part = first;
    while (part != NULL) {
        size_t len = strlen(part);

        if (first_iter) {
            if (len > 0) {
                for (size_t k = 0; k < len; ++k) {
                    char ch = part[k];
                    if (ch == '/' || ch == '\\')
                        *dst++ = PATH_SEPARATOR;
                    else
                        *dst++ = ch;
                }
            }
        }
        else {
            bool cur_starts_sep = (len > 0 && (part[0] == '/' || part[0] == '\\'));
            if (!prev_end_sep && !cur_starts_sep) {
                *dst = PATH_SEPARATOR;
                dst++;
                if (len > 0) {
                    for (size_t k = 0; k < len; ++k) {
                        char ch = part[k];
                        if (ch == '/' || ch == '\\')
                            *dst++ = PATH_SEPARATOR;
                        else
                            *dst++ = ch;
                    }
                }
            }
            else if (prev_end_sep && cur_starts_sep) {
                /* both have separators, skip leading separator of current */
                if (len > 1) {
                    for (size_t k = 1; k < len; ++k) {
                        char ch = part[k];
                        if (ch == '/' || ch == '\\')
                            *dst++ = PATH_SEPARATOR;
                        else
                            *dst++ = ch;
                    }
                }
            }
            else {
                /* either previous has sep or current starts with sep (but not both) */
                if (len > 0) {
                    for (size_t k = 0; k < len; ++k) {
                        char ch = part[k];
                        if (ch == '/' || ch == '\\')
                            *dst++ = PATH_SEPARATOR;
                        else
                            *dst++ = ch;
                    }
                }
            }
        }

        prev_end_sep = (len > 0 && (part[len - 1] == '/' || part[len - 1] == '\\'));
        first_iter   = false;

        part = va_arg(ap, const char*);
    }
    va_end(ap);

    /* null terminate */
    *dst = '\0';

    return result;
}

/**
 * @brief Get directory name from path.
 * @param path The file path.
 * @return Directory name (caller should free) or NULL on error.
 */
char* util_path_dirname(const char* path)
{
    if (path == NULL)
        return NULL;

    const char* last_sep = strrchr(path, PATH_SEPARATOR);
    if (last_sep == NULL) {
        /* 没有找到分隔符，返回当前目录 */
        char* result = (char*)malloc(2);
        if (result != NULL) {
            strcpy(result, ".");
        }
        return result;
    }

    size_t len = last_sep - path;
    if (len == 0) {
        /* 根目录情况 */
        char* result = (char*)malloc(2);
        if (result != NULL) {
            result[0] = PATH_SEPARATOR;
            result[1] = '\0';
        }
        return result;
    }

    char* result = (char*)malloc(len + 1);
    if (result != NULL) {
        strncpy(result, path, len);
        result[len] = '\0';
    }

    return result;
}

/**
 * @brief Get base name from path.
 * @param path The file path.
 * @return Base name (caller should free) or NULL on error.
 */
char* util_path_basename(const char* path)
{
    if (path == NULL)
        return NULL;

    const char* last_sep       = strrchr(path, PATH_SEPARATOR);
    const char* basename_start = (last_sep != NULL) ? (last_sep + 1) : path;

    size_t len    = strlen(basename_start);
    char*  result = (char*)malloc(len + 1);
    if (result != NULL) {
        strcpy(result, basename_start);
    }

    return result;
}

/**
 * @brief Get file extension from path.
 * @param path The file path.
 * @return File extension (caller should free) or NULL if no extension.
 */
char* util_path_extension(const char* path)
{
    if (path == NULL)
        return NULL;

    char* basename = util_path_basename(path);
    if (basename == NULL)
        return NULL;

    const char* last_dot = strrchr(basename, '.');
    char*       result   = NULL;

    if (last_dot != NULL && last_dot != basename) {
        size_t len = strlen(last_dot);
        result     = (char*)malloc(len + 1);
        if (result != NULL) {
            strcpy(result, last_dot);
        }
    }

    free(basename);
    return result;
}

/**
 * @brief Normalize path separators.
 * @param path The file path.
 * @return Normalized path (caller should free) or NULL on error.
 */
char* util_path_normalize(const char* path)
{
    if (path == NULL)
        return NULL;

    size_t path_len = strlen(path);
    char*  result   = (char*)malloc(path_len + 1);
    if (result == NULL)
        return NULL;

    strcpy(result, path);

    /* 将所有分隔符统一为当前平台的分隔符 */
    for (size_t i = 0; i < path_len; i++) {
        if (result[i] == '/' || result[i] == '\\') {
            result[i] = PATH_SEPARATOR;
        }
    }

    return result;
}

/**
 * @brief Check if path is absolute.
 * @param path The file path.
 * @return true if path is absolute, false otherwise.
 */
bool util_path_is_absolute(const char* path)
{
    if (path == NULL || path[0] == '\0')
        return false;

#ifdef _WIN32
    /* Windows: 检查驱动器号或UNC路径 */
    if ((strlen(path) >= 2 && path[1] == ':') || (strlen(path) >= 2 && path[0] == '\\' && path[1] == '\\')) {
        return true;
    }
#else
    /* Unix/Linux: 检查是否以 '/' 开头 */
    if (path[0] == '/') {
        return true;
    }
#endif

    return false;
}
