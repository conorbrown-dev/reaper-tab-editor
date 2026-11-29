#include "kit_render.h"

#include <algorithm>
#include <cmath>

// GDI+ uses unqualified min/max, which NOMINMAX removes.
namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <objidl.h>
#include <gdiplus.h>

#include "drum_profile.h"

using namespace Gdiplus;

namespace {

ULONG_PTR g_token = 0;
int g_refs = 0;
const float kPi = 3.14159265f;

Color C(int r, int g, int b, int a = 255) { return Color((BYTE)a, (BYTE)r, (BYTE)g, (BYTE)b); }

struct Finish {
  Color dark, mid, light, gloss;
};
const Finish kAlpineWhite{C(118, 118, 114), C(204, 204, 198), C(236, 236, 231), C(253, 253, 251)};
const Finish kSnareBlue{C(12, 46, 96), C(34, 106, 186), C(66, 148, 226), C(176, 214, 248)};

enum class Head { Coated, DarkClear };

RectF Box(const DrumPiece& p) {
  return RectF((REAL)p.x0, (REAL)p.y0, (REAL)(p.x1 - p.x0), (REAL)(p.y1 - p.y0));
}
float HeadH(float w) { return w * 0.30f; }
bool IsCymbal(PieceKind k) {
  return k == PieceKind::Crash || k == PieceKind::China || k == PieceKind::Splash || k == PieceKind::Stack ||
         k == PieceKind::Bell || k == PieceKind::Ride || k == PieceKind::HiHat || k == PieceKind::XHat;
}
bool IsShell(PieceKind k) {
  return k == PieceKind::Snare || k == PieceKind::RackTom || k == PieceKind::FloorTom || k == PieceKind::RotoTom;
}
// Floor contact height for something whose stand top is at y (things further back stand higher).
float FootY(float y) { return std::min(548.0f, 330.0f + y * 0.85f); }

std::wstring Widen(const std::string& s) {
  if (s.empty()) return L"";
  const int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), &w[0], n);
  return w;
}

// ---------------------------------------------------------------- hardware
void Rod(Graphics& g, PointF a, PointF b, float w) {
  Pen p(C(14, 14, 16), w);
  p.SetStartCap(LineCapRound);
  p.SetEndCap(LineCapRound);
  g.DrawLine(&p, a, b);
  Pen hl(C(120, 120, 130, 150), std::max(0.5f, w * 0.28f));
  g.DrawLine(&hl, PointF(a.X - w * 0.22f, a.Y), PointF(b.X - w * 0.22f, b.Y));
}

void Tripod(Graphics& g, float x, float footY, float size) {
  const float hub = footY - size * 0.55f;
  Rod(g, PointF(x, hub), PointF(x - size, footY), 2.6f);
  Rod(g, PointF(x, hub), PointF(x + size, footY), 2.6f);
  Rod(g, PointF(x, hub), PointF(x + size * 0.25f, footY - size * 0.35f), 2.2f);
}

void SoftShadow(Graphics& g, float cx, float y, float w, float h, int alpha) {
  GraphicsPath p;
  p.AddEllipse(RectF(cx - w / 2, y - h / 2, w, h));
  PathGradientBrush b(&p);
  b.SetCenterColor(C(0, 0, 0, alpha));
  Color sur = C(0, 0, 0, 0);
  int n = 1;
  b.SetSurroundColors(&sur, &n);
  g.FillPath(&b, &p);
}

// ---------------------------------------------------------------- drums
void CylinderPath(GraphicsPath& path, RectF b) {
  const float hh = HeadH(b.Width);
  path.AddArc(RectF(b.X, b.Y, b.Width, hh), 180, 180);
  path.AddArc(RectF(b.X, b.GetBottom() - hh, b.Width, hh), 0, 180);
  path.CloseFigure();
}

void KickPath(GraphicsPath& path, RectF b) {
  const float depth = b.Height * 0.09f;
  const RectF backEnd(b.X + b.Width * 0.05f, b.Y - depth, b.Width * 0.90f, b.Height * 0.90f);
  path.AddArc(backEnd, 180, 180);
  path.AddArc(b, 0, 180);
  path.CloseFigure();
}

