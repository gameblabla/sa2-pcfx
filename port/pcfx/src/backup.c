#include <pcfx/filesys.h>
#include <string.h>

// Never format backup RAM. The game rotates two files, keeping the previous
// generation available until its replacement has been read back successfully.
#define DIR FILESYS_PATH_INTERNAL "/SA2"
static const char *const paths[] = { DIR "/SAVE0.DAT", DIR "/SAVE1.DAT" };
static u32 scratch[512];

int PcfxReadSave(unsigned slot, void *dest, unsigned size)
{
    u32 got = 0;
    return slot < 2 && filesys_init(scratch, sizeof scratch) >= 0
        && filesys_load_file(paths[slot], dest, size, &got) >= 0 && got == size;
}

int PcfxWriteSave(unsigned slot, const void *src, unsigned size)
{
    static u32 verify[1024];
    if (slot >= 2 || size > sizeof verify || filesys_init(scratch, sizeof scratch) < 0) return 1;
    int rc = filesys_mkdir(DIR);
    if (rc < 0 && rc != FILESYS_ERR_ALREADY_EXISTS) return 1;
    if (filesys_save_file(paths[slot], src, size) < 0) return 1;
    return !PcfxReadSave(slot, verify, size) || memcmp(src, verify, size) != 0;
}

int PcfxEraseSave(unsigned slot)
{
    if (slot >= 2 || filesys_init(scratch, sizeof scratch) < 0) return 1;
    int rc = filesys_remove(paths[slot]);
    return rc < 0 && rc != FILESYS_ERR_NOT_FOUND;
}
