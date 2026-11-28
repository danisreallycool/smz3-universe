/* Writes the world goal icons the apps cut from the player's ROMs as .pv files, for tools/gen_site_rom_icons.py to turn
 * into the site's PNGs. It builds core/gen/smz3_goalicons.c in, to reuse its sheet decoder for Lanmola, which is no goal.
 *   gen_site_rom_icons <Super Metroid rom> <ALttP rom> <out dir> */
#include <stdio.h>
#include "smz3_goalicons.c"

static uint8_t *load(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return NULL; }
    fclose(f);
    *len = (size_t)n;
    if (*len % 0x8000 == 0x200) { *len -= 0x200; return d + 0x200; }   /* copier header */
    return d;
}

static void put(const char *name, const uint8_t *pv, size_t n, void *ctx)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.pv", (const char *)ctx, name);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(pv, 1, n, f); fclose(f); }
}

int main(int argc, char **argv)
{
    if (argc != 4) { fprintf(stderr, "usage: %s <Super Metroid rom> <ALttP rom> <out dir>\n", argv[0]); return 2; }
    size_t sl = 0, zl = 0;
    uint8_t *sm = load(argv[1], &sl), *z3 = load(argv[2], &zl);
    if (!sm || !z3) { fprintf(stderr, "cannot read the ROMs\n"); return 1; }
    int made = smz_goal_icons(sm, sl, z3, zl, put, argv[3]);
    static const Piece lanmola = {0x31, 0, 0, 16, 16, 0, 0, 0};   /* its head, light world palette 0 */
    memset(icon, 0, sizeof icon);
    if (z3_sheet(z3, zl, lanmola.sheet, 0)) { place(&lanmola, 16, 16); made += emit("boss_lanmola", 16, 16, put, argv[3]); }
    printf("%d icons\n", made);
    return 0;
}
