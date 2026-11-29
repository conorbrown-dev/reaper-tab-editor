// Realistic drum-kit artwork drawn with GDI+ (anti-aliasing, gradients, alpha).
// Finish: alpine white lacquer shells, blue snare, black hardware, dark bronze
// cymbals, dark clear tom heads, coated snare/kick heads.
// No REAPER dependency, so the kit_preview tool can render it on its own.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <vector>

enum class KitLightKind { Hover, Selected, Playing };

struct KitLight {
  int piece;
  KitLightKind kind;
  std::string badge;  // text shown next to the piece (Playing only)
};

struct KitView {
  RECT area{};
  float s = 1, ox = 0, oy = 0;  // design space -> pixels
};

void KitRender_Startup();   // GDI+ init (call once)
void KitRender_Shutdown();
KitView KitRender_View(RECT area);  // fits the kit into `area`, keeping its proportions
void KitRender_Draw(HDC dc, const KitView& v, const std::vector<KitLight>& lights);
int KitRender_HitTest(const KitView& v, POINT pt);  // piece index or -1
