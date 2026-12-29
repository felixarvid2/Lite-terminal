/* LightTerm – inbyggda bilder för emoji som saknar tecken i teckensnitten.
 * SPDX-License-Identifier: MIT
 *
 * Rutnäten är 16x16 tecken och genereras av scripts/gen_emoji.py.
 */
#include "lightterm.h"
#include <stddef.h>

static const char *const art_grin[16] = {
    "OOOOOOOOOOOOOOOO",
    "OOOOOOOOOOOOOOOO",
    "OOOOOYYYYYYOOOOO",
    "OOOOYYYYYYYYOOOO",
    "OOOYYYYYYYYYYOOO",
    "OOYYKKYYYYKKYYOO",
    "OOYYKKYYYYKKYYOO",
    "OOYYYYYYYYYYYYOO",
    "OOYYYYYYYYYYYYOO",
    "OOYYKYYYYYYKYYOO",
    "OOYYYKYYYYKYYYOO",
    "OOOYYYKKKKYYYOOO",
    "OOOOYYYYYYYYOOOO",
    "OOOOOYYYYYYOOOOO",
    "OOOOOOOOOOOOOOOO",
    "OOOOOOOOOOOOOOOO",
};
static const char *const art_heart[16] = {
    "................",
    "................",
    "....RRR..RRR....",
    "...RRRRRRRRRR...",
    "..RRPPRRRRPRRR..",
    "..RRPRRRRRRRRR..",
    "..RRRRRRRRRRRR..",
    "..RRRRRRRRRRRR..",
    "...RRRRRRRRRR...",
    "....RRRRRRRR....",
    ".....RRRRRR.....",
    "......RRRR......",
    "......RRRR......",
    "......rrrr......",
    "................",
    "................",
};
static const char *const art_fire[16] = {
    ".......OO.......",
    ".......OO.......",
    ".......OO.......",
    "......OOOO......",
    "......OOOO......",
    ".....OOYYOO.....",
    ".....OOYYOO.....",
    "....OOOYYOOO....",
    "....OOYYYYOO....",
    "...OOOYYYYOOO...",
    "...OOYYYYYYOO...",
    "...OOYYWWYYOO...",
    "..OOYYWWWWYYOO..",
    "...OOWWWWWWOO...",
    "....OYWWWWYO....",
    "......OYYO......",
};
static const char *const art_check[16] = {
    "................",
    "................",
    ".............Gg.",
    "...........gGGGg",
    "..........gGGGGg",
    ".........gGGGGg.",
    "........gGGGGg..",
    "..Gg....gGGGg...",
    "gGGGg..gGGGGg...",
    ".gGGGggGGGGg....",
    "..gGGGGGGGg.....",
    "...gGGGGGg......",
    "....gGGGg.......",
    "......Gg........",
    "................",
    "................",
};
static const char *const art_cross[16] = {
    "................",
    "................",
    "................",
    "...RR...........",
    "...RRR..........",
    "....RRR.....R...",
    ".....RRR...RR...",
    "......RRR.RRR...",
    ".......RRRRR....",
    "........RRR.....",
    ".......RRRRR....",
    "......RRR.RRR...",
    ".....RRR...RR...",
    "................",
    "................",
    "................",
};
static const char *const art_warn[16] = {
    "................",
    "................",
    "................",
    ".......KK.......",
    ".......KK.......",
    "......KKKK......",
    ".....KYKKYK.....",
    ".....KYKKYK.....",
    "....KYYKKYYK....",
    "...KYYYKKYYYK...",
    "...KYYYYYYYYK...",
    "..KYYYYKKYYYYK..",
    "..KYYYYKKYYYYK..",
    ".KYYYYYYYYYYYYK.",
    "KYYYYYYYYYYYYYYK",
    "KKKKKKKKKKKKKKKK",
};
static const char *const art_rocket[16] = {
    "................",
    ".......RR.......",
    ".......RR.......",
    "......WWWW......",
    "......DWWD......",
    "......DBBD......",
    "......DBBD......",
    "......DWWD......",
    "....RRDWWDRR....",
    "....RRDWWDRR....",
    "....RRDKKDRR....",
    "....RRWWWWRR....",
    ".......OO.......",
    ".......OO.......",
    ".......OO.......",
    ".......OO.......",
};
static const char *const art_party[16] = {
    "................",
    ".....YY.........",
    "..RR.Y...GG.....",
    "..RR.....G..BB..",
    "............BBRR",
    "...PP..OO.....R.",
    "...P...O...WW...",
    "...........WW..Y",
    ".RR......GG....Y",
    ".R...YY..GG..BB.",
    ".....Y.......B..",
    "...PP...........",
    "...P...OO..WW...",
    "..PP...OO..W....",
    "..PP..GG..BB....",
    "......G...B.....",
};
static const char *const art_star[16] = {
    "................",
    ".......OO.......",
    ".......OO.......",
    "......OYYO......",
    "......OYYO......",
    "..OOOOYYYYOOOO..",
    "..OYYYYYYYYYYO..",
    "..OOYYYYYYYYOO..",
    "....OYYYYYYO....",
    ".....OYYYYO.....",
    "....OYYOOYYO....",
    "....OYO..OYO....",
    "....OOO..OOO....",
    "....O......O....",
    "................",
    "................",
};
static const char *const art_moon[16] = {
    "................",
    ".....OOO........",
    "....OYO.........",
    "...OYO..........",
    "..OYYO..........",
    ".OYYYO..........",
    ".OYYYO..........",
    ".OYYYO..........",
    ".OYYYYO.........",
    ".OYYYYYO........",
    ".OYYYYYYO.....O.",
    "..OYYYYYYOOOOO..",
    "...OYYYYYYYYO...",
    "....OYYYYYYO....",
    ".....OOOOOO.....",
    "................",
};
static const struct { uint32_t cp; const char *const *rows; const char *name; } emoji_table[] = {
    { 0x1F600u, art_grin, "grin" },
    { 0x2764u, art_heart, "heart" },
    { 0x1F525u, art_fire, "fire" },
    { 0x2705u, art_check, "check" },
    { 0x274Cu, art_cross, "cross" },
    { 0x26A0u, art_warn, "warn" },
    { 0x1F680u, art_rocket, "rocket" },
    { 0x1F389u, art_party, "party" },
    { 0x2B50u, art_star, "star" },
    { 0x1F319u, art_moon, "moon" },
};

uint32_t
lt_emoji_pixel(char c)
{
    switch (c) {
    case 'K': return 0x1a1a1a;
    case 'W': return 0xffffff;
    case 'Y': return 0xffcc33;
    case 'y': return 0xffe680;
    case 'O': return 0xff8c1a;
    case 'R': return 0xe63946;
    case 'r': return 0xb3202c;
    case 'G': return 0x2ecc71;
    case 'g': return 0x1e9e55;
    case 'B': return 0x3b82f6;
    case 'b': return 0x93c5fd;
    case 'P': return 0xff8fb1;
    case 'N': return 0x8b5a2b;
    case 'S': return 0xf4c28a;
    case 'D': return 0x9ca3af;
    case 'T': return 0x4b5563;
    default: return 0;
    }
}

int
lt_emoji_art(uint32_t cp, const char *const **rows)
{
    for (size_t i = 0; i < sizeof(emoji_table) / sizeof(emoji_table[0]); i++) {
        if (emoji_table[i].cp == cp) {
            if (rows != NULL)
                *rows = emoji_table[i].rows;
            return 1;
        }
    }
    return 0;
}

