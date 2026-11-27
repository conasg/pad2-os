#ifndef PAD2_MENU_RENDER_H
#define PAD2_MENU_RENDER_H
#include "Pad2Font.h"
#define PAD2_UI_WIDTH 3000
#define PAD2_UI_HEIGHT 2120
static void Pad2Rect (UINT32 *Fb, int X, int Y, int W, int H, UINT32 Color) {
  int I, J;
  for (J = Y; J < Y + H; ++J)
    for (I = X; I < X + W; ++I)
      if (I >= 0 && I < PAD2_UI_WIDTH && J >= 0 && J < PAD2_UI_HEIGHT)
        Fb[J * PAD2_UI_WIDTH + I] = Color;
}
static void Pad2Text (UINT32 *Fb, const CHBOOT_FONT *F, const char *S, int X, int Y, UINT32 Fg, UINT32 Bg) {
  for (; *S; ++S) {
    unsigned C = (unsigned char)*S;
    const CHBOOT_GLYPH *G;
    int Row, Col;
    if (C < 32 || C > 126) C = '?';
    G = &ChFontGlyphs[F->FirstGlyph + C - 32];
    for (Row = 0; Row < G->Height; ++Row)
      for (Col = 0; Col < G->Width; ++Col) {
        int Px = X + G->Left + Col, Py = Y + G->Top + Row;
        unsigned A = (ChFontData[G->Offset + Row * ((G->Width + 1) / 2) + (Col >> 1)] >> ((Col & 1) ? 0 : 4)) & 15;
        UINT32 Color = 0;
        unsigned Shift;
        if (Px < 0 || Px >= PAD2_UI_WIDTH || Py < 0 || Py >= PAD2_UI_HEIGHT) continue;
        for (Shift = 0; Shift < 24; Shift += 8)
          Color |= ((((Fg >> Shift) & 255) * A + ((Bg >> Shift) & 255) * (15 - A)) / 15) << Shift;
        Fb[Py * PAD2_UI_WIDTH + Px] = Color;
      }
    X += G->Advance;
  }
}
static inline void Pad2DrawMenu (UINT32 *Fb, unsigned Selected, int AndroidReady, const char *Message) {
  const UINT32 Bg = 0x101820, Fg = 0xF2F5F7, Sel = 0x23649A, Other = 0x202E3C;
  Pad2Rect (Fb, 0, 0, PAD2_UI_WIDTH, PAD2_UI_HEIGHT, Bg);
  Pad2Text (Fb, &FontTITLE, "Choose an operating system", 280, 410, Fg, Bg);
  Pad2Rect (Fb, 250, 590, 2500, 270, Selected == 0 ? Sel : Other);
  Pad2Text (Fb, &FontTITLE, "Linux", 340, 765, Fg, Selected == 0 ? Sel : Other);
  Pad2Rect (Fb, 250, 920, 2500, 270, Selected == 1 ? Sel : Other);
  Pad2Text (Fb, &FontTITLE, AndroidReady ? "Android" : "Android unavailable", 340, 1095, Fg, Selected == 1 ? Sel : Other);
  Pad2Text (Fb, &FontITEM, "Volume: choose     Power: boot", 280, 1440, Fg, Bg);
  Pad2Text (Fb, &FontITEM, Message ? Message : "Press Volume to stop the countdown", 280, 1600, Fg, Bg);
}
#endif
