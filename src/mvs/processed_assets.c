#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "mvs/memintrf.h"
#include "mvs/processed_assets.h"
#include "common/path_utils.h"
#include "common/runtime_paths.h"
#include "common/zip_archive.h"

static int processed_asset_uses_parent(int type)
{
    switch (type)
    {
    case MVS_PROCESSED_CROM: return use_parent_crom;
    case MVS_PROCESSED_SROM: return use_parent_srom;
    case MVS_PROCESSED_VROM: return use_parent_vrom;
    case MVS_PROCESSED_INFO:
    default:
        return use_parent_crom && use_parent_srom && use_parent_vrom;
    }
}


static bool processed_root_has_assets(const char *root)
{
    char path[PATH_MAX];
    const char *names[2] = { game_name, parent_name };

    if (root == NULL || root[0] == '\0')
        return false;

    for (size_t i = 0; i < 2; i++)
    {
        const char *name = names[i];
        if (name[0] == '\0')
            continue;
        if (path_format(path, sizeof(path), "%s/%s_cache/cache_info", root, name) &&
            access(path, R_OK) == 0)
            return true;
        if (path_format(path, sizeof(path), "%s/%s_cache.zip", root, name) &&
            access(path, R_OK) == 0)
            return true;
    }
    return false;
}

const char *mvs_processed_asset_root(void)
{
    if (processed_root_has_assets(processed_dir))
        return processed_dir;
#if USE_CACHE
    /* Compatibility for pre-migration installs. Full-resident/no-cache builds
     * intentionally never consult the legacy cache/ root. */
    if (processed_root_has_assets(cache_dir))
        return cache_dir;
#endif
    return processed_dir;
}

static const char *processed_asset_name(int type)
{
    switch (type)
    {
    case MVS_PROCESSED_INFO: return "cache_info";
    case MVS_PROCESSED_CROM: return "crom";
    case MVS_PROCESSED_SROM: return "srom";
    case MVS_PROCESSED_VROM: return "vrom";
    default: return NULL;
    }
}

int mvs_processed_asset_open(int type)
{
    const char *name = processed_asset_name(type);
    const char *root = mvs_processed_asset_root();
    char path[PATH_MAX];
    int fd = -1;

    if (name == NULL)
        return -1;
    if (processed_asset_uses_parent(type) && parent_name[0])
    {
        if (path_format(path, sizeof(path), "%s/%s_cache/%s", root, parent_name, name))
            fd = open(path, O_RDONLY, 0777);
    }
    if (fd < 0 && path_format(path, sizeof(path), "%s/%s_cache/%s", root, game_name, name))
        fd = open(path, O_RDONLY, 0777);
    return fd;
}

size_t mvs_processed_asset_zip_read(int type, const char *name, void *buf, size_t size)
{
    zip_archive_t archive = {0};
    zip_entry_t entry = {0};
    const char *root = mvs_processed_asset_root();
    char path[PATH_MAX];
    size_t bytes = 0;

    if (processed_asset_uses_parent(type) && parent_name[0] &&
        path_format(path, sizeof(path), "%s/%s_cache.zip", root, parent_name) &&
        zip_archive_open(&archive, path))
    {
        if (zip_entry_open(&archive, name, &entry))
        {
            bytes = zip_entry_read(&entry, buf, size);
            if (!zip_entry_close(&entry)) bytes = 0;
            zip_archive_close(&archive);
            return bytes;
        }
        zip_archive_close(&archive);
    }

    if (!path_format(path, sizeof(path), "%s/%s_cache.zip", root, game_name) ||
        !zip_archive_open(&archive, path))
        return 0;
    if (zip_entry_open(&archive, name, &entry))
    {
        bytes = zip_entry_read(&entry, buf, size);
        if (!zip_entry_close(&entry)) bytes = 0;
    }
    zip_archive_close(&archive);
    return bytes;
}


#if USE_CACHE
/* ROMCNV stores the entire V-ROM in one deflate stream. The YM2610 needs
 * random reads, so expand it once alongside the ZIP, using bounded RAM.
 * Include the source CRC in the name so a reconversion invalidates it. */
static int open_zip_vrom(zip_archive_t *archive, const char *path, size_t size)
{
    zip_entry_t entry = {0};
    uint8_t *buffer;
    size_t remaining = size;
    int fd = open(path, O_RDONLY);
    bool ok;

    if (fd >= 0)
    {
        if (lseek(fd, 0, SEEK_END) == (off_t)size && lseek(fd, 0, SEEK_SET) == 0)
            return fd;
        close(fd);
    }

    buffer = malloc(64 * 1024);
    if (!buffer)
        return -1;
    if (!zip_entry_open(archive, "vrom", &entry))
    {
        free(buffer);
        return -1;
    }

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    while (fd >= 0 && remaining)
    {
        size_t chunk = remaining < 64 * 1024 ? remaining : 64 * 1024;
        if (zip_entry_read(&entry, buffer, chunk) != chunk)
            break;
        /* Never publish a full-length file before miniz verifies the CRC.
         * Some console filesystems do not support atomic rename. */
        if (chunk == remaining && !zip_entry_close(&entry))
            break;
        if (write(fd, buffer, chunk) != (ssize_t)chunk)
            break;
        remaining -= chunk;
    }
    zip_entry_close(&entry);
    free(buffer);
    if (fd < 0)
        return -1;
    ok = close(fd) == 0 && remaining == 0;
    if (!ok)
    {
        remove(path);
        return -1;
    }
    return open(path, O_RDONLY);
}