void FillFinish(Graphics& g, GraphicsPath& path, RectF b, const Finish& f) {
  LinearGradientBrush br(PointF(b.X - 1, 0), PointF(b.GetRight() + 1, 0), f.dark, f.dark);
  Color cols[7] = {f.dark, f.mid, f.light, f.gloss, f.light, f.mid, f.dark};
  REAL pos[7] = {0.0f, 0.10f, 0.26f, 0.36f, 0.56f, 0.86f, 1.0f};
  br.SetInterpolationColors(cols, pos, 7);
  g.FillPath(&br, &path);
  LinearGradientBrush shade(PointF(0, b.Y - 1), PointF(0, b.GetBottom() + 1), C(0, 0, 0, 0), C(0, 0, 0, 80));
  g.FillPath(&shade, &path);
}

void GlossStreak(Graphics& g, GraphicsPath& clip, RectF b, float at, float width, int alpha) {
  g.SetClip(&clip);
  const float x0 = b.X + b.Width * at, w = b.Width * width;
  LinearGradientBrush gl(PointF(x0 - 0.5f, 0), PointF(x0 + w + 0.5f, 0), C(255, 255, 255, 0), C(255, 255, 255, 0));
  Color gc[3] = {C(255, 255, 255, 0), C(255, 255, 255, alpha), C(255, 255, 255, 0)};
  REAL gp[3] = {0.0f, 0.5f, 1.0f};
  gl.SetInterpolationColors(gc, gp, 3);
  g.FillRectangle(&gl, RectF(x0, b.Y - b.Height, w, b.Height * 3));
  g.ResetClip();
}

// Black hoop band hanging below the front half of ellipse `ell`.
void HoopBand(Graphics& g, RectF ell, float bandH) {
  GraphicsPath p;
  p.AddArc(ell, 0, 180);
  RectF e2 = ell;
  e2.Y += bandH;
  p.AddArc(e2, 180, -180);
  p.CloseFigure();
  LinearGradientBrush br(PointF(ell.X - 1, 0), PointF(ell.GetRight() + 1, 0), C(8, 8, 10), C(8, 8, 10));
  Color cols[5] = {C(6, 6, 8), C(36, 36, 42), C(110, 110, 122), C(30, 30, 34), C(6, 6, 8)};
  REAL pos[5] = {0.0f, 0.18f, 0.32f, 0.6f, 1.0f};
  br.SetInterpolationColors(cols, pos, 5);
  g.FillPath(&br, &p);
}

void Lugs(Graphics& g, RectF b, float hh, float bandH, int n) {
  const float cx = b.X + b.Width / 2, rx = b.Width / 2;
  const float bodyH = b.Height - hh;
  const float rodW = std::max(0.6f, b.Width * 0.008f);
  Pen rod(C(20, 20, 22), rodW);
  SolidBrush lugBrush(C(14, 14, 16));
  Pen lugHi(C(130, 130, 140, 170), std::max(0.4f, b.Width * 0.006f));
  // Short tube lugs just inside each hoop, with a short tension rod from the hoop.
  const float lugH = std::max(2.0f, std::min(bodyH * 0.13f, b.Width * 0.09f));
  for (int i = 0; i < n; ++i) {
    const float t = kPi * (i + 0.5f) / n;  // 0..pi across the front of the drum
    const float x = cx + rx * std::cos(t) * 0.97f;
    const float yTop = b.Y + hh / 2 + (hh / 2) * std::sin(t);
    const float lugW = std::max(1.0f, b.Width * 0.03f * std::sin(t));
    const float gap = bandH * 0.9f;
    const float topLug = yTop + bandH + gap;
    const float botLug = yTop + bodyH - bandH - gap - lugH;
    g.DrawLine(&rod, PointF(x, yTop + bandH * 0.5f), PointF(x, topLug));
    g.DrawLine(&rod, PointF(x, botLug + lugH), PointF(x, yTop + bodyH - bandH * 0.5f));
    for (float ly : {topLug, botLug}) {
      g.FillRectangle(&lugBrush, RectF(x - lugW / 2, ly, lugW, lugH));
      g.DrawLine(&lugHi, PointF(x - lugW / 4, ly + lugH * 0.2f), PointF(x - lugW / 4, ly + lugH * 0.8f));
    }
  }
}

