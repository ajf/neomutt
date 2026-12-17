// SPDX-License-Identifier: GPL-2.0-or-later
// Curses doesn't store hyperlink attributes. Overlay only the visible cells
// of a freshly drawn pager, using the final glyphs and styles from stdscr.
#include "config.h"
#include <stdio.h>
#include <wchar.h>
#include "mutt/lib.h"
#include "mutt_curses.h"
#include "mutt_window.h"
#include "osc8.h"

struct LinkRun
{
  int row, col, width;
  unsigned int id;
  const char *url; // Borrowed until the next pager repaint or close
};

static struct MuttWindow *Owner;
static struct LinkRun *Runs;
static size_t Count, Capacity;
static bool Pending;

void osc8_clear(struct MuttWindow *win)
{
  if (!Owner || (win && (Owner != win)))
    return;
  // Curses cannot see a change from a link to identical unlinked text.
  int last = -1;
  for (size_t i = 0; i < Count; i++)
  {
    int row = Runs[i].row;
    if ((row != last) && (row < LINES))
      wredrawln(stdscr, row, 1);
    last = row;
  }
  Count = 0;
  Pending = false;
  Owner = NULL;
  if (win)
  {
    FREE(&Runs);
    Capacity = 0;
  }
}

void osc8_add(struct MuttWindow *win, int row, int col, int width, unsigned int id, const char *url)
{
  row += win->state.row_offset;
  col += win->state.col_offset;
  if ((width <= 0) || (row < 0) || (row >= LINES) || (col < 0) || (col + width > COLS))
    return;
  Pending = true;
  Owner = win;
  if (Count > 0)
  {
    struct LinkRun *run = &Runs[Count - 1];
    if ((run->id == id) && (run->row == row) && (run->col + run->width == col))
    {
      run->width += width;
      return;
    }
  }
  if (Count == Capacity)
  {
    Capacity = Capacity ? Capacity * 2 : 32;
    MUTT_MEM_REALLOC(&Runs, Capacity, struct LinkRun);
  }
  Runs[Count++] = (struct LinkRun) { row, col, width, id, url };
}

static void link_color(int code, int color)
{
  if (color < 0)
    return;
  if ((COLORS > 256) && (color >= 8))
    printf("\033[%d;2;%d;%d;%dm", code, (color >> 16) & 255, (color >> 8) & 255, color & 255);
  else
    printf("\033[%d;5;%dm", code, color);
}

static void link_style(attr_t attrs, short pair)
{
  fputs("\033[0;4m", stdout);
  if (attrs & A_REVERSE) fputs("\033[7m", stdout);
  if (attrs & A_BOLD)    fputs("\033[1m", stdout);
  if (attrs & A_DIM)     fputs("\033[2m", stdout);
  if (attrs & A_ITALIC)  fputs("\033[3m", stdout);
#ifdef NEOMUTT_DIRECT_COLORS
  int fg = -1, bg = -1;
  if ((pair > 0) && (extended_pair_content(pair, &fg, &bg) == OK))
#else
  short fg = -1, bg = -1;
  if ((pair > 0) && (pair_content(pair, &fg, &bg) == OK))
#endif
  {
    link_color(38, fg);
    link_color(48, bg);
  }
}

// Curses restores the text but has no record of OSC 8 attributes.
void osc8_invalidate(void)
{
  if (Owner)
    Pending = true;
}

void osc8_paint(void)
{
  if (!Pending || !Owner || !mutt_window_is_visible(Owner))
    return;
  Pending = false;
  int y, x;
  getyx(stdscr, y, x);
  fputs("\0337", stdout); // DEC save cursor and rendition
  for (size_t i = 0; i < Count; i++)
  {
    const struct LinkRun *run = &Runs[i];
    if ((run->row >= LINES) || (run->col + run->width > COLS))
      continue;
    printf("\033[%d;%dH\033]8;id=nm%u;%s\033\\", run->row + 1, run->col + 1, run->id, run->url);
    attr_t prev = 0;
    short last = -1;
    for (int col = run->col; col < run->col + run->width; )
    {
      cchar_t cell;
      wchar_t chars[CCHARW_MAX + 1] = { 0 };
      attr_t attrs = 0;
      short pair = 0;
      if ((mvwin_wch(stdscr, run->row, col, &cell) == ERR) ||
          (getcchar(&cell, chars, &attrs, &pair, NULL) == ERR))
        break;
      int width = wcwidth(chars[0]);
      if ((width <= 0) || (col + width > run->col + run->width))
        break;
      if ((pair != last) || (attrs != prev))
        link_style(attrs, pair);
      prev = attrs;
      last = pair;
      printf("%ls", chars);
      col += width;
    }
    fputs("\033]8;;\033\\", stdout);
  }
  fputs("\0338", stdout);
  fflush(stdout);
  move(y, x);
}
