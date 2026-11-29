#include "drum_profile.h"

// Invasion 2. Note numbers come from REAPER\MIDINoteNames\invasion2.txt.
// The drawing is from the drummer's seat: hi-hat on the left, ride on the right,
// matching the "Left"/"Right" in the piece names.
const DrumLibrary& ActiveDrumLibrary() {
  static const DrumLibrary lib = [] {
    DrumLibrary d;
    d.name = "Invasion 2";
    d.shortName = "Invasion 2";
    d.setupTips =
        "This drum editor is set up for Invasion 2, using the note map in\n"
        "REAPER\\MIDINoteNames\\invasion2.txt.\n\n"
        "The kit is drawn from the drummer's seat: hi-hat on the left, ride on the right.\n"
        "Pieces light up blue while they're playing (or at the edit cursor when stopped)\n"
        "and amber when their notes are selected.\n\n"
        "ENTERING HITS\n"
        "  Click a kit piece        insert its main articulation at the cursor\n"
        "  Right-click a kit piece  choose any of its articulations\n"
        "  Ctrl+click a kit piece   hear it without inserting anything\n"
        "                           (Ctrl+right-click: hear any articulation)\n"
        "  Letter keys              K kick, J left kick, S snare, D side stick, H hats,\n"
        "                           O open hats, P hat pedal, R ride, B ride bell,\n"
        "                           C crash L, V crash R, X china L, Z china R,\n"
        "                           T/Y/U rack toms 1-3, F/G floor toms 1-2\n"
        "  1-9                      insert articulation 1-9 of the caret row's piece\n"
        "  Hold Shift / Alt         accent (velocity 127) / ghost note (velocity 45)\n"
        "  Double-click grid cell   insert that row's main articulation\n\n"
        "EDITING\n"
        "  Click / drag a hit       select / move (drag up/down = another kit piece)\n"
        "  Right-click a hit        change its articulation\n"
        "  Up/Down                  caret row;  Alt+Up/Down move hits to another piece\n"
        "  Shift+Up/Down            velocity +/- 8;  Ctrl+Shift+Up/Down cycle articulation\n"
        "  Left/Right               cursor by grid (Ctrl = measure, Alt = nudge hits)\n"
        "  Delete, Esc, Ctrl+A, +/-, Space (play from cursor / stop) as in the Tab Editor\n\n"
        "ADK is shown as a small extra drum beside the hi-hat pedal; its exact role in\n"
        "Invasion 2 isn't documented in the note map.";

    using K = PieceKind;
    // Bounds follow the Invasion 2 kit render (drummer's seat), in a 1000 x 560 space.
    d.pieces = {
        {"China Left", "China L", K::China, 14, 62, 181, 105, false, 'X', {{72, "China Left", "C"}, {73, "China Left Choke", "C'"}}},
        {"Crash Far Left", "Crash FL", K::Crash, 124, 38, 262, 76, false, 0, {{58, "Crash Far Left", "X"}, {59, "Crash Far Left Choke", "X'"}}},
        {"Crash Left", "Crash L", K::Crash, 291, 11, 425, 43, true, 'C', {{60, "Crash Left", "X"}, {61, "Crash Left Choke", "X'"}}},
        {"Bell Left", "Bell L", K::Bell, 272, 74, 334, 92, false, 0, {{84, "Bell Left", "B"}, {85, "Bell Left Choke", "B'"}}},
        {"Splash Center", "Splash C", K::Splash, 403, 78, 466, 100, false, 0, {{76, "Splash Center", "S"}, {77, "Splash Center Choke", "S'"}}},
        {"China Center", "China C", K::China, 477, 26, 568, 50, false, 0, {{86, "China Center", "C"}, {87, "China Center Choke", "C'"}}},
        {"Crash Right", "Crash R", K::Crash, 582, 15, 722, 50, true, 'V', {{64, "Crash Right", "X"}, {65, "Crash Right Choke", "X'"}}},
        {"Bell Right", "Bell R", K::Bell, 575, 74, 653, 95, false, 0, {{88, "Bell Right", "B"}, {89, "Bell Right Choke", "B'"}}},
        {"Splash Right", "Splash R", K::Splash, 720, 57, 792, 76, false, 0, {{80, "Splash Right", "S"}, {81, "Splash Right Choke", "S'"}}},
        {"China Right", "China R", K::China, 801, 40, 978, 76, false, 'Z', {{74, "China Right", "C"}, {75, "China Right Choke", "C'"}}},
        {"Crash Far Right", "Crash FR", K::Crash, 682, 69, 830, 110, false, 0, {{66, "Crash Far Right", "X"}, {67, "Crash Far Right Choke", "X'"}}},
        {"X-Hats", "X-Hats", K::XHat, 613, 110, 722, 143, false, 0, {{22, "XHats Closed", "x"}, {25, "XHats Open", "o"}}},
        {"Stack", "Stack", K::Stack, 763, 126, 911, 167, false, 0, {{83, "Stack", "K"}}},
        {"Ride", "Ride", K::Ride, 668, 157, 835, 205, true, 'R', {{68, "Ride", "x"}, {69, "Ride Bell", "B"}}},
        {"Hi-Hat", "Hi-Hat", K::HiHat, 224, 132, 343, 164, true, 'H',
         {{51, "HH Closed Tip", "x"},
          {52, "HH Closed Edge", "X"},
          {49, "HH Tight Tip", "t"},
          {50, "HH Tight Edge", "T"},
          {53, "HH Open 1", "o"},
          {54, "HH Open 2", "o2"},
          {55, "HH Open 3", "O"},
          {56, "HH Pedal Chick", "p"},
          {57, "HH Pedal Ching", "P"}}},
        {"Roto Tom 1", "Roto 1", K::RotoTom, 214, 190, 262, 212, false, 0, {{17, "Roto Tom 1", "o"}}},
        {"Roto Tom 2", "Roto 2", K::RotoTom, 268, 182, 316, 204, false, 0, {{18, "Roto Tom 2", "o"}}},
        {"Roto Tom 3", "Roto 3", K::RotoTom, 322, 174, 370, 196, false, 0, {{19, "Roto Tom 3", "o"}}},
        {"Rack Tom 1", "Rack 1", K::RackTom, 361, 129, 437, 208, true, 'T', {{42, "Rack Tom 1", "o"}}},
        {"Rack Tom 2", "Rack 2", K::RackTom, 439, 124, 520, 200, true, 'Y', {{43, "Rack Tom 2", "o"}}},
        {"Rack Tom 3", "Rack 3", K::RackTom, 528, 129, 625, 219, false, 'U', {{44, "Rack Tom 3", "o"}}},
        {"Floor Tom 1", "Floor 1", K::FloorTom, 549, 229, 668, 382, true, 'F', {{45, "Floor Tom 1", "o"}}},
        {"Floor Tom 2", "Floor 2", K::FloorTom, 606, 272, 758, 448, false, 'G', {{46, "Floor Tom 2", "o"}}},
        {"Floor Tom 3", "Floor 3", K::FloorTom, 665, 322, 859, 534, false, 0, {{47, "Floor Tom 3", "o"}}},
        {"Floor Tom 4", "Floor 4", K::FloorTom, 138, 265, 315, 448, false, 0, {{48, "Floor Tom 4", "o"}}},
        {"Snare", "Snare", K::Snare, 382, 214, 506, 300, true, 'S',
         {{38, "Snare", "o"}, {37, "Side Stick", "x"}, {39, "Snares Off", "n"}}},
        {"ADK", "ADK", K::Aux, 325, 300, 375, 352, false, 0, {{34, "ADK", "o"}}},
        {"Left Kick", "Kick L", K::Kick, 352, 202, 500, 372, true, 'J', {{35, "Left Kick", "o"}}},
        {"Right Kick", "Kick R", K::Kick, 462, 204, 612, 382, true, 'K', {{36, "Right Kick", "o"}}},
    };
    return d;
  }();
  return lib;
}

bool FindDrumNote(const DrumLibrary& lib, int note, int& piece, int& artic) {
  for (int p = 0; p < (int)lib.pieces.size(); ++p)
    for (int a = 0; a < (int)lib.pieces[p].artics.size(); ++a)
      if (lib.pieces[p].artics[a].note == note) {
        piece = p;
        artic = a;
        return true;
      }
  piece = artic = -1;
  return false;
}