void DrawHead(Graphics& g, RectF top, Head head, float hoopT) {
  SolidBrush hoop(C(12, 12, 14));
  g.FillEllipse(&hoop, top);
  Pen rimHi(C(150, 150, 160, 160), std::max(0.5f, hoopT * 0.3f));
  g.DrawArc(&rimHi, top, 195, 120);
  const RectF in(top.X + hoopT, top.Y + hoopT * 0.32f, top.Width - 2 * hoopT, top.Height - hoopT * 0.64f);
  if (head == Head::Coated) {
    LinearGradientBrush br(PointF(0, in.Y - 1), PointF(0, in.GetBottom() + 1), C(210, 208, 200), C(247, 245, 238));
    g.FillEllipse(&br, in);
  } else {
    LinearGradientBrush br(PointF(0, in.Y - 1), PointF(0, in.GetBottom() + 1), C(20, 20, 24, 252), C(66, 66, 74, 248));
    g.FillEllipse(&br, in);
    // Clear film: the far bearing edge and shell interior show through.
    Pen edge(C(150, 150, 160, 80), std::max(0.5f, hoopT * 0.35f));
    const RectF e2(in.X + in.Width * 0.05f, in.Y + in.Height * 0.12f, in.Width * 0.90f, in.Height * 0.90f);
    g.DrawArc(&edge, e2, 195, 150);
  }
  GraphicsPath hp;
  hp.AddEllipse(in);
  PathGradientBrush pg(&hp);
  pg.SetCenterPoint(PointF(in.X + in.Width * 0.34f, in.Y + in.Height * 0.34f));
  pg.SetCenterColor(C(255, 255, 255, head == Head::Coated ? 80 : 60));
  Color sur = C(255, 255, 255, 0);
  int n = 1;
  pg.SetSurroundColors(&sur, &n);
  g.FillPath(&pg, &hp);
}

void DrawShellDrum(Graphics& g, RectF b, const Finish& f, Head head, bool legs) {
  const float hh = HeadH(b.Width);
  const float hoopT = std::max(1.2f, b.Width * 0.032f);
  const float bandH = std::max(1.5f, b.Height * 0.055f);
  const float cx = b.X + b.Width / 2;
  if (legs) {
    const float footY = b.GetBottom() + b.Height * 0.16f;
    const float attachY = b.Y + hh / 2 + (b.Height - hh) * 0.45f;
    Rod(g, PointF(cx + b.Width * 0.18f, attachY), PointF(cx + b.Width * 0.22f, footY - b.Height * 0.08f), 2.4f);
    Rod(g, PointF(b.X + b.Width * 0.05f, attachY), PointF(b.X - b.Width * 0.05f, footY), 2.6f);
    Rod(g, PointF(b.GetRight() - b.Width * 0.05f, attachY), PointF(b.GetRight() + b.Width * 0.05f, footY), 2.6f);
  }
  GraphicsPath body;
  CylinderPath(body, b);
  FillFinish(g, body, b, f);
  GlossStreak(g, body, b, 0.24f, 0.10f, 120);
  GlossStreak(g, body, b, 0.70f, 0.05f, 50);
  HoopBand(g, RectF(b.X, b.GetBottom() - hh - bandH, b.Width, hh), bandH);
  Lugs(g, b, hh, bandH, b.Width > 90 ? 6 : 5);
  HoopBand(g, RectF(b.X, b.Y, b.Width, hh), bandH);
  DrawHead(g, RectF(b.X, b.Y, b.Width, hh), head, hoopT);
  Pen outline(C(0, 0, 0, 70), 0.8f);
  g.DrawPath(&outline, &body);
}

