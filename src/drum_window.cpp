// Drum editor window, set up for Invasion 2.
// Layout, top to bottom: kit drawing (pieces light up as they play), info bar,
// ruler, drum grid (one row per kit piece, articulations drawn as glyphs).
#include "drum_window.h"

#include <windowsx.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "drum_profile.h"
#include "editor_common.h"
#include "kit_render.h"
#include "reaper_api.h"

namespace {

const char* kExt = "DrumEditor";
const char* kClassName = "ReaperDrumEditorWindow";
const UINT_PTR kTimerId = 1;
const bool kNoSort = true;
const double kFlashSeconds = 0.18;  // how long a piece stays lit after a hit during playback

// ---------------------------------------------------------------- colours
const COLORREF cPanel = RGB(38, 38, 44);
const COLORREF cKitBg = RGB(28, 28, 32);
const COLORREF cFloor = RGB(22, 22, 25);
const COLORREF cText = RGB(225, 225, 230);
const COLORREF cDim = RGB(135, 135, 145);
const COLORREF cGridBg = RGB(24, 24, 28);
const COLORREF cGridAlt = RGB(29, 29, 34);
const COLORREF cOutside = RGB(16, 16, 19);
const COLORREF cRowLine = RGB(48, 48, 56);
const COLORREF cBar = RGB(165, 165, 175);
const COLORREF cBeat = RGB(58, 58, 66);
const COLORREF cGrid = RGB(38, 38, 45);
const COLORREF cSel = RGB(255, 190, 60);
const COLORREF cPlay = RGB(255, 70, 70);
const COLORREF cCursor = RGB(80, 200, 255);
const COLORREF cInk = RGB(15, 15, 18);
const COLORREF cHitLow = RGB(70, 95, 130);
const COLORREF cHitHigh = RGB(150, 215, 255);
const COLORREF cUnmapped = RGB(255, 95, 95);

// ---------------------------------------------------------------- state
struct Settings {
  bool showAllRows = false;
  bool follow = true;
  bool preview = true;
  bool docked = false;
  int sizePct = 100;
  int defVel = 100;
  double pxPerQN = 80.0;
};

struct DrumNote {
  int idx = 0;
  bool sel = false, muted = false;
  double startPpq = 0, endPpq = 0, startQN = 0, endQN = 0;
  int chan = 0, pitch = 0, vel = 100;
  int piece = -1, artic = -1;  // -1 = not in the kit map
  int row = 0;
};

struct Orig {
  int idx;
  double startPpq, endPpq, startQN;
  int pitch, row;
};

enum class DragMode { None, Move, Marquee };

struct Layout {
  RECT client{}, kit{}, info{}, ruler{}, grid{};
  int labelW = 90, rowH = 22, firstRowY = 0;
  int fontPx = 13, glyphPx = 14;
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
  std::vector<DrumNote> notes;
  std::vector<int> rows;  // piece index per grid row; -1 = "Other" (unmapped notes)
  double itemStartQN = 0, itemEndQN = 0;

  double viewQN = 0, rangeStartQN = 0;
  int caretPiece = -1;  // piece of the caret row

  DragMode drag = DragMode::None;
  POINT downPt{};
  int anchor = -1;
  std::vector<Orig> orig;
  bool changed = false;
  bool marqueeAdd = false;
  RECT marquee{};

  int hoverPiece = -1;
  bool trackingLeave = false;

  int audChan = -1, audPitch = -1;
  DWORD audOffTick = 0;

  std::string status;
  DWORD statusUntil = 0;

  int previewPiece = -1;  // piece lit by a Ctrl+click preview
  std::string previewName;
  DWORD previewUntil = 0;

  double lastPlayQN = -1e9, lastCursorQN = -1e9;
  int lastPlayState = -1;

  HDC measureDC = nullptr;
  HFONT font = nullptr, fontBold = nullptr, fontGlyph = nullptr;
  int fontPx = 0, glyphPx = 0;
};

Settings S;
State G;

const DrumLibrary& Lib() { return ActiveDrumLibrary(); }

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
  S.showAllRows = ExtInt("all_rows", 0) != 0;
  S.follow = ExtInt("follow", 1) != 0;
  S.preview = ExtInt("preview", 1) != 0;
  S.docked = ExtInt("docked", 0) != 0;
  S.sizePct = std::clamp(ExtInt("size_pct", 100), 60, 200);
  S.defVel = std::clamp(ExtInt("velocity", 100), 1, 127);
  S.pxPerQN = std::clamp((double)ExtInt("zoom", 80), 8.0, 800.0);
}
void SaveSettings() {
  SetExtInt("all_rows", S.showAllRows);
  SetExtInt("follow", S.follow);
  SetExtInt("preview", S.preview);
  SetExtInt("docked", S.docked);
  SetExtInt("size_pct", S.sizePct);
  SetExtInt("velocity", S.defVel);
  SetExtInt("zoom", (int)S.pxPerQN);
}

// ---------------------------------------------------------------- helpers
double GridQN() { return TakeGridQN(G.take); }
double NoteLenQN() { return TakeNoteLenQN(G.take); }
double Snap(double qn) {
  const double g = GridQN();
  return std::floor(qn / g + 0.5) * g;
}
void Invalidate() {
  if (G.hwnd) InvalidateRect(G.hwnd, nullptr, FALSE);
}
void SetStatus(const std::string& s) {
  G.status = s;
  G.statusUntil = GetTickCount() + 3000;
  Invalidate();
}

void EnsureFonts(int px, int glyphPx) {
  if (px == G.fontPx && glyphPx == G.glyphPx && G.font) return;
  if (G.font) DeleteObject(G.font);
  if (G.fontBold) DeleteObject(G.fontBold);
  if (G.fontGlyph) DeleteObject(G.fontGlyph);
  G.font = MakeFont(px, FW_NORMAL);
  G.fontBold = MakeFont(px, FW_BOLD);
  G.fontGlyph = MakeFont(glyphPx, FW_BOLD);
  G.fontPx = px;
  G.glyphPx = glyphPx;
}
int TextW(const std::string& s, HFONT f) {
  if (!G.measureDC || !f) return (int)s.size() * 7;
  HGDIOBJ of = SelectObject(G.measureDC, f);
  SIZE sz{};
  GetTextExtentPoint32A(G.measureDC, s.c_str(), (int)s.size(), &sz);
  SelectObject(G.measureDC, of);
  return sz.cx;
}

