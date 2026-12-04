#ifdef __C64__

/*
  Graphics functionality

  Multicolour text mode with the Atari client's character set: the Atari
  draws the game in ANTIC mode 4, whose 4 colour characters are the C64's
  multicolour characters, pixel for pixel. Pixel colours:
    00 background (blue), 01 $D022 (black: the shadows),
    10 $D023 (orange: the lines), 11 colour RAM (white, or green for the
    characters from $80 on, the Atari's inverse characters).
  The board is the MS-DOS client's, one column left of the Atari's, so its
  right-hand line fits in column 39.

  Sprites stand in for the Atari's player/missile graphics: 0-3 the active
  player's column (behind the characters), 4-5 the frame around the die
  under the cursor.

  VIC bank 3: screen $C000, sprite data $C400, character set $C800.
*/

#include <c64.h>
#include <peekpoke.h>
#include <string.h>
#include <stdlib.h>

#include "../platform-specific/graphics.h"
#ifdef C64U
#include "c64u.h"
#endif

extern unsigned char charset[];

#define SCREEN_LOC ((unsigned char*)0xC000)
#define SPRITE_LOC ((unsigned char*)0xC400)
#define CHARSET_LOC ((unsigned char*)0xC800)
#define COLOR_LOC ((unsigned char*)0xD800)
#define COLOR_OFFSET 0x1800 // colour RAM less screen

#define xypos(x,y) (SCREEN_LOC + (x) + rowOffset[y])

// Colours
#define COL_BACKGROUND COLOR_BLUE
#define COL_SHADOW COLOR_BLACK
#define COL_LINES COLOR_ORANGE
#define COL_TEXT (8 + COLOR_WHITE)    // 8: a multicolour character
#define COL_TEXT_ALT (8 + COLOR_GREEN)
#define COL_HIGHLIGHT COLOR_GRAY1          // the active player's column
#define COL_HIGHLIGHT_THIS COLOR_LIGHTBLUE // ... when it is this player's turn
#define COL_HIGHLIGHT_FLASH COLOR_CYAN
#define COL_CURSOR COLOR_YELLOW

// Sprites
#define SPR_BLOCK_COLUMN 16 // $C400: the column, full height
#define SPR_BLOCK_COLUMN_END 17 // $C440: its last part
#define SPR_BLOCK_CURSOR_L 18 // $C480: the dice frame, left part
#define SPR_BLOCK_CURSOR_R 19 // $C4C0: right part
#define SPR_POINTERS (SCREEN_LOC + 0x3F8)
#define COLUMN_TOP 55   // raster line of the column's top (row 0, 4 lines down)
#define COLUMN_LINES 158

static const unsigned int rowOffset[25] = {
  0, 40, 80, 120, 160, 200, 240, 280, 320, 360, 400, 440, 480,
  520, 560, 600, 640, 680, 720, 760, 800, 840, 880, 920, 960
};

unsigned char colorMode=0;
static int8_t highlightX=-1, prevHighlightX=-1;
static uint8_t cursorX, cursorOn, prevCursorOn, prevCursorX;
static unsigned char screenBackup[WIDTH*HEIGHT];

