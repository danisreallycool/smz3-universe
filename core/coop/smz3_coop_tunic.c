#include <stddef.h>
#include <stdint.h>
#include "smz3_coop_tunic.h"

const char *const SMZ_TUNIC_NAMES[SMZ_TUNICS] = {"Sprite's own", "Blue", "Green", "Purple", "Red", "Orange", "Yellow", "Lime",
                                                "Teal", "Cyan", "Navy", "Pink", "Magenta", "Brown", "White", "Black"};
static const uint32_t TUNIC_RGB[SMZ_TUNICS] = {0, 0x4F9DE0, 0x5CC26B, 0xB07CE8, 0xE86A5A, 0xF0902C, 0xF0D840, 0xA8E048,
                                               0x30B0A0, 0x58D8F0, 0x3048B0, 0xF098C8, 0xD048C0, 0x8C5A30, 0xF0F0F0, 0x303038};

int smz_tunic_value(int i)
{
    if (i <= 0 || i >= SMZ_TUNICS) return 0;
    uint32_t c = TUNIC_RGB[i];
    return 0x8000 | (int)((c >> 19 & 31) | (c >> 11 & 31) << 5 | (c >> 3 & 31) << 10);
}

const char *smz_tunic_name(int value)
{
    for (int i = 1; i < SMZ_TUNICS; i++)
        if (value && smz_tunic_value(i) == value) return SMZ_TUNIC_NAMES[i];
    return NULL;
}
