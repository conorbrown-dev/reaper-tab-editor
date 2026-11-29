#include "tab_model.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <numeric>

const std::vector<Tuning>& TuningPresets() {
  static const std::vector<Tuning> presets = {
      {"Guitar 6 - Standard (EADGBE)", {64, 59, 55, 50, 45, 40}},
      {"Guitar 6 - Drop D", {64, 59, 55, 50, 45, 38}},
      {"Guitar 6 - Eb Standard", {63, 58, 54, 49, 44, 39}},
      {"Guitar 6 - D Standard", {62, 57, 53, 48, 43, 38}},
      {"Guitar 6 - Drop C", {62, 57, 53, 48, 43, 36}},
      {"Guitar 6 - Open G (DGDGBD)", {62, 59, 55, 50, 43, 38}},
      {"Guitar 6 - Open D (DADF#AD)", {62, 57, 54, 50, 45, 38}},
      {"Guitar 6 - DADGAD", {62, 57, 55, 50, 45, 38}},
      {"Guitar 7 - Standard (BEADGBE)", {64, 59, 55, 50, 45, 40, 35}},
      {"Guitar 8 - Standard (F#BEADGBE)", {64, 59, 55, 50, 45, 40, 35, 30}},
      {"Bass 4 - Standard (EADG)", {43, 38, 33, 28}},
      {"Bass 4 - Drop D", {43, 38, 33, 26}},
      {"Bass 5 - Standard (BEADG)", {43, 38, 33, 28, 23}},
      {"Bass 6 - Standard (BEADGC)", {48, 43, 38, 33, 28, 23}},
      {"Ukulele - Standard (GCEA)", {69, 64, 60, 67}},
      // Append new presets at the end: saved settings store the index.
      {"Guitar 8 - Drop E (Shreddage 3 Hydra)", {64, 59, 55, 50, 45, 40, 35, 28}},
  };
  return presets;
}

std::string PitchName(int pitch) {
  static const char* names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  if (pitch < 0) pitch = 0;
  return std::string(names[pitch % 12]) + std::to_string(pitch / 12 - 1);
}

void AssignStrings(std::vector<TabNote>& notes, const Tuning& tuning, int maxFret, bool useChannels) {
  const int n = (int)tuning.pitches.size();
  if (n == 0) return;

  std::vector<int> order(notes.size());
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
    if (notes[a].startQN != notes[b].startQN) return notes[a].startQN < notes[b].startQN;
    return notes[a].pitch > notes[b].pitch;
  });

  const double chordWindow = 1.0 / 64.0;  // notes starting this close together form one chord
  double hand = 3.0;                      // running estimate of the fretting-hand position
  size_t i = 0;
  while (i < order.size()) {
    size_t j = i;
    const double q = notes[order[i]].startQN;
    while (j < order.size() && notes[order[j]].startQN - q < chordWindow) ++j;

    std::vector<bool> used(n, false);
    std::vector<int> pending;
    for (size_t k = i; k < j; ++k) {
      TabNote& nt = notes[order[k]];
      nt.assigned = nt.playable = false;
      if (useChannels && nt.chan >= 0 && nt.chan < n) {
        const int f = nt.pitch - tuning.pitches[nt.chan];
        if (f >= 0 && f <= maxFret) {
          nt.string = nt.chan;
          nt.fret = f;
          nt.assigned = nt.playable = true;
          used[nt.chan] = true;
          continue;
        }
      }
      pending.push_back(order[k]);  // already in descending pitch order
    }

    for (int idx : pending) {
      TabNote& nt = notes[idx];
      int best = -1;
      double bestCost = 1e9;
      for (int s = 0; s < n; ++s) {
        if (used[s]) continue;
        const int f = nt.pitch - tuning.pitches[s];
        if (f < 0 || f > maxFret) continue;
        double cost = (f == 0) ? 0.5 : std::fabs(f - hand);
        if (f > hand + 4) cost += 2.0;  // discourage big stretches up the neck
        if (cost < bestCost) {
          bestCost = cost;
          best = s;
        }
      }
      if (best >= 0) {
        used[best] = true;
        nt.string = best;
        nt.fret = nt.pitch - tuning.pitches[best];
        nt.playable = true;
      } else {
        // Out of range, or every fitting string is taken: pick the closest string anyway.
        int bs = 0, bd = INT_MAX;
        for (int s = 0; s < n; ++s) {
          const int f = nt.pitch - tuning.pitches[s];
          const int d = f < 0 ? -f : (f > maxFret ? f - maxFret : 0);
          if (d < bd) {
            bd = d;
            bs = s;
          }
        }
        nt.string = bs;
        nt.fret = nt.pitch - tuning.pitches[bs];
        nt.playable = (nt.fret >= 0 && nt.fret <= maxFret);
      }
    }

    double sum = 0;
    int cnt = 0;
    for (size_t k = i; k < j; ++k) {
      const TabNote& nt = notes[order[k]];
      if (nt.playable && nt.fret > 0) {
        sum += nt.fret;
        ++cnt;
      }
    }
    if (cnt) hand = hand * 0.3 + 0.7 * (sum / cnt);
    i = j;
  }
}
