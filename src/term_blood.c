/* LightTerm – adapter för Blood-kärnan. Koden här äger bara resurser som
 * används av C-gränssnittet. Emulatorns tillstånd ägs av Blood per panel.
 * SPDX-License-Identifier: MIT
 */
#include "term_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>

_Static_assert(sizeof(Cell) == 12, "LightTerm cell size");
_Static_assert(sizeof(uintptr_t) <= sizeof(uint64_t), "Blood callback context");

/* Blood lämnar tillbaka ett nollvärde vid fel. Läs trådens felstatus innan
 * något annat anrop görs, så att fel inte kan se ut som tomma rader. */
static void
checked(int ok)
{
    int code = blood_last_trap_code();
    if (!ok || code != 0) {
        const char *why = code ? blood_last_trap_msg() : NULL;
        fprintf(stderr, "LightTerm Blood: %s (%d)\n", why ? why : "invalid engine state", code);
        abort();
    }
}

static uint64_t
context(Term *t)
{
    return (uint64_t)(uintptr_t)t;
}

static Term *
pane(uint64_t ctx)
{
    return (Term *)(uintptr_t)ctx;
}

static void
copy_text(char *dst, size_t cap, const uint8_t *src, size_t len)
{
    if (len >= cap)
        len = cap - 1;
    if (len)
        memcpy(dst, src, len);
    dst[len] = '\0';
}

/* Synkrona återanrop från Host i blood/exports.blood. Ingen lånad pekare
 * sparas. Anropa inte kärnan medan dess panel är utlånad. */
void
ltb_host_write(uint64_t ctx, const uint8_t *bytes, size_t len)
{
    term_queue(pane(ctx), (const char *)bytes, len);
}

void
ltb_host_reset(uint64_t ctx)
{
    Term *t = pane(ctx);
    lt_clear_hyperlinks(t);
    term_image_clear(t);
    lt_kitty_reset(t);
    free(t->clip_req);
    t->clip_req = NULL;
    t->clip_req_len = t->clip_req_sel = 0;
    t->osc_cwd[0] = '\0';
    t->cmd_done_pending = t->notify_pending = 0;
    t->sync_since = 0;
}

void ltb_host_sync(uint64_t ctx) { pane(ctx)->sync_since = time(NULL); }
void ltb_host_bell(uint64_t ctx) { pane(ctx)->bell = 1; }
void ltb_host_done(uint64_t ctx) { pane(ctx)->cmd_done_pending = 1; }
void ltb_host_erase(uint64_t ctx, uint64_t first) { lt_image_erase(pane(ctx), (long)first); }
void ltb_host_shift(uint64_t ctx, uint64_t n) { lt_image_shift(pane(ctx), -(long)n); }

void
ltb_host_title(uint64_t ctx, const uint8_t *s, size_t n)
{
    Term *t = pane(ctx);
    copy_text(t->title, sizeof(t->title), s, n);
    t->title_dirty = 1;
}

void
ltb_host_directory(uint64_t ctx, const uint8_t *s, size_t n)
{
    Term *t = pane(ctx);
    copy_text(t->osc_cwd, sizeof(t->osc_cwd), s, n);
    t->title_dirty = 1;
}

void
ltb_host_link(uint64_t ctx, uint8_t slot, const uint8_t *uri, size_t n)
{
    Term *t = pane(ctx);
    free(t->uris[slot]);
    t->uris[slot] = strndup((const char *)uri, n);
}

void
ltb_host_clipboard(uint64_t ctx, bool primary, const uint8_t *bytes, size_t n)
{
    Term *t = pane(ctx);
    if (n > t->osc52_max)
        return;
    char *copy = malloc(n + 1);
    if (!copy)
        return;
    copy_text(copy, n + 1, bytes, n);
    free(t->clip_req);
    t->clip_req = copy;
    t->clip_req_len = (int)n;
    t->clip_req_sel = primary;
}

void
ltb_host_notify(uint64_t ctx, const uint8_t *title, size_t nt, const uint8_t *body, size_t nb)
{
    Term *t = pane(ctx);
    if (nt)
        copy_text(t->notify_title, sizeof(t->notify_title), title, nt);
    else
        snprintf(t->notify_title, sizeof(t->notify_title), "%.120s",
                 t->title[0] ? t->title : LIGHTTERM_NAME);
    copy_text(t->notify_body, sizeof(t->notify_body), body, nb);
    t->notify_pending = 1;
}

