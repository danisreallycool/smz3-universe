#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "smz3_ui_gen.h"
#include "smz3_itemopts.h"
#include "smz3_ui_items.h"
#include "smz3_plando.h"
#include "smz3_jingles_data.h"
#include "smz3_runlogic.h"
#include "smz3_run.h"
#include "smz3_sm.h"
#include "z3_generate.h"

static const char *const N_KEYS[] = {"None", "Both games", "Zelda only", "Metroid only", "Random"};
static const char *const N_PLACE[] = {"Anywhere", "Dungeons + Metroid", "Crystal dungeons + Metroid", "Vanilla game", "Opposite game"};
static const char *const N_DOOR[] = {"Closed", "Open", "Random"};
static const char *const N_MAP[] = {"Whole map", "Discovered only"};
static const char *const N_FILTER[] = {"None (sharp)", "Smooth", "CRT", "LCD"};
static const char *const N_SHAPE[] = {"Original (4:3)", "Wide (16:9)", "Square pixels (8:7)"};
static const char *const N_HELP[] = {"All helps", "Limited helps", "No helps"};
static const char *const N_WALL[] = {"Easy", "Normal", "Medium", "Hard"};
static const char *const N_MODE[] = {"Vanilla", "All Dungeons", "Spazer Hunt"};
static const char *const N_SMLOGIC[] = {"Casual", "Tournament"};
static const char *const N_SMPLACE[] = {"Full", "Major/minor split"};
static const char *const N_SMGEN[] = {"Classic", "Map Rando"};
/* Map Rando: the shown names, then upstream's preset names (data/presets of the packed data) in the same order */
static const char *const N_MRPRESET[] = {"Beginner", "Season 5", "Mentor Tournament", "Expert Challenge"};
static const char *const MR_PRESETS[] = {"Default", "Community Race Season 5", "Mentor Tournament", "Summer Series Expert Challenge"};
static const char *const N_MRSKILL[] = {"Preset's own", "Basic", "Medium", "Hard", "Very Hard", "Expert", "Extreme", "Insane", "Beyond"};
/* A Link to the Past alone: the values of Z3_OPTIONS (core/z3gen/z3_options_gen.c) in its order, so an index is a value there */
static const char *const N_Z3STATE[] = {"Standard", "Open", "Inverted", "Retro"};
static const char *const N_Z3GOAL[] = {"Defeat Ganon", "Fast Ganon", "All Dungeons", "Master Sword Pedestal", "Triforce Pieces", "Ganonhunt", "Completionist"};
static const char *const N_Z3CRYSTALS[] = {"None", "1", "2", "3", "4", "5", "6", "7", "Random"};
static const char *const N_Z3DUNGEON[] = {"Standard", "Maps and compasses", "Maps, compasses, keys", "Full keysanity"};
static const char *const N_Z3ACCESS[] = {"100% Inventory", "100% Locations", "Not guaranteed"};
static const char *const N_Z3PLACE[] = {"Basic", "Advanced"};
static const char *const N_Z3SWORDS[] = {"Randomized", "Assured", "Vanilla", "Swordless"};
static const char *const N_Z3POOL[] = {"Normal", "Hard", "Expert"};
static const char *const N_Z3HEART[] = {"Off", "Double", "Normal", "Half", "Quarter"};
static const char *const N_Z3MENU[] = {"Slow", "Normal", "Fast", "Instant"};
static const char *const N_Z3GLITCH[] = {"None", "Overworld Glitches", "Hybrid Major Glitches", "Major Glitches", "No Logic"};
static const char *const N_Z3BOSS[] = {"None", "Simple", "Full", "Random"};
/* "Random" then the jingles in SMZ_JINGLES order (tools/gen_jingles.py); the static assert below keeps the lists in step. */
static const char *const N_JINGLE[] = {"Random", "Vanilla", "Blue Badger", "Battletoads Win", "Vampire Killer", "FF Victory", "KQ5 Town", "Kirby Win",
    "Buffed Kirby Win", "Mega Man Boss Selected", "SNAAAKE", "Pizza Time", "Shadowgate", "Sonic 2 Bonus", "SMB1", "Theme of Super Metroid",
    "YI Castle", "Manbo's Mambo", "Saria's Song", "Zelda Secret"};
_Static_assert(sizeof N_JINGLE / sizeof N_JINGLE[0] == SMZ_JINGLE_COUNT + 1, "jingle names");

/* Order matters: ui_settings reads the first block by index (see enum below). */
enum { O_SEED, O_KEYS, O_PLACE, O_GANON, O_GT, O_TOURIAN, O_LINK, O_SAMUS, O_MAP, O_DARK, O_FILTER, O_SHAPE, O_HELP, O_HELPS, O_PYRAMID, O_DOOR, O_WALL, O_MODE, O_PLANDO, O_JINGLE, O_SPAZ_POOL, O_SPAZ_REQ, O_NERF, O_SAVES, O_MORPH, O_MUSIC, O_REACH, O_FKEYS, O_REWIND, O_ITEM0, O_LOGIC0 = O_ITEM0 + SMZ_ITEMOPT_GROUP_COUNT };

