#pragma once
#include <stdint.h>
#include <stdbool.h>

#define GFX_W 320
#define GFX_H 240

/* RGB888 → RGB565 */
#define RGB(r,g,b) ((uint16_t)( (((r)>>3)<<11) | (((g)>>2)<<5) | ((b)>>3) ))

#define COL_BLACK   RGB(0,0,0)
#define COL_WHITE   RGB(255,255,255)
#define COL_RED     RGB(220,30,30)
#define COL_GREEN   RGB(30,200,60)
#define COL_BLUE    RGB(50,130,220)
#define COL_YELLOW  RGB(240,200,0)
#define COL_ORANGE  RGB(240,120,0)
#define COL_GRAY    RGB(100,100,100)
#define COL_LTGRAY  RGB(180,180,180)
#define COL_DKGRAY  RGB(40,40,40)
#define COL_CYAN    RGB(0,200,200)

/* The single global framebuffer – write here, then call hal_display_flush(gfx_fb). */
extern uint16_t gfx_fb[GFX_W * GFX_H];

void gfx_clear(uint16_t colour);
void gfx_pixel(int x, int y, uint16_t colour);
void gfx_hline(int x, int y, int w, uint16_t colour);
void gfx_vline(int x, int y, int h, uint16_t colour);
void gfx_rect(int x, int y, int w, int h, uint16_t colour);
void gfx_fill_rect(int x, int y, int w, int h, uint16_t colour);

/* 6×8 bitmap font.  scale=1 → 6×8 px, scale=2 → 12×16 px, etc. */
void gfx_char(int x, int y, char c, uint16_t fg, uint16_t bg, int scale);
void gfx_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale);

/* Helpers for right/centre-aligned text */
int  gfx_text_w(const char *s, int scale);  /* pixel width of string */
void gfx_text_right(int rx, int y, const char *s, uint16_t fg, uint16_t bg, int scale);
void gfx_text_center(int cx, int y, const char *s, uint16_t fg, uint16_t bg, int scale);

/* Graph: plot one pixel-column at gx for value v in [v_min, v_max],
 * confined to the rect (rx,ry,rw,rh). */
void gfx_graph_dot(int rx, int ry, int rw, int rh,
                   int gx, float v, float v_min, float v_max,
                   uint16_t colour);

/* Horizontal progress bar */
void gfx_progress_bar(int x, int y, int w, int h,
                       float fraction, uint16_t fg, uint16_t bg);
