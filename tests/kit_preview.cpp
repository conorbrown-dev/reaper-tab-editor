// Renders the Drum Editor's kit artwork to a BMP so it can be checked without
// REAPER:  kit_preview.exe out.bmp [width] [height]
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../src/drum_profile.h"
#include "../src/kit_render.h"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: kit_preview out.bmp [width] [height]\n");
    return 1;
  }
  const int w = argc > 2 ? atoi(argv[2]) : 1200;
  const int h = argc > 3 ? atoi(argv[3]) : w * 56 / 100;

  // Light snare + hi-hat + right kick as "playing", a floor tom as "selected",
  // and the ride as "hover", to check all three highlight styles.
  const DrumLibrary& lib = ActiveDrumLibrary();
  std::vector<KitLight> lights;
  for (int p = 0; p < (int)lib.pieces.size(); ++p) {
    const char* n = lib.pieces[p].name;
    if (!strcmp(n, "Ride")) lights.push_back({p, KitLightKind::Hover, ""});
    if (!strcmp(n, "Floor Tom 2")) lights.push_back({p, KitLightKind::Selected, ""});
  }
  for (int p = 0; p < (int)lib.pieces.size(); ++p) {
    const char* n = lib.pieces[p].name;
    if (!strcmp(n, "Snare")) lights.push_back({p, KitLightKind::Playing, "Snare"});
    if (!strcmp(n, "Hi-Hat")) lights.push_back({p, KitLightKind::Playing, "HH Closed Tip"});
    if (!strcmp(n, "Right Kick")) lights.push_back({p, KitLightKind::Playing, "Right Kick"});
  }

  KitRender_Startup();
  HDC screen = GetDC(nullptr);
  HDC dc = CreateCompatibleDC(screen);
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = h;  // bottom-up
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 24;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HGDIOBJ old = SelectObject(dc, bmp);
  KitRender_Draw(dc, KitRender_View({0, 0, w, h}), lights);
  GdiFlush();

  const int stride = ((w * 3 + 3) / 4) * 4;
  BITMAPFILEHEADER fh{};
  fh.bfType = 0x4D42;
  fh.bfOffBits = sizeof(fh) + sizeof(bi.bmiHeader);
  fh.bfSize = fh.bfOffBits + stride * h;
  bi.bmiHeader.biSizeImage = stride * h;
  FILE* f = std::fopen(argv[1], "wb");
  if (!f) return 1;
  std::fwrite(&fh, sizeof(fh), 1, f);
  std::fwrite(&bi.bmiHeader, sizeof(bi.bmiHeader), 1, f);
  std::fwrite(bits, stride * h, 1, f);
  std::fclose(f);

  SelectObject(dc, old);
  DeleteObject(bmp);
  DeleteDC(dc);
  ReleaseDC(nullptr, screen);
  KitRender_Shutdown();
  std::printf("wrote %s (%dx%d)\n", argv[1], w, h);
  return 0;
}