const unsigned char diceChars[] = {
  // Normal dice
  0x41, 0x40, 0x42, 0x40, 0x45, 0x40, 0x43, 0x40, 0x44, // 1
  0x41, 0x40, 0x47, 0x40, 0x40, 0x40, 0x48, 0x40, 0x44, // 2
  0x41, 0x40, 0x47, 0x40, 0x45, 0x40, 0x48, 0x40, 0x44, // 3
  0x46, 0x40, 0x47, 0x40, 0x40, 0x40, 0x48, 0x40, 0x49, // 4
  0x46, 0x40, 0x47, 0x40, 0x45, 0x40, 0x48, 0x40, 0x49, // 5
  0x46, 0x40, 0x47, 0x4A, 0x40, 0x4B, 0x48, 0x40, 0x49, // 6

  // Kept dice
  0x21, 0x4C, 0x22, 0x20, 0x25, 0x20, 0x23, 0x4D, 0x24, // 1
  0x21, 0x4C, 0x27, 0x20, 0x20, 0x20, 0x28, 0x4D, 0x24, // 2
  0x21, 0x4C, 0x27, 0x20, 0x25, 0x20, 0x28, 0x4D, 0x24, // 3
  0x26, 0x4C, 0x27, 0x20, 0x20, 0x20, 0x28, 0x4D, 0x29, // 4
  0x26, 0x4C, 0x27, 0x20, 0x25, 0x20, 0x28, 0x4D, 0x29, // 5
  0x26, 0x4C, 0x27, 0x2A, 0x20, 0x2B, 0x28, 0x4D, 0x29, // 6

  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 13 - Empty space

  // "Roll" button
  0x41, 0x40, 0x42, 0x2C, 0x2D, 0x2E, 0x43, 0x30, 0x44, // 14 - 1 Roll left
  0x41, 0x40, 0x42, 0x2C, 0x2D, 0x2E, 0x43, 0x2F, 0x44, // 15 - 2 Rolls left
  0x41, 0x40, 0x42, 0x2C, 0x2D, 0x2E, 0x43, 0x50, 0x44, // 16 - Cannot roll

  // "Roll" button pushed
  0xC1, 0xC0, 0xC2, 0xAC, 0xAD, 0xAE, 0xC3, 0xB0, 0xC4, // 17 - 1 Roll left
  0xC1, 0xC0, 0xC2, 0xAC, 0xAD, 0xAE, 0xC3, 0xAF, 0xC4, // 18 - 2 Rolls left
  0xC1, 0xC0, 0xC2, 0xAC, 0xAD, 0xAE, 0xC3, 0xD0, 0xC4, // 19 - Cannot roll

  // Alternate color
  0xC1, 0xC0, 0xC2, 0xC0, 0xC5, 0xC0, 0xC3, 0xC0, 0xC4, // 1
  0xC1, 0xC0, 0xC7, 0xC0, 0xC0, 0xC0, 0xC8, 0xC0, 0xC4, // 2
  0xC1, 0xC0, 0xC7, 0xC0, 0xC5, 0xC0, 0xC8, 0xC0, 0xC4, // 3
  0xC6, 0xC0, 0xC7, 0xC0, 0xC0, 0xC0, 0xC8, 0xC0, 0xC9, // 4
  0xC6, 0xC0, 0xC7, 0xC0, 0xC5, 0xC0, 0xC8, 0xC0, 0xC9, // 5
  0xC6, 0xC0, 0xC7, 0xCA, 0xC0, 0xCB, 0xC8, 0xC0, 0xC9, // 6

  // Kept Alternate dice
  0xA1, 0xCC, 0xA2, 0xA0, 0xA5, 0xA0, 0xA3, 0xCD, 0xA4, // 1
  0xA1, 0xCC, 0xA7, 0xA0, 0xA0, 0xA0, 0xA8, 0xCD, 0xA4, // 2
  0xA1, 0xCC, 0xA7, 0xA0, 0xA5, 0xA0, 0xA8, 0xCD, 0xA4, // 3
  0xA6, 0xCC, 0xA7, 0xA0, 0xA0, 0xA0, 0xA8, 0xCD, 0xA9, // 4
  0xA6, 0xCC, 0xA7, 0xA0, 0xA5, 0xA0, 0xA8, 0xCD, 0xA9, // 5
  0xA6, 0xCC, 0xA7, 0xAA, 0xA0, 0xAB, 0xA8, 0xCD, 0xA9 // 6
};

// A character and its colour
static void put(unsigned char *pos, unsigned char c) {
  *pos = c;
  pos[COLOR_OFFSET] = (c & 0x80) ? COL_TEXT_ALT : COL_TEXT;
}

static void fill(unsigned char *pos, unsigned char c, unsigned char w) {
  memset(pos, c, w);
  memset(pos + COLOR_OFFSET, (c & 0x80) ? COL_TEXT_ALT : COL_TEXT, w);
}