void DrawKick(Graphics& g, RectF b, bool pedal) {
  const float w = b.Width, h = b.Height, cx = b.X + w / 2;
  // spurs
  Rod(g, PointF(b.X + w * 0.08f, b.Y + h * 0.70f), PointF(b.X - w * 0.06f, b.GetBottom() + h * 0.06f), 2.4f);
  Rod(g, PointF(b.GetRight() - w * 0.08f, b.Y + h * 0.70f), PointF(b.GetRight() + w * 0.06f, b.GetBottom() + h * 0.06f), 2.4f);
  // shell receding away from the drummer
  GraphicsPath shell;
  KickPath(shell, b);
  FillFinish(g, shell, b, kAlpineWhite);
  // hoop
  GraphicsPath hp;
  hp.AddEllipse(b);
  LinearGradientBrush hoop(PointF(b.X - 1, 0), PointF(b.GetRight() + 1, 0), C(8, 8, 10), C(8, 8, 10));
  Color hc[5] = {C(6, 6, 8), C(40, 40, 46), C(105, 105, 116), C(28, 28, 32), C(6, 6, 8)};
  REAL hpos[5] = {0.0f, 0.2f, 0.32f, 0.6f, 1.0f};
  hoop.SetInterpolationColors(hc, hpos, 5);
  g.FillPath(&hoop, &hp);
  // claws
  SolidBrush claw(C(16, 16, 18));
  for (int i = 0; i < 10; ++i) {
    const float a = 2 * kPi * i / 10 + 0.3f;
    const float x = cx + (w / 2) * std::cos(a), y = b.Y + h / 2 + (h / 2) * std::sin(a);
    g.FillEllipse(&claw, RectF(x - w * 0.018f, y - w * 0.018f, w * 0.036f, w * 0.036f));
  }
  // coated batter head
  const float t = w * 0.06f;
  const RectF in(b.X + t, b.Y + t, w - 2 * t, h - 2 * t);
  GraphicsPath ip;
  ip.AddEllipse(in);
  PathGradientBrush head(&ip);
  head.SetCenterPoint(PointF(in.X + in.Width * 0.42f, in.Y + in.Height * 0.40f));
  head.SetCenterColor(C(249, 247, 241));
  Color hs = C(200, 198, 190);
  int n = 1;
  head.SetSurroundColors(&hs, &n);
  g.FillPath(&head, &ip);
  Pen ring(C(170, 168, 160, 120), std::max(0.5f, w * 0.006f));
  g.DrawEllipse(&ring, RectF(in.X + w * 0.03f, in.Y + w * 0.03f, in.Width - w * 0.06f, in.Height - w * 0.06f));
  // impact patch
  SolidBrush patch(C(218, 215, 205));
  g.FillEllipse(&patch, RectF(cx - w * 0.11f, b.Y + h * 0.56f, w * 0.22f, h * 0.17f));
  if (pedal) {
    const float base = b.GetBottom();
    PointF board[4] = {PointF(cx - w * 0.07f, base - h * 0.05f), PointF(cx + w * 0.07f, base - h * 0.05f),
                       PointF(cx + w * 0.10f, base + h * 0.20f), PointF(cx - w * 0.10f, base + h * 0.20f)};
    LinearGradientBrush bb(PointF(0, base - h * 0.06f), PointF(0, base + h * 0.21f), C(40, 40, 46), C(10, 10, 12));
    g.FillPolygon(&bb, board, 4);
    // Pedal frame posts and the beater resting just below the head's centre.
    Rod(g, PointF(cx - w * 0.08f, base + h * 0.02f), PointF(cx - w * 0.08f, base - h * 0.13f), 2.6f);
    Rod(g, PointF(cx + w * 0.08f, base + h * 0.02f), PointF(cx + w * 0.08f, base - h * 0.13f), 2.6f);
    Rod(g, PointF(cx - w * 0.08f, base - h * 0.13f), PointF(cx + w * 0.08f, base - h * 0.13f), 2.4f);
    Rod(g, PointF(cx, base - h * 0.12f), PointF(cx, base - h * 0.24f), 1.6f);
    SolidBrush beater(C(18, 18, 20));
    g.FillEllipse(&beater, RectF(cx - w * 0.03f, base - h * 0.28f, w * 0.06f, h * 0.05f));
  }
}