int RowOfPiece(int piece) {
  for (int r = 0; r < (int)G.rows.size(); ++r)
    if (G.rows[r] == piece) return r;
  return -1;
}

std::string RowLabel(int r) {
  if (r < 0 || r >= (int)G.rows.size()) return "";
  return G.rows[r] < 0 ? "Other" : Lib().pieces[G.rows[r]].shortName;
}

// ---------------------------------------------------------------- layout
Layout GetLayout() {
  Layout L;
  if (!G.hwnd) return L;
  GetClientRect(G.hwnd, &L.client);
  const int w = std::max(200, (int)L.client.right);
  const double size = S.sizePct / 100.0;
  // The kit keeps the reference render's proportions (1000 x 560) and is drawn
  // to fit; it gets a bit under half the window width in height.
  const int kitH = std::clamp((int)std::lround(w * 0.44 * size), 160, 640);
  L.rowH = std::clamp((int)std::lround(w / 52.0 * size), 18, 34);
  L.fontPx = std::clamp((int)std::lround(L.rowH * 0.58), 12, 19);
  L.glyphPx = std::clamp((int)std::lround(L.rowH * 0.68), 12, 22);
  EnsureFonts(L.fontPx, L.glyphPx);
  L.labelW = std::max(80, TextW("Crash FL  ", G.fontBold) + 14);

  int y = 0;
  L.kit = {0, 0, w, kitH};
  y = kitH;
  const int infoH = L.fontPx + 10;
  L.info = {0, y, w, y + infoH};
  y += infoH;
  const int rulerH = L.fontPx + 7;
  L.ruler = {0, y, w, y + rulerH};
  y += rulerH;
  L.grid = {0, y, w, std::max(y, (int)L.client.bottom)};
  L.firstRowY = L.grid.top + 2;
  return L;
}

double ViewWidthQN(const Layout& L) { return std::max(1, (int)L.grid.right - L.labelW) / S.pxPerQN; }
int XOf(const Layout& L, double qn) { return L.labelW + (int)std::floor((qn - G.viewQN) * S.pxPerQN + 0.5); }
double QNOf(const Layout& L, int x) { return G.viewQN + (x - L.labelW) / S.pxPerQN; }
int RowTop(const Layout& L, int r) { return L.firstRowY + r * L.rowH; }
int RowAtY(const Layout& L, int y) {
  if (G.rows.empty()) return -1;
  return std::clamp((y - L.firstRowY) / std::max(1, L.rowH), 0, (int)G.rows.size() - 1);
}

