#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "smz3_coop_tunic.h"
#include "smz3_coop_mails.h"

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

static int lum(int bgr) { return (bgr & 31) * 3 + (bgr >> 5 & 31) * 6 + (bgr >> 10 & 31); }

static int shade(int bgr, int pct)
{
    int r = (bgr & 31) * pct / 100, g = (bgr >> 5 & 31) * pct / 100, b = (bgr >> 10 & 31) * pct / 100;
    return r | g << 5 | b << 10;
}

/* out[1..15] with the tunic over the entries in mask (bit i: entry i + 1) */
static void tint(uint16_t out[16], int mask, int tunic)
{
    int idx[15], n = 0;
    for (int i = 0; i < 15; i++) if (mask >> i & 1) idx[n++] = i + 1;
    for (int a = 0; a < n; a++)   /* brightest first */
        for (int b = a + 1; b < n; b++)
            if (lum(out[idx[b]]) > lum(out[idx[a]])) { int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
    for (int r = 0; r < n; r++) out[idx[r]] = (uint16_t)shade(tunic & 0x7FFF, r == 0 ? 100 : r == 1 ? 75 : 56);
}

static int rd16(const uint8_t *p, int a) { return p[a] | p[a + 1] << 8; }

void smz_tunic_recolour(const uint8_t *pal, uint16_t out[16], int tunic)
{
    int mask = 0;
    for (int i = 0; i < 15; i++)
        if (i + 1 != 13 && (rd16(pal, i * 2) != rd16(pal, 30 + i * 2) || rd16(pal, i * 2) != rd16(pal, 60 + i * 2))) mask |= 1 << i;
    tint(out, mask, tunic);
}

void smz_tunic_preview(const char *sprite, uint8_t *pv, size_t len, int tunic)
{
    if (!(tunic & 0x8000) || !sprite || len < 2 || (size_t)pv[0] * pv[1] * 4 + 2 > len) return;
    int lo = 0, hi = (int)(sizeof SMZ_LINK_MAILS / sizeof *SMZ_LINK_MAILS) - 1, k = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, c = strcmp(SMZ_LINK_MAILS[mid].name, sprite);
        if (!c) { k = mid; break; }
        if (c < 0) lo = mid + 1; else hi = mid - 1;
    }
    if (k < 0) return;
    uint16_t out[16] = {0};
    memcpy(out + 1, SMZ_LINK_MAILS[k].green, sizeof SMZ_LINK_MAILS[k].green);
    tint(out, SMZ_LINK_MAILS[k].mask, tunic);
    for (size_t p = 2; p + 3 < len && p < 2 + (size_t)pv[0] * pv[1] * 4; p += 4) {   /* a preview's colour is the BGR555 one x 8 */
        if (!pv[p + 3]) continue;
        for (int i = 0; i < 15; i++) {
            int c = SMZ_LINK_MAILS[k].green[i];
            if (!(SMZ_LINK_MAILS[k].mask >> i & 1) || pv[p] != (c & 31) << 3 || pv[p + 1] != (c >> 5 & 31) << 3 || pv[p + 2] != (c >> 10 & 31) << 3) continue;
            pv[p] = (uint8_t)((out[i + 1] & 31) << 3); pv[p + 1] = (uint8_t)((out[i + 1] >> 5 & 31) << 3); pv[p + 2] = (uint8_t)((out[i + 1] >> 10 & 31) << 3);
            break;
        }
    }
}

int smz_tunic_swatch(const char *key, uint8_t pv[6])
{
    if (strncmp(key, "swatch/", 7)) return 0;
    int c = (int)strtol(key + 7, NULL, 16);
    pv[0] = pv[1] = 1;
    pv[2] = (uint8_t)((c & 31) << 3); pv[3] = (uint8_t)((c >> 5 & 31) << 3); pv[4] = (uint8_t)((c >> 10 & 31) << 3); pv[5] = 255;
    return 1;
}
