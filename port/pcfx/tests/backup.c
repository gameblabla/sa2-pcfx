#include <assert.h>
#include <string.h>
#include "global.h"
#include "game/sa2/save.h"
#include "malloc_ewram.h"

u32 gFlags;
u16 Random(void) { return 123; }

static unsigned char files[4][4096];
static unsigned lengths[4], writes;
static int fail, card_free;
extern int PcfxCardAvailable(void *);
extern void PcfxSelectCard(int);
int filesys_diskfree(const char *path)
{
    assert(!strcmp(path, "/CARD"));
    return card_free;
}

static int slot(const char *path)
{
    assert(!strncmp(path, "/SRAM/", 6) || !strncmp(path, "/CARD/", 6));
    assert(!strcmp(path + 6, "SA2/SAVE0.DAT") || !strcmp(path + 6, "SA2/SAVE1.DAT"));
    return 2 * (path[1] == 'C') + (strstr(path, "SAVE1") != NULL);
}

int filesys_init(void *scratch, unsigned size) { return !scratch || size < 8192 ? -30 : 0; }
int filesys_mkdir(const char *path) { return strcmp(path, "/SRAM/SA2") && strcmp(path, "/CARD/SA2") ? -1 : 0; }
int filesys_load_file(const char *path, void *dest, unsigned size, unsigned *got)
{
    int i = slot(path);
    if (!lengths[i]) return -15;
    *got = size < lengths[i] ? size : lengths[i];
    memcpy(dest, files[i], *got);
    return 0;
}
int filesys_save_file(const char *path, const void *src, unsigned size)
{
    int i = slot(path);
    writes++;
    if (fail) return -1;
    assert(size <= sizeof files[i]);
    lengths[i] = size;
    memcpy(files[i], src, size);
    return 0;
}
int filesys_remove(const char *path) { lengths[slot(path)] = 0; return 0; }

static void boot(void)
{
    EwramInitHeap();
    SaveInit();
}

int main(void)
{
    boot();
    assert(!SaveGameExists());
    assert(NewSaveGame());
    gLoadedSaveGame->difficultyLevel = 1;
    gLoadedSaveGame->timeLimitDisabled = TRUE;
    gLoadedSaveGame->language = 3;
    gLoadedSaveGame->buttonConfig = (struct ButtonConfig){ B_BUTTON, R_BUTTON, A_BUTTON };
    gLoadedSaveGame->score = 125;
    assert(WriteSaveGame());
    gLoadedSaveGame->score = 500;
    fail = 1;
    assert(!WriteSaveGame());
    fail = 0;
    assert(WriteSaveGame() && writes == 4);
    boot();
    assert(SaveGameExists() && LoadSaveGame() && gLoadedSaveGame->score == 500);
    assert(gLoadedSaveGame->difficultyLevel == 1 && gLoadedSaveGame->timeLimitDisabled);
    assert(gLoadedSaveGame->language == 3);
    assert(gLoadedSaveGame->buttonConfig.jump == B_BUTTON && gLoadedSaveGame->buttonConfig.attack == R_BUTTON
           && gLoadedSaveGame->buttonConfig.trick == A_BUTTON);
    files[0][24] ^= 1;
    boot();
    assert(LoadSaveGame() && gLoadedSaveGame->score == 125);
    assert(lengths[0] && lengths[1]);
    gLoadedSaveGame->score = 750;
    assert(WriteSaveGame());
    lengths[0] /= 2;
    boot();
    assert(LoadSaveGame() && gLoadedSaveGame->score == 125);

    char work[8192];
    card_free = -19;
    assert(!PcfxCardAvailable(work));
    card_free = 0;
    assert(PcfxCardAvailable(work));
    PcfxSelectCard(1);
    boot();
    assert(!SaveGameExists());
    gLoadedSaveGame->unlockedLevels[0] = 3;
    assert(WriteSaveGame());
    boot();
    assert(LoadSaveGame() && gLoadedSaveGame->unlockedLevels[0] == 3);
    gLoadedSaveGame->unlockedCharacters |= 2;
    assert(WriteSaveGame());
    boot();
    assert(LoadSaveGame() && (gLoadedSaveGame->unlockedCharacters & 2));
    assert(lengths[2] && lengths[3]);
    PcfxSelectCard(0);
    boot();
    assert(LoadSaveGame() && gLoadedSaveGame->score == 125);
    assert(!gLoadedSaveGame->unlockedLevels[0]);
}
