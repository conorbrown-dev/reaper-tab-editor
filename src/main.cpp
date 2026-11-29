// REAPER extension entry point: registers the Tab Editor and Drum Editor
// actions, menu entries and keyboard hook, and reopens windows that were open
// last session.
#include <cstring>
#include <string>

#include "drum_window.h"
#include "reaper_api.h"
#include "tab_window.h"

namespace {

reaper_plugin_info_t* g_rec = nullptr;
int g_cmdTab = 0, g_cmdTabMidi = 0;
int g_cmdDrum = 0, g_cmdDrumMidi = 0;

custom_action_register_t g_actTab = {0, "TABEDITOR_TOGGLE", "Tab Editor: Show/hide tab editor", nullptr};
custom_action_register_t g_actTabMidi = {32060, "TABEDITOR_TOGGLE_ME", "Tab Editor: Show/hide tab editor", nullptr};
custom_action_register_t g_actDrum = {0, "DRUMEDITOR_TOGGLE", "Drum Editor: Show/hide drum editor (Invasion 2)", nullptr};
custom_action_register_t g_actDrumMidi = {32060, "DRUMEDITOR_TOGGLE_ME", "Drum Editor: Show/hide drum editor (Invasion 2)",
                                          nullptr};

bool IsTab(int cmd) { return cmd != 0 && (cmd == g_cmdTab || cmd == g_cmdTabMidi); }
bool IsDrum(int cmd) { return cmd != 0 && (cmd == g_cmdDrum || cmd == g_cmdDrumMidi); }

bool HookCommand2(KbdSectionInfo*, int cmd, int, int, int, HWND) {
  if (IsTab(cmd)) {
    TabEditor_Toggle();
    return true;
  }
  if (IsDrum(cmd)) {
    DrumEditor_Toggle();
    return true;
  }
  return false;
}

int ToggleAction(int cmd) {
  if (IsTab(cmd)) return TabEditor_IsOpen() ? 1 : 0;
  if (IsDrum(cmd)) return DrumEditor_IsOpen() ? 1 : 0;
  return -1;
}

void MenuHook(const char* menuid, HMENU menu, int flag) {
  if (flag != 0 || !menuid || strcmp(menuid, "Main extensions")) return;
  if (g_cmdTab) AppendMenuA(menu, MF_STRING, g_cmdTab, "Tab Editor (Shreddage 3 Hydra)");
  if (g_cmdDrum) AppendMenuA(menu, MF_STRING, g_cmdDrum, "Drum Editor (Invasion 2)");
}

int TranslateAccel(MSG* msg, accelerator_register_t*) {
  if (int r = TabEditor_TranslateAccel(msg)) return r;
  return DrumEditor_TranslateAccel(msg);
}
accelerator_register_t g_accel = {TranslateAccel, true, nullptr};

// Runs once on REAPER's main thread after startup to restore the windows.
void StartupTimer() {
  g_rec->Register("-timer", (void*)StartupTimer);
  if (TabEditor_WasOpenLastSession()) TabEditor_Open();
  if (DrumEditor_WasOpenLastSession()) DrumEditor_Open();
}

}  // namespace

extern "C" __declspec(dllexport) int ReaperPluginEntry(HINSTANCE hInstance, reaper_plugin_info_t* rec) {
  if (!rec) {  // unloading
    TabEditor_Shutdown();
    DrumEditor_Shutdown();
    if (g_rec) {
      g_rec->Register("-accelerator", &g_accel);
      g_rec->Register("-hookcustommenu", (void*)MenuHook);
      g_rec->Register("-toggleaction", (void*)ToggleAction);
      g_rec->Register("-hookcommand2", (void*)HookCommand2);
    }
    return 0;
  }
  if (rec->caller_version != REAPER_PLUGIN_VERSION || !rec->GetFunc || !rec->Register) return 0;

  std::string missing;
  if (!LoadReaperApi(rec, missing)) {
    MessageBoxA(rec->hwnd_main, ("Tab Editor needs a newer REAPER. Missing API functions:\n" + missing).c_str(),
                "Tab Editor", MB_OK | MB_ICONWARNING);
    return 0;
  }
  g_rec = rec;

  g_cmdTab = rec->Register("custom_action", &g_actTab);
  g_cmdTabMidi = rec->Register("custom_action", &g_actTabMidi);
  g_cmdDrum = rec->Register("custom_action", &g_actDrum);
  g_cmdDrumMidi = rec->Register("custom_action", &g_actDrumMidi);
  rec->Register("hookcommand2", (void*)HookCommand2);
  rec->Register("toggleaction", (void*)ToggleAction);
  rec->Register("hookcustommenu", (void*)MenuHook);
  rec->Register("accelerator", &g_accel);
  AddExtensionsMainMenu();

  TabEditor_Init(hInstance, rec->hwnd_main, g_cmdTab);
  DrumEditor_Init(hInstance, rec->hwnd_main, g_cmdDrum);
  rec->Register("timer", (void*)StartupTimer);
  return 1;
}