void
ltb_host_image(uint64_t ctx, bool kitty, uint64_t line, uint64_t col, const uint8_t *data, size_t len)
{
    lt_term_graphic(pane(ctx), kitty, (long)line, (int)col, (const char *)data, len);
}

static lightterm_Frame
begin_frame(const Term *t)
{
    return (lightterm_Frame){.viewport = {
        .offset = t->view_off, .selected = t->sel_active,
        .anchor = t->sel_aline, .anchor_col = t->sel_acol,
        .first = t->sel_line0, .first_col = t->sel_col0,
        .last = t->sel_line1, .last_col = t->sel_col1,
        .match_line = t->hl_line, .match_col = t->hl_col0, .match_end = t->hl_col1
    }};
}

static void
end_frame(Term *t, const lightterm_Frame *f)
{
    const lightterm_Viewport *v = &f->viewport;
    t->view_off = (int)v->offset;
    t->sel_active = v->selected;
    t->sel_aline = v->anchor;
    t->sel_acol = (int)v->anchor_col;
    t->sel_line0 = v->first;
    t->sel_col0 = (int)v->first_col;
    t->sel_line1 = v->last;
    t->sel_col1 = (int)v->last_col;
    t->hl_line = v->match_line;
    t->hl_col0 = (int)v->match_col;
    t->hl_col1 = (int)v->match_end;
    memcpy(t->colors, f->colors, sizeof(t->colors));
    t->main_buf.rows = t->alt_buf.rows = t->rows;
    t->main_buf.count = t->rows + f->history;
    t->alt_buf.count = t->rows;
    t->in_alt = f->alt;
    t->buf = f->alt ? &t->alt_buf : &t->main_buf;
    t->compact_cursor = f->compact ? 0 : -1;
    t->cx = f->x;
    t->cy = f->y;
    t->cursor_style = f->cursor_shape;
    t->cursor_visible = f->visible;
    t->focus_report = f->focus;
    t->bracketed_paste = f->bracketed;
    t->sync_output = f->synchronized;
    t->mouse_sgr = f->sgr_mouse;
    t->mouse_mode = f->mouse;
    t->kitty_flags = f->kitty;
    t->modify_other_keys = f->modify_keys;
    t->g0_gfx = f->g0;
    t->cur_link = f->link;
    t->nparams = f->nparams;
    t->prompt_state = f->prompt;
    t->last_exit = f->exit_code;
    if (t->progress != f->progress || t->progress_state != f->progress_state)
        t->title_dirty = 1;
    t->progress = f->progress;
    t->progress_state = f->progress_state;
    t->dirty = 1;
}

void
term_set_theme(Term *t, const Theme *th)
{
    lt_load_palette(t, th);
    checked(ltb_theme(t->engine, t->colors, COLOR_CUSTOM));
}

void
term_init(Term *t, int cols, int rows, int scrollback)
{
    memset(t, 0, sizeof(*t));
    t->cols = cols < 1 ? 1 : cols;
    t->rows = rows < 1 ? 1 : rows;
    t->scrollback = scrollback < 0 ? 0 : scrollback > 200000 ? 200000 : scrollback;
    t->fd = t->hl_line = -1;
    t->osc52_max = 65536;
    t->next_image_id = 1;
    snprintf(t->term_name, sizeof(t->term_name), "xterm-256color");
    t->engine = ltb_new(t->cols, t->rows, t->scrollback);
    checked(t->engine != 0);
    term_set_theme(t, theme_get(NULL));
    t->buf = &t->main_buf;
    t->main_buf.rows = t->main_buf.count = t->rows;
    t->alt_buf.rows = t->alt_buf.count = t->rows;
    t->compact_cursor = -1;
    t->cursor_visible = 1;
}

void
term_free(Term *t)
{
    if (t->engine)
        checked(ltb_free(t->engine));
    t->engine = 0;
    lt_free_host(t);
}

void
term_reset(Term *t)
{
    lightterm_Frame frame = begin_frame(t);
    checked(ltb_reset(t->engine, context(t), &frame));
    end_frame(t, &frame);
}

void
term_feed(Term *t, const char *data, size_t len)
{
    if (!len)
        return;
    lightterm_Frame frame = begin_frame(t);
    /* Återanropen har ensam åtkomst till t medan Blood lånar indata. */
    char name[sizeof(t->term_name)];
    memcpy(name, t->term_name, sizeof(name));
    t->feeding = 1;
    checked(ltb_feed(t->engine, context(t), &frame, (const uint8_t *)data, len,
                     (const uint8_t *)name, strnlen(name, sizeof(name)), t->osc52_max));
    t->feeding = 0;
    end_frame(t, &frame);
}