std::string Glyph(const DrumNote& n) {
  if (n.piece < 0) return std::to_string(n.pitch);
  return Lib().pieces[n.piece].artics[n.artic].glyph;
}
RECT NoteBox(const Layout& L, const DrumNote& n) {
  const int x = XOf(L, n.startQN);
  const int w = TextW(Glyph(n), G.fontGlyph) + 8;
  const int top = RowTop(L, n.row);
  return {x - w / 2, top + 2, x - w / 2 + w, top + L.rowH - 2};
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
void SetCursorQN(double qn) {
  SetEditCurPos(TimeMap2_QNToTime(nullptr, qn), false, false);
  EnsureVisible(qn);
  Invalidate();
}

// ---------------------------------------------------------------- take / notes
void BuildRows() {
  const DrumLibrary& lib = Lib();
  std::vector<bool> used(lib.pieces.size(), false);
  bool other = false;
  for (const auto& n : G.notes) {
    if (n.piece >= 0)
      used[n.piece] = true;
    else
      other = true;
  }
  G.rows.clear();
  for (int p = 0; p < (int)lib.pieces.size(); ++p)
    if (S.showAllRows || lib.pieces[p].coreRow || used[p] || p == G.caretPiece) G.rows.push_back(p);
  if (other) G.rows.push_back(-1);
  for (auto& n : G.notes) n.row = std::max(0, RowOfPiece(n.piece));
  if (G.caretPiece < 0 || RowOfPiece(G.caretPiece) < 0) {
    // Default caret: snare if shown, else first row.
    int snare = -1;
    for (int p = 0; p < (int)lib.pieces.size(); ++p)
      if (lib.pieces[p].kind == PieceKind::Snare) snare = p;
    G.caretPiece = RowOfPiece(snare) >= 0 ? snare : (G.rows.empty() ? -1 : G.rows[0]);
  }
}

void Reload() {
  G.notes.clear();
  G.lastReload = GetTickCount();
  if (G.take && !ValidatePtr2(nullptr, G.take, "MediaItem_Take*")) G.take = nullptr;
  if (!G.take) {
    G.item = nullptr;
    G.hash.clear();
    BuildRows();
    Invalidate();
    return;
  }
  G.item = GetMediaItemTake_Item(G.take);
  int cnt = 0, cc = 0, sx = 0;
  MIDI_CountEvts(G.take, &cnt, &cc, &sx);
  G.notes.reserve(cnt);
  for (int i = 0; i < cnt; ++i) {
    DrumNote n;
    if (!MIDI_GetNote(G.take, i, &n.sel, &n.muted, &n.startPpq, &n.endPpq, &n.chan, &n.pitch, &n.vel)) continue;
    n.idx = i;
    n.startQN = MIDI_GetProjQNFromPPQPos(G.take, n.startPpq);
    n.endQN = MIDI_GetProjQNFromPPQPos(G.take, n.endPpq);
    FindDrumNote(Lib(), n.pitch, n.piece, n.artic);
    G.notes.push_back(n);
  }
  BuildRows();
  if (G.item) {
    const double pos = GetMediaItemInfo_Value(G.item, "D_POSITION");
    const double len = GetMediaItemInfo_Value(G.item, "D_LENGTH");
    G.itemStartQN = TimeMap2_timeToQN(nullptr, pos);
    G.itemEndQN = TimeMap2_timeToQN(nullptr, pos + len);
  }
  G.hash = MidiTakeHash(G.take);
  UpdateScrollbar();
  Invalidate();
}

void Commit(const char* undoName) {
  if (!G.take) return;
  MIDI_Sort(G.take);
  if (undoName && G.item) Undo_OnStateChange_Item(nullptr, undoName, G.item);
  if (G.item) UpdateItemInProject(G.item);
  Reload();
}

DrumNote* ByIdx(int idx) {
  for (auto& n : G.notes)
    if (n.idx == idx) return &n;
  return nullptr;
}

void SetSel(int idx, bool sel) {
  MIDI_SetNote(G.take, idx, &sel, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &kNoSort);
}

bool AnySelected() {
  for (const auto& n : G.notes)
    if (n.sel) return true;
  return false;
}

// ---------------------------------------------------------------- audition
void AuditionOff() {
  if (G.audPitch >= 0) StuffMIDIMessage(0, 0x80 | (G.audChan & 15), G.audPitch, 0);
  G.audPitch = -1;
}
// force = play even when "Preview hits when editing" is off (explicit Ctrl+click previews).
void Audition(int pitch, int vel, bool force = false) {
  if ((!S.preview && !force) || pitch < 0 || pitch > 127) return;
  AuditionOff();
  StuffMIDIMessage(0, 0x90, pitch, std::clamp(vel, 1, 127));
  G.audChan = 0;
  G.audPitch = pitch;
  G.audOffTick = GetTickCount() + 250;
}

// ---------------------------------------------------------------- edits
// Shift = accent, Alt = ghost note.
int VelocityFromModifiers() {
  if (GetKeyState(VK_MENU) < 0) return 45;
  if (GetKeyState(VK_SHIFT) < 0) return 127;
  return S.defVel;
}

// Insert (or replace) a hit of piece/artic at the edit cursor. A hit of the same
// piece already at that spot is changed instead of doubled.
void InsertHit(int piece, int artic, int vel) {
  if (!G.take) {
    MessageBeep(MB_OK);
    SetStatus("Open or select a MIDI item first.");
    return;
  }
  const DrumPiece& p = Lib().pieces[piece];
  if (artic < 0 || artic >= (int)p.artics.size()) {
    MessageBeep(MB_OK);
    return;
  }
  const int pitch = p.artics[artic].note;
  const double q = CursorQN();
  MIDI_SelectAll(G.take, false);
  const bool sel = true;
  bool replaced = false;
  for (const auto& n : G.notes)
    if (n.piece == piece && std::fabs(n.startQN - q) < 1.0 / 128.0) {
      MIDI_SetNote(G.take, n.idx, &sel, nullptr, nullptr, nullptr, nullptr, &pitch, &vel, &kNoSort);
      replaced = true;
      break;
    }
  if (!replaced) {
    const double sp = MIDI_GetPPQPosFromProjQN(G.take, q);
    const double ep = MIDI_GetPPQPosFromProjQN(G.take, q + NoteLenQN());
    MIDI_InsertNote(G.take, true, false, sp, ep, 0, pitch, vel, &kNoSort);
  }
  G.caretPiece = piece;
  Audition(pitch, vel);
  Commit(replaced ? "Drum Editor: change hit" : "Drum Editor: insert hit");
  SetStatus(std::string(replaced ? "Changed to " : "Inserted ") + p.artics[artic].name + "  (velocity " +
            std::to_string(vel) + ")");
}

void DeleteSelected() {
  if (!G.take) return;
  std::vector<int> del;
  for (const auto& n : G.notes)
    if (n.sel) del.push_back(n.idx);
  if (del.empty()) {  // fall back to the hit on the caret row at the cursor
    const double q = CursorQN();
    for (const auto& n : G.notes)
      if (n.piece == G.caretPiece && std::fabs(n.startQN - q) < 1.0 / 128.0) del.push_back(n.idx);
  }
  if (del.empty()) return;
  std::sort(del.rbegin(), del.rend());
  for (int idx : del) MIDI_DeleteNote(G.take, idx);
  Commit("Drum Editor: delete hits");
}

void ChangeVelocity(int d) {
  if (!G.take) return;
  bool any = false;
  int last = 0;
  for (const auto& n : G.notes) {
    if (!n.sel) continue;
    const int v = std::clamp(n.vel + d, 1, 127);
    MIDI_SetNote(G.take, n.idx, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &v, &kNoSort);
    any = true;
    last = v;
  }
  if (!any) return;
  Commit("Drum Editor: change velocity");
  SetStatus("Velocity " + std::to_string(last));
}

// Change selected hits to articulation `artic` of their piece (cycling when artic < 0).
void CycleArtic(int dir) {
  if (!G.take) return;
  bool any = false;
  for (const auto& n : G.notes) {
    if (!n.sel || n.piece < 0) continue;
    const auto& arts = Lib().pieces[n.piece].artics;
    const int a = ((n.artic + dir) % (int)arts.size() + (int)arts.size()) % (int)arts.size();
    const int pitch = arts[a].note;
    MIDI_SetNote(G.take, n.idx, nullptr, nullptr, nullptr, nullptr, nullptr, &pitch, nullptr, &kNoSort);
    any = true;
  }
  if (any) Commit("Drum Editor: change articulation");
}

void SetArtic(int idx, int piece, int artic) {
  const int pitch = Lib().pieces[piece].artics[artic].note;
  MIDI_SetNote(G.take, idx, nullptr, nullptr, nullptr, nullptr, nullptr, &pitch, nullptr, &kNoSort);
  Commit("Drum Editor: change articulation");
}

void NudgeSelected(int dir) {
  if (!G.take) return;
  const double dq = dir * GridQN();
  bool any = false;
  for (const auto& n : G.notes) {
    if (!n.sel) continue;
    const double sp = MIDI_GetPPQPosFromProjQN(G.take, n.startQN + dq);
    const double ep = sp + (n.endPpq - n.startPpq);
    MIDI_SetNote(G.take, n.idx, nullptr, nullptr, &sp, &ep, nullptr, nullptr, nullptr, &kNoSort);
    any = true;
  }
  if (any) Commit("Drum Editor: nudge hits");
}

// Pitch for a hit moved onto another row: same articulation position if the
// target piece has it, else the target's main articulation.
int PitchForRow(int row, int artic) {
  if (row < 0 || row >= (int)G.rows.size() || G.rows[row] < 0) return -1;
  const auto& arts = Lib().pieces[G.rows[row]].artics;
  return arts[(artic >= 0 && artic < (int)arts.size()) ? artic : 0].note;
}

void MoveSelectedRows(int d) {
  if (!G.take) return;
  std::vector<std::pair<int, int>> changes;
  for (const auto& n : G.notes) {
    if (!n.sel) continue;
    const int p = PitchForRow(n.row + d, n.artic);
    if (p < 0) {
      MessageBeep(MB_OK);
      return;
    }
    changes.push_back({n.idx, p});
  }
  if (changes.empty()) return;
  for (auto& c : changes)
    MIDI_SetNote(G.take, c.first, nullptr, nullptr, nullptr, nullptr, nullptr, &c.second, nullptr, &kNoSort);
  const int r = std::clamp(RowOfPiece(G.caretPiece) + d, 0, (int)G.rows.size() - 1);
  if (G.rows[r] >= 0) G.caretPiece = G.rows[r];
  Commit("Drum Editor: move hits to another piece");
}

void MoveCursorByMeasure(int dir) {
  const double q = CursorQN();
  double ms = 0, me = 0;
  TimeMap_QNToMeasures(nullptr, q + 1e-6, &ms, &me);
  if (dir > 0)
    SetCursorQN(me);
  else if (q - ms > 1e-4)
    SetCursorQN(ms);
  else {
    TimeMap_QNToMeasures(nullptr, std::max(0.0, ms - 1e-3), &ms, &me);
    SetCursorQN(ms);
  }
}

void TogglePlayFromCaret() {
  if (IsPlaying())
    Main_OnCommand(1016, 0);  // Transport: Stop
  else {
    AuditionOff();
    Main_OnCommand(1007, 0);  // Transport: Play (from the edit cursor)
  }
  Invalidate();
}

// ---------------------------------------------------------------- what is playing
// Notes lit on the kit: during playback, hits from the last kFlashSeconds;
// when stopped, hits at the edit cursor.
std::vector<const DrumNote*> NotesNow() {
  std::vector<const DrumNote*> v;
  if (IsPlaying()) {
    const double t = GetPlayPosition2();
    for (const auto& n : G.notes) {
      const double st = TimeMap2_QNToTime(nullptr, n.startQN);
      if (st <= t + 0.005 && t - st < kFlashSeconds) v.push_back(&n);
    }
  } else {
    const double q = CursorQN();
    for (const auto& n : G.notes)
      if (std::fabs(n.startQN - q) < 1.0 / 128.0) v.push_back(&n);
  }
  return v;
}

// ---------------------------------------------------------------- kit drawing
// Artwork lives in kit_render.cpp; here we only decide what lights up.
void PaintKit(HDC dc, const Layout& L) {
  const DrumLibrary& lib = Lib();
  const size_t n = lib.pieces.size();
  std::vector<bool> selPiece(n, false), nowPiece(n, false);
  std::vector<std::string> badge(n);
  for (const auto& note : G.notes)
    if (note.sel && note.piece >= 0) selPiece[note.piece] = true;
  for (const DrumNote* note : NotesNow()) {
    if (note->piece < 0) continue;
    nowPiece[note->piece] = true;
    const std::string a = lib.pieces[note->piece].artics[note->artic].name;
    if (badge[note->piece].find(a) == std::string::npos)
      badge[note->piece] = badge[note->piece].empty() ? a : badge[note->piece] + " + " + a;
  }
  std::vector<KitLight> lights;
  if (G.hoverPiece >= 0 && !nowPiece[G.hoverPiece] && !selPiece[G.hoverPiece])
    lights.push_back({G.hoverPiece, KitLightKind::Hover, ""});
  for (size_t p = 0; p < n; ++p)
    if (selPiece[p] && !nowPiece[p]) lights.push_back({(int)p, KitLightKind::Selected, ""});
  for (size_t p = 0; p < n; ++p)
    if (nowPiece[p]) lights.push_back({(int)p, KitLightKind::Playing, badge[p]});
  if (G.previewPiece >= 0 && GetTickCount() < G.previewUntil && !nowPiece[G.previewPiece])
    lights.push_back({G.previewPiece, KitLightKind::Playing, G.previewName});
  KitRender_Draw(dc, KitRender_View(L.kit), lights);

  SetBkMode(dc, TRANSPARENT);
  SelectObject(dc, G.fontBold);
  Text(dc, L.kit.left + 10, L.kit.top + 6, lib.shortName, cDim);
  SelectObject(dc, G.font);
  Text(dc, L.kit.right - 10, L.kit.top + 6, "drummer's view", cDim, TA_RIGHT | TA_TOP);
}

int HitPiece(const Layout& L, POINT pt) { return KitRender_HitTest(KitRender_View(L.kit), pt); }

// ---------------------------------------------------------------- grid painting
void PaintInfo(HDC dc, const Layout& L) {
  FillR(dc, L.info, RGB(30, 30, 35));
  HLine(dc, 0, L.info.right, L.info.top, RGB(55, 55, 62));
  SelectObject(dc, G.font);
  const DrumLibrary& lib = Lib();
  std::string s;
  char buf[512];
  if (G.status.size() && GetTickCount() < G.statusUntil) {
    s = G.status;
  } else if (G.hoverPiece >= 0) {
    const DrumPiece& p = lib.pieces[G.hoverPiece];
    s = std::string(p.name) + ":  click = " + p.artics[0].name;
    if (p.artics.size() > 1) s += ",  right-click for all " + std::to_string(p.artics.size()) + " articulations";
    if (p.hotkey) s += std::string(",  key ") + p.hotkey;
    s += ",  Ctrl+click to hear without inserting";
  } else if (!G.take) {
    s = "No MIDI take. Open a MIDI item in the MIDI editor, or select a MIDI item.";
  } else {
    const char* name = GetTakeName(G.take);
    snprintf(buf, sizeof(buf), "%s   |   %s   |   Grid %s   |   Caret: %s   |   Velocity %d (Shift = 127, Alt = 45)",
             name ? name : "", lib.shortName.c_str(), GridLabel(GridQN()).c_str(),
             G.caretPiece >= 0 ? lib.pieces[G.caretPiece].name : "-", S.defVel);
    s = buf;
  }
  Text(dc, 8, L.info.top + 5, s, cText);
}

void PaintRulerAndGrid(HDC dc, const Layout& L) {
  const int x0 = L.labelW, xr = L.grid.right;
  const double q0 = G.viewQN, q1 = G.viewQN + ViewWidthQN(L);
  const int nRows = (int)G.rows.size();
  const int yA = L.firstRowY, yB = RowTop(L, nRows);

  FillR(dc, L.ruler, cPanel);
  FillR(dc, L.grid, cGridBg);
  for (int r = 0; r < nRows; ++r)
    if (r % 2) FillR(dc, {x0, RowTop(L, r), xr, RowTop(L, r + 1)}, cGridAlt);
  if (G.take) {
    const int xs = XOf(L, G.itemStartQN), xe = XOf(L, G.itemEndQN);
    if (xs > x0) FillR(dc, {x0, L.grid.top, std::min(xs, xr), L.grid.bottom}, cOutside);
    if (xe < xr) FillR(dc, {std::max(xe, x0), L.grid.top, xr, L.grid.bottom}, cOutside);
  } else {
    FillR(dc, L.grid, cOutside);
  }

  HRGN clip = CreateRectRgn(x0, L.ruler.top, xr, L.grid.bottom);
  SelectClipRgn(dc, clip);

  const double grid = GridQN();
  if (grid * S.pxPerQN >= 8)
    for (double q = std::ceil(q0 / grid) * grid; q < q1; q += grid) VLine(dc, XOf(L, q), yA, yB, cGrid);
  SelectObject(dc, G.font);
  ForEachMeasure(q0 - 1, q1, [&](double ms, double me, int num, int tsNum, int tsDen) {
    const double beat = 4.0 / tsDen;
    for (int k = 1; k < tsNum; ++k) {
      const double bq = ms + k * beat;
      if (bq < me - 1e-9) VLine(dc, XOf(L, bq), yA, yB, cBeat);
    }
    const int x = XOf(L, ms);
    VLine(dc, x, yA, yB, cBar);
    VLine(dc, x, L.ruler.top + L.fontPx / 2, L.ruler.bottom, cBar);
    Text(dc, x + 3, L.ruler.top + 2, std::to_string(num), cText);
  });
  for (int r = 0; r <= nRows; ++r) HLine(dc, x0, xr, RowTop(L, r), cRowLine);

  // caret: edit cursor line + box on the caret row
  const int cx = XOf(L, CursorQN());
  VLine(dc, cx, L.ruler.top, L.grid.bottom, cCursor);
  const int cr = RowOfPiece(G.caretPiece);
  if (cr >= 0) Frame(dc, {cx - L.rowH / 2, RowTop(L, cr) + 1, cx + L.rowH / 2 + 1, RowTop(L, cr + 1)}, cCursor);

  // hits
  SelectObject(dc, G.fontGlyph);
  for (const auto& n : G.notes) {
    const RECT b = NoteBox(L, n);
    if (b.right < x0 || b.left > xr) continue;
    COLORREF fill = n.sel ? cSel : Mix(cHitLow, cHitHigh, n.vel / 127.0);
    if (n.piece < 0) fill = cUnmapped;
    if (n.muted) fill = Mix(fill, cGridBg, 0.6);
    FillR(dc, b, fill);
    TextIn(dc, b, Glyph(n), cInk);
  }

  if (IsPlaying()) {
    const int px = XOf(L, PlayQN());
    FillR(dc, {px, L.ruler.top, px + 2, L.grid.bottom}, cPlay);
  }
  if (G.drag == DragMode::Marquee) Frame(dc, G.marquee, cText, PS_DOT);
  SelectClipRgn(dc, nullptr);
  DeleteObject(clip);

  // row labels
  FillR(dc, {0, L.ruler.top, x0, L.grid.bottom}, cPanel);
  for (int r = 0; r < nRows; ++r) {
    const bool caret = G.rows[r] == G.caretPiece && G.rows[r] >= 0;
    SelectObject(dc, caret ? G.fontBold : G.font);
    RECT lr{6, RowTop(L, r), x0 - 6, RowTop(L, r + 1)};
    SetTextColor(dc, caret ? cCursor : cDim);
    DrawTextA(dc, RowLabel(r).c_str(), -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  }
}

void Paint(HWND hwnd) {
  PAINTSTRUCT ps;
  HDC hdc = BeginPaint(hwnd, &ps);
  const Layout L = GetLayout();
  const int w = std::max(1, (int)L.client.right), h = std::max(1, (int)L.client.bottom);
  HDC dc = CreateCompatibleDC(hdc);
  HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
  HGDIOBJ ob = SelectObject(dc, bmp);
  HGDIOBJ of = SelectObject(dc, G.font);
  SetBkMode(dc, TRANSPARENT);
  FillR(dc, L.client, cPanel);
  PaintKit(dc, L);
  PaintInfo(dc, L);
  PaintRulerAndGrid(dc, L);
  BitBlt(hdc, 0, 0, w, h, dc, 0, 0, SRCCOPY);
  SelectObject(dc, of);
  SelectObject(dc, ob);
  DeleteObject(bmp);
  DeleteDC(dc);
  EndPaint(hwnd, &ps);
}

// ---------------------------------------------------------------- mouse
int HitNote(const Layout& L, POINT p) {
  for (int i = (int)G.notes.size() - 1; i >= 0; --i) {
    const RECT b = NoteBox(L, G.notes[i]);
    if (PtInRect(&b, p)) return i;
  }
  return -1;
}

// Ctrl+click / Ctrl+right-click on the kit: play the sound and light the piece,
// without writing anything to the take.
void PreviewPiece(int piece, int artic, int vel) {
  const DrumPiece& p = Lib().pieces[piece];
  if (artic < 0 || artic >= (int)p.artics.size()) return;
  Audition(p.artics[artic].note, vel, true);
  G.previewPiece = piece;
  G.previewName = std::string("Preview: ") + p.artics[artic].name;
  G.previewUntil = GetTickCount() + 400;
  G.status = std::string("Previewing ") + p.artics[artic].name + " (velocity " + std::to_string(vel) +
             ") - not inserted";
  G.statusUntil = GetTickCount() + 2500;
  Invalidate();
}

// changeIdx >= 0: change that hit; preview: just play the chosen articulation.
void ShowArticMenu(int piece, POINT screenPt, int changeIdx, bool preview = false) {
  const DrumPiece& p = Lib().pieces[piece];
  HMENU m = CreatePopupMenu();
  const std::string title = preview ? std::string("Hear (") + p.name + ", nothing inserted)"
                            : changeIdx >= 0 ? std::string("Change to (") + p.name + ")"
                                             : std::string("Insert at cursor (") + p.name + ")";
  AppendMenuA(m, MF_STRING | MF_GRAYED, 0, title.c_str());
  for (int a = 0; a < (int)p.artics.size(); ++a) {
    std::string label = std::string(p.artics[a].name) + "\t" + p.artics[a].glyph;
    if (a < 9) label = std::to_string(a + 1) + "  " + label;
    AppendMenuA(m, MF_STRING, 100 + a, label.c_str());
  }
  const int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, G.hwnd, nullptr);
  DestroyMenu(m);
  if (cmd < 100) return;
  if (preview)
    PreviewPiece(piece, cmd - 100, S.defVel);
  else if (changeIdx >= 0)
    SetArtic(changeIdx, piece, cmd - 100);
  else
    InsertHit(piece, cmd - 100, S.defVel);
}

void BeginDrag(int anchorIdx, POINT pt) {
  G.drag = DragMode::Move;
  G.downPt = pt;
  G.anchor = -1;
  G.orig.clear();
  G.changed = false;
  for (const auto& n : G.notes) {
    if (!n.sel) continue;
    if (n.idx == anchorIdx) G.anchor = (int)G.orig.size();
    G.orig.push_back({n.idx, n.startPpq, n.endPpq, n.startQN, n.pitch, n.row});
  }
  if (G.anchor < 0) G.drag = DragMode::None;
}

void ApplyDrag(POINT pt, bool noSnap) {
  const Layout L = GetLayout();
  const Orig& a = G.orig[G.anchor];
  const double raw = (pt.x - G.downPt.x) / S.pxPerQN;
  const double ns = noSnap ? a.startQN + raw : Snap(a.startQN + raw);
  const double dq = ns - a.startQN;
  int dR = (int)std::floor((pt.y - G.downPt.y) / (double)L.rowH + 0.5);
  for (const Orig& o : G.orig)
    if (dR && PitchForRow(o.row + dR, 0) < 0) dR = 0;
  for (const Orig& o : G.orig) {
    const double sp = MIDI_GetPPQPosFromProjQN(G.take, o.startQN + dq);
    const double ep = sp + (o.endPpq - o.startPpq);
    int pitch = o.pitch;
    if (dR) {
      int piece = -1, artic = -1;
      FindDrumNote(Lib(), o.pitch, piece, artic);
      pitch = PitchForRow(o.row + dR, artic);
    }
    MIDI_SetNote(G.take, o.idx, nullptr, nullptr, &sp, &ep, nullptr, &pitch, nullptr, &kNoSort);
    if (DrumNote* n = ByIdx(o.idx)) {
      n->startQN = o.startQN + dq;
      n->pitch = pitch;
      FindDrumNote(Lib(), pitch, n->piece, n->artic);
      n->row = o.row + dR;
    }
  }
  G.changed = std::fabs(dq) > 1e-9 || dR != 0;
  Invalidate();
}

void CancelDrag() {
  if (G.drag == DragMode::Move) {
    for (const Orig& o : G.orig)
      MIDI_SetNote(G.take, o.idx, nullptr, nullptr, &o.startPpq, &o.endPpq, nullptr, &o.pitch, nullptr, &kNoSort);
    if (G.take) MIDI_Sort(G.take);
  }
  G.drag = DragMode::None;
  if (GetCapture() == G.hwnd) ReleaseCapture();
  Reload();
}

void OnLButtonDown(POINT pt, WPARAM keys) {
  SetFocus(G.hwnd);
  const Layout L = GetLayout();
  const bool ctrl = (keys & MK_CONTROL) != 0, shift = (keys & MK_SHIFT) != 0;

  const int piece = HitPiece(L, pt);
  if (piece >= 0) {
    if (ctrl)
      PreviewPiece(piece, 0, VelocityFromModifiers());  // hear it only
    else
      InsertHit(piece, 0, VelocityFromModifiers());
    return;
  }
  if (PtInRect(&L.ruler, pt) && pt.x >= L.labelW) {
    SetCursorQN(std::max(0.0, Snap(QNOf(L, pt.x))));
    return;
  }
  if (!PtInRect(&L.grid, pt)) return;
  const int row = RowAtY(L, pt.y);
  if (pt.x < L.labelW) {
    if (row >= 0 && G.rows[row] >= 0) {
      G.caretPiece = G.rows[row];
      Audition(Lib().pieces[G.caretPiece].artics[0].note, S.defVel);
    }
    Invalidate();
    return;
  }
  if (!G.take) return;

  const int hit = HitNote(L, pt);
  if (hit >= 0) {
    const DrumNote n = G.notes[hit];
    if (ctrl) {
      SetSel(n.idx, !n.sel);
      MIDI_Sort(G.take);
      Reload();
      return;
    }
    if (!n.sel) {
      if (!shift) MIDI_SelectAll(G.take, false);
      SetSel(n.idx, true);
      MIDI_Sort(G.take);
      Reload();
    }
    if (n.piece >= 0) G.caretPiece = n.piece;
    SetEditCurPos(TimeMap2_QNToTime(nullptr, n.startQN), false, false);
    Audition(n.pitch, n.vel);
    BeginDrag(n.idx, pt);
    if (G.drag != DragMode::None) SetCapture(G.hwnd);
    Invalidate();
    return;
  }

  if (row >= 0 && G.rows[row] >= 0) G.caretPiece = G.rows[row];
  if (!shift && !ctrl) SetCursorQN(std::max(0.0, Snap(QNOf(L, pt.x))));
  G.drag = DragMode::Marquee;
  G.marqueeAdd = ctrl || shift;
  G.downPt = pt;
  G.marquee = {pt.x, pt.y, pt.x, pt.y};
  SetCapture(G.hwnd);
  Invalidate();
}

// Double-click on an empty grid cell inserts that row's main articulation there.
void OnLButtonDblClk(POINT pt) {
  const Layout L = GetLayout();
  if (!PtInRect(&L.grid, pt) || pt.x < L.labelW || HitNote(L, pt) >= 0) return;
  const int row = RowAtY(L, pt.y);
  if (row < 0 || G.rows[row] < 0) return;
  SetCursorQN(std::max(0.0, Snap(QNOf(L, pt.x))));
  InsertHit(G.rows[row], 0, VelocityFromModifiers());
}

void OnMouseMove(POINT pt, WPARAM keys) {
  const Layout L = GetLayout();
  if (G.drag == DragMode::Move) {
    ApplyDrag(pt, (keys & MK_SHIFT) != 0);
    return;
  }
  if (G.drag == DragMode::Marquee) {
    G.marquee = {std::min(G.downPt.x, pt.x), std::min(G.downPt.y, pt.y), std::max(G.downPt.x, pt.x),
                 std::max(G.downPt.y, pt.y)};
    Invalidate();
    return;
  }
  const int p = HitPiece(L, pt);
  if (p != G.hoverPiece) {
    G.hoverPiece = p;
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
  if (mode == DragMode::Move) {
    if (G.changed)
      Commit("Drum Editor: move hits");
    else {
      MIDI_Sort(G.take);
      Reload();
    }
  } else if (mode == DragMode::Marquee) {
    const Layout L = GetLayout();
    const bool dragged = std::abs(pt.x - G.downPt.x) > 3 || std::abs(pt.y - G.downPt.y) > 3;
    if (!G.marqueeAdd) MIDI_SelectAll(G.take, false);
    if (dragged)
      for (const auto& n : G.notes) {
        const RECT b = NoteBox(L, n);
        RECT out;
        if (IntersectRect(&out, &b, &G.marquee)) SetSel(n.idx, true);
      }
    MIDI_Sort(G.take);
    Reload();
  }
}

// ---------------------------------------------------------------- menus
enum {
  ID_SIZE = 1200,
  ID_VEL = 1400,
  ID_ALL_ROWS = 1600,
  ID_FOLLOW,
  ID_PREVIEW,
  ID_DOCK,
  ID_TIPS,
};

void Close(bool byUser);
void OpenWindow();

void ShowContextMenu(POINT screenPt) {
  const DrumLibrary& lib = Lib();
  HMENU m = CreatePopupMenu();
  AppendMenuA(m, MF_STRING | MF_CHECKED, ID_TIPS, ("Library: " + lib.shortName + " (default) - help...").c_str());
  AppendMenuA(m, MF_SEPARATOR, 0, nullptr);
  HMENU vel = CreatePopupMenu();
  for (int v : {64, 80, 100, 110, 127})
    AppendMenuA(vel, MF_STRING | (v == S.defVel ? MF_CHECKED : 0), ID_VEL + v, std::to_string(v).c_str());
  HMENU sz = CreatePopupMenu();
  for (int p : {75, 90, 100, 115, 130, 150, 175})
    AppendMenuA(sz, MF_STRING | (p == S.sizePct ? MF_CHECKED : 0), ID_SIZE + p, (std::to_string(p) + "%").c_str());
  AppendMenuA(m, MF_POPUP, (UINT_PTR)vel, "Default velocity");
  AppendMenuA(m, MF_POPUP, (UINT_PTR)sz, "Size");
  AppendMenuA(m, MF_STRING | (S.showAllRows ? MF_CHECKED : 0), ID_ALL_ROWS, "Show all kit pieces as rows");
  AppendMenuA(m, MF_STRING | (S.follow ? MF_CHECKED : 0), ID_FOLLOW, "Follow playback");
  AppendMenuA(m, MF_STRING | (S.preview ? MF_CHECKED : 0), ID_PREVIEW, "Preview hits when editing");
  AppendMenuA(m, MF_STRING | (S.docked ? MF_CHECKED : 0), ID_DOCK, "Dock window");
  const int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, G.hwnd, nullptr);
  DestroyMenu(m);

  if (cmd > ID_VEL && cmd <= ID_VEL + 127)
    S.defVel = cmd - ID_VEL;
  else if (cmd > ID_SIZE && cmd < ID_SIZE + 200)
    S.sizePct = cmd - ID_SIZE;
  else if (cmd == ID_ALL_ROWS)
    S.showAllRows = !S.showAllRows;
  else if (cmd == ID_FOLLOW)
    S.follow = !S.follow;
  else if (cmd == ID_PREVIEW)
    S.preview = !S.preview;
  else if (cmd == ID_DOCK) {
    Close(false);
    S.docked = !S.docked;
    SaveSettings();
    OpenWindow();
    return;
  } else if (cmd == ID_TIPS) {
    MessageBoxA(G.hwnd, lib.setupTips.c_str(), ("Drum Editor - " + lib.shortName).c_str(), MB_OK);
    return;
  } else
    return;
  SaveSettings();
  Reload();
}

void OnRButtonUp(POINT pt) {
  const Layout L = GetLayout();
  POINT sp = pt;
  ClientToScreen(G.hwnd, &sp);
  const int piece = HitPiece(L, pt);
  if (piece >= 0) {
    ShowArticMenu(piece, sp, -1, GetKeyState(VK_CONTROL) < 0);
    return;
  }
  if (PtInRect(&L.grid, pt) && pt.x >= L.labelW) {
    const int hit = HitNote(L, pt);
    if (hit >= 0 && G.notes[hit].piece >= 0) {
      ShowArticMenu(G.notes[hit].piece, sp, G.notes[hit].idx);
      return;
    }
  }
  ShowContextMenu(sp);
}

// ---------------------------------------------------------------- keyboard
struct HotKey {
  char key;
  const char* piece;
  int artic;
};
// Extra letter shortcuts beyond each piece's own hotkey (its main articulation).
const HotKey kExtraKeys[] = {
    {'D', "Snare", 1},   // side stick
    {'O', "Hi-Hat", 4},  // open 1
    {'P', "Hi-Hat", 7},  // pedal chick
    {'B', "Ride", 1},    // ride bell
};

bool LetterHit(WPARAM vk, int& piece, int& artic) {
  const DrumLibrary& lib = Lib();
  for (int p = 0; p < (int)lib.pieces.size(); ++p)
    if (lib.pieces[p].hotkey && (WPARAM)lib.pieces[p].hotkey == vk) {
      piece = p;
      artic = 0;
      return true;
    }
  for (const auto& hk : kExtraKeys)
    if ((WPARAM)hk.key == vk)
      for (int p = 0; p < (int)lib.pieces.size(); ++p)
        if (!strcmp(lib.pieces[p].name, hk.piece)) {
          piece = p;
          artic = hk.artic;
          return true;
        }
  return false;
}

bool WantsKey(WPARAM vk) {
  if (vk >= '0' && vk <= '9') return true;
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return true;
  int p, a;
  if (vk == 'A' || LetterHit(vk, p, a)) return true;
  switch (vk) {
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
    case VK_DELETE: case VK_BACK: case VK_ESCAPE: case VK_HOME: case VK_END:
    case VK_ADD: case VK_SUBTRACT: case VK_OEM_PLUS: case VK_OEM_MINUS:
    case VK_SPACE:
      return true;
  }
  return false;
}

bool OnKeyDown(WPARAM vk) {
  const bool ctrl = GetKeyState(VK_CONTROL) < 0;
  const bool shift = GetKeyState(VK_SHIFT) < 0;
  const bool alt = GetKeyState(VK_MENU) < 0;

  int digit = -1;
  if (vk >= '1' && vk <= '9') digit = (int)(vk - '1');
  if (vk >= VK_NUMPAD1 && vk <= VK_NUMPAD9) digit = (int)(vk - VK_NUMPAD1);
  if (digit >= 0 && !ctrl) {
    if (G.caretPiece >= 0) InsertHit(G.caretPiece, digit, VelocityFromModifiers());
    return true;
  }
  if (vk == 'A' && ctrl && !shift) {
    if (G.take) {
      MIDI_SelectAll(G.take, true);
      Reload();
    }
    return true;
  }
  int piece, artic;
  if (!ctrl && LetterHit(vk, piece, artic)) {
    InsertHit(piece, artic, VelocityFromModifiers());
    return true;
  }
  switch (vk) {
    case VK_SPACE:
      if (ctrl || alt) return false;
      TogglePlayFromCaret();
      return true;
    case VK_DELETE:
    case VK_BACK:
      DeleteSelected();
      return true;
    case VK_LEFT:
    case VK_RIGHT: {
      const int dir = vk == VK_RIGHT ? 1 : -1;
      if (alt)
        NudgeSelected(dir);
      else if (ctrl)
        MoveCursorByMeasure(dir);
      else
        SetCursorQN(std::max(0.0, Snap(CursorQN() + dir * GridQN())));
      return true;
    }
    case VK_UP:
    case VK_DOWN: {
      const int dir = vk == VK_DOWN ? 1 : -1;
      if (alt)
        MoveSelectedRows(dir);
      else if (shift && ctrl)
        CycleArtic(-dir);
      else if (shift)
        ChangeVelocity(-dir * 8);
      else if (!G.rows.empty()) {
        int r = RowOfPiece(G.caretPiece);
        do {
          r = std::clamp(r + dir, 0, (int)G.rows.size() - 1);
        } while (G.rows[r] < 0 && r > 0 && r < (int)G.rows.size() - 1);
        if (G.rows[r] >= 0) G.caretPiece = G.rows[r];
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
      else if (G.take) {
        MIDI_SelectAll(G.take, false);
        Reload();
      }
      return true;
    case VK_ADD:
    case VK_OEM_PLUS:
    case VK_SUBTRACT:
    case VK_OEM_MINUS: {
      const Layout L = GetLayout();
      Zoom((vk == VK_ADD || vk == VK_OEM_PLUS) ? 1.25 : 0.8, XOf(L, CursorQN()));
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------- timer
void Tick() {
  MediaItem_Take* t = FindMidiTake(G.take);
  if (t != G.take) {
    if (G.drag != DragMode::None) {
      G.drag = DragMode::None;
      if (GetCapture() == G.hwnd) ReleaseCapture();
    }
    G.take = t;
    Reload();
    if (G.take) SetView(G.itemStartQN - 0.25);
  } else if (G.take && G.drag == DragMode::None) {
    if (MidiTakeHash(G.take) != G.hash || GetTickCount() - G.lastReload > 500) Reload();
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
  if (G.previewPiece >= 0 && GetTickCount() >= G.previewUntil) {
    G.previewPiece = -1;
    Invalidate();
  }
  if (G.status.size() && GetTickCount() >= G.statusUntil) {
    G.status.clear();
    Invalidate();
  }
  if (G.audPitch >= 0 && (int)(GetTickCount() - G.audOffTick) >= 0) AuditionOff();
}

// ---------------------------------------------------------------- window
std::string WindowTitle() { return "Drum Editor - " + Lib().shortName; }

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
      if (G.font) DeleteObject(G.font);
      if (G.fontBold) DeleteObject(G.fontBold);
      if (G.fontGlyph) DeleteObject(G.fontGlyph);
      G.font = G.fontBold = G.fontGlyph = nullptr;
      G.fontPx = G.glyphPx = 0;
      if (G.measureDC) DeleteDC(G.measureDC);
      G.measureDC = nullptr;
      G.hwnd = nullptr;
      G.take = nullptr;
      G.item = nullptr;
      G.notes.clear();
      G.drag = DragMode::None;
      if (G.cmdToggle) RefreshToolbar2(0, G.cmdToggle);
      return 0;
    case WM_CLOSE:
      Close(true);
      return 0;
    case WM_COMMAND:
      if (LOWORD(wp) == IDCANCEL) {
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
    case WM_LBUTTONDBLCLK:
      OnLButtonDblClk({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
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
      if (G.hoverPiece >= 0) {
        G.hoverPiece = -1;
        Invalidate();
      }
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(hwnd, &p);
        SetCursor(LoadCursorA(nullptr, HitPiece(GetLayout(), p) >= 0 ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_RBUTTONUP:
      OnRButtonUp({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
      return 0;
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
  wc.style = CS_DBLCLKS;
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
      DockWindowAddEx(G.hwnd, title.c_str(), "drumeditor", true);
      DockWindowActivate(G.hwnd);
    }
  } else {
    const int x = ExtInt("x", 160), y = ExtInt("y", 100);
    // The realistic kit is taller: grow a window saved by the first version once.
    int h = ExtInt("h", 920);
    if (!ExtInt("layout_v2", 0)) {
      h = std::max(h, 920);
      SetExtInt("layout_v2", 1);
    }
    h = std::max(300, h);
    const int w = std::max(500, ExtInt("w", 1200));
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
void DrumEditor_Init(HINSTANCE inst, HWND mainHwnd, int cmdToggle) {
  G.inst = inst;
  G.main = mainHwnd;
  G.cmdToggle = cmdToggle;
  LoadSettings();
  KitRender_Startup();
}

void DrumEditor_Shutdown() {
  Close(false);
  if (G.classRegistered) UnregisterClassA(kClassName, G.inst);
  G.classRegistered = false;
  KitRender_Shutdown();
}

void DrumEditor_Open() { OpenWindow(); }

void DrumEditor_Toggle() {
  if (G.hwnd)
    Close(true);
  else
    OpenWindow();
}

bool DrumEditor_IsOpen() { return G.hwnd != nullptr; }

bool DrumEditor_WasOpenLastSession() { return ExtInt("open", 0) != 0; }

int DrumEditor_TranslateAccel(MSG* msg) {
  if (!G.hwnd || !msg) return 0;
  if (msg->hwnd != G.hwnd && !IsChild(G.hwnd, msg->hwnd)) return 0;
  switch (msg->message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP: {
      // Ctrl+letter (other than Ctrl+A) stays REAPER's: Ctrl+Z undo, Ctrl+Shift+Z redo, etc.
      const WPARAM vk = msg->wParam;
      if (GetKeyState(VK_CONTROL) < 0 && vk >= 'B' && vk <= 'Z') return 0;
      return WantsKey(vk) ? -1 : 0;
    }
    case WM_CHAR:
    case WM_SYSCHAR:
      return -1;
  }
  return 0;
}
