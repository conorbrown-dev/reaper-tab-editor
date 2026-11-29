// Sample-library profiles: which MIDI notes are keyswitches and what they do.
// Only Impact Soundworks Shreddage 3 Hydra exists for now; more libraries can be
// added later as further LibraryProfile entries.
#pragma once
#include <string>
#include <vector>

struct Keyswitch {
  int note;           // MIDI note number
  const char* label;  // button text
  const char* lane;   // text in the keyswitch lane above the tab
  const char* name;   // full name
  bool hold;          // must be held across the notes it affects (else latching/trigger)
};

struct KeyswitchGroup {
  const char* title;
  unsigned color;  // 0x00BBGGRR (COLORREF layout)
  std::vector<Keyswitch> keys;
};

struct LibraryProfile {
  std::string name;
  std::string shortName;
  int playableLow = 0, playableHigh = 127;  // notes outside this range are keyswitches
  int defaultTuning = 0;                    // index into TuningPresets()
  int handPositionNote = -1;                // keyswitch whose velocity selects the fret
  int keyswitchOctaveOffset = -2;           // octave number of MIDI note 0 in the library's docs
  std::string setupTips;
  std::vector<KeyswitchGroup> groups;
};

const LibraryProfile& ActiveLibrary();
const Keyswitch* FindKeyswitch(const LibraryProfile& lib, int note, int* groupOut = nullptr);
bool IsKeyswitchNote(const LibraryProfile& lib, int pitch);
