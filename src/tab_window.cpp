// Tab editor window, set up for Impact Soundworks Shreddage 3 Hydra.
// Layout, top to bottom: fretboard, info bar, keyswitch buttons, ruler,
// keyswitch lane, tablature. Strings are stored in the MIDI channel
// (channel 1 = string 1 = top line), which matches Hydra's MIDI Guitar Mode.
// Notes outside the library's playable range are keyswitches: they appear in
// the lane, never on the tab.
#include "tab_window.h"

#include <windowsx.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "library_profile.h"
#include "reaper_api.h"
#include "tab_model.h"

namespace {

const char* kExt = "TabEditor";
const char* kClassName = "ReaperTabEditorWindow";
const UINT_PTR kTimerId = 1;
const bool kNoSort = true;

// ---------------------------------------------------------------- colours
const COLORREF cPanel = RGB(38, 38, 44);
const COLORREF cWood = RGB(66, 46, 32);
const COLORREF cWoodDead = RGB(36, 26, 20);
const COLORREF cWire = RGB(170, 170, 175);
const COLORREF cNut = RGB(225, 215, 190);
const COLORREF cString = RGB(200, 190, 165);
const COLORREF cInlay = RGB(130, 112, 90);
const COLORREF cText = RGB(225, 225, 230);
const COLORREF cDim = RGB(135, 135, 145);
const COLORREF cTabBg = RGB(24, 24, 28);
const COLORREF cOutside = RGB(16, 16, 19);
const COLORREF cLine = RGB(105, 105, 115);
const COLORREF cBar = RGB(165, 165, 175);
const COLORREF cBeat = RGB(52, 52, 60);
const COLORREF cGrid = RGB(36, 36, 42);
const COLORREF cSel = RGB(255, 190, 60);
const COLORREF cGuess = RGB(120, 180, 255);
const COLORREF cBad = RGB(255, 95, 95);
const COLORREF cMuted = RGB(110, 110, 115);
const COLORREF cSustain = RGB(70, 100, 140);
const COLORREF cSustainSel = RGB(170, 125, 40);
const COLORREF cPlay = RGB(255, 70, 70);
const COLORREF cCursor = RGB(80, 200, 255);
const COLORREF cInk = RGB(15, 15, 18);
const COLORREF cBtn = RGB(52, 52, 60);
const COLORREF cBtnHover = RGB(78, 78, 90);
const COLORREF cHydra = RGB(175, 38, 38);
const COLORREF cLaneBg = RGB(31, 31, 36);

// ---------------------------------------------------------------- state
struct Settings {
  int tuning = 15;
  int maxFret = 24;
  bool useChannels = true;
  bool showFretboard = true;
  bool showButtons = true;
  bool follow = true;
  bool preview = true;
  bool docked = false;
  int sizePct = 100;
  double pxPerQN = 80.0;
};

struct Orig {
  int idx;
  bool key;
  double startPpq, endPpq, startQN, endQN;
  int chan, pitch, string;
};

enum class DragMode { None, Move, Resize, Marquee };

struct Layout {
  RECT client{}, fret{}, info{}, buttons{}, ruler{}, lane{}, tab{};
  int labelW = 40;
  int sp = 22;          // fretboard string spacing
  int rowH = 24;        // tab line spacing
  int firstLineY = 0;
  int tabFontPx = 17, smallFontPx = 13;
  int btnH = 20, laneRowH = 19;
};

struct FretGeo {
  int labelR = 0, nut = 0, right = 0, top = 0, n = 0, maxFret = 24, sp = 22;
  double Wire(int k) const {
    if (k <= 0) return nut;
    const double num = 1.0 - std::pow(2.0, -k / 18.0);
    const double den = 1.0 - std::pow(2.0, -maxFret / 18.0);
    return nut + (right - nut) * num / den;
  }
  int Y(int s) const { return top + s * sp; }
  int Center(int f) const { return f == 0 ? nut - sp / 2 - 2 : (int)((Wire(f - 1) + Wire(f)) / 2); }
};

struct Btn {
  RECT r;
  int kind;  // 0 = library header, 1 = group title, 2 = keyswitch button
  int group, key;
  std::string text;
};

struct Chip {
  int pos;  // index into G.keys
  RECT r;
  std::string text;
  COLORREF col;
};

struct IdxRef {
  bool key = false;
  int pos = -1;
};

struct State {
  HINSTANCE inst = nullptr;
  HWND main = nullptr;
  int cmdToggle = 0;
  HWND hwnd = nullptr;
  bool classRegistered = false;

  MediaItem_Take* take = nullptr;
  MediaItem* item = nullptr;
  std::string hash;
  DWORD lastReload = 0;
  std::vector<TabNote> notes;  // playable notes (shown as tab)
  std::vector<TabNote> keys;   // keyswitch notes (shown in the lane)
  std::vector<IdxRef> idxMap;  // MIDI note index -> notes/keys
  double itemStartQN = 0, itemEndQN = 0;

  double viewQN = 0;
  double rangeStartQN = 0;
  int caretString = 0;
  int lastVel = 96;

  DragMode drag = DragMode::None;
  POINT downPt{};
  int anchor = -1;
  std::vector<Orig> orig;
  bool changed = false;
  int lastDString = 0;
  bool marqueeAdd = false;
  RECT marquee{};

  int hoverString = -1, hoverFret = -1, hoverBtn = -1, hoverChip = -1;
  bool trackingLeave = false;

  DWORD digitTick = 0;
  int digitString = -1, digitValue = -1;
  double digitQN = -1;

  int audChan = -1, audPitch = -1;
  DWORD audOffTick = 0;

  std::string status;
  DWORD statusUntil = 0;

  double lastPlayQN = -1e9, lastCursorQN = -1e9;
  int lastPlayState = -1;

  HDC measureDC = nullptr;
  HFONT fontTab = nullptr, fontSmall = nullptr, fontBold = nullptr;
  int fontTabPx = 0, fontSmallPx = 0;
  int digitW = 7;