// ---------------------------------------------------------------- cymbals
void DrawCymbalDisc(Graphics& g, RectF r, PieceKind kind) {
  const float w = r.Width, h = r.Height, cx = r.X + w / 2, cy = r.Y + h / 2;
  SolidBrush under(C(38, 24, 10));
  RectF ru = r;
  ru.Y += std::max(0.8f, h * 0.07f);
  g.FillEllipse(&under, ru);

  GraphicsPath ep;
  ep.AddEllipse(r);
  PathGradientBrush pg(&ep);
  pg.SetCenterPoint(PointF(cx - w * 0.06f, cy - h * 0.12f));
  pg.SetCenterColor(C(170, 126, 70));
  Color sur = C(70, 47, 22);
  int n = 1;
  pg.SetSurroundColors(&sur, &n);
  g.FillPath(&pg, &ep);

  g.SetClip(&ep);
  Pen lathe(C(28, 16, 4, 45), std::max(0.4f, h * 0.022f));
  for (int i = 1; i <= 10; ++i) {
    const float k = i / 11.0f;
    g.DrawEllipse(&lathe, RectF(cx - w * k / 2, cy - h * k / 2, w * k, h * k));
  }
  // Soft light reflection on the bow (upper left) and a fainter one lower right.
  auto glint = [&](float fx, float fy, float fw, float fh, int alpha) {
    GraphicsPath gp;
    gp.AddEllipse(RectF(cx + w * fx - w * fw / 2, cy + h * fy - h * fh / 2, w * fw, h * fh));
    PathGradientBrush gb(&gp);
    gb.SetCenterColor(C(255, 232, 192, alpha));
    Color none = C(255, 232, 192, 0);
    int one = 1;
    gb.SetSurroundColors(&none, &one);
    g.FillPath(&gb, &gp);
  };
  glint(-0.18f, -0.16f, 0.46f, 0.42f, 85);
  glint(0.22f, 0.18f, 0.30f, 0.28f, 35);
  g.ResetClip();

  if (kind == PieceKind::China) {
    Pen flange(C(44, 28, 10), std::max(1.0f, h * 0.16f));
    RectF fr = r;
    fr.Inflate(-w * 0.03f, -h * 0.05f);
    g.DrawEllipse(&flange, fr);
    Pen lip(C(130, 92, 48, 210), std::max(0.6f, h * 0.045f));
    RectF lr = r;
    lr.Y -= h * 0.07f;
    g.DrawArc(&lip, lr, 180, 180);
  }

  const float bs = kind == PieceKind::Bell ? 0.46f : kind == PieceKind::Ride ? 0.24f : kind == PieceKind::Splash ? 0.27f : 0.2f;
  const RectF br(cx - w * bs / 2, cy - h * bs * 0.75f - h * 0.08f, w * bs, h * bs * 1.5f);
  GraphicsPath bp;
  bp.AddEllipse(br);
  PathGradientBrush bg(&bp);
  bg.SetCenterPoint(PointF(br.X + br.Width * 0.38f, br.Y + br.Height * 0.34f));
  bg.SetCenterColor(C(200, 154, 94));
  Color bsur = C(92, 62, 30);
  bg.SetSurroundColors(&bsur, &n);
  g.FillPath(&bg, &bp);

  SolidBrush nut(C(14, 14, 16));
  g.FillEllipse(&nut, RectF(cx - w * 0.02f, br.Y - h * 0.10f, w * 0.04f, h * 0.20f));
  Pen rim(C(44, 28, 12, 220), std::max(0.6f, h * 0.03f));
  g.DrawEllipse(&rim, r);
}

void DrawCymbal(Graphics& g, RectF r, PieceKind kind) {
  const float w = r.Width, h = r.Height, cx = r.X + w / 2;
  if (kind == PieceKind::HiHat || kind == PieceKind::XHat) {
    const float gap = h * 0.28f, ch = h - gap;
    Rod(g, PointF(cx, r.Y - h * 0.5f), PointF(cx, r.GetBottom()), 2.2f);
    DrawCymbalDisc(g, RectF(r.X, r.Y + gap, w, ch), PieceKind::Crash);
    DrawCymbalDisc(g, RectF(r.X, r.Y, w, ch), PieceKind::Crash);
    Rod(g, PointF(cx, r.Y - h * 0.55f), PointF(cx, r.Y + ch * 0.2f), 2.2f);
  } else if (kind == PieceKind::Stack) {
    DrawCymbalDisc(g, RectF(r.X, r.Y + h * 0.30f, w, h * 0.70f), PieceKind::China);
    DrawCymbalDisc(g, RectF(r.X + w * 0.08f, r.Y, w * 0.84f, h * 0.62f), PieceKind::Crash);
  } else {
    DrawCymbalDisc(g, r, kind);
  }
}

