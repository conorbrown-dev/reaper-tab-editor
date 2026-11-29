// Drum-library profile: kit pieces, their articulations (MIDI notes) and where
// each piece sits in the kit drawing. Only Invasion 2 exists for now.
#pragma once
#include <string>
#include <vector>

enum class PieceKind { Kick, Snare, RackTom, FloorTom, RotoTom, HiHat, XHat, Crash, China, Splash, Stack, Bell, Ride, Aux };

struct DrumArtic {
  int note;
  const char* name;   // full name, as in the note-name map
  const char* glyph;  // short symbol drawn in the drum grid
};

struct DrumPiece {
  const char* name;
  const char* shortName;  // grid row label
  PieceKind kind;
  int x0, y0, x1, y1;     // bounds in the kit drawing's design space (kDesignW x kDesignH)
  bool coreRow;           // always shown in the grid
  char hotkey;            // letter that inserts the default articulation ('\0' = none)
  std::vector<DrumArtic> artics;  // [0] = default; digits 1-9 pick by position
};

struct DrumLibrary {
  std::string name, shortName, setupTips;
  std::vector<DrumPiece> pieces;  // grid row order, top to bottom
};

constexpr int kDesignW = 1000;
constexpr int kDesignH = 560;

const DrumLibrary& ActiveDrumLibrary();
// Piece and articulation for a MIDI note; returns false if the note isn't mapped.
bool FindDrumNote(const DrumLibrary& lib, int note, int& piece, int& artic);