void
term_set_size(Term *t, int cols, int rows)
{
    if (cols < 1) cols = 1;
    if (rows < 1) rows = 1;
    if (cols == t->cols && rows == t->rows)
        return;
    size_t n = (size_t)term_image_count(t);
    lightterm_Point *points = n ? calloc(n, sizeof(*points)) : NULL;
    if (n && !points)
        return;
    size_t i = 0;
    for (TermImage *im = t->images; im; im = im->next)
        points[i++] = (lightterm_Point){im->line, im->col};
    lightterm_Frame frame = begin_frame(t);
    checked(ltb_resize(t->engine, context(t), &frame, cols, rows, points, n));
    t->cols = cols;
    t->rows = rows;
    end_frame(t, &frame);
    i = 0;
    for (TermImage *im = t->images; im; im = im->next) {
        im->line = points[i].line;
        im->col = (int)points[i].col;
        i++;
    }
    free(points);
    if (n)
        lt_image_shift(t, 0); /* släpp bilder som inte längre har en rad */
    if (t->fd >= 0) {
        struct winsize ws = {.ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols};
        ioctl(t->fd, TIOCSWINSZ, &ws);
    }
}

static void
set_history(Term *t, int limit, bool clear)
{
    t->scrollback = limit < 0 ? 0 : limit > 200000 ? 200000 : limit;
    lightterm_Frame frame = begin_frame(t);
    checked(ltb_scrollback(t->engine, context(t), &frame, t->scrollback, clear));
    end_frame(t, &frame);
}

void term_set_scrollback(Term *t, int lines) { set_history(t, lines, false); }
void term_clear_scrollback(Term *t) { set_history(t, t->scrollback, true); }

int
term_compact(Term *t, int max_rows)
{
    int32_t count = 0;
    bool more = false;
    if (max_rows <= 0)
        return 0;
    checked(ltb_compact(t->engine, max_rows, &count, &more));
    t->compact_cursor = more ? 0 : -1;
    return count;
}

/* Giltig fram till nästa radläsning, precis som en expanderad historikrad. */
Cell *
lt_buf_line(Term *t, Buf *buf, long line)
{
    if (line < 0 || line >= buf->count)
        return NULL;
    if (t->cols > t->scratch_cols) {
        Cell *row = realloc(t->scratch, (size_t)t->cols * sizeof(*row));
        if (!row)
            return NULL;
        t->scratch = row;
        t->scratch_cols = t->cols;
    }
    checked(ltb_line(t->engine, line, buf == &t->main_buf, t->scratch, t->cols));
    return t->scratch;
}

Cell *term_line(Term *t, long logical) { return lt_buf_line(t, t->buf, logical); }

long
term_prompt_jump(Term *t, long top, int dir)
{
    long line = (long)ltb_prompt(t->engine, top, dir < 0);
    checked(1);
    if (line >= 0)
        term_scroll_to(t, (int)(term_hist_lines(t) - line));
    return line;
}

int
term_cmd_output(Term *t, char **out)
{
    int64_t first = -1, last = -1;
    checked(ltb_output(t->engine, &first, &last));
    *out = NULL;
    return first < 0 ? 0 : lt_lines_join(t, &t->main_buf, first, last, out);
}

void
term_key(Term *t, KeySym ks, const char *utf8, int ulen, unsigned mods)
{
    size_t n = utf8 && ulen > 0 ? (size_t)ulen : 0;
    checked(ltb_key(t->engine, context(t), (uint32_t)ks, (const uint8_t *)utf8, n, mods));
}

void
term_paste(Term *t, const char *text, size_t len)
{
    checked(ltb_paste(t->engine, context(t), (const uint8_t *)text, len));
}

int term_mouse_active(const Term *t) { return t->mouse_mode != 0; }

void
term_mouse(Term *t, int button, int press, int col, int row, unsigned mods)
{
    lightterm_Mouse event = {button, press != 0, false, col, row, mods};
    checked(ltb_mouse(t->engine, context(t), &event));
}

void
term_mouse_motion(Term *t, int button, int col, int row, unsigned mods)
{
    lightterm_Mouse event = {button, true, true, col, row, mods};
    checked(ltb_mouse(t->engine, context(t), &event));
}