// ---------------------------------------------------------------- layout helpers
void PieceOutline(GraphicsPath& p, const DrumPiece& pc, float grow) {
  RectF b = Box(pc);
  if (IsShell(pc.kind)) {
    b.Inflate(grow, grow);
    CylinderPath(p, b);
  } else if (pc.kind == PieceKind::Kick || pc.kind == PieceKind::Aux) {
    b.Inflate(grow, grow);
    KickPath(p, b);
  } else {
    b.Inflate(grow + b.Width * 0.02f, grow + std::max(3.0f, b.Height * 0.1f));
    p.AddEllipse(b);
  }
}

std::vector<int> DrawOrder() {
  const DrumLibrary& lib = ActiveDrumLibrary();
  std::vector<int> drums, cymbals;
  auto addKind = [&](PieceKind k) {
    for (int i = 0; i < (int)lib.pieces.size(); ++i)
      if (lib.pieces[i].kind == k) drums.push_back(i);
  };
  addKind(PieceKind::RotoTom);
  addKind(PieceKind::RackTom);
  addKind(PieceKind::Kick);
  addKind(PieceKind::Aux);
  std::vector<int> floors;
  for (int i = 0; i < (int)lib.pieces.size(); ++i)
    if (lib.pieces[i].kind == PieceKind::FloorTom) floors.push_back(i);
  std::sort(floors.begin(), floors.end(), [&](int a, int b) { return lib.pieces[a].y1 < lib.pieces[b].y1; });
  drums.insert(drums.end(), floors.begin(), floors.end());
  addKind(PieceKind::Snare);
  for (int i = 0; i < (int)lib.pieces.size(); ++i)
    if (IsCymbal(lib.pieces[i].kind)) cymbals.push_back(i);
  std::sort(cymbals.begin(), cymbals.end(), [&](int a, int b) { return lib.pieces[a].y1 < lib.pieces[b].y1; });
  drums.insert(drums.end(), cymbals.begin(), cymbals.end());
  return drums;
}

void DrawBackground(Graphics& g, const KitView& v) {
  const RECT& a = v.area;
  const float top = (float)a.top, bot = (float)a.bottom;
  LinearGradientBrush bg(PointF(0, top - 1), PointF(0, bot + 1), C(30, 28, 32), C(14, 13, 12));
  Color cols[4] = {C(26, 25, 29), C(36, 33, 34), C(31, 28, 26), C(14, 13, 12)};
  REAL pos[4] = {0.0f, 0.42f, 0.55f, 1.0f};
  bg.SetInterpolationColors(cols, pos, 4);
  g.FillRectangle(&bg, RectF((REAL)a.left, top, (REAL)(a.right - a.left), bot - top));
}

