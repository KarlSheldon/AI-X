#ifndef LIBRARIES_KEYMAP_H
#define LIBRARIES_KEYMAP_H
#include "exec/types.h"

struct KeyMap {
    const char *km_Name;
    const char  km_Unshifted[128];
    const char  km_Shifted[128];
    const char  km_Alt[128];
};

const struct KeyMap *AskKeyMapDefault(void);
void SetKeyMapDefault(const struct KeyMap *km);
WORD MapRawKey(UWORD rawkey, UWORD qual, char *buffer, LONG length, const struct KeyMap *km);
LONG MapANSI(const char *str, LONG count, char *buffer, LONG length, const struct KeyMap *km);

#endif
