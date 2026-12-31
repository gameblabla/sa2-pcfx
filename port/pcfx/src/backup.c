#include <pcfx/filesys.h>
#include <string.h>

// Never format backup RAM. The game rotates two files, keeping the previous
// generation available until its replacement has been read back successfully.
#define INTERNAL FILESYS_PATH_INTERNAL "/SA2"
#define CARD FILESYS_PATH_EXTERNAL "/SA2"
static const struct {
    const char *dir, *files[2];
} volumes[] = {
    { INTERNAL, { INTERNAL "/SAVE0.DAT", INTERNAL "/SAVE1.DAT" } },
    { CARD, { CARD "/SAVE0.DAT", CARD "/SAVE1.DAT" } },
};
// Keep the boot choice across engine resets, even if the card is removed.
static unsigned external;
// The retail BIOS returns -30 with 2 KiB. Reserve its persistent heap
// alongside the game's save buffers each time EngineInit resets EWRAM.
enum { BIOS_HEAP_BYTES = 8192 };
extern void *EwramMalloc(unsigned size);
static void *scratch;

int PcfxCardAvailable(void *work)
{
    return filesys_init(work, BIOS_HEAP_BYTES) >= 0 && filesys_diskfree(FILESYS_PATH_EXTERNAL) >= 0;
}

void PcfxSelectCard(int use_card) { external = !!use_card; }

void PcfxBackupInit(void) { scratch = EwramMalloc(BIOS_HEAP_BYTES); }

int PcfxReadSave(unsigned slot, void *dest, unsigned size)
{
    u32 got = 0;
    return slot < 2 && filesys_init(scratch, BIOS_HEAP_BYTES) >= 0
        && filesys_load_file(volumes[external].files[slot], dest, size, &got) >= 0 && got == size;
}

int PcfxWriteSave(unsigned slot, const void *src, unsigned size)
{
    u32 verify[1024];
    if (slot >= 2 || size > sizeof verify || filesys_init(scratch, BIOS_HEAP_BYTES) < 0) return 1;
    int rc = filesys_mkdir(volumes[external].dir);
    if (rc < 0 && rc != FILESYS_ERR_ALREADY_EXISTS) return 1;
    if (filesys_save_file(volumes[external].files[slot], src, size) < 0) return 1;
    return !PcfxReadSave(slot, verify, size) || memcmp(src, verify, size) != 0;
}

int PcfxEraseSave(unsigned slot)
{
    if (slot >= 2 || filesys_init(scratch, BIOS_HEAP_BYTES) < 0) return 1;
    int rc = filesys_remove(volumes[external].files[slot]);
    return rc < 0 && rc != FILESYS_ERR_NOT_FOUND;
}