#define B(k, l, t) {k, l, t, OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0}
#define Q(k, l, t) {k, l, t, OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0}
const UiOptDef UI_OPTS[] = {
    {"Seed", "Seed", "0 picks a random seed. Left/right change it by 1, A adds 1000.", OPT_SEED, LEVEL_RUN, 0, 2147483646, 0, 0},
    {"Keysanity", "Keysanity", "Shuffles keys, maps, compasses and keycards.", OPT_ENUM, LEVEL_RUN, 0, 4, 0, N_KEYS},
    {"ItemPlacement", "Item placement", "Where each game's items may end up.", OPT_ENUM, LEVEL_RUN, 0, 4, 0, N_PLACE},
    {"GanonCrystals", "Crystals for Ganon", "Crystals needed to damage Ganon.", OPT_INT, LEVEL_RUN, 0, 7, 7, 0},
    {"GtCrystals", "Crystals for Tower", "Crystals needed to open Ganon's Tower.", OPT_INT, LEVEL_RUN, 0, 7, 7, 0},
    {"TourianBosses", "Bosses for Tourian", "Metroid bosses to beat before Tourian opens.", OPT_INT, LEVEL_RUN, 0, 4, 4, 0},
    {"LinkSprite", "Link sprite", "Sprite for A Link to the Past.", OPT_SPRITE, LEVEL_RUN, 0, 0, 0, 0},
    {"SamusSprite", "Samus sprite", "Sprite for Super Metroid.", OPT_SPRITE, LEVEL_RUN, 0, 0, 0, 0},
    {"MapMode", "Tracker map", "Whole map shows every check; discovered only shows what you have found.", OPT_ENUM, LEVEL_RUN, 0, 1, 0, N_MAP},
    {"LightDarkRooms", "Light dark rooms", "Light every dark room of A Link to the Past.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    {"ScreenFilter", "Screen filter", "Video filter of the game screen.", OPT_ENUM, LEVEL_RUN, 0, 3, 0, N_FILTER},
    {"ScreenShape", "Screen shape", "Wide stretches the picture to 16:9.", OPT_ENUM, LEVEL_RUN, 0, 2, 0, N_SHAPE},
    {"HelpMode", "Helps", "All: tiles, map dots, free hints. Limited: ask, a few times. None: no help.", OPT_ENUM, LEVEL_RUN, 0, 2, 0, N_HELP},
    {"HelpCount", "Helps available", "Limited mode: how many times you can ask.", OPT_INT, LEVEL_RUN, 1, 15, 3, 0},
    {"PyramidHole", "Pyramid hole", "Closed opens after Ganon's Tower is completed.", OPT_ENUM, LEVEL_RUN, 0, 2, 0, N_DOOR},
    {"TourianBossDoor", "Tourian boss door", "Closed needs the Crateria boss keycard.", OPT_ENUM, LEVEL_RUN, 0, 2, 0, N_DOOR},
    {"WallJumpDifficulty", "Wall jump logic", "How hard the wall jumps in logic may be. Easy never asks for one.", OPT_ENUM, LEVEL_RUN, 0, 3, 2, N_WALL},
    {"GameMode", "Game mode", "Vanilla, All Dungeons or Spazer Hunt (collect spazers).", OPT_ENUM, LEVEL_RUN, 0, 2, 0, N_MODE},
    {"Plando", "Plando", "A plando file from the SMZ3 plando folder replaces the generated seed.", OPT_SPRITE, LEVEL_RUN, 0, 0, 0, 0},
    {"EtecoonsJingle", "Etecoons jingle", "The jingle played when you find the Etecoons. Random picks one from the seed.", OPT_ENUM, LEVEL_RUN, 0, SMZ_JINGLE_COUNT, 0, N_JINGLE},
    {"SpazersInPool", "Spazers in pool", "Spazer Hunt: how many spazers are placed.", OPT_INT, LEVEL_RUN, 1, 60, 40, 0},
    {"SpazersRequired", "Spazers required", "Spazer Hunt: how many you need to beat the game.", OPT_INT, LEVEL_RUN, 1, 60, 30, 0},
    {"NerfedCharge", "Nerfed charge", "Charge the beam from the start, at a third of the damage.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    {"SaveStates", "Save states", "Allow save states in this run. Off keeps the run honest: only the game's own saves.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    {"QuickMorph", "Quick morph", "Super Metroid: the aim-down button turns Samus into a ball; aim up and down share one button.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    {"MusicPackage", "Music package", "Original, random, or an MSU-1 pack from the SMZ3 music folder.", OPT_SPRITE, LEVEL_RUN, 0, 1, 0, 0},
    {"ShowReachable", "Reachable checks", "The tracker map marks the checks you can reach now.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    {"ShowFixedKeys", "Fixed keys", "The dungeon maps mark the keys under pots and on enemies until you take them.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    {"Rewind", "Rewind", "Go back a few seconds while playing. Offline runs only: ladder and daily runs never rewind.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    ITEM_OPT_DEFS
    Q("PreventScrewAttackSoftLock", "No Screw Attack soft locks", "Screw Attack is not expected without the morph ball."),
    Q("PreventFivePowerBombSeed", "No five power bomb seeds", "Expects at least two power bomb upgrades."),
    Q("LeftSandPitRequiresSpringBall", "Left sand pit needs Spring Ball", "Spring ball is expected for the left sand pit."),
    Q("LaunchPadRequiresIceBeam", "Launchpad needs Ice Beam", "Ice beam is expected to freeze the boyons."),
    Q("WaterwayNeedsGravitySuit", "Waterway needs Gravity Suit", "Gravity suit is expected for the Waterway."),
    Q("EasyEastCrateriaSkyItem", "Easy East Crateria sky item", "Space jump or speed booster is expected."),
    Q("EasyBlueBrinstarTop", "Easy Blue Brinstar top", "Space jump or gravity suit is expected."),
    Q("KholdstareNeedsCaneOfSomaria", "Kholdstare needs Somaria", "Cane of Somaria is expected."),
    Q("ZoraNeedsRupeeItems", "Zora needs rupee items", "Rupee items are expected for Zora."),
    Q("QuarterMagic", "Quarter magic", "Assume quarter magic in logic."),
    Q("PreventLowResourceDarkWorld", "No low resource Dark World", "Avoid starting the Dark World without resources."),
    B("FireRodDarkRooms", "Fire rod dark rooms", "Fire rod may light dark rooms."),
    B("InfiniteBombJump", "Infinite bomb jump", "Allow infinite bomb jumps."),
    B("ParlorSpeedBooster", "Parlor speed booster break in", "Allow the parlor speed booster break in."),
    B("MoatSpeedBooster", "Moat speed booster fly by", "Allow the moat speed booster fly by."),
    B("MockBall", "Mockball", "Allow mockball."),
    B("SwordOnlyDarkRooms", "Sword only dark rooms", "Dark rooms may be crossed with only the sword."),
    B("LightWorldSouthFakeFlippers", "Light World south fake flippers", "Allow fake flippers in the south."),
    /* Super Metroid alone (tewtal's generator): only shown, saved and written to the settings in that mode */
    {"SmLogic", "Logic", "Casual expects only easy moves; Tournament may ask for harder ones.", OPT_ENUM, LEVEL_RUN, 0, 1, 1, N_SMLOGIC},
    {"SmPlacement", "Item placement", "Split keeps major items on major spots and minor ones on minor spots.", OPT_ENUM, LEVEL_RUN, 0, 1, 1, N_SMPLACE},
    {"SmRace", "Race seed", "No spoiler: the same seed number gives another seed.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    {"SmGenerator", "Generator", "Classic is tewtal's randomizer; Map Rando (blkerby) rebuilds the whole map, as SM races do.", OPT_ENUM, LEVEL_RUN, 0, 1, 0, N_SMGEN},
    {"SmMrPreset", "Preset", "Map Rando's settings: Beginner for a first seed, Season 5 is the community race league.", OPT_ENUM, LEVEL_RUN, 0, 3, 1, N_MRPRESET},
    {"SmMrSkill", "Skill level", "The tricks Map Rando's logic may ask for.", OPT_ENUM, LEVEL_RUN, 0, 8, 0, N_MRSKILL},
    /* A Link to the Past alone (alttpr's options, z3_option_set): only shown, saved and written to the settings in that mode */
    {"Z3WorldState", "World state", "Open starts in Link's house; Standard with the escape; Inverted in the Dark World; Retro buys arrows and keys.", OPT_ENUM, LEVEL_RUN, 0, 3, 1, N_Z3STATE},
    {"Z3Goal", "Goal", "What ends the run.", OPT_ENUM, LEVEL_RUN, 0, 6, 0, N_Z3GOAL},
    {"Z3TowerOpen", "Crystals for Tower", "Crystals needed to open Ganon's Tower.", OPT_ENUM, LEVEL_RUN, 0, 8, 7, N_Z3CRYSTALS},
    {"Z3GanonOpen", "Crystals for Ganon", "Crystals needed to damage Ganon.", OPT_ENUM, LEVEL_RUN, 0, 8, 7, N_Z3CRYSTALS},
    {"Z3DungeonItems", "Dungeon items", "Which dungeon items may leave their dungeon.", OPT_ENUM, LEVEL_RUN, 0, 3, 0, N_Z3DUNGEON},
    {"Z3Accessibility", "Accessibility", "100% Inventory: every item can be reached; Locations: every place too.", OPT_ENUM, LEVEL_RUN, 0, 2, 0, N_Z3ACCESS},
    {"Z3Placement", "Item placement", "Basic keeps items out of places that need tricks or many hearts.", OPT_ENUM, LEVEL_RUN, 0, 1, 1, N_Z3PLACE},
    {"Z3Swords", "Swords", "Assured starts with a sword; Swordless has none.", OPT_ENUM, LEVEL_RUN, 0, 3, 0, N_Z3SWORDS},
    {"Z3ItemPool", "Item pool", "Hard and Expert take upgrades out of the pool.", OPT_ENUM, LEVEL_RUN, 0, 2, 0, N_Z3POOL},
    {"Z3ItemFunction", "Item functionality", "Hard and Expert weaken some items.", OPT_ENUM, LEVEL_RUN, 0, 2, 0, N_Z3POOL},
    {"Z3Hints", "Hints", "The telepathic tiles tell where items are.", OPT_BOOL, LEVEL_RUN, 0, 1, 1, 0},
    {"Z3Glitches", "Glitches required", "The tricks the logic may ask for; No Logic places items anywhere.", OPT_ENUM, LEVEL_RUN, 0, 4, 0, N_Z3GLITCH},
    {"Z3Tournament", "Tournament", "No spoiler, as alttpr's race seeds.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
    {"Z3HeartBeep", "Heart beep", "How often the low health beep sounds.", OPT_ENUM, LEVEL_RUN, 0, 4, 2, N_Z3HEART},
    {"Z3MenuSpeed", "Menu speed", "How fast the item menu opens.", OPT_ENUM, LEVEL_RUN, 0, 3, 1, N_Z3MENU},
    {"Z3Quickswap", "Item quickswap", "L and R change the item without the menu.", OPT_BOOL, LEVEL_RUN, 0, 1, 1, 0},
    {"Z3BossShuffle", "Boss shuffle", "Simple and Full move the dungeon bosses; Random draws each one.", OPT_ENUM, LEVEL_RUN, 0, 3, 0, N_Z3BOSS},
    {"Z3StartBoots", "Start with boots", "Pegasus Boots from the start, as the Casual Boots races.", OPT_BOOL, LEVEL_RUN, 0, 1, 0, 0},
};
const int UI_OPT_COUNT = sizeof UI_OPTS / sizeof UI_OPTS[0];
/* after O_Z30, in Z3_OPTIONS' order; each is the Z3_OPTIONS entry of its key, whose values it lists in their order */
enum { O_Z3STATE, O_Z3GOAL, O_Z3TOWER, O_Z3GANON, O_Z3DUNGEON, O_Z3ACCESS, O_Z3PLACE, O_Z3SWORDS, O_Z3POOL, O_Z3FUNC, O_Z3HINTS,
       O_Z3GLITCH, O_Z3TOURN, O_Z3HEART, O_Z3MENU, O_Z3SWAP, O_Z3BOSS, O_Z3BOOTS };
static const char *const Z3_KEYS[] = {"world_state", "goals", "tower_open", "ganon_open", "dungeon_items", "accessibility",
    "item_placement", "weapons", "item_pool", "item_functionality", "hints", "glitches_required", "tournament", "heart_beep",
    "menu_speed", "quickswap", "boss_shuffle", "start_boots"};
#define O_Z3N (int)(sizeof Z3_KEYS / sizeof Z3_KEYS[0])   /* the last UI_OPTS rows, one per Z3_OPTIONS entry */
#define O_Z30 (UI_OPT_COUNT - O_Z3N)
#define O_SM0 (O_Z30 - 6)
enum { O_SMLOGIC, O_SMPLACE, O_SMRACE, O_SMGEN, O_MRPRESET, O_MRSKILL };   /* after O_SM0 */

static const Z3Option *z3_opt(int o)
{
    for (int k = 0; k < Z3_OPTION_COUNT; k++) if (!strcmp(Z3_OPTIONS[k].key, Z3_KEYS[o])) return &Z3_OPTIONS[k];
    return NULL;
}

/* The Create run tabs: the popular options, the run itself, what only touches one game, and how it is played. */
const char *const UI_TABS[LEVEL_ITEMS][24] = {
    {"GameMode", "Keysanity", "WallJumpDifficulty", "HelpMode", "HelpCount", "LightDarkRooms", "QuickMorph", "SaveStates", "Rewind",
     "ShowReachable", NULL},
    {"Seed", "GameMode", "Keysanity", "ItemPlacement", "HelpMode", "HelpCount", "MapMode", "Plando", NULL},
    {"GanonCrystals", "GtCrystals", "PyramidHole", "LightDarkRooms", "FireRodDarkRooms", "SwordOnlyDarkRooms",
     "InfiniteBombJump", "MoatSpeedBooster", "LightWorldSouthFakeFlippers", "KholdstareNeedsCaneOfSomaria", "ZoraNeedsRupeeItems",
     "QuarterMagic", "PreventLowResourceDarkWorld", NULL},
    {"TourianBosses", "TourianBossDoor", "EtecoonsJingle", "WallJumpDifficulty", "NerfedCharge", "QuickMorph",
     "SpazersInPool", "SpazersRequired", "PreventScrewAttackSoftLock", "PreventFivePowerBombSeed", "LeftSandPitRequiresSpringBall",
     "LaunchPadRequiresIceBeam", "WaterwayNeedsGravitySuit", "EasyEastCrateriaSkyItem", "EasyBlueBrinstarTop", "ParlorSpeedBooster",
     "MockBall", NULL},
    {"ScreenFilter", "ScreenShape", "SaveStates", "Rewind", "ShowReachable", "ShowFixedKeys", "MusicPackage", NULL},
};
const char *const UI_TABS_SM[LEVEL_ITEMS][24] = {
    {"SmGenerator", "SmLogic", "SmPlacement", "SmMrPreset", "SmMrSkill", "SaveStates", "Rewind", NULL},
    {"Seed", "SmGenerator", "SmLogic", "SmPlacement", "SmRace", "SmMrPreset", "SmMrSkill", "MapMode", NULL},
    {NULL},
    {NULL},
    {"ScreenFilter", "ScreenShape", "SaveStates", "Rewind", NULL},
};
const char *const UI_TABS_Z3[LEVEL_ITEMS][24] = {
    {"Z3WorldState", "Z3Goal", "Z3Swords", "Z3DungeonItems", "Z3Placement", "LightDarkRooms", "SaveStates", "Rewind", NULL},
    {"Seed", "Z3WorldState", "Z3Goal", "Z3TowerOpen", "Z3GanonOpen", "Z3Accessibility", "Z3Placement", "Z3Tournament", "MapMode", NULL},
    {"Z3DungeonItems", "Z3Swords", "Z3StartBoots", "Z3ItemPool", "Z3ItemFunction", "Z3Hints", "Z3Glitches", "Z3BossShuffle", "LightDarkRooms", NULL},
    {NULL},
    {"ScreenFilter", "ScreenShape", "SaveStates", "Rewind", "Z3HeartBeep", "Z3MenuSpeed", "Z3Quickswap", NULL},
};
_Static_assert((int)O_LINK == UIO_LINK && (int)O_SAMUS == UIO_SAMUS && (int)O_PLANDO == UIO_PLANDO && (int)O_JINGLE == UIO_JINGLE && (int)O_MAP == UIO_MAP && (int)O_SHAPE == UIO_SHAPE && (int)O_HELP == UIO_HELP && (int)O_HELPS == UIO_HELPS && (int)O_MODE == UIO_MODE, "option indices");

static SmzPlando g_plando;
static int g_plando_loaded;

int ui_set_plando(const char *yaml, size_t len, char *err, size_t errcap)
{
    g_plando_loaded = 0;
    if (!yaml) return 0;
    if (smz_plando_parse(&g_plando, yaml, len, err, errcap)) return -1;
    g_plando_loaded = 1;
    return 0;
}
const SmzPlando *ui_plando(void) { return g_plando_loaded ? &g_plando : NULL; }
void ui_plando_name(const SmzUi *u, char name[32])
{
    int i = u->value[O_PLANDO];
    name[0] = 0;
    if (i > 0 && i < u->sprite_count[2]) { strncpy(name, u->sprites[2][i], 31); name[31] = 0; }
}

void ui_settings(const SmzUi *u, int32_t seed_if_random, SmzSettings *s, SmzPatchCfg *pc, char link[32], char samus[32])
{
    smz_settings_defaults(s);
    s->seed = u->value[O_SEED] ? u->value[O_SEED] : seed_if_random;
    smz_patch_cfg_defaults(pc, s);                 /* the guids are derived from the seed */
    int k = u->value[O_KEYS];
    if (k == 4) k = (unsigned)s->seed % 4;                      /* Random */
    static const int KEYMAP[4] = {KEYS_None, KEYS_Both, KEYS_Zelda, KEYS_SuperMetroid};
    s->keysanity = KEYMAP[k];
    s->placement_rule = u->value[O_PLACE];
    s->ganon_crystals = u->value[O_GANON];
    s->gt_crystals = u->value[O_GT];
    s->tourian_bosses = u->value[O_TOURIAN];
    int py = u->value[O_PYRAMID], dr = u->value[O_DOOR];
    pc->pyramid_open = py == 2 ? (s->seed >> 3) & 1 : py;
    pc->tourian_door_open = dr == 2 ? (s->seed >> 5) & 1 : dr;
    smz_cfg_set(&s->cfg, "WallJumpDifficulty", u->value[O_WALL]);
    for (int i = O_LOGIC0; i < O_SM0; i++) smz_cfg_set(&s->cfg, UI_OPTS[i].key, u->value[i]);
    s->game_mode = u->value[O_MODE];
    s->spazers_in_pool = u->value[O_SPAZ_POOL];
    s->spazers_required = u->value[O_SPAZ_REQ] < s->spazers_in_pool ? u->value[O_SPAZ_REQ] : s->spazers_in_pool;
    for (int g = 0; g < SMZ_ITEMOPT_GROUP_COUNT; g++) s->item_opt[g] = (uint8_t)u->value[O_ITEM0 + g];
    smz_settings_normalize(s);
    if (s->game_mode == MODE_AllDungeons) pc->pyramid_open = 0;
    pc->pyramid_open = pc->pyramid_open != 0;
    pc->light_dark_rooms = u->value[O_DARK];
    pc->nerfed_charge = u->value[O_NERF];
    pc->quick_morph = u->value[O_MORPH];
    pc->sm_default_controls = 1;   /* the app's Super Metroid layout; the C# oracle and gen_rom leave it off */
    pc->etecoons_jingle = u->value[O_JINGLE];
    pc->hint_tiles = u->value[O_HELP] == 0 ? 15 : 0;   /* hint tiles are part of "all helps" only */
    int li = u->value[O_LINK], si = u->value[O_SAMUS];
    link[0] = samus[0] = 0;
    if (li > 0 && li < u->sprite_count[0]) { strncpy(link, u->sprites[0][li], 31); link[31] = 0; }
    if (si > 0 && si < u->sprite_count[1]) { strncpy(samus, u->sprites[1][si], 31); samus[31] = 0; }
    if (g_plando_loaded) {                 /* the plando decides the seed, the goals, the logic and the doors */
        smz_plando_settings(&g_plando, s);
        SmzPatchCfg guids;
        smz_patch_cfg_defaults(&guids, s);   /* the guids follow the plando's seed */
        memcpy(pc->seed_guid, guids.seed_guid, sizeof pc->seed_guid);
        memcpy(pc->world_guid, guids.world_guid, sizeof pc->world_guid);
        pc->pyramid_open = g_plando.open_pyramid;
        pc->tourian_door_open = g_plando.skip_tourian_door;
        pc->hint_tiles = 0;
        pc->plando = &g_plando;
    }
}

void ui_apply_run_settings(SmzUi *u, const char *json)
{
    static const int KEYIDX[4] = {0, 2, 3, 1};   /* KEYS_None, KEYS_Zelda, KEYS_SuperMetroid, KEYS_Both as the Keysanity option */
    SmzSettings s;
    if (smz_settings_mode(json) == SMZ_MODE_SM) {
        const char *seed = strstr(json, "\"seed\":\"");
        u->value[O_SEED] = seed ? atoi(seed + 8) : 0;
        u->value[O_SM0 + O_SMGEN] = smz_sm_is_maprando(json);
        u->value[O_SM0 + O_MRPRESET] = UI_OPTS[O_SM0 + O_MRPRESET].def;
        u->value[O_SM0 + O_MRSKILL] = 0;
        for (int k = 0; k < (int)(sizeof MR_PRESETS / sizeof *MR_PRESETS); k++) {
            char pat[64];
            snprintf(pat, sizeof pat, "\"preset\":\"%s\"", MR_PRESETS[k]);
            if (strstr(json, pat)) u->value[O_SM0 + O_MRPRESET] = k;
        }
        for (int k = 1; k < (int)(sizeof N_MRSKILL / sizeof *N_MRSKILL); k++) {
            char pat[64];
            snprintf(pat, sizeof pat, "\"skill\":\"%s\"", N_MRSKILL[k]);
            if (strstr(json, pat)) u->value[O_SM0 + O_MRSKILL] = k;
        }
        u->value[O_SM0 + O_SMLOGIC] = !strstr(json, "\"logic\":\"casual\"");
        u->value[O_SM0 + O_SMPLACE] = !strstr(json, "\"placement\":\"full\"");
        u->value[O_SM0 + O_SMRACE] = strstr(json, "\"race\":\"true\"") != NULL;
        u->value[O_SAVES] = strstr(json, "\"saveStates\":true") != NULL;
        u->value[O_REWIND] = strstr(json, "\"rewind\":true") != NULL;
        return;
    }
    if (smz_settings_mode(json) == SMZ_MODE_Z3) {   /* back from alttpr's keys and values, by their place in Z3_OPTIONS */
        const char *seed = strstr(json, "\"seed\":\"");
        u->value[O_SEED] = seed ? atoi(seed + 8) : 0;
        for (int i = O_Z30; i < UI_OPT_COUNT; i++) u->value[i] = UI_OPTS[i].def;
        for (int o = 0; o < O_Z3N; o++) {
            const Z3Option *z = z3_opt(o);
            char pat[40];
            if (o == O_Z3BOOTS) u->value[O_Z30 + o] = strstr(json, "\"start_boots\":\"true\"") != NULL;
            if (!z) continue;
            snprintf(pat, sizeof pat, "\"%s\":\"", z->key);
            const char *at = strstr(json, pat);
            if (!at) continue;
            at += strlen(pat);
            if (!z->values) u->value[O_Z30 + o] = !strncmp(at, "true", 4);
            else for (int v = 0; v < z->n_values && v <= UI_OPTS[O_Z30 + o].max; v++) {
                size_t k = strlen(z->values[v].key);
                if (!strncmp(at, z->values[v].key, k) && at[k] == '"') u->value[O_Z30 + o] = o == O_Z3HINTS ? v == 0 : v;
            }
        }
        u->value[O_SAVES] = strstr(json, "\"saveStates\":true") != NULL;
        u->value[O_REWIND] = strstr(json, "\"rewind\":true") != NULL;
        u->value[O_DARK] = strstr(json, "\"lightDarkRooms\":true") != NULL;
        return;
    }
    smz_logic_settings(json, &s);
    u->value[O_SEED] = s.seed;
    u->value[O_KEYS] = KEYIDX[s.keysanity & 3];
    u->value[O_PLACE] = s.placement_rule;
    u->value[O_GANON] = s.ganon_crystals;
    u->value[O_GT] = s.gt_crystals;
    u->value[O_TOURIAN] = s.tourian_bosses;
    u->value[O_MODE] = s.game_mode;
    u->value[O_SPAZ_POOL] = s.spazers_in_pool;
    u->value[O_SPAZ_REQ] = s.spazers_required;
    u->value[O_WALL] = smz_cfg_get(&s.cfg, "WallJumpDifficulty");
    for (int i = O_LOGIC0; i < O_SM0; i++) u->value[i] = smz_cfg_get(&s.cfg, UI_OPTS[i].key);
    for (int g = 0; g < SMZ_ITEMOPT_GROUP_COUNT; g++) u->value[O_ITEM0 + g] = s.item_opt[g];
    if (strstr(json, "\"saveStates\":false")) u->value[O_SAVES] = 0;
    u->value[O_REWIND] = strstr(json, "\"rewind\":true") != NULL;
}

/* 1 when every option that changes the run's rules is at its default; the seed, sprites, screen, map view and jingle are cosmetic. */
int ui_opt_cosmetic(int i)
{
    return i == O_SEED || i == O_LINK || i == O_SAMUS || i == O_MAP || i == O_FILTER || i == O_SHAPE || i == O_JINGLE || i == O_MORPH || i == O_MUSIC || i == O_REACH || i == O_FKEYS
        || i == O_SM0 + O_SMRACE || i == O_Z30 + O_Z3TOURN || i == O_Z30 + O_Z3HEART || i == O_Z30 + O_Z3MENU || i == O_Z30 + O_Z3SWAP;
}

const char *ui_opt_tip(const SmzUi *u, int i)
{
    if (u->game_mode == SMZ_MODE_SM && u->value[O_SM0 + O_SMGEN]) {
        if (i == O_HELP) return "The tracker's route. All: every step. Limited: a few steps. None: hidden.";
        if (i == O_HELPS) return "Limited: how many route steps you can see.";
    }
    return UI_OPTS[i].tip;
}

int ui_opt_hidden(const SmzUi *u, int i)
{
    int sm = u->game_mode == SMZ_MODE_SM, z3 = u->game_mode == SMZ_MODE_Z3;   /* each game shows only its own options */
    int mr = sm && u->value[O_SM0 + O_SMGEN];   /* Map Rando has its own options, map and Samus */
    if (i >= O_Z30) return !z3;
    if (i == O_SM0 + O_SMGEN) return !sm || (!mr && smz_sm_maprando_state() == SMZ_MR_NONE);
    if (i >= O_SM0 + O_MRPRESET) return !mr;
    if (i >= O_SM0) return !sm || mr;
    if (z3) return !(i == O_SEED || i == O_LINK || i == O_MAP || i == O_FILTER || i == O_SHAPE || i == O_SAVES || i == O_REWIND);
    if (mr && i == O_HELPS) return u->value[O_HELP] != 1;
    if (mr) return !(i == O_SEED || i == O_FILTER || i == O_SHAPE || i == O_SAVES || i == O_REWIND || i == O_HELP);
    if (sm) return !(i == O_SEED || i == O_SAMUS || i == O_MAP || i == O_FILTER || i == O_SHAPE || i == O_SAVES || i == O_REWIND);
    int mode = u->value[O_MODE];
    if (i == O_HELPS) return u->value[O_HELP] != 1;
    if (i == O_SPAZ_POOL || i == O_SPAZ_REQ) return mode != 2;
    if (i == O_GANON || i == O_TOURIAN) return mode == 1 || mode == 2;   /* smz_settings_normalize */
    if (i == O_PYRAMID) return mode == 1;
    return 0;
}

int ui_rules_are(const SmzUi *u, const int *want)
{
    for (int i = 0; i < UI_OPT_COUNT; i++) {
        if (ui_opt_cosmetic(i) || ui_opt_hidden(u, i)) continue;
        if (UI_OPTS[i].kind == OPT_SPRITE) { if (u->value[i] != 0) return 0; continue; }
        if (u->value[i] != want[i]) return 0;
    }
    return 1;
}

int ui_is_default(const SmzUi *u) { return ui_run_preset(u) >= 0; }


/* Super Metroid alone: its generator's options in "sm", then the keys the hosts read for every run (the SMZ3-only aids off). */
static int sm_settings_json(const SmzUi *u, int32_t seed_if_random, char *out, size_t cap)
{
    static const char *const FILTER[] = {"sharp", "smooth", "crt", "lcd"};
    static const char *const SHAPE[] = {"original", "wide", "pixel"};
    char samus[32] = "";
    int si = u->value[O_SAMUS];
    if (si > 0 && si < u->sprite_count[1]) snprintf(samus, sizeof samus, "%s", u->sprites[1][si]);
    /* every online run sets Race (no spoiler), as the server rebuilds its seed: the monthly, the weekly and an uploaded run */
    int race = u->value[O_SM0 + O_SMRACE] || u->run_mode >= 4 || ui_online_now(u), mr = u->value[O_SM0 + O_SMGEN], skill = u->value[O_SM0 + O_MRSKILL];
    char gen[160];
    /* Map Rando's route in the tracker (smz3_route.h): only a Cozy or custom run off the ladders, as its Helps say */
    const char *route = !mr || (u->run_mode != 0 && u->run_mode != 2) || ui_is_default(u) || ui_online_now(u) ? "none" : u->value[O_HELP] == 0 ? "all" : u->value[O_HELP] == 1 ? "limited" : "none";
    /* Cozy Map Rando: upstream's most generous quality of life, with the whole map shown (core/maprando settings_of) */
    if (mr) snprintf(gen, sizeof gen, "\"generator\":\"maprando\",\"preset\":\"%s\"%s%s%s%s", MR_PRESETS[u->value[O_SM0 + O_MRPRESET]],
                     skill ? ",\"skill\":\"" : "", skill ? N_MRSKILL[skill] : "", skill ? "\"" : "", u->run_mode == 0 ? ",\"qol\":\"Max+Map\"" : "");
    else snprintf(gen, sizeof gen, "\"logic\":\"%s\",\"goal\":\"defeatmb\",\"placement\":\"%s\",\"race\":\"%s\"",
                  u->value[O_SM0 + O_SMLOGIC] ? "tournament" : "casual", u->value[O_SM0 + O_SMPLACE] ? "split" : "full", race ? "true" : "false");
    if (mr) samus[0] = 0;
    int n = snprintf(out, cap,
        "{\"game\":\"sm\",\"seed\":\"%d\",\"sm\":{%s},"
        "\"mapMode\":\"%s\",\"saveStates\":%s,\"rewind\":%s,\"defaultRules\":%s,\"screenFilter\":\"%s\",\"screenShape\":\"%s\",\"samusSprite\":\"%s\","
        "\"linkSprite\":\"\",\"helpMode\":\"none\",\"helpCount\":0,\"routeHelps\":\"%s\",\"routeCount\":%d,\"plando\":\"\",\"musicPackage\":\"\",\"lightDarkRooms\":false,\"nerfedCharge\":false,"
        "\"quickMorph\":false,\"showReachable\":false,\"showFixedKeys\":false,\"diff\":[",
        u->value[O_SEED] ? u->value[O_SEED] : seed_if_random, gen,
        u->value[O_MAP] && !mr ? "discovered" : "all", u->value[O_SAVES] ? "true" : "false", u->value[O_REWIND] ? "true" : "false",
        ui_is_default(u) ? "true" : "false", FILTER[u->value[O_FILTER]], SHAPE[u->value[O_SHAPE]], samus, route, u->value[O_HELPS]);
    for (int i = O_SM0, first = 1; i < O_Z30 && n < (int)cap; i++) {   /* "Label: value" for the run's info screen */
        if (ui_opt_hidden(u, i) || (i == O_SM0 + O_SMGEN && !mr)) continue;
        char v[44];
        ui_value_text(u, i, v, sizeof v);
        n += snprintf(out + n, cap - n, "%s\"%s: %s\"", first ? "" : ",", UI_OPTS[i].label, v);
        first = 0;
    }
    if (n < (int)cap) n += snprintf(out + n, cap - n, "]}");
    return n < (int)cap ? n : -1;
}

/* A Link to the Past alone: alttpr's options in "z3" (the cosmetic ones only when changed, so Original is z3_settings_default),
 * then the keys the hosts read for every run, as Super Metroid's. */
static int z3_settings_json(const SmzUi *u, int32_t seed_if_random, char *out, size_t cap)
{
    static const char *const FILTER[] = {"sharp", "smooth", "crt", "lcd"};
    static const char *const SHAPE[] = {"original", "wide", "pixel"};
    char link[32] = "";
    int li = u->value[O_LINK];
    if (li > 0 && li < u->sprite_count[0]) snprintf(link, sizeof link, "%s", u->sprites[0][li]);
    int n = snprintf(out, cap, "{\"game\":\"z3\",\"seed\":\"%d\",\"z3\":{", u->value[O_SEED] ? u->value[O_SEED] : seed_if_random);
    /* every online run is a tournament ROM (no spoiler), as the server rebuilds its seed: the monthly, the weekly and an uploaded run */
    int tournament = u->value[O_Z30 + O_Z3TOURN] || u->run_mode >= 4 || ui_online_now(u);
    for (int o = 0, first = 1; o < O_Z3N && n < (int)cap; o++) {
        int i = O_Z30 + o, v = o == O_Z3TOURN ? tournament : u->value[i];
        const Z3Option *z = z3_opt(o);
        if (o == O_Z3BOOTS && v) { n += snprintf(out + n, cap - n, "%s\"start_boots\":\"true\"", first ? "" : ","); first = 0; }   /* written only when on: Original's JSON stays as it was */
        if (!z || (ui_opt_cosmetic(i) && o != O_Z3TOURN && v == UI_OPTS[i].def)) continue;
        if (o == O_Z3HINTS) v = !v;
        const char *val = !z->values ? (v ? "true" : "false") : v < z->n_values ? z->values[v].key : z->def;
        n += snprintf(out + n, cap - n, "%s\"%s\":\"%s\"", first ? "" : ",", z->key, val);
        first = 0;
    }
    if (n < (int)cap) n += snprintf(out + n, cap - n,
        "},\"mapMode\":\"%s\",\"saveStates\":%s,\"rewind\":%s,\"defaultRules\":%s,\"screenFilter\":\"%s\",\"screenShape\":\"%s\",\"linkSprite\":\"%s\","
        "\"samusSprite\":\"\",\"helpMode\":\"none\",\"helpCount\":0,\"plando\":\"\",\"musicPackage\":\"\",\"lightDarkRooms\":%s,\"nerfedCharge\":false,"
        "\"quickMorph\":false,\"showReachable\":false,\"showFixedKeys\":false,\"diff\":[",
        u->value[O_MAP] ? "discovered" : "all", u->value[O_SAVES] ? "true" : "false", u->value[O_REWIND] ? "true" : "false",
        ui_is_default(u) ? "true" : "false", FILTER[u->value[O_FILTER]], SHAPE[u->value[O_SHAPE]], link, u->value[O_DARK] ? "true" : "false");
    for (int i = O_Z30, first = 1; i < UI_OPT_COUNT && n < (int)cap; i++) {   /* the world state, the goal and what was changed */
        if (i > O_Z30 + O_Z3GOAL && u->value[i] == UI_OPTS[i].def) continue;
        char v[44];
        ui_value_text(u, i, v, sizeof v);
        n += snprintf(out + n, cap - n, "%s\"%s: %s\"", first ? "" : ",", UI_OPTS[i].label, v);
        first = 0;
    }
    if (n < (int)cap) n += snprintf(out + n, cap - n, "]}");
    return n < (int)cap ? n : -1;
}

/* The run's settings as JSON, in the format both frontends store with a run (keys and values as the generator's schema names them). */
int ui_settings_json(const SmzUi *u, int32_t seed_if_random, char *out, size_t cap)
{
    if (u->game_mode == SMZ_MODE_SM) return sm_settings_json(u, seed_if_random, out, cap);
    if (u->game_mode == SMZ_MODE_Z3) return z3_settings_json(u, seed_if_random, out, cap);
    static const char *const KEYS[] = {"None", "Zelda", "SuperMetroid", "Both"};
    static const char *const PLACE[] = {"Anywhere", "DungeonsAndMetroid", "CrystalDungeonsAndMetroid", "SameGame", "OppositeGame"};
    static const char *const FILTER[] = {"sharp", "smooth", "crt", "lcd"};
    static const char *const SHAPE[] = {"original", "wide", "pixel"};
    static const char *const HELP[] = {"all", "limited", "none"};
    static const char *const MODE[] = {"Vanilla", "AllDungeons", "SpazerHunt"};
    SmzSettings s; SmzPatchCfg pc; char link[32], samus[32], plando[32], music[32];
    ui_settings(u, seed_if_random, &s, &pc, link, samus);
    {   /* "" keeps the game's music, "*" draws from every package, anything else is a package folder */
        int m = u->value[O_MUSIC];
        if (m <= 0 || m >= u->sprite_count[3]) music[0] = 0;
        else if (m == 1) strcpy(music, "*");
        else { snprintf(music, sizeof music, "%s", u->sprites[3][m]); for (char *c = music; *c; c++) if (*c == '"' || *c == '\\') *c = '_'; }
    }
    ui_plando_name(u, plando);
    int n = snprintf(out, cap,
        "{\"seed\":\"%d\",\"keysanity\":\"%s\",\"itemPlacement\":\"%s\",\"gameMode\":\"%s\",\"ganonCrystals\":%d,"
        "\"ganonsTowerCrystals\":%d,\"tourianBosses\":%d,\"pyramidHole\":\"%s\",\"tourianBossDoor\":\"%s\","
        "\"mapMode\":\"%s\",\"lightDarkRooms\":%s,\"nerfedCharge\":%s,\"saveStates\":%s,\"quickMorph\":%s,\"musicPackage\":\"%s\",\"defaultRules\":%s,\"screenFilter\":\"%s\",\"screenShape\":\"%s\",\"helpMode\":\"%s\",\"helpCount\":%d,\"linkSprite\":\"%s\",\"samusSprite\":\"%s\",\"plando\":\"%s\",\"etecoonsJingle\":%d,\"showReachable\":%s,\"showFixedKeys\":%s,\"rewind\":%s,",
        s.seed, KEYS[s.keysanity], PLACE[s.placement_rule], MODE[s.game_mode], s.ganon_crystals, s.gt_crystals, s.tourian_bosses,
        pc.pyramid_open ? "Open" : "Closed", pc.tourian_door_open ? "Open" : "Closed",
        u->value[O_MAP] ? "discovered" : "all", u->value[O_DARK] ? "true" : "false", u->value[O_NERF] ? "true" : "false", u->value[O_SAVES] ? "true" : "false", u->value[O_MORPH] ? "true" : "false", music, ui_is_default(u) ? "true" : "false", FILTER[u->value[O_FILTER]], SHAPE[u->value[O_SHAPE]], HELP[u->value[O_HELP]], u->value[O_HELPS], link, samus, g_plando_loaded ? plando : "", u->value[O_JINGLE], u->value[O_REACH] ? "true" : "false", u->value[O_FKEYS] ? "true" : "false", u->value[O_REWIND] ? "true" : "false");
    /* options that differ from the defaults, as "Label: value" lines for the run's info on the bottom screen */
    n += snprintf(out + n, n < (int)cap ? cap - n : 0, "\"diff\":[");
    for (int i = 0, first = 1; i < UI_OPT_COUNT && n < (int)cap; i++) {
        if (i == O_SEED || i == O_LINK || i == O_SAMUS || i == O_MAP || i == O_FILTER || i == O_SHAPE || i == O_JINGLE || i == O_MORPH || i == O_MUSIC || i == O_HELPS || ui_opt_hidden(u, i)) continue;
        if (UI_OPTS[i].kind == OPT_SPRITE ? u->value[i] == 0 : u->value[i] == UI_OPTS[i].def) continue;
        char v[44], line[96];
        ui_value_text(u, i, v, sizeof v);
        snprintf(line, sizeof line, "%s: %s", UI_OPTS[i].label, v);
        for (char *c = line; *c; c++) if (*c == '"' || *c == '\\') *c = '\'';
        n += snprintf(out + n, cap - n, "%s\"%s\"", first ? "" : ",", line);
        first = 0;
    }
    n += snprintf(out + n, n < (int)cap ? cap - n : 0, "],\"logic\":{");
    for (int i = O_LOGIC0; i < O_SM0 && n < (int)cap; i++)
        n += snprintf(out + n, cap - n, "\"%s\":%s,", UI_OPTS[i].key, smz_cfg_get(&s.cfg, UI_OPTS[i].key) ? "true" : "false");
    /* the frontends hand every integer in "logic" to the generator by name (smz_setting_set) */
    n += snprintf(out + n, n < (int)cap ? cap - n : 0, "\"GameMode\":%d,\"SpazersInPool\":%d,\"SpazersRequired\":%d,", s.game_mode, s.spazers_in_pool, s.spazers_required);
    for (int g = 0; g < SMZ_ITEMOPT_GROUP_COUNT && n < (int)cap; g++)
        if (s.item_opt[g]) n += snprintf(out + n, cap - n, "\"%s\":%d,", UI_OPTS[O_ITEM0 + g].key, s.item_opt[g]);
    if (n < (int)cap) n += snprintf(out + n, cap - n, "\"WallJumpDifficulty\":%d}}", s.cfg.WallJumpDifficulty);
    return n < (int)cap ? n : -1;
}