void DrawStandsAndShadows(Graphics& g) {
  const DrumLibrary& lib = ActiveDrumLibrary();
  // Floor shadows first.
  for (const auto& p : lib.pieces) {
    const RectF b = Box(p);
    const float cx = b.X + b.Width / 2;
    if (p.kind == PieceKind::FloorTom)
      SoftShadow(g, cx, b.GetBottom() + b.Height * 0.15f, b.Width * 1.5f, b.Width * 0.22f, 150);
    else if (p.kind == PieceKind::Kick || p.kind == PieceKind::Aux)
      SoftShadow(g, cx, b.GetBottom() + b.Height * 0.04f, b.Width * 1.4f, b.Width * 0.2f, 150);
    else if (p.kind == PieceKind::Snare)
      SoftShadow(g, cx, b.GetBottom() + b.Height * 0.9f, b.Width * 1.0f, b.Width * 0.18f, 110);
    else if (IsCymbal(p.kind))
      SoftShadow(g, cx, FootY(b.Y + b.Height / 2), b.Width * 0.55f, b.Width * 0.08f, 90);
  }
  // Rack tom holder: a post between the kicks with arms to each tom.
  const float postX = 452, postTop = 168;
  Rod(g, PointF(postX, postTop), PointF(postX, 330), 4.0f);
  for (const auto& p : lib.pieces) {
    const RectF b = Box(p);
    const float cx = b.X + b.Width / 2, cy = b.Y + b.Height / 2;
    switch (p.kind) {
      case PieceKind::RackTom:
        Rod(g, PointF(cx, b.GetBottom() - b.Height * 0.3f), PointF(postX, postTop), 3.0f);
        break;
      case PieceKind::RotoTom: {
        const float foot = FootY(cy) + 20;
        Rod(g, PointF(cx, b.GetBottom()), PointF(cx, foot - 14), 2.4f);
        Tripod(g, cx, foot, 14);
        break;
      }
      case PieceKind::Snare: {
        const float foot = b.GetBottom() + b.Height * 0.9f;
        Rod(g, PointF(cx, b.GetBottom() - HeadH(b.Width) * 0.4f), PointF(cx, foot - 22), 3.0f);
        Tripod(g, cx, foot, 26);
        break;
      }
      case PieceKind::HiHat: {
        const float foot = 440, footX = cx + 20;
        Rod(g, PointF(cx, cy), PointF(footX, foot - 26), 3.2f);
        Tripod(g, footX, foot - 6, 26);
        PointF board[4] = {PointF(footX - 8, foot - 14), PointF(footX + 10, foot - 14), PointF(footX + 22, foot + 10),
                           PointF(footX - 2, foot + 10)};
        LinearGradientBrush bb(PointF(0, foot - 15), PointF(0, foot + 11), C(40, 40, 46), C(10, 10, 12));
        g.FillPolygon(&bb, board, 4);
        break;
      }
      default:
        if (IsCymbal(p.kind)) {
          const float foot = FootY(cy);
          Rod(g, PointF(cx, cy), PointF(cx, foot - 18), 2.8f);
          Tripod(g, cx, foot, 20);
        }
        break;
    }
  }
}

void DrawPiece(Graphics& g, const DrumPiece& p) {
  const RectF b = Box(p);
  switch (p.kind) {
    case PieceKind::Kick: DrawKick(g, b, true); break;
    case PieceKind::Aux: DrawKick(g, b, false); break;
    case PieceKind::Snare: DrawShellDrum(g, b, kSnareBlue, Head::Coated, false); break;
    case PieceKind::RackTom:
    case PieceKind::RotoTom: DrawShellDrum(g, b, kAlpineWhite, Head::DarkClear, false); break;
    case PieceKind::FloorTom: DrawShellDrum(g, b, kAlpineWhite, Head::DarkClear, true); break;
    default: DrawCymbal(g, b, p.kind); break;
  }
}

void Glow(Graphics& g, const DrumPiece& p, Color c) {
  GraphicsPath path;
  PieceOutline(path, p, 2.0f);
  const float widths[3] = {13, 8, 4.5f};
  const int alphas[3] = {35, 70, 120};
  for (int i = 0; i < 3; ++i) {
    Pen pen(C(c.GetR(), c.GetG(), c.GetB(), alphas[i]), widths[i]);
    pen.SetLineJoin(LineJoinRound);
    g.DrawPath(&pen, &path);
  }
  Pen crisp(c, 2.2f);
  crisp.SetLineJoin(LineJoinRound);
  g.DrawPath(&crisp, &path);
}