  std::vector<Btn> btns;
};

Settings S;
State G;

const LibraryProfile& Lib() { return ActiveLibrary(); }

// ---------------------------------------------------------------- settings
int ExtInt(const char* key, int def) {
  const char* v = GetExtState(kExt, key);
  return (v && *v) ? atoi(v) : def;
}
void SetExtInt(const char* key, int v) {
  char buf[32];
  snprintf(buf, sizeof(buf), "%d", v);
  SetExtState(kExt, key, buf, true);
}
void LoadSettings() {
  const int nTun = (int)TuningPresets().size();
  S.tuning = std::clamp(ExtInt("tuning", Lib().defaultTuning), 0, nTun - 1);
  // First run with the Hydra profile: switch to Hydra's tuning once.
  if (!ExtInt("hydra_defaults", 0)) {
    S.tuning = Lib().defaultTuning;
    SetExtInt("hydra_defaults", 1);
    SetExtInt("tuning", S.tuning);
  }
  S.maxFret = std::clamp(ExtInt("frets", 24), 12, 30);
  S.useChannels = ExtInt("use_channels", 1) != 0;
  S.showFretboard = ExtInt("show_fretboard", 1) != 0;
  S.showButtons = ExtInt("show_buttons", 1) != 0;
  S.follow = ExtInt("follow", 1) != 0;
  S.preview = ExtInt("preview", 1) != 0;
  S.docked = ExtInt("docked", 0) != 0;
  S.sizePct = std::clamp(ExtInt("size_pct", 100), 60, 200);
  S.pxPerQN = std::clamp((double)ExtInt("zoom", 80), 8.0, 800.0);
}
void SaveSettings() {
  SetExtInt("tuning", S.tuning);
  SetExtInt("frets", S.maxFret);
  SetExtInt("use_channels", S.useChannels);
  SetExtInt("show_fretboard", S.showFretboard);
  SetExtInt("show_buttons", S.showButtons);
  SetExtInt("follow", S.follow);
  SetExtInt("preview", S.preview);
  SetExtInt("docked", S.docked);
  SetExtInt("size_pct", S.sizePct);
  SetExtInt("zoom", (int)S.pxPerQN);
}

// ---------------------------------------------------------------- helpers
const Tuning& CurTuning() { return TuningPresets()[S.tuning]; }
int NumStrings() { return (int)CurTuning().pitches.size(); }

double CursorQN() { return TimeMap2_timeToQN(nullptr, GetCursorPosition()); }
bool IsPlaying() { return (GetPlayState() & 1) != 0; }
double PlayQN() { return TimeMap2_timeToQN(nullptr, GetPlayPosition2()); }
double NowQN() { return IsPlaying() ? PlayQN() : CursorQN(); }

double GridQN() {
  double g = G.take ? MIDI_GetGrid(G.take, nullptr, nullptr) : 0.25;
  return g > 1e-6 ? g : 0.25;
}
double NoteLenQN() {
  double len = 0;
  double g = G.take ? MIDI_GetGrid(G.take, nullptr, &len) : 0.25;
  if (len <= 1e-6) len = g;
  return len > 1e-6 ? len : 0.25;
}
double Snap(double qn) {
  const double g = GridQN();
  return std::floor(qn / g + 0.5) * g;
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

// Note name in the library's own numbering (Hydra: MIDI 0 = C-2).
std::string LibNoteName(int note) {
  static const char* names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  return std::string(names[note % 12]) + std::to_string(note / 12 + Lib().keyswitchOctaveOffset);
}

void SetStatus(const std::string& s) {
  G.status = s;
  G.statusUntil = GetTickCount() + 3000;
  if (G.hwnd) InvalidateRect(G.hwnd, nullptr, FALSE);
}

// ---------------------------------------------------------------- fonts
HFONT MakeFont(int px, int weight) {
  return CreateFontA(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
}
void EnsureFonts(int tabPx, int smallPx) {
  if (tabPx == G.fontTabPx && smallPx == G.fontSmallPx && G.fontTab) return;
  if (G.fontTab) DeleteObject(G.fontTab);
  if (G.fontSmall) DeleteObject(G.fontSmall);
  if (G.fontBold) DeleteObject(G.fontBold);
  G.fontTab = MakeFont(tabPx, FW_BOLD);
  G.fontSmall = MakeFont(smallPx, FW_NORMAL);
  G.fontBold = MakeFont(smallPx, FW_BOLD);
  G.fontTabPx = tabPx;
  G.fontSmallPx = smallPx;
  if (G.measureDC) {
    HGDIOBJ of = SelectObject(G.measureDC, G.fontTab);
    SIZE sz{};
    GetTextExtentPoint32A(G.measureDC, "0", 1, &sz);
    G.digitW = std::max(6, (int)sz.cx);
    SelectObject(G.measureDC, of);
  }
}
int TextW(const std::string& s, HFONT f) {
  if (!G.measureDC || !f) return (int)s.size() * 7;
  HGDIOBJ of = SelectObject(G.measureDC, f);
  SIZE sz{};
  GetTextExtentPoint32A(G.measureDC, s.c_str(), (int)s.size(), &sz);
  SelectObject(G.measureDC, of);
  return sz.cx;
}

// ---------------------------------------------------------------- layout
void LayoutButtons(Layout& L, int top) {
  G.btns.clear();
  const int w = L.client.right;
  if (!S.showButtons) {
    L.buttons = {0, top, w, top};
    return;
  }
  const LibraryProfile& lib = Lib();
  const int left = 6, right = w - 6, h = L.btnH, gap = 4;
  int x = left, y = top + 4;
  auto place = [&](int bw, bool keepWithNext, int nextW) -> RECT {
    if (x > left && (x + bw > right || (keepWithNext && x + bw + gap + nextW > right))) {
      x = left;
      y += h + gap;
    }
    RECT r{x, y, x + bw, y + h};
    x += bw + gap;
    return r;
  };
  const std::string header = lib.shortName + "  \xBB";
  G.btns.push_back({place(TextW(header, G.fontBold) + 16, false, 0), 0, -1, -1, header});
  x += 6;
  for (int g = 0; g < (int)lib.groups.size(); ++g) {
    const auto& grp = lib.groups[g];
    const std::string title = grp.title;
    const int firstW = grp.keys.empty() ? 0 : TextW(grp.keys[0].label, G.fontSmall) + 14;
    G.btns.push_back({place(TextW(title, G.fontSmall) + 4, true, firstW), 1, g, -1, title});
    for (int k = 0; k < (int)grp.keys.size(); ++k) {
      const std::string t = grp.keys[k].label;
      G.btns.push_back({place(TextW(t, G.fontSmall) + 14, false, 0), 2, g, k, t});
    }
    x += 8;
  }
  L.buttons = {0, top, w, y + h + gap};
}

Layout GetLayout() {
  Layout L;
  if (!G.hwnd) return L;
  GetClientRect(G.hwnd, &L.client);
  const int w = std::max(200, (int)L.client.right);
  const int n = NumStrings();
  const double size = S.sizePct / 100.0;

  // Everything scales from the fretboard's string spacing, which follows the
  // board's length so the fretboard keeps a guitar-like length:width ratio.
  const int boardPx = std::max(200, w - 14 - 70);
  L.sp = std::clamp((int)std::lround(boardPx / 44.0 * size), 14, 40);
  L.rowH = std::max(16, (int)std::lround(L.sp * 1.1));
  L.tabFontPx = std::max(12, (int)std::lround(L.rowH * 0.72));
  L.smallFontPx = std::clamp((int)std::lround(L.sp * 0.56), 12, 19);
  EnsureFonts(L.tabFontPx, L.smallFontPx);
  L.labelW = std::max(40, L.smallFontPx * 3 + 4);
  L.btnH = L.smallFontPx + 8;
  L.laneRowH = L.smallFontPx + 7;

  int y = 0;
  if (S.showFretboard) {
    const int h = L.sp + (n - 1) * L.sp + L.sp + L.smallFontPx + 4;
    L.fret = {0, 0, w, h};
    y = h;
  }
  const int infoH = L.smallFontPx + 10;
  L.info = {0, y, w, y + infoH};
  y += infoH;
  LayoutButtons(L, y);
  y = L.buttons.bottom;
  const int rulerH = L.smallFontPx + 7;
  L.ruler = {0, y, w, y + rulerH};
  y += rulerH;
  L.lane = {0, y, w, y + 2 * L.laneRowH + 4};
  y = L.lane.bottom;
  L.tab = {0, y, w, std::max(y, (int)L.client.bottom)};
  L.firstLineY = L.tab.top + L.rowH;
  return L;
}

FretGeo GetFretGeo(const Layout& L) {
  FretGeo g;
  g.sp = L.sp;
  g.labelR = L.labelW;
  g.nut = g.labelR + L.sp + 8;
  g.right = std::max(g.nut + 100, (int)L.fret.right - 14);
  g.top = L.fret.top + L.sp;
  g.n = NumStrings();
  g.maxFret = S.maxFret;
  return g;
}

double ViewWidthQN(const Layout& L) { return std::max(1, (int)L.tab.right - L.labelW) / S.pxPerQN; }
int XOf(const Layout& L, double qn) { return L.labelW + (int)std::floor((qn - G.viewQN) * S.pxPerQN + 0.5); }
double QNOf(const Layout& L, int x) { return G.viewQN + (x - L.labelW) / S.pxPerQN; }
int LineY(const Layout& L, int s) { return L.firstLineY + s * L.rowH; }
int StringAtY(const Layout& L, int y) {
  const int s = (int)std::floor((y - L.firstLineY) / (double)L.rowH + 0.5);
  return std::clamp(s, 0, NumStrings() - 1);
}

void NoteLabel(const TabNote& n, char* buf, size_t sz) {
  if (!n.playable)
    snprintf(buf, sz, "?");
  else if (n.muted)
    snprintf(buf, sz, "(%d)", n.fret);
  else
    snprintf(buf, sz, "%d", n.fret);
}
int NoteBoxW(const TabNote& n) {
  char buf[16];
  NoteLabel(n, buf, sizeof(buf));
  return (int)strlen(buf) * G.digitW + 3;
}

void Invalidate() {
  if (G.hwnd) InvalidateRect(G.hwnd, nullptr, FALSE);
}

// ---------------------------------------------------------------- scrolling
void UpdateScrollbar() {
  if (!G.hwnd) return;
  const Layout L = GetLayout();
  const double vw = ViewWidthQN(L);
  double start = std::min(0.0, G.take ? G.itemStartQN : 0.0);
  start = std::min(start, G.viewQN);
  const double end = std::max((G.take ? G.itemEndQN : 0.0) + 8.0, G.viewQN + vw);
  G.rangeStartQN = start;
  SCROLLINFO si{sizeof(si)};
  si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
  si.nMin = 0;
  si.nMax = (int)((end - start) * 16.0);
  si.nPage = (UINT)(vw * 16.0);
  si.nPos = (int)((G.viewQN - start) * 16.0);
  SetScrollInfo(G.hwnd, SB_HORZ, &si, TRUE);
}

void SetView(double qn) {
  G.viewQN = qn;
  UpdateScrollbar();
  Invalidate();
}

void EnsureVisible(double qn) {
  const Layout L = GetLayout();
  const double vw = ViewWidthQN(L);
  if (qn < G.viewQN + vw * 0.02 || qn > G.viewQN + vw * 0.95) SetView(qn - vw * 0.25);
}

void Zoom(double factor, int anchorX) {
  const Layout L = GetLayout();
  const double q = QNOf(L, anchorX);
  S.pxPerQN = std::clamp(S.pxPerQN * factor, 8.0, 800.0);
  SetView(q - (anchorX - L.labelW) / S.pxPerQN);
}

// ---------------------------------------------------------------- take / notes
MediaItem_Take* FindTake() {
  if (HWND me = MIDIEditor_GetActive()) {
    MediaItem_Take* t = MIDIEditor_GetTake(me);
    if (t && ValidatePtr2(nullptr, t, "MediaItem_Take*")) return t;
  }
  if (MediaItem* it = GetSelectedMediaItem(nullptr, 0)) {
    MediaItem_Take* t = GetActiveTake(it);
    if (t && TakeIsMIDI(t)) return t;
  }
  if (G.take && ValidatePtr2(nullptr, G.take, "MediaItem_Take*")) return G.take;
  return nullptr;
}

std::string TakeHash() {
  char buf[128] = {0};
  if (G.take) MIDI_GetHash(G.take, false, buf, sizeof(buf));
  return buf;
}

TabNote* ByIdx(int idx) {
  if (idx < 0 || idx >= (int)G.idxMap.size()) return nullptr;
  const IdxRef r = G.idxMap[idx];
  if (r.pos < 0) return nullptr;
  return r.key ? &G.keys[r.pos] : &G.notes[r.pos];
}

void Reload() {
  G.notes.clear();
  G.keys.clear();
  G.idxMap.clear();
  G.lastReload = GetTickCount();
  G.caretString = std::clamp(G.caretString, 0, NumStrings() - 1);
  if (G.take && !ValidatePtr2(nullptr, G.take, "MediaItem_Take*")) G.take = nullptr;
  if (!G.take) {
    G.item = nullptr;
    G.hash.clear();
    Invalidate();
    return;
  }
  G.item = GetMediaItemTake_Item(G.take);
  int cnt = 0, cc = 0, sx = 0;
  MIDI_CountEvts(G.take, &cnt, &cc, &sx);
  G.idxMap.assign(std::max(cnt, 0), IdxRef{});
  const LibraryProfile& lib = Lib();
  for (int i = 0; i < cnt; ++i) {
    TabNote n;
    if (!MIDI_GetNote(G.take, i, &n.sel, &n.muted, &n.startPpq, &n.endPpq, &n.chan, &n.pitch, &n.vel)) continue;
    n.idx = i;
    n.startQN = MIDI_GetProjQNFromPPQPos(G.take, n.startPpq);
    n.endQN = MIDI_GetProjQNFromPPQPos(G.take, n.endPpq);
    if (IsKeyswitchNote(lib, n.pitch)) {
      G.idxMap[i] = {true, (int)G.keys.size()};
      G.keys.push_back(n);
    } else {
      G.idxMap[i] = {false, (int)G.notes.size()};
      G.notes.push_back(n);
    }
  }
  AssignStrings(G.notes, CurTuning(), S.maxFret, S.useChannels);
  if (G.item) {
    const double pos = GetMediaItemInfo_Value(G.item, "D_POSITION");
    const double len = GetMediaItemInfo_Value(G.item, "D_LENGTH");
    G.itemStartQN = TimeMap2_timeToQN(nullptr, pos);
    G.itemEndQN = TimeMap2_timeToQN(nullptr, pos + len);
  }
  G.hash = TakeHash();
  UpdateScrollbar();
  Invalidate();
}

// Finalise an edit: sort, add an undo point, refresh arrange and our model.
void Commit(const char* undoName) {
  if (!G.take) return;
  MIDI_Sort(G.take);
  if (undoName && G.item) Undo_OnStateChange_Item(nullptr, undoName, G.item);
  if (G.item) UpdateItemInProject(G.item);
  Reload();
}

int NoteAt(int string, double qn) {
  for (size_t i = 0; i < G.notes.size(); ++i)
    if (G.notes[i].string == string && std::fabs(G.notes[i].startQN - qn) < 1.0 / 128.0) return (int)i;
  return -1;
}

bool AnySelectedNotes() {
  for (const auto& n : G.notes)
    if (n.sel) return true;
  return false;
}

// Selected notes and keyswitches together.
std::vector<const TabNote*> SelectedAll() {
  std::vector<const TabNote*> v;
  for (const auto& n : G.notes)
    if (n.sel) v.push_back(&n);
  for (const auto& k : G.keys)
    if (k.sel) v.push_back(&k);
  return v;
}

void SetSel(int idx, bool sel) {
  MIDI_SetNote(G.take, idx, &sel, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &kNoSort);
}

void SetCursorQN(double qn) {
  SetEditCurPos(TimeMap2_QNToTime(nullptr, qn), false, false);
  EnsureVisible(qn);
  Invalidate();
}

// ---------------------------------------------------------------- audition
void AuditionOff() {
  if (G.audPitch >= 0) StuffMIDIMessage(0, 0x80 | (G.audChan & 15), G.audPitch, 0);
  G.audPitch = -1;
}
void Audition(int chan, int pitch, int vel, DWORD ms = 450) {
  if (!S.preview || pitch < 0 || pitch > 127) return;
  AuditionOff();
  StuffMIDIMessage(0, 0x90 | (chan & 15), pitch, std::clamp(vel, 1, 127));
  G.audChan = chan;
  G.audPitch = pitch;
  G.audOffTick = GetTickCount() + ms;
}

// ---------------------------------------------------------------- note edits
// Put fret `fret` on string `s` at the edit cursor (replacing a note already there).
void ApplyFret(int s, int fret, bool advance) {
  if (!G.take) {
    MessageBeep(MB_OK);
    return;
  }
  const Tuning& t = CurTuning();
  if (s < 0 || s >= (int)t.pitches.size() || fret < 0 || fret > S.maxFret) return;
  const int pitch = t.pitches[s] + fret;
  const LibraryProfile& lib = Lib();
  if (IsKeyswitchNote(lib, pitch)) {
    MessageBeep(MB_OK);
    SetStatus("String " + std::to_string(s + 1) + " fret " + std::to_string(fret) + " (" + PitchName(pitch) +
              ") is outside " + lib.shortName + "'s playable range (MIDI " + std::to_string(lib.playableLow) + "-" +
              std::to_string(lib.playableHigh) + ").");
    return;
  }
  const double q = CursorQN();
  const int i = NoteAt(s, q);
  MIDI_SelectAll(G.take, false);
  const bool sel = true;
  double len = NoteLenQN();
  if (i >= 0) {
    MIDI_SetNote(G.take, G.notes[i].idx, &sel, nullptr, nullptr, nullptr, &s, &pitch, nullptr, &kNoSort);
    len = G.notes[i].endQN - G.notes[i].startQN;
  } else {
    const double sp = MIDI_GetPPQPosFromProjQN(G.take, q);
    const double ep = MIDI_GetPPQPosFromProjQN(G.take, q + len);
    MIDI_InsertNote(G.take, true, false, sp, ep, s, pitch, G.lastVel, &kNoSort);
  }
  G.caretString = s;
  Audition(s, pitch, G.lastVel);
  Commit(i >= 0 ? "Tab Editor: change fret" : "Tab Editor: insert note");
  if (advance) SetCursorQN(q + len);
}

void DeleteNotes() {
  if (!G.take) return;
  std::vector<int> del;
  for (const TabNote* n : SelectedAll()) del.push_back(n->idx);
  if (del.empty()) {
    const int i = NoteAt(G.caretString, CursorQN());
    if (i >= 0) del.push_back(G.notes[i].idx);
  }
  if (del.empty()) return;
  std::sort(del.rbegin(), del.rend());
  for (int idx : del) MIDI_DeleteNote(G.take, idx);
  Commit("Tab Editor: delete notes");
}

// Move selected notes to the neighbouring string, keeping their pitch.
void MoveSelectedString(int d) {
  if (!G.take) return;
  const Tuning& t = CurTuning();
  const int n = NumStrings();
  std::vector<const TabNote*> sel;
  for (const auto& nt : G.notes) {
    if (!nt.sel) continue;
    const int ns = nt.string + d;
    const int f = (ns >= 0 && ns < n) ? nt.pitch - t.pitches[ns] : -1;
    if (f < 0 || f > S.maxFret) {
      MessageBeep(MB_OK);
      return;
    }
    sel.push_back(&nt);
  }
  if (sel.empty()) return;
  for (const TabNote* nt : sel) {
    const int ns = nt->string + d;
    MIDI_SetNote(G.take, nt->idx, nullptr, nullptr, nullptr, nullptr, &ns, nullptr, nullptr, &kNoSort);
  }
  G.caretString = std::clamp(G.caretString + d, 0, n - 1);
  Commit("Tab Editor: move notes to another string");
}

// Selected notes up/down d frets on the same string. Selected Hand Position
// keyswitches change their fret (velocity) instead.
void TransposeSelected(int d) {
  if (!G.take) return;
  const LibraryProfile& lib = Lib();
  std::vector<const TabNote*> sel;
  for (const auto& nt : G.notes) {
    if (!nt.sel) continue;
    if (nt.playable) {
      const int f = nt.fret + d;
      if (f < 0 || f > S.maxFret || IsKeyswitchNote(lib, nt.pitch + d)) {
        MessageBeep(MB_OK);
        return;
      }
    }
    sel.push_back(&nt);
  }
  bool any = false;
  for (const TabNote* nt : sel) {
    const int p = std::clamp(nt->pitch + d, 0, 127);
    const int ch = nt->string;
    MIDI_SetNote(G.take, nt->idx, nullptr, nullptr, nullptr, nullptr, &ch, &p, nullptr, &kNoSort);
    any = true;
  }
  for (const auto& k : G.keys) {
    if (!k.sel || k.pitch != lib.handPositionNote) continue;
    const int v = std::clamp(k.vel + d, 1, 24);
    MIDI_SetNote(G.take, k.idx, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &v, &kNoSort);
    SetStatus("Hand position: fret " + std::to_string(v));
    any = true;
  }
  if (!any) return;
  if (sel.size() == 1) Audition(sel[0]->string, sel[0]->pitch + d, sel[0]->vel);
  Commit("Tab Editor: transpose");
}

void NudgeSelected(int dir) {
  if (!G.take) return;
  const double dq = dir * GridQN();
  bool any = false;
  for (const TabNote* nt : SelectedAll()) {
    const double sp = MIDI_GetPPQPosFromProjQN(G.take, nt->startQN + dq);
    const double ep = sp + (nt->endPpq - nt->startPpq);
    MIDI_SetNote(G.take, nt->idx, nullptr, nullptr, &sp, &ep, nullptr, nullptr, nullptr, &kNoSort);
    any = true;
  }
  if (any) Commit("Tab Editor: nudge notes");
}

// Lengthen (dir > 0) or shorten selected notes by one grid step; falls back to the
// note at the caret when nothing is selected.
void ResizeSelected(int dir) {
  if (!G.take) return;
  std::vector<const TabNote*> targets = SelectedAll();
  if (targets.empty()) {
    const int i = NoteAt(G.caretString, CursorQN());
    if (i >= 0) targets.push_back(&G.notes[i]);
  }
  if (targets.empty()) return;
  const double g = GridQN();
  for (const TabNote* nt : targets) {
    const double e = std::max(nt->endQN + dir * g, nt->startQN + std::min(g, 1.0 / 32.0));
    const double ep = MIDI_GetPPQPosFromProjQN(G.take, e);
    MIDI_SetNote(G.take, nt->idx, nullptr, nullptr, nullptr, &ep, nullptr, nullptr, nullptr, &kNoSort);
  }
  Commit("Tab Editor: change note length");
}

// Write the displayed (possibly guessed) string of each note into its MIDI channel.
void WriteStrings(bool selectedOnly) {
  if (!G.take) return;
  bool any = false;
  for (const auto& nt : G.notes) {
    if (selectedOnly && !nt.sel) continue;
    if (!nt.playable || nt.chan == nt.string) continue;
    MIDI_SetNote(G.take, nt.idx, nullptr, nullptr, nullptr, nullptr, &nt.string, nullptr, nullptr, &kNoSort);
    any = true;
  }
  if (any) Commit("Tab Editor: assign strings");
}

void SelectAll(bool sel) {
  if (!G.take) return;
  MIDI_SelectAll(G.take, sel);
  Reload();
}

void MoveCursorByMeasure(int dir) {
  const double q = CursorQN();
  double ms = 0, me = 0;
  TimeMap_QNToMeasures(nullptr, q + 1e-6, &ms, &me);
  if (dir > 0) {
    SetCursorQN(me);
  } else if (q - ms > 1e-4) {
    SetCursorQN(ms);
  } else {
    TimeMap_QNToMeasures(nullptr, std::max(0.0, ms - 1e-3), &ms, &me);
    SetCursorQN(ms);
  }
}

void DigitEntry(int d) {
  const int s = G.caretString;
  const double q = CursorQN();
  const DWORD now = GetTickCount();
  int fret = d;
  if (G.digitString == s && std::fabs(G.digitQN - q) < 1e-6 && now - G.digitTick < 900 && G.digitValue >= 1 &&
      G.digitValue <= 9 && G.digitValue * 10 + d <= S.maxFret)
    fret = G.digitValue * 10 + d;
  ApplyFret(s, fret, false);
  G.digitTick = now;
  G.digitString = s;
  G.digitQN = q;
  G.digitValue = fret;
}

// ---------------------------------------------------------------- keyswitch edits
int HandFretForSelection() {
  int best = INT_MAX;
  for (const auto& n : G.notes)
    if (n.sel && n.playable && n.fret > 0) best = std::min(best, n.fret);
  if (best == INT_MAX) {
    const int i = NoteAt(G.caretString, CursorQN());
    if (i >= 0 && G.notes[i].fret > 0) best = G.notes[i].fret;
  }
  return best == INT_MAX ? 1 : best;
}

// Insert a keyswitch just before the selected notes (or at the edit cursor).
// Hold-type keyswitches span the selected notes. An existing keyswitch from the
// same group at that spot is replaced.
void InsertKeyswitch(int group, int keyIdx) {
  if (!G.take) {
    MessageBeep(MB_OK);
    SetStatus("Open or select a MIDI item first.");
    return;
  }
  const LibraryProfile& lib = Lib();
  const Keyswitch& ks = lib.groups[group].keys[keyIdx];

  double start = CursorQN(), end = start + NoteLenQN();
  bool haveSel = false;
  for (const auto& n : G.notes) {
    if (!n.sel) continue;
    if (!haveSel) {
      start = n.startQN;
      end = n.endQN;
      haveSel = true;
    } else {
      start = std::min(start, n.startQN);
      end = std::max(end, n.endQN);
    }
  }
  const double lead = 1.0 / 64.0;  // keyswitch lands slightly before the note it affects
  const double ksStart = std::max(start - lead, std::min(start, G.itemStartQN));
  const double ksEnd = ks.hold ? std::max(end, ksStart + lead) : ksStart + 0.125;

  std::vector<int> del;
  for (const auto& k : G.keys) {
    int g = -1;
    FindKeyswitch(lib, k.pitch, &g);
    if (g == group && std::fabs(k.startQN - ksStart) < 1.0 / 32.0) del.push_back(k.idx);
  }
  std::sort(del.rbegin(), del.rend());
  for (int idx : del) MIDI_DeleteNote(G.take, idx);

  const int vel = ks.note == lib.handPositionNote ? HandFretForSelection() : 100;
  const double sp = MIDI_GetPPQPosFromProjQN(G.take, ksStart);
  const double ep = MIDI_GetPPQPosFromProjQN(G.take, ksEnd);
  MIDI_InsertNote(G.take, false, false, sp, ep, 0, ks.note, vel, &kNoSort);
  Audition(0, ks.note, vel, 120);  // let the instrument latch it now, so previews match

  const std::string undo = std::string("Tab Editor: insert ") + lib.shortName + " keyswitch " + ks.name;
  Commit(undo.c_str());
  std::string msg = std::string("Inserted ") + ks.name;
  if (ks.note == lib.handPositionNote) msg += " = fret " + std::to_string(vel) + " (Shift+Up/Down to change)";
  SetStatus(msg);
}

// ---------------------------------------------------------------- drawing primitives
void FillR(HDC dc, RECT r, COLORREF c) {
  SetDCBrushColor(dc, c);
  FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}
void VLine(HDC dc, int x, int y0, int y1, COLORREF c) { FillR(dc, {x, y0, x + 1, y1}, c); }
void HLine(HDC dc, int x0, int x1, int y, COLORREF c, int th = 1) { FillR(dc, {x0, y, x1, y + th}, c); }
void Circle(HDC dc, int cx, int cy, int r, COLORREF edge, COLORREF fill, bool filled, int penW = 1) {
  HPEN pen = CreatePen(PS_SOLID, penW, edge);
  HGDIOBJ op = SelectObject(dc, pen);
  HGDIOBJ ob;
  if (filled) {
    SetDCBrushColor(dc, fill);
    ob = SelectObject(dc, GetStockObject(DC_BRUSH));
  } else {
    ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
  }
  Ellipse(dc, cx - r, cy - r, cx + r + 1, cy + r + 1);
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(pen);
}
void Frame(HDC dc, RECT r, COLORREF c, int style = PS_SOLID) {
  HPEN pen = CreatePen(style, 1, c);
  HGDIOBJ op = SelectObject(dc, pen);
  HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
  Rectangle(dc, r.left, r.top, r.right, r.bottom);
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(pen);
}
void Text(HDC dc, int x, int y, const std::string& s, COLORREF c, UINT align = TA_LEFT | TA_TOP) {
  SetTextColor(dc, c);
  SetTextAlign(dc, align);
  TextOutA(dc, x, y, s.c_str(), (int)s.size());
}
void TextIn(HDC dc, RECT r, const std::string& s, COLORREF c) {
  SetTextColor(dc, c);
  SetTextAlign(dc, TA_LEFT | TA_TOP);
  DrawTextA(dc, s.c_str(), (int)s.size(), &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

template <class F>
void ForEachMeasure(double q0, double q1, F fn) {
  double q = std::max(q0, 0.0);
  for (int guard = 0; q < q1 && guard < 4000; ++guard) {
    double ms = 0, me = 0;
    TimeMap_QNToMeasures(nullptr, q, &ms, &me);
    if (me <= ms + 1e-9) break;
    int num = 4, den = 4, meas = 0;
    double tempo = 120;
    const double t = TimeMap2_QNToTime(nullptr, ms);
    TimeMap_GetTimeSigAtTime(nullptr, t + 1e-7, &num, &den, &tempo);
    TimeMap2_timeToBeats(nullptr, t + 1e-7, &meas, nullptr, nullptr, nullptr);
    fn(ms, me, meas + 1, num, den);
    q = me + 1e-9;
  }
}

// ---------------------------------------------------------------- keyswitch lane
std::string LaneText(const TabNote& k) {
  const LibraryProfile& lib = Lib();
  const Keyswitch* ks = FindKeyswitch(lib, k.pitch);
  if (!ks) return "KS " + std::to_string(k.pitch);
  if (k.pitch == lib.handPositionNote) return "Hand " + std::to_string(k.vel);
  return ks->lane;
}
COLORREF LaneColor(const TabNote& k) {
  int g = -1;
  FindKeyswitch(Lib(), k.pitch, &g);
  return g >= 0 ? (COLORREF)Lib().groups[g].color : cDim;
}

std::vector<Chip> LaneChips(const Layout& L) {
  std::vector<Chip> out;
  const int rows = 2;
  std::vector<int> lastRight(rows, INT_MIN);
  for (int i = 0; i < (int)G.keys.size(); ++i) {
    const TabNote& k = G.keys[i];
    const std::string text = LaneText(k);
    const int w = TextW(text, G.fontSmall) + 10;
    const int x = XOf(L, k.startQN);
    int row = rows - 1;
    for (int r = 0; r < rows; ++r)
      if (lastRight[r] < x) {
        row = r;
        break;
      }
    lastRight[row] = std::max(lastRight[row], x + w + 2);
    if (x + w < L.labelW || x > L.lane.right) continue;
    const int top = L.lane.top + 2 + row * L.laneRowH;
    out.push_back({i, {x, top, x + w, top + L.laneRowH - 2}, text, LaneColor(k)});
  }
  return out;
}

int HitChip(const Layout& L, POINT p) {
  if (!PtInRect(&L.lane, p)) return -1;
  const auto chips = LaneChips(L);
  for (int i = (int)chips.size() - 1; i >= 0; --i)
    if (PtInRect(&chips[i].r, p)) return chips[i].pos;
  return -1;
}

// ---------------------------------------------------------------- painting
void Marker(HDC dc, int cx, int cy, int r, int fret, COLORREF fill) {
  Circle(dc, cx, cy, r, fill, fill, true);
  SelectObject(dc, G.fontBold);
  Text(dc, cx, cy - G.fontSmallPx * 6 / 10 - 1, std::to_string(fret), cInk, TA_CENTER | TA_TOP);
}

void PaintFretboard(HDC dc, const Layout& L) {
  if (!S.showFretboard) return;
  FillR(dc, L.fret, cPanel);
  const FretGeo g = GetFretGeo(L);
  const Tuning& t = CurTuning();
  const LibraryProfile& lib = Lib();
  const int n = g.n;
  const int half = g.sp / 2;
  const int yTop = g.Y(0) - half, yBot = g.Y(n - 1) + half;

  FillR(dc, {g.nut, yTop, g.right, yBot}, cWood);
  // Darken positions the library can't play (e.g. Hydra's high E above fret 17).
  for (int s = 0; s < n; ++s) {
    const int maxPlayable = lib.playableHigh - t.pitches[s];
    if (maxPlayable < S.maxFret) {
      const int x0 = maxPlayable < 0 ? g.nut : (int)g.Wire(maxPlayable);
      FillR(dc, {x0, g.Y(s) - half, g.right, g.Y(s) + half}, cWoodDead);
    }
  }
  const int inlayR = std::max(3, g.sp / 5);
  const int midY = (yTop + yBot) / 2;
  for (int f : {3, 5, 7, 9, 15, 17, 19, 21, 27})
    if (f <= S.maxFret) Circle(dc, g.Center(f), midY, inlayR, cInlay, cInlay, true);
  for (int f : {12, 24})
    if (f <= S.maxFret) {
      Circle(dc, g.Center(f), yTop + (yBot - yTop) / 3, inlayR, cInlay, cInlay, true);
      Circle(dc, g.Center(f), yTop + 2 * (yBot - yTop) / 3, inlayR, cInlay, cInlay, true);
    }
  const int wireW = std::max(2, g.sp / 10);
  for (int k = 1; k <= S.maxFret; ++k) {
    const int x = (int)g.Wire(k);
    FillR(dc, {x - wireW / 2, yTop, x - wireW / 2 + wireW, yBot}, cWire);
  }
  const int nutW = std::max(4, g.sp / 5);
  FillR(dc, {g.nut - nutW, yTop, g.nut, yBot}, cNut);

  SelectObject(dc, G.fontSmall);
  for (int s = 0; s < n; ++s) {
    const int th = 1 + (s * 3) / std::max(1, n);  // thicker towards the low strings
    HLine(dc, g.labelR - 2, g.right, g.Y(s) - th / 2, cString, th);
    Text(dc, 6, g.Y(s) - G.fontSmallPx * 6 / 10, PitchName(t.pitches[s]), s == G.caretString ? cCursor : cDim);
  }
  for (int f : {1, 3, 5, 7, 9, 12, 15, 17, 19, 21, 24})
    if (f <= S.maxFret) Text(dc, g.Center(f), yBot + 3, std::to_string(f), cDim, TA_CENTER | TA_TOP);

  const int mr = std::max(7, (int)(g.sp * 0.42));
  const double now = NowQN();
  for (const auto& nt : G.notes)
    if (nt.sel && nt.playable) Circle(dc, g.Center(nt.fret), g.Y(nt.string), mr + 1, cSel, 0, false, 2);
  for (const auto& nt : G.notes) {
    if (!nt.playable || nt.muted) continue;
    if (nt.startQN <= now + 1e-6 && now < nt.endQN - 1e-6) Marker(dc, g.Center(nt.fret), g.Y(nt.string), mr, nt.fret, cCursor);
  }
  if (G.hoverString >= 0 && G.hoverFret >= 0) Circle(dc, g.Center(G.hoverFret), g.Y(G.hoverString), mr, cText, 0, false);
}

void PaintInfo(HDC dc, const Layout& L) {
  FillR(dc, L.info, RGB(30, 30, 35));
  HLine(dc, 0, L.info.right, L.info.top, RGB(55, 55, 62));
  SelectObject(dc, G.fontSmall);
  const LibraryProfile& lib = Lib();
  std::string s;
  char buf[512];
  if (G.status.size() && GetTickCount() < G.statusUntil) {
    s = G.status;
  } else if (G.hoverBtn >= 0 && G.hoverBtn < (int)G.btns.size()) {
    const Btn& b = G.btns[G.hoverBtn];
    if (b.kind == 0) {
      s = "Tab editor profile: " + lib.name + ". Click for setup tips (MIDI Guitar Mode, tuning, keyswitches).";
    } else if (b.kind == 2) {
      const Keyswitch& ks = lib.groups[b.group].keys[b.key];
      snprintf(buf, sizeof(buf), "%s keyswitch: %s   |   MIDI note %d (%s in %s's manual)   |   %s", lib.shortName.c_str(),
               ks.name, ks.note, LibNoteName(ks.note).c_str(), lib.shortName.c_str(),
               ks.hold ? "held across the selected notes" : "inserted just before the selected notes / at the cursor");
      s = buf;
    }
  } else if (G.hoverChip >= 0 && G.hoverChip < (int)G.keys.size()) {
    const TabNote& k = G.keys[G.hoverChip];
    const Keyswitch* ks = FindKeyswitch(lib, k.pitch);
    snprintf(buf, sizeof(buf), "Keyswitch: %s   |   MIDI note %d, velocity %d   |   click to select, drag to move, Del to delete",
             ks ? ks->name : "(not in profile)", k.pitch, k.vel);
    s = buf;
  } else if (!G.take) {
    s = "No MIDI take. Open a MIDI item in the MIDI editor, or select a MIDI item.";
  } else {
    const Tuning& t = CurTuning();
    const char* name = GetTakeName(G.take);
    snprintf(buf, sizeof(buf), "%s   |   %s   |   %s   |   Grid %s   |   Caret: string %d (%s)", name ? name : "",
             lib.shortName.c_str(), t.name.c_str(), GridLabel(GridQN()).c_str(), G.caretString + 1,
             PitchName(t.pitches[G.caretString]).c_str());
    s = buf;
    if (G.hoverString >= 0 && G.hoverFret >= 0) {
      const int p = t.pitches[G.hoverString] + G.hoverFret;
      snprintf(buf, sizeof(buf), "   |   String %d fret %d = %s%s", G.hoverString + 1, G.hoverFret, PitchName(p).c_str(),
               IsKeyswitchNote(lib, p) ? " (out of range)" : "");
      s += buf;
    }
  }
  Text(dc, 8, L.info.top + 5, s, cText);
}

void PaintButtons(HDC dc, const Layout& L) {
  if (!S.showButtons) return;
  FillR(dc, L.buttons, RGB(33, 33, 38));
  const LibraryProfile& lib = Lib();
  for (int i = 0; i < (int)G.btns.size(); ++i) {
    const Btn& b = G.btns[i];
    const bool hot = i == G.hoverBtn;
    if (b.kind == 0) {
      FillR(dc, b.r, hot ? RGB(205, 55, 55) : cHydra);
      SelectObject(dc, G.fontBold);
      TextIn(dc, b.r, b.text, RGB(255, 255, 255));
    } else if (b.kind == 1) {
      SelectObject(dc, G.fontSmall);
      RECT r = b.r;
      TextIn(dc, r, b.text, cDim);
    } else {
      FillR(dc, b.r, hot ? cBtnHover : cBtn);
      FillR(dc, {b.r.left, b.r.top, b.r.left + 3, b.r.bottom}, (COLORREF)lib.groups[b.group].color);
      SelectObject(dc, G.fontSmall);
      RECT r = b.r;
      r.left += 3;
      TextIn(dc, r, b.text, cText);
    }
  }
}

void PaintLane(HDC dc, const Layout& L) {
  FillR(dc, L.lane, cLaneBg);
  const auto chips = LaneChips(L);
  HRGN clip = CreateRectRgn(L.labelW, L.lane.top, L.lane.right, L.tab.bottom);
  SelectClipRgn(dc, clip);
  SelectObject(dc, G.fontSmall);
  const int y0 = LineY(L, 0);
  for (const Chip& c : chips) {
    const TabNote& k = G.keys[c.pos];
    // Tick down into the tab so it's clear which notes the keyswitch precedes.
    VLine(dc, c.r.left, L.lane.bottom, y0 - L.rowH / 2, c.col);
    const Keyswitch* ks = FindKeyswitch(Lib(), k.pitch);
    if (ks && ks->hold) {
      const int xe = XOf(L, k.endQN);
      if (xe > c.r.right) FillR(dc, {c.r.right, (c.r.top + c.r.bottom) / 2 - 1, xe, (c.r.top + c.r.bottom) / 2 + 2}, c.col);
    }
    FillR(dc, c.r, k.sel ? cSel : c.col);
    if (c.pos == G.hoverChip) Frame(dc, c.r, cText);
    TextIn(dc, c.r, c.text, cInk);
  }
  SelectClipRgn(dc, nullptr);
  DeleteObject(clip);
  FillR(dc, {0, L.lane.top, L.labelW, L.lane.bottom}, cPanel);
  Text(dc, L.labelW - 6, L.lane.top + 4, "KS", cDim, TA_RIGHT | TA_TOP);
}

void PaintRulerAndTab(HDC dc, const Layout& L) {
  const int n = NumStrings();
  const Tuning& t = CurTuning();
  const int x0 = L.labelW, xr = L.tab.right;
  const double q0 = G.viewQN, q1 = G.viewQN + ViewWidthQN(L);

  FillR(dc, L.ruler, cPanel);
  FillR(dc, L.tab, cTabBg);
  if (G.take) {
    const int xs = XOf(L, G.itemStartQN), xe = XOf(L, G.itemEndQN);
    if (xs > x0) FillR(dc, {x0, L.tab.top, std::min(xs, xr), L.tab.bottom}, cOutside);
    if (xe < xr) FillR(dc, {std::max(xe, x0), L.tab.top, xr, L.tab.bottom}, cOutside);
  } else {
    FillR(dc, L.tab, cOutside);
  }

  const int yA = LineY(L, 0) - L.rowH / 2, yB = LineY(L, n - 1) + L.rowH / 2;
  HRGN clip = CreateRectRgn(x0, L.ruler.top, xr, L.tab.bottom);
  SelectClipRgn(dc, clip);

  const double grid = GridQN();
  if (grid * S.pxPerQN >= 8)
    for (double q = std::ceil(q0 / grid) * grid; q < q1; q += grid) VLine(dc, XOf(L, q), yA, yB, cGrid);

  SelectObject(dc, G.fontSmall);
  ForEachMeasure(q0 - 1, q1, [&](double ms, double me, int num, int tsNum, int tsDen) {
    const double beat = 4.0 / tsDen;
    for (int k = 1; k < tsNum; ++k) {
      const double bq = ms + k * beat;
      if (bq < me - 1e-9) VLine(dc, XOf(L, bq), yA, yB, cBeat);
    }
    const int x = XOf(L, ms);
    VLine(dc, x, LineY(L, 0), LineY(L, n - 1) + 1, cBar);
    VLine(dc, x, L.ruler.top + L.smallFontPx / 2, L.ruler.bottom, cBar);
    Text(dc, x + 3, L.ruler.top + 2, std::to_string(num), cText);
  });

  for (int s = 0; s < n; ++s) HLine(dc, x0, xr, LineY(L, s), cLine);

  const int cx = XOf(L, CursorQN());
  VLine(dc, cx, L.ruler.top, L.tab.bottom, cCursor);

  // Notes
  SelectObject(dc, G.fontTab);
  char label[16];
  const int halfBox = G.fontTabPx * 6 / 10 + 1;
  for (const auto& nt : G.notes) {
    const int xs = XOf(L, nt.startQN), xe = XOf(L, nt.endQN);
    if (xe < x0 || xs > xr) continue;
    const int y = LineY(L, nt.string);
    NoteLabel(nt, label, sizeof(label));
    const int bw = NoteBoxW(nt);
    const RECT box{xs - 1, y - halfBox, xs + bw, y + halfBox + 1};
    const COLORREF sus = nt.sel ? cSustainSel : cSustain;
    const int bt = std::max(3, L.rowH / 8);
    if (xe - 1 > box.right) {
      FillR(dc, {box.right, y - bt / 2, xe - 1, y - bt / 2 + bt}, sus);
      FillR(dc, {xe - 2, y - bt * 2, xe, y + bt * 2}, sus);
    }
    FillR(dc, box, nt.sel ? cSel : cTabBg);
    COLORREF col = cText;
    if (nt.sel)
      col = cInk;
    else if (!nt.playable)
      col = cBad;
    else if (nt.muted)
      col = cMuted;
    else if (!nt.assigned)
      col = cGuess;
    Text(dc, xs + 1, y - G.fontTabPx * 6 / 10, label, col);
  }

  {  // caret box
    const int y = LineY(L, G.caretString);
    const int hh = L.rowH / 2;
    Frame(dc, {cx - 3, y - hh, cx + 2 * G.digitW + 4, y + hh + 1}, cCursor);
  }

  if (IsPlaying()) {
    const int px = XOf(L, PlayQN());
    FillR(dc, {px, L.ruler.top, px + 2, L.tab.bottom}, cPlay);
  }
  if (G.drag == DragMode::Marquee) Frame(dc, G.marquee, cText, PS_DOT);

  SelectClipRgn(dc, nullptr);
  DeleteObject(clip);

  FillR(dc, {0, L.ruler.top, x0, L.ruler.bottom}, cPanel);
  FillR(dc, {0, L.tab.top, x0, L.tab.bottom}, cPanel);
  SelectObject(dc, G.fontSmall);
  for (int s = 0; s < n; ++s)
    Text(dc, x0 - 6, LineY(L, s) - G.fontSmallPx * 6 / 10, PitchName(t.pitches[s]), s == G.caretString ? cCursor : cDim,
         TA_RIGHT | TA_TOP);
}

void Paint(HWND hwnd) {
  PAINTSTRUCT ps;
  HDC hdc = BeginPaint(hwnd, &ps);
  const Layout L = GetLayout();
  const int w = std::max(1, (int)L.client.right), h = std::max(1, (int)L.client.bottom);
  HDC dc = CreateCompatibleDC(hdc);
  HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
  HGDIOBJ ob = SelectObject(dc, bmp);
  HGDIOBJ of = SelectObject(dc, G.fontSmall);
  SetBkMode(dc, TRANSPARENT);

  FillR(dc, L.client, cPanel);
  PaintFretboard(dc, L);
  PaintInfo(dc, L);
  PaintButtons(dc, L);
  PaintRulerAndTab(dc, L);
  PaintLane(dc, L);

  BitBlt(hdc, 0, 0, w, h, dc, 0, 0, SRCCOPY);
  SelectObject(dc, of);
  SelectObject(dc, ob);
  DeleteObject(bmp);
  DeleteDC(dc);
  EndPaint(hwnd, &ps);
}

// ---------------------------------------------------------------- hit testing
bool FretHit(const Layout& L, POINT p, int& s, int& f) {
  if (!S.showFretboard || !PtInRect(&L.fret, p)) return false;
  const FretGeo g = GetFretGeo(L);
  const int half = g.sp / 2;
  if (p.y < g.Y(0) - half || p.y > g.Y(g.n - 1) + half) return false;
  s = std::clamp((int)std::floor((p.y - g.top) / (double)g.sp + 0.5), 0, g.n - 1);
  if (p.x < g.labelR || p.x > g.right) return false;
  if (p.x < g.nut) {
    f = 0;
    return true;
  }
  for (int k = 1; k <= S.maxFret; ++k)
    if (p.x < g.Wire(k)) {
      f = k;
      return true;
    }
  return false;
}

int HitButton(POINT p) {
  for (int i = 0; i < (int)G.btns.size(); ++i)
    if (G.btns[i].kind != 1 && PtInRect(&G.btns[i].r, p)) return i;
  return -1;
}

int HitNote(const Layout& L, POINT p, bool& onEnd) {
  onEnd = false;
  int body = -1;
  const int halfBox = G.fontTabPx * 6 / 10 + 1;
  for (int i = (int)G.notes.size() - 1; i >= 0; --i) {
    const TabNote& nt = G.notes[i];
    const int y = LineY(L, nt.string);
    if (std::abs(p.y - y) > halfBox + 1) continue;
    const int xs = XOf(L, nt.startQN), xe = XOf(L, nt.endQN);
    const int bw = NoteBoxW(nt);
    // Length handle: end of the sustain line, or right edge of the number for short notes.
    const int handleX = std::max(xe, xs + bw);
    if (std::abs(p.x - handleX) <= 5 && p.x >= xs + bw - 2) {
      onEnd = true;
      return i;
    }
    if (p.x >= xs - 1 && p.x <= xs + bw) return i;
    if (body < 0 && p.x > xs && p.x < xe && std::abs(p.y - y) <= 4) body = i;
  }
  return body;
}

// ---------------------------------------------------------------- mouse
void BeginDrag(int anchorIdx, bool resize, POINT pt) {
  G.drag = resize ? DragMode::Resize : DragMode::Move;
  G.downPt = pt;
  G.anchor = -1;
  G.orig.clear();
  G.changed = false;
  G.lastDString = 0;
  for (const TabNote* nt : SelectedAll()) {
    const bool key = G.idxMap[nt->idx].key;
    if (nt->idx == anchorIdx) G.anchor = (int)G.orig.size();
    G.orig.push_back({nt->idx, key, nt->startPpq, nt->endPpq, nt->startQN, nt->endQN, nt->chan, nt->pitch,
                      key ? -1 : nt->string});
  }
  if (G.anchor < 0) G.drag = DragMode::None;
}

void ApplyDrag(POINT pt, bool noSnap) {
  const Layout L = GetLayout();
  const Orig& a = G.orig[G.anchor];
  const double raw = (pt.x - G.downPt.x) / S.pxPerQN;
  const Tuning& t = CurTuning();
  const int n = NumStrings();

  if (G.drag == DragMode::Move) {
    const double ns = noSnap ? a.startQN + raw : Snap(a.startQN + raw);
    const double dq = ns - a.startQN;
    int dS = a.key ? 0 : (int)std::floor((pt.y - G.downPt.y) / (double)L.rowH + 0.5);
    for (const Orig& o : G.orig) {
      if (o.key || dS == 0) continue;
      const int s = o.string + dS;
      const int f = (s >= 0 && s < n) ? o.pitch - t.pitches[s] : -1;
      if (f < 0 || f > S.maxFret) {
        dS = G.lastDString;
        break;
      }
    }
    G.lastDString = dS;
    for (const Orig& o : G.orig) {
      const double sp = MIDI_GetPPQPosFromProjQN(G.take, o.startQN + dq);
      const double ep = sp + (o.endPpq - o.startPpq);
      const int ch = (dS && !o.key) ? o.string + dS : o.chan;
      MIDI_SetNote(G.take, o.idx, nullptr, nullptr, &sp, &ep, &ch, nullptr, nullptr, &kNoSort);
      if (TabNote* nt = ByIdx(o.idx)) {
        nt->startQN = o.startQN + dq;
        nt->endQN = o.endQN + dq;
        if (dS && !o.key) {
          nt->string = o.string + dS;
          nt->fret = o.pitch - t.pitches[nt->string];
          nt->assigned = nt->playable = true;
        }
      }
    }
    G.changed = std::fabs(dq) > 1e-9 || dS != 0;
  } else if (G.drag == DragMode::Resize) {
    const double ne = noSnap ? a.endQN + raw : Snap(a.endQN + raw);
    const double dq = ne - a.endQN;
    for (const Orig& o : G.orig) {
      const double e = std::max(o.endQN + dq, o.startQN + 1.0 / 32.0);
      const double ep = MIDI_GetPPQPosFromProjQN(G.take, e);
      MIDI_SetNote(G.take, o.idx, nullptr, nullptr, nullptr, &ep, nullptr, nullptr, nullptr, &kNoSort);
      if (TabNote* nt = ByIdx(o.idx)) nt->endQN = e;
    }
    G.changed = std::fabs(dq) > 1e-9;
  }
  Invalidate();
}

void CancelDrag() {
  if (G.drag == DragMode::Move || G.drag == DragMode::Resize) {
    for (const Orig& o : G.orig)
      MIDI_SetNote(G.take, o.idx, nullptr, nullptr, &o.startPpq, &o.endPpq, &o.chan, nullptr, nullptr, &kNoSort);
    if (G.take) MIDI_Sort(G.take);
  }
  G.drag = DragMode::None;
  if (GetCapture() == G.hwnd) ReleaseCapture();
  Reload();
}

// Select according to modifiers; returns false when Ctrl toggled (no drag).
bool ClickSelect(const TabNote& nt, bool ctrl, bool shift) {
  if (ctrl) {
    SetSel(nt.idx, !nt.sel);
    MIDI_Sort(G.take);
    Reload();
    return false;
  }
  if (!nt.sel) {
    if (!shift) MIDI_SelectAll(G.take, false);
    SetSel(nt.idx, true);
    MIDI_Sort(G.take);
    Reload();
  }
  return true;
}

void ShowSetupTips() { MessageBoxA(G.hwnd, Lib().setupTips.c_str(), ("Tab Editor - " + Lib().shortName).c_str(), MB_OK); }

void OnLButtonDown(POINT pt, WPARAM keys) {
  SetFocus(G.hwnd);
  const Layout L = GetLayout();
  const bool ctrl = (keys & MK_CONTROL) != 0, shift = (keys & MK_SHIFT) != 0;

  const int b = HitButton(pt);
  if (b >= 0) {
    if (G.btns[b].kind == 0)
      ShowSetupTips();
    else
      InsertKeyswitch(G.btns[b].group, G.btns[b].key);
    return;
  }
  int s, f;
  if (FretHit(L, pt, s, f)) {
    ApplyFret(s, f, shift);
    return;
  }
  if (PtInRect(&L.ruler, pt) && pt.x >= L.labelW) {
    SetCursorQN(std::max(0.0, Snap(QNOf(L, pt.x))));
    return;
  }
  if (!G.take) return;

  if (PtInRect(&L.lane, pt) && pt.x >= L.labelW) {
    const int c = HitChip(L, pt);
    if (c < 0) {
      if (!ctrl && !shift) SelectAll(false);
      SetCursorQN(std::max(0.0, Snap(QNOf(L, pt.x))));
      return;
    }
    const int idx = G.keys[c].idx;
    if (!ClickSelect(G.keys[c], ctrl, shift)) return;
    if (TabNote* k = ByIdx(idx)) SetEditCurPos(TimeMap2_QNToTime(nullptr, k->startQN), false, false);
    BeginDrag(idx, false, pt);
    if (G.drag != DragMode::None) SetCapture(G.hwnd);
    Invalidate();
    return;
  }

  if (!PtInRect(&L.tab, pt)) return;
  if (pt.x < L.labelW) {
    G.caretString = StringAtY(L, pt.y);
    Invalidate();
    return;
  }

  bool onEnd = false;
  const int hit = HitNote(L, pt, onEnd);
  if (hit >= 0) {
    const int idx = G.notes[hit].idx;
    if (!ClickSelect(G.notes[hit], ctrl, shift)) return;
    const TabNote* n2 = ByIdx(idx);
    if (!n2) return;
    G.caretString = n2->string;
    G.lastVel = n2->vel;
    // Put the caret on the note itself (no scrolling: the drag maps pixels from here).
    SetEditCurPos(TimeMap2_QNToTime(nullptr, n2->startQN), false, false);
    if (!onEnd) Audition(n2->string, n2->pitch, n2->vel);
    BeginDrag(idx, onEnd, pt);
    if (G.drag != DragMode::None) SetCapture(G.hwnd);
    Invalidate();
    return;
  }

  G.caretString = StringAtY(L, pt.y);
  if (!shift && !ctrl) SetCursorQN(std::max(0.0, Snap(QNOf(L, pt.x))));
  G.drag = DragMode::Marquee;
  G.marqueeAdd = ctrl || shift;
  G.downPt = pt;
  G.marquee = {pt.x, pt.y, pt.x, pt.y};
  SetCapture(G.hwnd);
  Invalidate();
}

void OnMouseMove(POINT pt, WPARAM keys) {
  const Layout L = GetLayout();
  if (G.drag == DragMode::Move || G.drag == DragMode::Resize) {
    ApplyDrag(pt, (keys & MK_SHIFT) != 0);
    return;
  }
  if (G.drag == DragMode::Marquee) {
    G.marquee = {std::min(G.downPt.x, pt.x), std::min(G.downPt.y, pt.y), std::max(G.downPt.x, pt.x),
                 std::max(G.downPt.y, pt.y)};
    Invalidate();
    return;
  }
  int s = -1, f = -1;
  if (!FretHit(L, pt, s, f)) s = f = -1;
  const int b = HitButton(pt);
  const int c = (pt.x >= L.labelW) ? HitChip(L, pt) : -1;
  if (s != G.hoverString || f != G.hoverFret || b != G.hoverBtn || c != G.hoverChip) {
    G.hoverString = s;
    G.hoverFret = f;
    G.hoverBtn = b;
    G.hoverChip = c;
    Invalidate();
  }
  if (!G.trackingLeave) {
    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, G.hwnd, 0};
    G.trackingLeave = TrackMouseEvent(&tme) != 0;
  }
}

void OnLButtonUp(POINT pt) {
  const DragMode mode = G.drag;
  G.drag = DragMode::None;
  if (GetCapture() == G.hwnd) ReleaseCapture();
  if (!G.take) return;

  if (mode == DragMode::Move || mode == DragMode::Resize) {
    if (G.changed)
      Commit(mode == DragMode::Move ? "Tab Editor: move notes" : "Tab Editor: change note length");
    else {
      MIDI_Sort(G.take);
      Reload();
    }
  } else if (mode == DragMode::Marquee) {
    const Layout L = GetLayout();
    const bool dragged = std::abs(pt.x - G.downPt.x) > 3 || std::abs(pt.y - G.downPt.y) > 3;
    if (!G.marqueeAdd) MIDI_SelectAll(G.take, false);
    if (dragged) {
      const int halfBox = G.fontTabPx * 6 / 10 + 1;
      for (const auto& nt : G.notes) {
        const int y = LineY(L, nt.string);
        const RECT r{XOf(L, nt.startQN) - 1, y - halfBox,
                     std::max(XOf(L, nt.endQN), XOf(L, nt.startQN) + NoteBoxW(nt)), y + halfBox};
        RECT out;
        if (IntersectRect(&out, &r, &G.marquee)) SetSel(nt.idx, true);
      }
    }
    MIDI_Sort(G.take);
    Reload();
  }
}

// ---------------------------------------------------------------- menu
enum {
  ID_TUNING = 1000,
  ID_FRETS = 1100,
  ID_SIZE = 1200,
  ID_USE_CHANNELS = 1400,
  ID_ASSIGN_SEL,
  ID_ASSIGN_ALL,
  ID_SHOW_FRETBOARD,
  ID_SHOW_BUTTONS,
  ID_FOLLOW,
  ID_PREVIEW,
  ID_DOCK,
  ID_LIB_HYDRA,
  ID_LIB_TIPS,
  ID_HELP,
};

const char* kHelp =
    "Tab Editor - shows the MIDI take open in the MIDI editor (or the selected MIDI item) as tablature.\n"
    "Profile: Impact Soundworks Shreddage 3 Hydra (click the red Hydra button for setup tips).\n"
    "Strings are stored as MIDI channels: channel 1 = top string, channel 2 = next, and so on.\n"
    "Blue numbers are notes whose string was guessed; red '?' notes don't fit the instrument.\n"
    "Notes outside Hydra's playable range are keyswitches and show in the KS lane above the tab.\n\n"
    "FRETBOARD\n"
    "  Click               put that fret at the edit cursor on that string\n"
    "  Shift+click         same, then advance the cursor by the note length\n\n"
    "KEYSWITCH BUTTONS / LANE\n"
    "  Click a button      insert that keyswitch before the selected notes (or at the cursor)\n"
    "  Click/drag a chip   select / move a keyswitch;  Del deletes it\n"
    "  Shift+Up/Down       change a selected Hand Position keyswitch's fret\n\n"
    "TAB VIEW\n"
    "  Click empty space   move edit cursor and caret string\n"
    "  Click/drag note     select (caret jumps to it) / move (drag up/down = other string, same pitch)\n"
    "  Drag note end       change length (the right edge of the number for short notes)\n"
    "                      Shift = no snap while dragging\n"
    "  Ctrl/Shift+click    toggle / add to selection; drag on empty space = marquee\n"
    "  Wheel / Ctrl+wheel  scroll / zoom\n\n"
    "KEYS\n"
    "  0-9                 type a fret on the caret string (two digits quickly = 10-24)\n"
    "  Up/Down             caret string\n"
    "  Left/Right          move cursor by grid   (Ctrl = by measure)\n"
    "  Alt+Up/Down         move selected notes to another string, same pitch\n"
    "  Shift+Up/Down       selected notes up/down one fret\n"
    "  Alt+Left/Right      nudge selected notes by grid\n"
    "  Shift+Left/Right    shorten / lengthen selected notes by grid (or the note at the caret)\n"
    "  Delete              delete selected notes (or the note at the caret)\n"
    "  A                   write guessed strings into MIDI channels (selection, or all)\n"
    "  Ctrl+A / Esc        select all / deselect\n"
    "  + / -               zoom\n"
    "  Space               play from the caret / stop\n"
    "  Other keys (Ctrl+Z...) go to REAPER as usual.\n\n"
    "Note preview goes through REAPER's virtual MIDI keyboard: arm and monitor a track\n"
    "with that input to hear it.";

void Close(bool byUser);
void OpenWindow();

void ShowContextMenu(POINT screenPt) {
  const LibraryProfile& lib = Lib();
  HMENU m = CreatePopupMenu();
  HMENU libm = CreatePopupMenu();
  AppendMenuA(libm, MF_STRING | MF_CHECKED, ID_LIB_HYDRA, (lib.name + " (default)").c_str());
  AppendMenuA(libm, MF_STRING | MF_GRAYED, 0, "Other libraries: coming later");
  AppendMenuA(libm, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(libm, MF_STRING, ID_LIB_TIPS, (lib.shortName + " setup tips...").c_str());
  AppendMenuA(m, MF_POPUP, (UINT_PTR)libm, ("Library: " + lib.shortName).c_str());
  AppendMenuA(m, MF_SEPARATOR, 0, nullptr);

  HMENU tun = CreatePopupMenu();
  const auto& presets = TuningPresets();
  for (int i = 0; i < (int)presets.size(); ++i)
    AppendMenuA(tun, MF_STRING | (i == S.tuning ? MF_CHECKED : 0), ID_TUNING + i, presets[i].name.c_str());
  HMENU fr = CreatePopupMenu();
  for (int f : {19, 20, 21, 22, 24, 27})
    AppendMenuA(fr, MF_STRING | (f == S.maxFret ? MF_CHECKED : 0), ID_FRETS + f, (std::to_string(f) + " frets").c_str());
  HMENU sz = CreatePopupMenu();
  for (int p : {75, 90, 100, 115, 130, 150, 175})
    AppendMenuA(sz, MF_STRING | (p == S.sizePct ? MF_CHECKED : 0), ID_SIZE + p, (std::to_string(p) + "%").c_str());
  AppendMenuA(m, MF_POPUP, (UINT_PTR)tun, "Tuning");
  AppendMenuA(m, MF_POPUP, (UINT_PTR)fr, "Frets");
  AppendMenuA(m, MF_POPUP, (UINT_PTR)sz, "Size");
  AppendMenuA(m, MF_STRING | (S.useChannels ? MF_CHECKED : 0), ID_USE_CHANNELS,
              "Strings from MIDI channel (ch 1 = top string)");
  AppendMenuA(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(m, MF_STRING | (AnySelectedNotes() ? 0 : MF_GRAYED), ID_ASSIGN_SEL,
              "Write strings to channels: selected notes\tA");
  AppendMenuA(m, MF_STRING | (G.take ? 0 : MF_GRAYED), ID_ASSIGN_ALL, "Write strings to channels: all notes");
  AppendMenuA(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(m, MF_STRING | (S.showFretboard ? MF_CHECKED : 0), ID_SHOW_FRETBOARD, "Show fretboard");
  AppendMenuA(m, MF_STRING | (S.showButtons ? MF_CHECKED : 0), ID_SHOW_BUTTONS, "Show keyswitch buttons");
  AppendMenuA(m, MF_STRING | (S.follow ? MF_CHECKED : 0), ID_FOLLOW, "Follow playback");
  AppendMenuA(m, MF_STRING | (S.preview ? MF_CHECKED : 0), ID_PREVIEW, "Preview notes when editing");
  AppendMenuA(m, MF_STRING | (S.docked ? MF_CHECKED : 0), ID_DOCK, "Dock window");
  AppendMenuA(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(m, MF_STRING, ID_HELP, "Help / shortcuts...");

  const int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, G.hwnd, nullptr);
  DestroyMenu(m);  // also destroys submenus

  if (cmd >= ID_TUNING && cmd < ID_TUNING + (int)presets.size()) {
    S.tuning = cmd - ID_TUNING;
    G.caretString = std::min(G.caretString, NumStrings() - 1);
  } else if (cmd > ID_FRETS && cmd < ID_FRETS + 100) {
    S.maxFret = cmd - ID_FRETS;
  } else if (cmd > ID_SIZE && cmd < ID_SIZE + 200) {
    S.sizePct = cmd - ID_SIZE;
  } else if (cmd == ID_USE_CHANNELS) {
    S.useChannels = !S.useChannels;
  } else if (cmd == ID_ASSIGN_SEL) {
    WriteStrings(true);
  } else if (cmd == ID_ASSIGN_ALL) {
    WriteStrings(false);
  } else if (cmd == ID_SHOW_FRETBOARD) {
    S.showFretboard = !S.showFretboard;
  } else if (cmd == ID_SHOW_BUTTONS) {
    S.showButtons = !S.showButtons;
  } else if (cmd == ID_FOLLOW) {
    S.follow = !S.follow;
  } else if (cmd == ID_PREVIEW) {
    S.preview = !S.preview;
  } else if (cmd == ID_DOCK) {
    Close(false);  // must run with the old docked state
    S.docked = !S.docked;
    SaveSettings();
    OpenWindow();
    return;
  } else if (cmd == ID_LIB_TIPS || cmd == ID_LIB_HYDRA) {
    ShowSetupTips();
    return;
  } else if (cmd == ID_HELP) {
    MessageBoxA(G.hwnd, kHelp, "Tab Editor", MB_OK);
    return;
  } else {
    return;
  }
  SaveSettings();
  Reload();
}

// ---------------------------------------------------------------- keyboard
bool WantsKey(WPARAM vk) {
  if (vk >= '0' && vk <= '9') return true;
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return true;
  switch (vk) {
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
    case VK_DELETE: case VK_BACK: case VK_ESCAPE: case VK_HOME: case VK_END:
    case VK_ADD: case VK_SUBTRACT: case VK_OEM_PLUS: case VK_OEM_MINUS:
    case VK_SPACE:
    case 'A':
      return true;
  }
  return false;
}

// Space: stop if playing, otherwise play from the tab caret (REAPER's edit cursor).
void TogglePlayFromCaret() {
  const int kTransportPlay = 1007, kTransportStop = 1016;
  if (GetPlayState() & 1) {
    Main_OnCommand(kTransportStop, 0);
  } else {
    AuditionOff();
    Main_OnCommand(kTransportPlay, 0);  // REAPER plays from the edit cursor = the tab caret
  }
  Invalidate();
}

bool OnKeyDown(WPARAM vk) {
  const bool ctrl = GetKeyState(VK_CONTROL) < 0;
  const bool shift = GetKeyState(VK_SHIFT) < 0;
  const bool alt = GetKeyState(VK_MENU) < 0;
  const int n = NumStrings();

  if (!ctrl && !alt) {
    if (vk >= '0' && vk <= '9') return DigitEntry((int)(vk - '0')), true;
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return DigitEntry((int)(vk - VK_NUMPAD0)), true;
  }
  switch (vk) {
    case VK_SPACE:
      if (ctrl || alt) return false;
      TogglePlayFromCaret();
      return true;
    case VK_DELETE:
    case VK_BACK:
      DeleteNotes();
      return true;
    case VK_LEFT:
    case VK_RIGHT: {
      const int dir = vk == VK_RIGHT ? 1 : -1;
      if (alt)
        NudgeSelected(dir);
      else if (shift)
        ResizeSelected(dir);
      else if (ctrl)
        MoveCursorByMeasure(dir);
      else
        SetCursorQN(std::max(0.0, Snap(CursorQN() + dir * GridQN())));
      return true;
    }
    case VK_UP:
    case VK_DOWN: {
      const int dir = vk == VK_DOWN ? 1 : -1;  // down = next string (lower pitch)
      if (alt)
        MoveSelectedString(dir);
      else if (shift)
        TransposeSelected(-dir);
      else {
        G.caretString = std::clamp(G.caretString + dir, 0, n - 1);
        Invalidate();
      }
      return true;
    }
    case VK_HOME:
      if (G.take) SetCursorQN(G.itemStartQN);
      return true;
    case VK_END:
      if (G.take) SetCursorQN(G.itemEndQN);
      return true;
    case VK_ESCAPE:
      if (G.drag != DragMode::None)
        CancelDrag();
      else
        SelectAll(false);
      return true;
    case 'A':
      if (ctrl)
        SelectAll(true);
      else
        WriteStrings(AnySelectedNotes());
      return true;
    case VK_ADD:
    case VK_OEM_PLUS:
    case VK_SUBTRACT:
    case VK_OEM_MINUS: {
      const Layout L = GetLayout();
      const double f = (vk == VK_ADD || vk == VK_OEM_PLUS) ? 1.25 : 0.8;
      Zoom(f, XOf(L, CursorQN()));
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------- timer
void Tick() {
  MediaItem_Take* t = FindTake();
  if (t != G.take) {
    if (G.drag != DragMode::None) {
      G.drag = DragMode::None;
      if (GetCapture() == G.hwnd) ReleaseCapture();
    }
    G.take = t;
    Reload();
    if (G.take) SetView(G.itemStartQN - 0.25);
  } else if (G.take && G.drag == DragMode::None) {
    const DWORD now = GetTickCount();
    if (TakeHash() != G.hash || now - G.lastReload > 500) Reload();
  }

  const int ps = GetPlayState();
  const double pq = (ps & 1) ? PlayQN() : -1e9;
  const double cq = CursorQN();
  if (ps != G.lastPlayState || pq != G.lastPlayQN || cq != G.lastCursorQN) {
    G.lastPlayState = ps;
    G.lastPlayQN = pq;
    G.lastCursorQN = cq;
    if ((ps & 1) && S.follow && G.drag == DragMode::None) {
      const Layout L = GetLayout();
      const double vw = ViewWidthQN(L);
      if (pq < G.viewQN || pq > G.viewQN + vw * 0.9) SetView(pq - vw * 0.05);
    }
    Invalidate();
  }
  if (G.status.size() && GetTickCount() >= G.statusUntil) {
    G.status.clear();
    Invalidate();
  }
  if (G.audPitch >= 0 && (int)(GetTickCount() - G.audOffTick) >= 0) AuditionOff();
}

// ---------------------------------------------------------------- window
std::string WindowTitle() { return "Tab Editor - " + Lib().shortName; }

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_CREATE:
      G.hwnd = hwnd;
      G.measureDC = CreateCompatibleDC(nullptr);
      G.take = nullptr;
      SetTimer(hwnd, kTimerId, 30, nullptr);
      return 0;
    case WM_DESTROY:
      KillTimer(hwnd, kTimerId);
      AuditionOff();
      if (G.fontTab) DeleteObject(G.fontTab);
      if (G.fontSmall) DeleteObject(G.fontSmall);
      if (G.fontBold) DeleteObject(G.fontBold);
      G.fontTab = G.fontSmall = G.fontBold = nullptr;
      G.fontTabPx = G.fontSmallPx = 0;
      if (G.measureDC) DeleteDC(G.measureDC);
      G.measureDC = nullptr;
      G.hwnd = nullptr;
      G.take = nullptr;
      G.item = nullptr;
      G.notes.clear();
      G.keys.clear();
      G.idxMap.clear();
      G.btns.clear();
      G.drag = DragMode::None;
      if (G.cmdToggle) RefreshToolbar2(0, G.cmdToggle);
      return 0;
    case WM_CLOSE:
      Close(true);
      return 0;
    case WM_COMMAND:
      if (LOWORD(wp) == IDCANCEL) {  // the docker's close button
        Close(true);
        return 0;
      }
      break;
    case WM_SIZE:
      UpdateScrollbar();
      Invalidate();
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT:
      Paint(hwnd);
      return 0;
    case WM_TIMER:
      if (wp == kTimerId) Tick();
      return 0;
    case WM_GETDLGCODE:
      return DLGC_WANTALLKEYS;
    case WM_LBUTTONDOWN:
      OnLButtonDown({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, wp);
      return 0;
    case WM_MOUSEMOVE:
      OnMouseMove({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, wp);
      return 0;
    case WM_LBUTTONUP:
      OnLButtonUp({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
      return 0;
    case WM_CAPTURECHANGED:
      if ((HWND)lp != hwnd && G.drag != DragMode::None) OnLButtonUp(G.downPt);
      return 0;
    case WM_MOUSELEAVE:
      G.trackingLeave = false;
      if (G.hoverString >= 0 || G.hoverBtn >= 0 || G.hoverChip >= 0) {
        G.hoverString = G.hoverFret = G.hoverBtn = G.hoverChip = -1;
        Invalidate();
      }
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(hwnd, &p);
        const Layout L = GetLayout();
        bool onEnd = false;
        LPCSTR cur = IDC_ARROW;
        int s, f;
        if (G.drag == DragMode::Resize)
          cur = IDC_SIZEWE;
        else if (PtInRect(&L.tab, p) && p.x >= L.labelW && HitNote(L, p, onEnd) >= 0 && onEnd)
          cur = IDC_SIZEWE;
        else if (FretHit(L, p, s, f) || HitButton(p) >= 0)
          cur = IDC_HAND;
        SetCursor(LoadCursorA(nullptr, cur));
        return TRUE;
      }
      break;
    case WM_RBUTTONUP: {
      POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ClientToScreen(hwnd, &p);
      ShowContextMenu(p);
      return 0;
    }
    case WM_MOUSEWHEEL: {
      POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(hwnd, &p);
      const int delta = GET_WHEEL_DELTA_WPARAM(wp);
      const Layout L = GetLayout();
      if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL)
        Zoom(std::pow(1.2, delta / 120.0), std::max((int)p.x, L.labelW));
      else
        SetView(G.viewQN - (delta / 120.0) * ViewWidthQN(L) * 0.1);
      return 0;
    }
    case WM_HSCROLL: {
      const Layout L = GetLayout();
      const double vw = ViewWidthQN(L);
      SCROLLINFO si{sizeof(si), SIF_TRACKPOS};
      GetScrollInfo(hwnd, SB_HORZ, &si);
      switch (LOWORD(wp)) {
        case SB_LINELEFT: SetView(G.viewQN - 1); break;
        case SB_LINERIGHT: SetView(G.viewQN + 1); break;
        case SB_PAGELEFT: SetView(G.viewQN - vw * 0.8); break;
        case SB_PAGERIGHT: SetView(G.viewQN + vw * 0.8); break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: SetView(G.rangeStartQN + si.nTrackPos / 16.0); break;
      }
      return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
      if (OnKeyDown(wp)) return 0;
      break;
    case WM_CHAR:
    case WM_SYSCHAR:
      return 0;
  }
  return DefWindowProcA(hwnd, msg, wp, lp);
}

void RegisterWindowClass() {
  if (G.classRegistered) return;
  WNDCLASSA wc{};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = G.inst;
  wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
  wc.lpszClassName = kClassName;
  G.classRegistered = RegisterClassA(&wc) != 0;
}

void OpenWindow() {
  if (G.hwnd) {
    if (S.docked)
      DockWindowActivate(G.hwnd);
    else
      SetForegroundWindow(G.hwnd);
    return;
  }
  RegisterWindowClass();
  LoadSettings();
  const std::string title = WindowTitle();
  if (S.docked) {
    CreateWindowExA(0, kClassName, title.c_str(), WS_CHILD | WS_HSCROLL | WS_CLIPSIBLINGS, 0, 0, 800, 300, G.main,
                    nullptr, G.inst, nullptr);
    if (G.hwnd) {
      DockWindowAddEx(G.hwnd, title.c_str(), "tabeditor", true);
      DockWindowActivate(G.hwnd);
    }
  } else {
    // The bigger layout needs more height: grow a window saved by older versions once.
    int h = ExtInt("h", 700);
    if (!ExtInt("layout_v2", 0)) {
      h = std::max(h, 700);
      SetExtInt("layout_v2", 1);
    }
    const int x = ExtInt("x", 120), y = ExtInt("y", 80);
    const int w = std::max(500, ExtInt("w", 1200));
    h = std::max(250, h);
    CreateWindowExA(0, kClassName, title.c_str(), WS_OVERLAPPEDWINDOW | WS_HSCROLL | WS_CLIPCHILDREN, x, y, w, h,
                    G.main, nullptr, G.inst, nullptr);
    if (G.hwnd) ShowWindow(G.hwnd, SW_SHOW);
  }
  if (G.hwnd) {
    SetExtState(kExt, "open", "1", true);
    Tick();
    SetFocus(G.hwnd);
  }
  if (G.cmdToggle) RefreshToolbar2(0, G.cmdToggle);
}

void Close(bool byUser) {
  if (!G.hwnd) return;
  HWND h = G.hwnd;
  if (S.docked) {
    DockWindowRemove(h);
  } else {
    RECT r;
    if (!IsIconic(h) && GetWindowRect(h, &r)) {
      SetExtInt("x", r.left);
      SetExtInt("y", r.top);
      SetExtInt("w", r.right - r.left);
      SetExtInt("h", r.bottom - r.top);
    }
  }
  if (byUser) SetExtState(kExt, "open", "0", true);
  SaveSettings();
  DestroyWindow(h);
}

}  // namespace

// ---------------------------------------------------------------- public API
void TabEditor_Init(HINSTANCE inst, HWND mainHwnd, int cmdToggle) {
  G.inst = inst;
  G.main = mainHwnd;
  G.cmdToggle = cmdToggle;
  LoadSettings();
}

void TabEditor_Shutdown() {
  Close(false);
  if (G.classRegistered) UnregisterClassA(kClassName, G.inst);
  G.classRegistered = false;
}

void TabEditor_Open() { OpenWindow(); }

void TabEditor_Toggle() {
  if (G.hwnd)
    Close(true);
  else
    OpenWindow();
}

bool TabEditor_IsOpen() { return G.hwnd != nullptr; }

bool TabEditor_WasOpenLastSession() { return ExtInt("open", 0) != 0; }

int TabEditor_TranslateAccel(MSG* msg) {
  if (!G.hwnd || !msg) return 0;
  if (msg->hwnd != G.hwnd && !IsChild(G.hwnd, msg->hwnd)) return 0;
  switch (msg->message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
      return WantsKey(msg->wParam) ? -1 : 0;
    case WM_CHAR:
    case WM_SYSCHAR:
      return -1;
  }
  return 0;
}
