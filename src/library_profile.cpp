#include "library_profile.h"

#define RGBV(r, g, b) ((unsigned)(r) | ((unsigned)(g) << 8) | ((unsigned)(b) << 16))

// Shreddage 3(.5) Hydra.
// Note numbers: REAPER\MIDINoteNames\hydra3_note_names.txt. "End of Range" markers
// sit at 27 and 82, so 28..81 is playable (28 = E1, Hydra's low drop-E string).
// From the Hydra manual: the guitar is an 8-string drop-tuned to low E; Force String,
// Set Hand, Picking Mode and Fretting Mode keyswitches are latching; Set Hand uses the
// keyswitch velocity as the fret; Pick String keys E6..B6 (100..107) go lowest to highest
// string; articulation keyswitches are latching by default; MIDI note 0 is called C-2.
const LibraryProfile& ActiveLibrary() {
  static const LibraryProfile hydra = [] {
    LibraryProfile p;
    p.name = "Impact Soundworks Shreddage 3 Hydra";
    p.shortName = "Shreddage 3 Hydra";
    p.playableLow = 28;
    p.playableHigh = 81;
    p.defaultTuning = 15;  // "Guitar 8 - Drop E (Shreddage 3 Hydra)"
    p.handPositionNote = 10;
    p.keyswitchOctaveOffset = -2;
    p.setupTips =
        "This tab editor is set up for Impact Soundworks Shreddage 3 Hydra.\n\n"
        "STRINGS\n"
        "The tab stores each note's string as its MIDI channel (channel 1 = highest string).\n"
        "Hydra reads exactly that layout in MIDI Guitar Mode:\n"
        "  1. In Kontakt, set the Hydra instrument's MIDI input to Omni.\n"
        "  2. In Hydra's Advanced tab, turn on MIDI Guitar Mode (leave Invert MIDI Channels off).\n"
        "Hydra will then play every note on the string shown in the tab. Without MIDI Guitar Mode,\n"
        "Hydra picks strings itself and you can steer it with the Force String / Hand keyswitches.\n\n"
        "TUNING\n"
        "Use the tuning 'Guitar 8 - Drop E (Shreddage 3 Hydra)': E1 B1 E2 A2 D3 G3 B3 E4.\n"
        "Hydra's playable range is MIDI 28-81, so the high E string stops at fret 17.\n\n"
        "KEYSWITCHES\n"
        "Click a button to insert that keyswitch on channel 1, just before the selected notes\n"
        "(or at the edit cursor). Keyswitches show in the lane above the tab, not as tab notes.\n"
        "Clicking a button again at the same spot replaces the keyswitch from that group.\n"
        "'Hand Pos' uses the lowest fret of the selected notes as its velocity; adjust it with\n"
        "Shift+Up/Down. 'Mute Str' / 'Choke Str' are held across the selected notes.\n"
        "Hydra's manual calls MIDI note 0 'C-2'; REAPER calls it C-1.";

    p.groups = {
        {"Articulation", RGBV(120, 205, 140),
         {{12, "Sus", "Sus", "Sustain", false},
          {13, "Mute", "Mute", "Mute", false},
          {14, "Stac", "Stac", "Staccato", false},
          {15, "PC Sus", "PC Sus", "Power Chord Sustain", false},
          {16, "PC Mute", "PC Mute", "Power Chord Mute", false},
          {17, "PC Stac", "PC Stac", "Power Chord Staccato", false},
          {18, "Trem", "Trem", "Tremolo", false},
          {19, "Choke", "Choke", "Choke", false},
          {20, "Tap", "Tap", "Tapping", false},
          {21, "Harm", "Harm", "Harmonics", false},
          {24, "Lg Slide", "Lg Slide", "Legato Slide", false},
          {25, "Fret Nz", "Fret Nz", "Fret Noise", false},
          {26, "Slide I/O", "Slide I/O", "Slide In/Out", false}}},
        {"Legato", RGBV(195, 160, 255),
         {{126, "On", "Legato On", "Legato On", false}, {127, "Off", "Legato Off", "Legato Off", false}}},
        {"Hand", RGBV(255, 170, 90),
         {{10, "Pos", "Hand", "Hand Position (velocity = fret)", false},
          {11, "Auto", "Hand Auto", "Hand Position Auto", false}}},
        {"Force string", RGBV(95, 200, 255),
         {{7, "1 e", "Str 1", "Force String 1 (high E4)", false},
          {6, "2 B", "Str 2", "Force String 2 (B3)", false},
          {5, "3 G", "Str 3", "Force String 3 (G3)", false},
          {4, "4 D", "Str 4", "Force String 4 (D3)", false},
          {3, "5 A", "Str 5", "Force String 5 (A2)", false},
          {2, "6 E", "Str 6", "Force String 6 (E2)", false},
          {1, "7 B", "Str 7", "Force String 7 (B1)", false},
          {0, "8 E", "Str 8", "Force String 8 (low E1)", false},
          {8, "Off", "Str Off", "Force String Off", false}}},
        {"Strum", RGBV(255, 215, 90),
         {{92, "Dn All", "Dn All", "Downstrum All", false},
          {93, "Up All", "Up All", "Upstrum All", false},
          {94, "Dn Part", "Dn Part", "Downstrum Partial", false},
          {95, "Up Part", "Up Part", "Upstrum Partial", false},
          {96, "Mute Str", "Mute Str", "Hold for Muted Strum", true},
          {97, "Choke Str", "Choke Str", "Hold for Choke Strum", true}}},
        {"Pick string", RGBV(255, 130, 170),
         {{107, "1", "Pick 1", "Pick String 1 (highest)", false},
          {106, "2", "Pick 2", "Pick String 2", false},
          {105, "3", "Pick 3", "Pick String 3", false},
          {104, "4", "Pick 4", "Pick String 4", false},
          {103, "5", "Pick 5", "Pick String 5", false},
          {102, "6", "Pick 6", "Pick String 6", false},
          {101, "7", "Pick 7", "Pick String 7", false},
          {100, "8", "Pick 8", "Pick String 8 (lowest)", false}}},
        {"Picking", RGBV(150, 220, 220),
         {{108, "Up", "Pk Up", "Picking Mode Up", false},
          {109, "Down", "Pk Down", "Picking Mode Down", false},
          {110, "Alt", "Pk Alt", "Picking Mode Alternate", false},
          {111, "Econ", "Pk Econ", "Picking Mode Economy", false}}},
        {"Fretting", RGBV(210, 210, 150),
         {{114, "Natural", "Fr Natural", "Fretting Mode Natural", false},
          {115, "Sweep", "Fr Sweep", "Fretting Mode Sweep", false},
          {116, "Mov Lead", "Fr Mov Lead", "Fretting Mode Moving Lead", false},
          {117, "Poly", "Fr Poly", "Fretting Mode Polyphonic", false}}},
    };
    return p;
  }();
  return hydra;
}

const Keyswitch* FindKeyswitch(const LibraryProfile& lib, int note, int* groupOut) {
  for (size_t g = 0; g < lib.groups.size(); ++g)
    for (const auto& k : lib.groups[g].keys)
      if (k.note == note) {
        if (groupOut) *groupOut = (int)g;
        return &k;
      }
  if (groupOut) *groupOut = -1;
  return nullptr;
}

bool IsKeyswitchNote(const LibraryProfile& lib, int pitch) {
  return pitch < lib.playableLow || pitch > lib.playableHigh;
}
