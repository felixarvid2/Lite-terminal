/* Delade funktioner mellan terminalkärnan och plattformskoden.
 * SPDX-License-Identifier: MIT
 */
#ifndef LIGHTTERM_TERM_INTERNAL_H
#define LIGHTTERM_TERM_INTERNAL_H

#include "lightterm.h"

void lt_load_palette(Term *t, const Theme *th);
void lt_clear_hyperlinks(Term *t);
void lt_free_host(Term *t);
void lt_image_shift(Term *t, long delta);
void lt_image_erase(Term *t, long first);
void lt_kitty_reset(Term *t);
void lt_term_graphic(Term *t, int kitty, long line, int col, const char *data, size_t len);
void lt_clamp_view(Term *t);
Cell *lt_buf_line(Term *t, Buf *b, long logical);
int lt_lines_join(Term *t, Buf *b, long l0, long l1, char **out);

#endif