// The colour RAM to match the whole screen (after a restore)
static void recolor(void) {
  static unsigned int n;
  static unsigned char *pos;
  pos = SCREEN_LOC;
  for (n = 0; n < WIDTH*HEIGHT; ++n, ++pos)
    pos[COLOR_OFFSET] = (*pos & 0x80) ? COL_TEXT_ALT : COL_TEXT;
}

// Sprite X positions are 9 bits
static void spriteX(unsigned char n, unsigned int x) {
  POKE(0xD000 + n*2, x & 0xFF);
  if (x & 0x100)
    VIC.spr_hi_x |= 1 << n;
  else
    VIC.spr_hi_x &= ~(1 << n);
}

static void initSprites(void) {
  static unsigned char i;
  static unsigned char *p;

  memset(SPRITE_LOC, 0, 256);

  // The column: 16 pixels wide, doubled to 32 (four characters)
  for (i = 0; i < 21; ++i) {
    p = SPRITE_LOC + i*3;
    p[0] = p[1] = 0xFF;
  }
  // Its last part: 16 lines, doubled to 32 (158 = 3 * 42 + 32)
  for (i = 0; i < 16; ++i) {
    p = SPRITE_LOC + 64 + i*3;
    p[0] = p[1] = 0xFF;
  }

  // The dice frame: 30x30 pixels, 2 pixels thick, from two sprites 6
  // pixels apart, each with its lines doubled in height (15 rows of data)
  for (i = 0; i < 15; ++i) {
    p = SPRITE_LOC + 128 + i*3;
    if (i == 0 || i == 14) {
      p[0] = p[1] = p[2] = 0xFF;
      p[64] = p[65] = p[66] = 0xFF;
    } else {
      p[0] = 0xC0;   // left side
      p[66] = 0x03;  // right side
    }
  }

  for (i = 0; i < 4; ++i)
    SPR_POINTERS[i] = i < 3 ? SPR_BLOCK_COLUMN : SPR_BLOCK_COLUMN_END;
  SPR_POINTERS[4] = SPR_BLOCK_CURSOR_L;
  SPR_POINTERS[5] = SPR_BLOCK_CURSOR_R;

  VIC.spr_ena = 0;
  VIC.spr_mcolor = 0;
  VIC.spr_exp_x = 0x0F;
  VIC.spr_exp_y = 0x3F;
  VIC.spr_bg_prio = 0x0F;  // the column behind the characters' lines and text
  for (i = 0; i < 4; ++i)
    POKE(0xD001 + i*2, COLUMN_TOP + i*42);
  VIC.spr4_color = VIC.spr5_color = COL_CURSOR;
}

unsigned char cycleNextColor() {
  return 0;
}

void setColorMode(unsigned char mode) {
  colorMode = mode;
}

void initGraphics() {
#ifdef C64U
  // The Command Interface and server screen, in the normal text screen
  c64u_startup();
#endif

  waitvsync();
  VIC.ctrl1 &= ~0x10;  // blank while setting up

  memcpy(CHARSET_LOC, charset, 1024);
  memcpy(CHARSET_LOC + 1024, charset, 1024);  // $80-$FF: the same, in the alternate colour

  memset(SCREEN_LOC, 0, 1000);
  memset(COLOR_LOC, COL_TEXT, 1000);
  initSprites();

  CIA2.pra = (CIA2.pra & ~3);  // VIC bank 3 ($C000)
  VIC.addr = 0x02;             // screen $C000, characters $C800
  VIC.bordercolor = COL_BACKGROUND;
  VIC.bgcolor0 = COL_BACKGROUND;
  VIC.bgcolor1 = COL_SHADOW;
  VIC.bgcolor2 = COL_LINES;
  VIC.ctrl2 |= 0x10;           // multicolour
  VIC.ctrl1 |= 0x10;
}

void resetGraphics() {
  waitvsync();
  VIC.spr_ena = 0;
  VIC.ctrl2 &= ~0x10;
  CIA2.pra = (CIA2.pra & ~3) | 3;  // VIC bank 0
  VIC.addr = 0x15;
  VIC.bordercolor = COLOR_LIGHTBLUE;
  VIC.bgcolor0 = COLOR_BLUE;
}

