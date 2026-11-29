#include <cstdio>
#include <vector>

#include <string>

#include "../src/library_profile.h"
#include "../src/tab_model.h"

static int g_fail = 0;
#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);    \
      ++g_fail;                                                   \
    }                                                             \
  } while (0)

static TabNote N(double qn, int pitch, int chan = 0) {
  TabNote n;
  n.startQN = qn;
  n.endQN = qn + 1;
  n.pitch = pitch;
  n.chan = chan;
  return n;
}

int main() {
  const Tuning& std6 = TuningPresets()[0];

  CHECK(PitchName(60) == "C4");
  CHECK(PitchName(40) == "E2");
  CHECK(PitchName(66) == "F#4");

  {  // Open E major chord, no channel info -> guessed onto the standard shape
    std::vector<TabNote> v = {N(0, 40), N(0, 47), N(0, 52), N(0, 56), N(0, 59), N(0, 64)};
    AssignStrings(v, std6, 24, false);
    const int strings[] = {5, 4, 3, 2, 1, 0};
    const int frets[] = {0, 2, 2, 1, 0, 0};
    for (int i = 0; i < 6; ++i) {
      CHECK(v[i].playable);
      CHECK(!v[i].assigned);
      CHECK(v[i].string == strings[i]);
      CHECK(v[i].fret == frets[i]);
    }
  }

  {  // Channel = string is honoured: E4 on channel 2 (B string) -> fret 5
    std::vector<TabNote> v = {N(0, 64, 1)};
    AssignStrings(v, std6, 24, true);
    CHECK(v[0].assigned && v[0].string == 1 && v[0].fret == 5);
  }

  {  // Channel that cannot hold the pitch falls back to a guess
    std::vector<TabNote> v = {N(0, 40, 0)};  // E2 on high E string is impossible
    AssignStrings(v, std6, 24, true);
    CHECK(!v[0].assigned && v[0].playable && v[0].string == 5 && v[0].fret == 0);
  }

  {  // Out of range note is flagged unplayable
    std::vector<TabNote> v = {N(0, 30)};
    AssignStrings(v, std6, 24, false);
    CHECK(!v[0].playable);
  }

  {  // Two notes in a chord never share a guessed string
    std::vector<TabNote> v = {N(0, 64), N(0, 64)};
    AssignStrings(v, std6, 24, false);
    CHECK(v[0].string != v[1].string);
  }

  {  // Shreddage 3 Hydra profile
    const LibraryProfile& lib = ActiveLibrary();
    const Tuning& hydra = TuningPresets()[lib.defaultTuning];
    CHECK(hydra.name.find("Hydra") != std::string::npos);
    CHECK(hydra.pitches.size() == 8);
    CHECK(hydra.pitches.back() == lib.playableLow);  // low E1 = MIDI 28
    for (int p : hydra.pitches) CHECK(!IsKeyswitchNote(lib, p));
    // Every keyswitch is outside the playable range and appears once.
    std::vector<int> seen(128, 0);
    for (const auto& g : lib.groups)
      for (const auto& k : g.keys) {
        CHECK(k.note >= 0 && k.note <= 127);
        CHECK(IsKeyswitchNote(lib, k.note));
        CHECK(seen[k.note]++ == 0);
      }
    int grp = -1;
    CHECK(FindKeyswitch(lib, 12, &grp) && grp == 0);         // Sustain
    CHECK(FindKeyswitch(lib, lib.handPositionNote) != nullptr);
    CHECK(FindKeyswitch(lib, 50) == nullptr);
  }

  if (g_fail == 0) std::printf("All tests passed\n");
  return g_fail ? 1 : 0;
}