int mvs_processed_zip_vrom_open(char *path, size_t capacity, size_t size)
{
    const char *root = mvs_processed_asset_root();
    const char *names[] = { parent_name, game_name };
    zip_entry_info_t info;

    if (!size)
        return -1;
    for (int i = use_parent_vrom && parent_name[0] ? 0 : 1; i < 2; ++i)
    {
        zip_archive_t archive = {0};
        int fd = -1;
        if (!path_format(path, capacity, "%s/%s_cache.zip", root, names[i]) ||
            !zip_archive_open(&archive, path))
            continue;
        if (!zip_archive_stat(&archive, "vrom", &info))
        {
            zip_archive_close(&archive);
            continue;
        }
        if (info.size == size &&
            path_format(path, capacity, "%s/%s_cache.%08x.vrom", root,
                names[i], (unsigned)info.crc32))
            fd = open_zip_vrom(&archive, path, size);
        zip_archive_close(&archive);
        return fd;
    }
    return -1;
}
#endif

static bool processed_asset_read_exact_fd(int fd, void *dst, size_t size)
{
    uint8_t *out = dst;
    size_t done = 0;

    while (done < size)
    {
        ssize_t got = read(fd, out + done, size - done);
        if (got <= 0)
            return false;
        done += (size_t)got;
    }
    return true;
}

static bool processed_asset_open_zip(int type, zip_archive_t *archive)
{
    const char *root = mvs_processed_asset_root();
    char path[PATH_MAX];

    if (processed_asset_uses_parent(type) && parent_name[0] &&
        path_format(path, sizeof(path), "%s/%s_cache.zip", root, parent_name) &&
        zip_archive_open(archive, path))
        return true;

    return path_format(path, sizeof(path), "%s/%s_cache.zip", root, game_name) &&
        zip_archive_open(archive, path);
}

bool mvs_processed_info_read(char version[8], uint8_t *usage, size_t usage_size)
{
    int fd = mvs_processed_asset_open(MVS_PROCESSED_INFO);

    if (fd >= 0)
    {
        bool ok = processed_asset_read_exact_fd(fd, version, 8) &&
            processed_asset_read_exact_fd(fd, usage, usage_size);
        close(fd);
        return ok;
    }

    zip_archive_t archive = {0};
    zip_entry_t entry = {0};
    bool ok = false;

    if (!processed_asset_open_zip(MVS_PROCESSED_INFO, &archive))
        return false;
    if (zip_entry_open(&archive, "cache_info", &entry))
    {
        ok = zip_entry_read(&entry, version, 8) == 8 &&
            zip_entry_read(&entry, usage, usage_size) == usage_size &&
            zip_entry_close(&entry);
    }
    zip_archive_close(&archive);
    return ok;
}

bool mvs_processed_crom_read(uint8_t *dst, size_t size)
{
    int fd = mvs_processed_asset_open(MVS_PROCESSED_CROM);

    if (fd >= 0)
    {
        bool ok = processed_asset_read_exact_fd(fd, dst, size);
        close(fd);
        return ok;
    }

    zip_archive_t archive = {0};
    bool ok = false;
    size_t offset = 0;
    unsigned block = 0;

    if (!processed_asset_open_zip(MVS_PROCESSED_CROM, &archive))
        return false;

    ok = true;
    while (offset < size)
    {
        static const char hex[] = "0123456789abcdef";
        char name[4];
        zip_entry_t entry = {0};
        size_t bytes = size - offset;

        if (bytes > 0x10000)
            bytes = 0x10000;
        if (block > 0xfff)
        {
            ok = false;
            break;
        }
        name[0] = hex[(block >> 8) & 0xf];
        name[1] = hex[(block >> 4) & 0xf];
        name[2] = hex[block & 0xf];
        name[3] = '\0';

        if (!zip_entry_open(&archive, name, &entry) ||
            zip_entry_read(&entry, dst + offset, bytes) != bytes ||
            !zip_entry_close(&entry))
        {
            if (zip_entry_is_open(&entry))
                zip_entry_close(&entry);
            ok = false;
            break;
        }
        offset += bytes;
        block++;
    }
    zip_archive_close(&archive);
    return ok;
}
