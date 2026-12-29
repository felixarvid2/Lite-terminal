/* LightTerm – översättning av gränssnittets texter.
 * Standard är engelska; svenska väljs med language=sv eller språkinställning.
 * SPDX-License-Identifier: MIT
 */
#include "lightterm.h"

#include <stdlib.h>
#include <string.h>

static int g_sv = 0;

/* Källa (svenska) -> engelsk text. Saknas en rad visas den svenska texten. */
static const struct {
    const char *sv;
    const char *en;
} dict[] = {
    /* Teman och etiketter */
    {"Solarized mörk", "Solarized Dark"},
    {"Solarized ljus", "Solarized Light"},
    {"Gruvbox mörk", "Gruvbox Dark"},
    {"I-balk", "I-beam"},
    {"Understrykning", "Underline"},
    {"Automatisk", "Automatic"},
    {"Svenska", "Swedish"},

    /* Inställningar */
    {"Inställningar", "Settings"},
    {"Utseende", "Appearance"},
    {"Beteende", "Behavior"},
    {"Start", "Startup"},
    {"Tema", "Theme"},
    {"Teckensnitt", "Font"},
    {"Markörform", "Cursor shape"},
    {"Språk", "Language"},
    {"Markören blinkar", "Cursor blinks"},
    {"Fet text ger ljusare färg", "Bold text uses bright color"},
    {"Kopiera vid markering", "Copy on select"},
    {"Hörbar klocka", "Audible bell"},
    {"Klickbara länkar", "Clickable links"},
    {"Rulla vid ny utdata", "Scroll on output"},
    {"Rulla vid tangenttryck", "Scroll on keystroke"},
    {"Tillåt OSC 52 (urklipp)", "Allow OSC 52 (clipboard)"},
    {"Scrollback (rader)", "Scrollback (lines)"},
    {"Skal", "Shell"},
    {"standard: $SHELL", "default: $SHELL"},
    {"Avbryt", "Cancel"},
    {"Spara", "Save"},
    {"Stäng", "Close"},

    /* Meny */
    {"Ny flik", "New tab"},
    {"Nytt fönster", "New window"},
    {"Kopiera", "Copy"},
    {"Klistra in", "Paste"},
    {"Markera allt", "Select all"},
    {"Sök…", "Search…"},
    {"Öppna länk…", "Open link…"},
    {"Kopiera kommandots utdata", "Copy command output"},
    {"Föregående kommandoprompt", "Previous prompt"},
    {"Nästa kommandoprompt", "Next prompt"},
    {"Rensa scrollback", "Clear scrollback"},
    {"Dela höger", "Split right"},
    {"Dela nedåt", "Split down"},
    {"Synkronisera skrivning", "Synchronize input"},
    {"✓ Synkronisera skrivning", "✓ Synchronize input"},
    {"Stäng panel", "Close pane"},
    {"Stäng flik", "Close tab"},
    {"Stäng fönster", "Close window"},
    {"Zooma in", "Zoom in"},
    {"Zooma ut", "Zoom out"},
    {"Återställ zoom", "Reset zoom"},
    {"Helskärm", "Fullscreen"},
    {"Tangentkommandon", "Keyboard shortcuts"},
    {"Om LightTerm", "About LightTerm"},

    /* Sökfält och fönstertitel */
    {"Sök i terminalen", "Search terminal"},
    {"Ogiltigt uttryck", "Invalid expression"},
    {"Inga träffar", "No matches"},
    {"av", "of"},
    {"Byt namn på flik", "Rename tab"},
    {"Maximera panel", "Maximize pane"},
    {"Återställ panel", "Restore pane"},
    {"Lika stora paneler", "Equal panes"},
    {"Byt namn", "Rename"},
    {"Stäng?", "Close?"},
    {"Återställ standard", "Reset to defaults"},
    {"Skrivbordsaviseringar", "Desktop notifications"},
    {"Visuell klocka", "Visual bell"},
    {"Återställ session", "Restore session"},
    {"Redigerare", "Editor"},
    {"OSC 52-gräns (byte)", "OSC 52 limit (bytes)"},
    {"Fönsterbredd", "Window width"},
    {"Fönsterhöjd", "Window height"},
    {"Barnprocessen körs fortfarande.", "A child process is still running."},
    {"Retur = stäng, Esc = avbryt", "Enter = close, Esc = cancel"},
    {"Retur = byt namn, Esc = avbryt", "Enter = rename, Esc = cancel"},
    {" fel", " err"},
    {" [synk]", " [sync]"},

    /* Klistra in-dialog */
    {"Klistra in flera rader?", "Paste multiple lines?"},
    {"Retur = klistra in, Esc = avbryt", "Enter = paste, Esc = cancel"},

    /* Snabbtangenter */
    {"Byt flik", "Switch tab"},
    {"Välj flik 1–9", "Select tab 1–9"},
    {"Dela höger (sida vid sida)", "Split right (side by side)"},
    {"Dela nedåt (ovanför/under)", "Split down (top/bottom)"},
    {"Byt panel", "Switch pane"},
    {"Sök", "Search"},
    {"Nästa / föregående träff", "Next / previous match"},
    {"Öppna länk (snabblänkar)", "Open link (hints)"},
    {"Synkronisera skrivning i fliken", "Synchronize input in tab"},
    {"Föregående / nästa kommandoprompt", "Previous / next prompt"},
    {"Visa eller dölj fönstret", "Show or hide window"},
    {"Zooma in / ut", "Zoom in / out"},
    {"Ctrl+Skift+T", "Ctrl+Shift+T"},
    {"Ctrl+Skift+N", "Ctrl+Shift+N"},
    {"Ctrl+Skift+W", "Ctrl+Shift+W"},
    {"Ctrl+Skift+X", "Ctrl+Shift+X"},
    {"Ctrl+Skift+Q", "Ctrl+Shift+Q"},
    {"Ctrl+Skift+R", "Ctrl+Shift+R"},
    {"Ctrl+Skift+D", "Ctrl+Shift+D"},
    {"Ctrl+Skift+← / → / ↑ / ↓", "Ctrl+Shift+← / → / ↑ / ↓"},
    {"Ctrl+Skift+C", "Ctrl+Shift+C"},
    {"Ctrl+Skift+V", "Ctrl+Shift+V"},
    {"Ctrl+Skift+A", "Ctrl+Shift+A"},
    {"Ctrl+Skift+F", "Ctrl+Shift+F"},
    {"Ctrl+Skift+U", "Ctrl+Shift+U"},
    {"Ctrl+Skift+O", "Ctrl+Shift+O"},
    {"Ctrl+Skift+M", "Ctrl+Shift+M"},
    {"Ctrl+Skift+K", "Ctrl+Shift+K"},
    {"F3 / Skift+F3", "F3 / Shift+F3"},

    /* Om LightTerm */
    {"En lättviktig terminal för Linux med flikar, paneler,", "A lightweight terminal for Linux with tabs, panes,"},
    {"sökning och teman.", "search and themes."},
    {"Copyright © 2026 LightTerm-bidragsgivare", "Copyright © 2026 LightTerm contributors"},
    {"Licens: MIT", "License: MIT"},

    /* Felmeddelanden och inställningsfil */
    {"Kunde inte öppna något teckensnitt.", "Could not open any font."},
    {"Kunde inte spara inställningarna i", "Could not save the settings to"},
    {"# LightTerm – inställningar", "# LightTerm settings"},
    {"# Filen skrivs av programmet. Du kan även redigera den för hand.",
     "# Written by the program. You can also edit it by hand."},
    {"# Minnesvänligt: håll scrollback måttligt, till exempel 5000 rader.",
     "# Memory friendly: keep scrollback moderate, for example 5000 lines."},
};

static int
env_is_sv(void)
{
    static const char *const vars[] = {"LC_ALL", "LC_MESSAGES", "LANG", NULL};
    for (int i = 0; vars[i] != NULL; i++) {
        const char *v = getenv(vars[i]);
        if (v != NULL && v[0] != '\0')
            return strncmp(v, "sv", 2) == 0;
    }
    return 0;
}

void
i18n_init(const char *setting)
{
    if (setting != NULL && strcmp(setting, "sv") == 0)
        g_sv = 1;
    else if (setting != NULL && strcmp(setting, "en") == 0)
        g_sv = 0;
    else
        g_sv = env_is_sv();
}

int
i18n_is_sv(void)
{
    return g_sv;
}

const char *
tr(const char *sv)
{
    if (sv == NULL || g_sv)
        return sv;
    size_t n = sizeof(dict) / sizeof(dict[0]);
    for (size_t i = 0; i < n; i++) {
        if (strcmp(dict[i].sv, sv) == 0)
            return dict[i].en;
    }
    return sv;
}