static void showCursor(void) {
  static unsigned int sx;
  if (!cursorOn) {
    VIC.spr_ena &= ~0x30;
    return;
  }
  sx = 24 + cursorX*8 - 3;
  spriteX(4, sx);
  spriteX(5, sx + 6);
  VIC.spr4_y = VIC.spr5_y = 51 + (HEIGHT-4)*8 - 3;
  VIC.spr_ena |= 0x30;
}

void setHighlight(int8_t player, bool isThisPlayer, uint8_t flash ) {
  static unsigned char i, c;
  static unsigned int sx;

  highlightX = player;
  if (player < 0) {
    VIC.spr_ena &= ~0x0F;
    return;
  }

  // From the middle of the column's left-hand line, four characters wide
  sx = 24 + (SCORES_X+5)*8 + player*32;
  c = isThisPlayer ? (flash ? COL_HIGHLIGHT_FLASH : COL_HIGHLIGHT_THIS) : COL_HIGHLIGHT;
  for (i = 0; i < 4; ++i) {
    spriteX(i, sx);
    POKE(0xD027 + i, c);
  }
  VIC.spr_ena |= 0x0F;
}

bool saveScreenBuffer() {
  memcpy(screenBackup, SCREEN_LOC, WIDTH*HEIGHT);
  prevHighlightX = highlightX;
  prevCursorOn = cursorOn;
  prevCursorX = cursorX;
  return true;
}

void restoreScreenBuffer() {
  waitvsync();
  memcpy(SCREEN_LOC, screenBackup, WIDTH*HEIGHT);
  recolor();
  if (prevHighlightX >= 0) {
    setHighlight(prevHighlightX, state.localPlayerIsActive, 0);
  }
  cursorOn = prevCursorOn;
  cursorX = prevCursorX;
  showCursor();
}

void drawText(unsigned char x, unsigned char y, char* s) {
  static unsigned char c;
  static unsigned char* pos;

  pos = xypos(x,y);

  while(c=*s++) {
    if (c<65 && c>=32) c-=32;
    put(pos++, c);
  }
}

void drawChar(unsigned char x, unsigned char y, char c, unsigned char alt) {
  if (c<65 && c>=32) c-=32;
  if (alt) {
    if (c<65 || c> 90)
      c+=128;
    else
      c+=32;
  }
  put(xypos(x,y), c);
}

void drawTextAlt(unsigned char x, unsigned char y, char* s) {
  static unsigned char c;
  static unsigned char* pos;

  pos = xypos(x,y);

  while(c=*s++) {
    if (c<65 && c>=32) c-=32;
    if (c<65 || c> 90)
      c+=128;
    else
      c+=32;

    put(pos++, c);
  }
}

void resetScreen(bool forBorderScreen) {
  static uint8_t i;
  waitvsync();
  setHighlight(-1,0,0);
  cursorOn = 0;
  showCursor();

  // Clear screen memory
  if (!forBorderScreen) {
    fill(SCREEN_LOC, 0, 250);
    fill(SCREEN_LOC + 250, 0, 250);
    fill(SCREEN_LOC + 500, 0, 250);
    fill(SCREEN_LOC + 750, 0, 250);
  } else {
    // Keep the dice in the four corners
    for (i = 3; i < HEIGHT-3; ++i)
      fill(xypos(0,i), 0, WIDTH);
    for (i = 0; i < 3; ++i) {
      fill(xypos(3,i), 0, WIDTH-6);
      fill(xypos(3,HEIGHT-1-i), 0, WIDTH-6);
    }
  }
}

void drawDie(unsigned char x, unsigned char y, unsigned char s, bool isSelected, bool isHighlighted) {
  static const unsigned char *source;
  static unsigned char *dest;
  static unsigned char r;
  if (!s || s>16)
    return;

  // Locate the diceChar index for this die number
  source=diceChars + (s-1)*9 ;

  // Is die being kept?
  if (isSelected)
    source+=54;

  // Change the dice color
  if (isHighlighted) {
    if (s<14)
      source+=171;
    else
      source+=27;
  }

  // Draw the dice to the screen
  dest = xypos(x,y);
  for (r = 0; r < 3; ++r) {
    put(dest, source[0]);
    put(dest+1, source[1]);
    put(dest+2, source[2]);
    source += 3;
    dest += 40;
  }
}

