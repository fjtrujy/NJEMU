#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <miniz.h>
#include "common/runtime_paths.h"
#include "mvs/processed_assets.h"

char processed_dir[PATH_MAX] = ".";
char cache_dir[PATH_MAX];
char game_name[16] = "testclone";
char parent_name[16] = "testparent";
int use_parent_crom, use_parent_srom, use_parent_vrom;
static unsigned char samples[2 * 65536 + 31];

static void make_archive(const char *path, const char *entry)
{
    mz_zip_archive writer = {0};
    assert(mz_zip_writer_init_file(&writer, path, 0));
    assert(mz_zip_writer_add_mem(&writer, entry, samples, sizeof(samples), MZ_BEST_SPEED));
    assert(mz_zip_writer_finalize_archive(&writer));
    assert(mz_zip_writer_end(&writer));
}

static void check_audio(char *path)
{
    unsigned char part[32];
    int fd = mvs_processed_zip_vrom_open(path, PATH_MAX, sizeof(samples));
    assert(fd >= 0);
    assert(lseek(fd, 0, SEEK_CUR) == 0);
    assert(lseek(fd, -32, SEEK_END) == (off_t)sizeof(samples) - 32);
    assert(read(fd, part, sizeof(part)) == sizeof(part));
    assert(memcmp(part, samples + sizeof(samples) - sizeof(part), sizeof(part)) == 0);
    assert(lseek(fd, 65530, SEEK_SET) == 65530);
    assert(read(fd, part, sizeof(part)) == sizeof(part));
    assert(memcmp(part, samples + 65530, sizeof(part)) == 0);
    close(fd);
}

int main(void)
{
    char path[PATH_MAX], old[PATH_MAX];
    for (size_t i = 0; i < sizeof(samples); ++i)
        samples[i] = (unsigned char)(i * 13 + (i >> 16));

    make_archive("testparent_cache.zip", "vrom");
    use_parent_vrom = 1;
    assert(mvs_processed_zip_vrom_open(path, sizeof(path), sizeof(samples) - 1) < 0);
    check_audio(old);
    check_audio(path);
    assert(strcmp(old, path) == 0);
    assert(truncate(path, 100) == 0);
    check_audio(path);

    /* A replacement ZIP with the same length must not reuse stale audio. */
    samples[65531]++;
    make_archive("testparent_cache.zip", "vrom");
    check_audio(path);
    assert(strcmp(old, path) != 0);
    remove(old);
    remove(path);

    use_parent_vrom = 0;
    assert(mvs_processed_zip_vrom_open(path, sizeof(path), sizeof(samples)) < 0);
    make_archive("testparent_cache.zip", "cache_info");
    make_archive("testclone_cache.zip", "vrom");
    use_parent_vrom = 1;
    check_audio(path);
    assert(strstr(path, "testclone_cache.") != NULL);
    remove(path);

    /* Corrupt the central directory CRC. A failed extraction must not
     * leave behind a full-length file that a later launch could trust. */
    FILE *zip = fopen("testclone_cache.zip", "r+b");
    assert(zip);
    /* One entry, no extra fields or archive comment. */
    assert(fseek(zip, -(22 + 46 + 4) + 16, SEEK_END) == 0);
    int crc_byte = fgetc(zip);
    assert(crc_byte != EOF && fseek(zip, -1, SEEK_CUR) == 0);
    assert(fputc(crc_byte ^ 1, zip) != EOF);
    assert(fclose(zip) == 0);
    assert(mvs_processed_zip_vrom_open(path, sizeof(path), sizeof(samples)) < 0);
    assert(access(path, F_OK) != 0);
    remove("testparent_cache.zip");
    remove("testclone_cache.zip");
    return 0;
}