void Badge(Graphics& g, const DrumPiece& p, const std::string& text, Color c) {
  if (text.empty()) return;
  FontFamily ff(L"Segoe UI");
  Font font(&ff, 15.0f, FontStyleBold, UnitPixel);
  const std::wstring w = Widen(text);
  RectF tb;
  g.MeasureString(w.c_str(), -1, &font, PointF(0, 0), &tb);
  const RectF b = Box(p);
  const float bw = tb.Width + 10, bh = tb.Height + 4;
  float x = b.X + b.Width / 2 - bw / 2;
  float y = (p.kind == PieceKind::Kick || p.kind == PieceKind::Aux) ? b.Y + b.Height * 0.25f : b.Y - bh - 6;
  x = std::clamp(x, 2.0f, kDesignW - bw - 2);
  y = std::clamp(y, 2.0f, kDesignH - bh - 2);
  GraphicsPath rr;
  const float r = 5;
  rr.AddArc(RectF(x, y, 2 * r, 2 * r), 180, 90);
  rr.AddArc(RectF(x + bw - 2 * r, y, 2 * r, 2 * r), 270, 90);
  rr.AddArc(RectF(x + bw - 2 * r, y + bh - 2 * r, 2 * r, 2 * r), 0, 90);
  rr.AddArc(RectF(x, y + bh - 2 * r, 2 * r, 2 * r), 90, 90);
  rr.CloseFigure();
  SolidBrush fill(C(c.GetR(), c.GetG(), c.GetB(), 235));
  g.FillPath(&fill, &rr);
  SolidBrush ink(C(12, 12, 14));
  g.DrawString(w.c_str(), -1, &font, PointF(x + 5, y + 2), &ink);
}

Color LightColor(KitLightKind k) {
  switch (k) {
    case KitLightKind::Playing: return C(80, 200, 255);
    case KitLightKind::Selected: return C(255, 190, 60);
    default: return C(235, 235, 240);
  }
}

}  // namespace

void KitRender_Startup() {
  if (g_refs++ == 0) {
    GdiplusStartupInput in;
    GdiplusStartup(&g_token, &in, nullptr);
  }
}

void KitRender_Shutdown() {
  if (g_refs > 0 && --g_refs == 0) GdiplusShutdown(g_token);
}

KitView KitRender_View(RECT area) {
  KitView v;
  v.area = area;
  const float w = (float)(area.right - area.left) - 16, h = (float)(area.bottom - area.top) - 10;
  v.s = std::max(0.05f, std::min(w / kDesignW, h / kDesignH));
  v.ox = (float)area.left + ((float)(area.right - area.left) - kDesignW * v.s) / 2;
  v.oy = (float)area.top + 5;
  return v;
}

void KitRender_Draw(HDC dc, const KitView& v, const std::vector<KitLight>& lights) {
  if (!g_refs) return;
  Graphics g(dc);
  g.SetSmoothingMode(SmoothingModeAntiAlias);
  g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
  g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
  DrawBackground(g, v);
  g.TranslateTransform(v.ox, v.oy);
  g.ScaleTransform(v.s, v.s);

  const DrumLibrary& lib = ActiveDrumLibrary();
  DrawStandsAndShadows(g);
  for (int p : DrawOrder()) DrawPiece(g, lib.pieces[p]);

  // Hover and selection glows first, playing glows (with badges) on top.
  for (int pass = 0; pass < 2; ++pass)
    for (const KitLight& l : lights) {
      if (l.piece < 0 || l.piece >= (int)lib.pieces.size()) continue;
      const bool playing = l.kind == KitLightKind::Playing;
      if ((pass == 1) != playing) continue;
      Glow(g, lib.pieces[l.piece], LightColor(l.kind));
    }
  for (const KitLight& l : lights)
    if (l.kind == KitLightKind::Playing && l.piece >= 0 && l.piece < (int)lib.pieces.size())
      Badge(g, lib.pieces[l.piece], l.badge, LightColor(l.kind));
}

int KitRender_HitTest(const KitView& v, POINT pt) {
  if (!g_refs || !PtInRect(&v.area, pt)) return -1;
  const float x = (pt.x - v.ox) / v.s, y = (pt.y - v.oy) / v.s;
  const DrumLibrary& lib = ActiveDrumLibrary();
  const auto order = DrawOrder();
  for (int i = (int)order.size() - 1; i >= 0; --i) {
    GraphicsPath path;
    PieceOutline(path, lib.pieces[order[i]], 1.0f);
    if (path.IsVisible(x, y)) return order[i];
  }
  return -1;
}
