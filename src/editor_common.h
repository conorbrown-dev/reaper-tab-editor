// Helpers shared by the Tab Editor and the Drum Editor: transport/time,
// GDI drawing primitives and measure iteration.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <string>

#include "reaper_api.h"

// ---- time / transport
double CursorQN();
bool IsPlaying();
double PlayQN();
double NowQN();  // play position while playing, else edit cursor
double TakeGridQN(MediaItem_Take* take);
double TakeNoteLenQN(MediaItem_Take* take);
std::string GridLabel(double gridQN);
// Active MIDI editor take, else selected item's MIDI take, else `current` if still valid.
MediaItem_Take* FindMidiTake(MediaItem_Take* current);
std::string MidiTakeHash(MediaItem_Take* take);

// ---- drawing
HFONT MakeFont(int px, int weight);
void FillR(HDC dc, RECT r, COLORREF c);
void VLine(HDC dc, int x, int y0, int y1, COLORREF c);
void HLine(HDC dc, int x0, int x1, int y, COLORREF c, int th = 1);
void Circle(HDC dc, int cx, int cy, int r, COLORREF edge, COLORREF fill, bool filled, int penW = 1);
void EllipseR(HDC dc, RECT r, COLORREF edge, COLORREF fill, bool filled, int penW = 1);
void Frame(HDC dc, RECT r, COLORREF c, int style = PS_SOLID);
void Text(HDC dc, int x, int y, const std::string& s, COLORREF c, UINT align = TA_LEFT | TA_TOP);
void TextIn(HDC dc, RECT r, const std::string& s, COLORREF c);
COLORREF Mix(COLORREF a, COLORREF b, double t);  // t = 0 -> a, 1 -> b

// Calls fn(measureStartQN, measureEndQN, measureNumber, tsNum, tsDen) for each
// measure overlapping [q0, q1).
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
