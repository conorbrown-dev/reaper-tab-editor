#include "editor_common.h"

#include <cmath>
#include <cstdio>

double CursorQN() { return TimeMap2_timeToQN(nullptr, GetCursorPosition()); }
bool IsPlaying() { return (GetPlayState() & 1) != 0; }
double PlayQN() { return TimeMap2_timeToQN(nullptr, GetPlayPosition2()); }
double NowQN() { return IsPlaying() ? PlayQN() : CursorQN(); }

double TakeGridQN(MediaItem_Take* take) {
  const double g = take ? MIDI_GetGrid(take, nullptr, nullptr) : 0.25;
  return g > 1e-6 ? g : 0.25;
}

double TakeNoteLenQN(MediaItem_Take* take) {
  double len = 0;
  const double g = take ? MIDI_GetGrid(take, nullptr, &len) : 0.25;
  if (len <= 1e-6) len = g;
  return len > 1e-6 ? len : 0.25;
}

std::string GridLabel(double g) {
  char buf[32];
  const double d = 4.0 / g;
  if (std::fabs(d - std::floor(d + 0.5)) < 1e-6)
    snprintf(buf, sizeof(buf), "1/%d", (int)std::floor(d + 0.5));
  else
    snprintf(buf, sizeof(buf), "%.3g QN", g);
  return buf;
}

MediaItem_Take* FindMidiTake(MediaItem_Take* current) {
  if (HWND me = MIDIEditor_GetActive()) {
    MediaItem_Take* t = MIDIEditor_GetTake(me);
    if (t && ValidatePtr2(nullptr, t, "MediaItem_Take*")) return t;
  }
  if (MediaItem* it = GetSelectedMediaItem(nullptr, 0)) {
    MediaItem_Take* t = GetActiveTake(it);
    if (t && TakeIsMIDI(t)) return t;
  }
  if (current && ValidatePtr2(nullptr, current, "MediaItem_Take*")) return current;
  return nullptr;
}

std::string MidiTakeHash(MediaItem_Take* take) {
  char buf[128] = {0};
  if (take) MIDI_GetHash(take, false, buf, sizeof(buf));
  return buf;
}

HFONT MakeFont(int px, int weight) {
  return CreateFontA(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
}

void FillR(HDC dc, RECT r, COLORREF c) {
  SetDCBrushColor(dc, c);
  FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}
void VLine(HDC dc, int x, int y0, int y1, COLORREF c) { FillR(dc, {x, y0, x + 1, y1}, c); }
void HLine(HDC dc, int x0, int x1, int y, COLORREF c, int th) { FillR(dc, {x0, y, x1, y + th}, c); }

void EllipseR(HDC dc, RECT r, COLORREF edge, COLORREF fill, bool filled, int penW) {
  HPEN pen = CreatePen(PS_SOLID, penW, edge);
  HGDIOBJ op = SelectObject(dc, pen);
  HGDIOBJ ob;
  if (filled) {
    SetDCBrushColor(dc, fill);
    ob = SelectObject(dc, GetStockObject(DC_BRUSH));
  } else {
    ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
  }
  Ellipse(dc, r.left, r.top, r.right, r.bottom);
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(pen);
}

void Circle(HDC dc, int cx, int cy, int r, COLORREF edge, COLORREF fill, bool filled, int penW) {
  EllipseR(dc, {cx - r, cy - r, cx + r + 1, cy + r + 1}, edge, fill, filled, penW);
}

void Frame(HDC dc, RECT r, COLORREF c, int style) {
  HPEN pen = CreatePen(style, 1, c);
  HGDIOBJ op = SelectObject(dc, pen);
  HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
  Rectangle(dc, r.left, r.top, r.right, r.bottom);
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(pen);
}

void Text(HDC dc, int x, int y, const std::string& s, COLORREF c, UINT align) {
  SetTextColor(dc, c);
  SetTextAlign(dc, align);
  TextOutA(dc, x, y, s.c_str(), (int)s.size());
}

void TextIn(HDC dc, RECT r, const std::string& s, COLORREF c) {
  SetTextColor(dc, c);
  SetTextAlign(dc, TA_LEFT | TA_TOP);
  DrawTextA(dc, s.c_str(), (int)s.size(), &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

COLORREF Mix(COLORREF a, COLORREF b, double t) {
  t = std::clamp(t, 0.0, 1.0);
  auto ch = [&](int ca, int cb) { return (int)std::lround(ca + (cb - ca) * t); };
  return RGB(ch(GetRValue(a), GetRValue(b)), ch(GetGValue(a), GetGValue(b)), ch(GetBValue(a), GetBValue(b)));
}
