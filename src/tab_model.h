// Pure data model: tunings and string/fret assignment. No REAPER or Win32 dependency.
#pragma once
#include <string>
#include <vector>

struct Tuning {
  std::string name;
  std::vector<int> pitches;  // MIDI pitch of each open string; index 0 = top tab line (highest)
};

const std::vector<Tuning>& TuningPresets();
std::string PitchName(int pitch);  // e.g. "E4", "F#2"

struct TabNote {
  // From REAPER
  int idx = 0;  // MIDI note index in the take
  bool sel = false, muted = false;
  double startPpq = 0, endPpq = 0;
  int chan = 0, pitch = 0, vel = 96;
  double startQN = 0, endQN = 0;  // project quarter notes
  // Derived
  int string = 0;         // 0 = top line
  int fret = 0;
  bool assigned = false;  // string came from the MIDI channel (otherwise guessed)
  bool playable = false;  // fits on the instrument
};

// Fills string/fret/assigned/playable for every note. Notes whose MIDI channel
// is a valid string (channel 1 = string 1 = top line) and whose fret is in range
// keep that string when useChannels is true; the rest are guessed per chord,
// preferring frets near the recent hand position. Vector order is not changed.
void AssignStrings(std::vector<TabNote>& notes, const Tuning& tuning, int maxFret, bool useChannels);
