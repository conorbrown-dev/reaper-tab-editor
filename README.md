# REAPER Tab Editor

A native REAPER extension (C++, Win32/GDI) that shows a MIDI take as guitar/bass tablature with a horizontal fretboard above it, and lets you edit it.

**Set up for Impact Soundworks Shreddage 3 Hydra.** The window title, the red Hydra button and the right-click **Library** menu all name it. The default tuning is Hydra's 8-string drop E (E1 B1 E2 A2 D3 G3 B3 E4). Notes outside Hydra's playable range (MIDI 28–81) are treated as keyswitches. The keyswitch buttons insert Hydra's articulations, strums, Force String, Hand Position, and picking and fretting modes. Profiles for other libraries can be added later in `src/library_profile.cpp`.

### Using it with Hydra
1. In Kontakt, set the Hydra instrument's MIDI input to **Omni**.
2. In Hydra's **Advanced** tab, turn on **MIDI Guitar Mode**. Hydra then reads the string from the MIDI channel (channel 1 is the highest string), which is how the tab stores strings. Every note plays on the string shown in the tab.
3. Click a keyswitch button to insert that keyswitch on channel 1, just before the selected notes or at the edit cursor. Keyswitches appear as coloured chips in the **KS** lane above the tab. Drag a chip to move it, or press Delete to remove it.
   - **Hand Pos:** uses the lowest fret of the selected notes as its velocity. Hydra treats this velocity as the fret. Change it with Shift+Up/Down.
   - **Mute Str / Choke Str:** these are held across the selected notes.

## Build and install

You need Visual Studio Build Tools with "Desktop development with C++" and CMake.

```powershell
.\build.ps1            # build + run tests
.\build.ps1 -Install   # also copy reaper_tabeditor.dll to %APPDATA%\REAPER\UserPlugins (REAPER must be closed)
```

Start REAPER, then run **Extensions > Tab Editor** or the action **Tab Editor: Show/hide tab editor**. The action is in the Main and MIDI Editor sections, so you can bind it to a key in either.

## How it works

- It follows the take in the active MIDI editor. Otherwise it uses the selected MIDI item.
- **Strings are stored as MIDI channels.** Channel 1 is the top tab line (high E on guitar), channel 2 is the next, and so on. Notes whose channel doesn't give a valid string are placed automatically and drawn in **blue**. Press **A** to write those guesses into the channels. Notes that don't fit the instrument show as a red **?**.
- Selection is shared with the piano roll, and every edit creates a normal REAPER undo point.
- Settings are stored per user through REAPER ExtState: tuning, fret count, docking, zoom and the other toggles. Right-click the window to change them.

Right-click the window and choose **Help / shortcuts** for the full key and mouse reference. In short:
- **Fretboard:** click to place a note at the edit cursor. Shift+click also advances the cursor.
- **Tab:** type fret numbers on the caret string (two quick digits enter 10–24).
- **Moving notes:** drag to move, drag up or down to change string at the same pitch, and drag the end of a note to change its length.
- **Alt+Up/Down:** change string at the same pitch.
- **Shift+Up/Down:** move up or down one fret.
- **Shift+Left/Right:** shorten or lengthen the selected notes by one grid step. You can also drag the end of the sustain line, or the right edge of the number for short notes.
- **Space:** plays from the caret (REAPER's edit cursor), or stops playback.
- **Clicking a note** selects it and moves the edit cursor and caret onto it.

Note preview uses REAPER's virtual MIDI keyboard input. Arm a track that has that input and monitoring on to hear it.

## Code layout

| File | Purpose |
|---|---|
| `src/main.cpp` | Plugin entry, action/menu/accelerator registration |
| `src/reaper_api.*` | Minimal hand-written subset of the REAPER SDK, resolved by name at load |
| `src/tab_model.*` | Tunings and string/fret assignment (no REAPER dependency; unit-tested) |
| `src/library_profile.*` | Sample-library profiles: Shreddage 3 Hydra keyswitches, playable range, setup tips |
| `src/tab_window.cpp` | The window: drawing, mouse/keyboard editing, docking |
| `tests/test_model.cpp` | Tests for the assignment logic |

## Limitations

- Windows only. A macOS/Linux port would go through SWELL.
- It shows one take at a time and ignores other takes open in the same MIDI editor.
- There are no tab techniques yet (bends, slides, hammer-ons and so on). These could be stored as MIDI text events or notation events.
- Docking uses `DockWindowAddEx` with a plain child window. This hasn't been tested in every docker configuration.