void drawIcon(unsigned char x, unsigned char y, unsigned char icon) {
  put(xypos(x,y),icon);
}

void drawBlank(unsigned char x, unsigned char y) {
  put(xypos(x,y),0);
}

void drawSpace(unsigned char x, unsigned char y, unsigned char w) {
  fill(xypos(x,y),0,w);
}

void drawClock(unsigned char x, unsigned char y) {
  put(xypos(x,y),0x37);
}

void drawConnectionIcon(unsigned char x, unsigned char y) {
  put(xypos(x,y), 0x03);
  put(xypos(x,y)+1, 0x04);
}

// The rows below the board (the Atari, with 26 rows, starts one higher)
void clearBelowBoard() {
  static uint8_t y;
  for (y = HEIGHT-4; y < HEIGHT; ++y)
    fill(xypos(0,y),0,WIDTH);
}

void drawBoard() {
  static uint8_t y,x,c;
  static unsigned char *dest;

  // Thin horz lines
  fill(xypos(9,9),84,31);
  fill(xypos(10,12),84,30);
  fill(xypos(0,5),84,9);

  // Thick horz lines
  fill(xypos(16,0),82,24);
  fill(xypos(10,2),82,30);
  fill(xypos(10,20),82,30);

  // Main scores box
  drawBox(9,2,5,17);

  // Vertical lines: six, and the right-hand one in column 39
  c=91;
  dest = xypos(15,0);
  for (y=0;y<20;y++) {
    for (x=0;x<24;x+=4) {
      put(dest+x, c);
    }
    put(dest+24, y ? 124 : 85);  // the top right corner on row 0
    c=124;
    dest+=40;
  }
  put(xypos(39,20), 90);  // the bottom right corner

  // Cross sections
  dest = xypos(9,9);
  for (x=0;x<7;x++) {
    if (x) {
      put(dest-40*7,86);
      put(dest+40*11,88);
    }
    put(dest, 83);
    put(dest+40*3, 83);

    if (x)
      dest+=4;
    else
      dest+=6;
  }

  put(xypos(15,0),81);

  // Score names (16 for end game score)
  for(y = 0; y<14; y++) {
    drawTextAlt(SCORES_X,scoreY[y],scores[y]);
  }

  // Fujitzee score text
  drawFujitzee(SCORES_X,scoreY[14]);
  put(xypos(SCORES_X-1,scoreY[14]),5);
}

void drawFujitzee(unsigned char x, unsigned char y) {
  static unsigned char i;
  for (i = 0; i < 6; ++i)
    put(xypos(x-1+i,y), 0x38+i); // "/|\TZEE"
}

void drawLine(unsigned char x, unsigned char y, unsigned char w) {
  fill(xypos(x,y),82,w);
}

void drawBox(unsigned char x, unsigned char y, unsigned char w, unsigned char h) {
  static unsigned char i;
  static unsigned char* pos;

  pos = xypos(x,y);

  // Top row
  put(pos,81);
  fill(pos+1,82,w);
  put(pos+w+1,85);

  // Sides
  for(i=0;i<h;i++) {
    pos+=40;
    put(pos,124);
    put(pos+w+1,124);
  }

  // Bottom row
  put(pos+=40,87);
  fill(pos+1,82,w);
  put(pos+w+1,90);
}

// The Atari draws the frame with characters in the rows above and below the
// dice. With 25 rows, the one above is the board's bottom line, so here it
// is two sprites over the gaps around the die.
void drawDiceCursor(unsigned char x) {
  cursorX = x;
  cursorOn = 1;
  showCursor();
}

void hideDiceCursor(unsigned char x) {
  (void)x;
  cursorOn = 0;
  showCursor();
}

#endif /* __C64__ */
