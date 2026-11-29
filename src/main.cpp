// REAPER extension entry point: registers the "Tab Editor" actions, menu entry
// and keyboard hook, and reopens the window if it was open last session.
#include <cstring>
#include <string>

#include "reaper_api.h"
#include "tab_window.h"

namespace {

reaper_plugin_info_t* g_rec = nullptr;
int g_cmdMain = 0;
int g_cmdMidi = 0;

custom_action_register_t g_actMain = {0, "TABEDITOR_TOGGLE", "Tab Editor: Show/hide tab editor", nullptr};
custom_action_register_t g_actMidi = {32060, "TABEDITOR_TOGGLE_ME", "Tab Editor: Show/hide tab editor", nullptr};

bool HookCommand2(KbdSectionInfo*, int cmd, int, int, int, HWND) {
  if (cmd != 0 && (cmd == g_cmdMain || cmd == g_cmdMidi)) {
    TabEditor_Toggle();
    return true;
  }
  return false;
}

int ToggleAction(int cmd) {
  if (cmd != 0 && (cmd == g_cmdMain || cmd == g_cmdMidi)) return TabEditor_IsOpen() ? 1 : 0;
  return -1;
}

void MenuHook(const char* menuid, HMENU menu, int flag) {
  if (flag == 0 && menuid && !strcmp(menuid, "Main extensions") && g_cmdMain)
    AppendMenuA(menu, MF_STRING, g_cmdMain, "Tab Editor");
}

int TranslateAccel(MSG* msg, accelerator_register_t*) { return TabEditor_TranslateAccel(msg); }
accelerator_register_t g_accel = {TranslateAccel, true, nullptr};

// Runs once on REAPER's main thread after startup to restore the window.
void StartupTimer() {
  g_rec->Register("-timer", (void*)StartupTimer);
  if (TabEditor_WasOpenLastSession()) TabEditor_Open();
}

}  // namespace

extern "C" __declspec(dllexport) int ReaperPluginEntry(HINSTANCE hInstance, reaper_plugin_info_t* rec) {
  if (!rec) {  // unloading
    TabEditor_Shutdown();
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

  g_cmdMain = rec->Register("custom_action", &g_actMain);
  g_cmdMidi = rec->Register("custom_action", &g_actMidi);
  rec->Register("hookcommand2", (void*)HookCommand2);
  rec->Register("toggleaction", (void*)ToggleAction);
  rec->Register("hookcustommenu", (void*)MenuHook);
  rec->Register("accelerator", &g_accel);
  AddExtensionsMainMenu();

  TabEditor_Init(hInstance, rec->hwnd_main, g_cmdMain);
  rec->Register("timer", (void*)StartupTimer);
  return 1;
}
