#ifndef MUTT_GUI_OSC8_H
#define MUTT_GUI_OSC8_H
struct MuttWindow;
void osc8_clear(struct MuttWindow *win);
void osc8_add(struct MuttWindow *win, int row, int col, int width, unsigned int id, const char *url);
void osc8_invalidate(void);
void osc8_paint(void);
#endif
