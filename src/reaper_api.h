// Minimal subset of the REAPER extension SDK (reaper_plugin.h /
// reaper_plugin_functions.h) covering only what this extension uses.
// Functions are resolved by name at load time via rec->GetFunc().
// To switch to the official SDK later, include its headers instead and
// replace LoadReaperApi() with REAPERAPI_LoadAPI().
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>

class ReaProject;
class MediaItem;
class MediaItem_Take;
struct KbdSectionInfo;

#define REAPER_PLUGIN_VERSION 0x20E

struct reaper_plugin_info_t {
  int caller_version;
  HWND hwnd_main;
  int (*Register)(const char* name, void* infostruct);
  void* (*GetFunc)(const char* name);
};

struct custom_action_register_t {
  int uniqueSectionId;  // 0 = main, 32060 = MIDI editor
  const char* idStr;
  const char* name;
  void* extra;
};

struct accelerator_register_t {
  // return 0 = not ours, 1 = eat, -1 = pass to the focused window untranslated
  int (*translateAccel)(MSG* msg, accelerator_register_t* ctx);
  bool isLocal;
  void* user;
};

#define TABEDITOR_API_FUNCS(X)                                                                    \
  X(HWND, MIDIEditor_GetActive, ())                                                               \
  X(MediaItem_Take*, MIDIEditor_GetTake, (HWND midieditor))                                       \
  X(int, MIDI_CountEvts, (MediaItem_Take * take, int* notecnt, int* ccevtcnt, int* textsyxcnt))   \
  X(bool, MIDI_GetNote,                                                                           \
    (MediaItem_Take * take, int noteidx, bool* selected, bool* muted, double* startppq,          \
     double* endppq, int* chan, int* pitch, int* vel))                                            \
  X(bool, MIDI_SetNote,                                                                           \
    (MediaItem_Take * take, int noteidx, const bool* selected, const bool* muted,                \
     const double* startppq, const double* endppq, const int* chan, const int* pitch,            \
     const int* vel, const bool* noSort))                                                         \
  X(bool, MIDI_InsertNote,                                                                        \
    (MediaItem_Take * take, bool selected, bool muted, double startppq, double endppq, int chan, \
     int pitch, int vel, const bool* noSort))                                                     \
  X(bool, MIDI_DeleteNote, (MediaItem_Take * take, int noteidx))                                  \
  X(void, MIDI_SelectAll, (MediaItem_Take * take, bool select))                                   \
  X(void, MIDI_Sort, (MediaItem_Take * take))                                                     \
  X(bool, MIDI_GetHash, (MediaItem_Take * take, bool notesonly, char* hash, int hash_sz))         \
  X(double, MIDI_GetGrid, (MediaItem_Take * take, double* swing, double* noteLen))                \
  X(double, MIDI_GetProjQNFromPPQPos, (MediaItem_Take * take, double ppqpos))                     \
  X(double, MIDI_GetPPQPosFromProjQN, (MediaItem_Take * take, double projqn))                     \
  X(double, TimeMap2_timeToQN, (ReaProject * proj, double tpos))                                  \
  X(double, TimeMap2_QNToTime, (ReaProject * proj, double qn))                                    \
  X(double, TimeMap2_timeToBeats,                                                                 \
    (ReaProject * proj, double tpos, int* measures, int* cml, double* fullbeats, int* cdenom))    \
  X(int, TimeMap_QNToMeasures, (ReaProject * proj, double qn, double* qnStart, double* qnEnd))    \
  X(void, TimeMap_GetTimeSigAtTime,                                                               \
    (ReaProject * proj, double time, int* num, int* denom, double* tempo))                        \
  X(int, GetPlayState, ())                                                                        \
  X(double, GetPlayPosition2, ())                                                                 \
  X(double, GetCursorPosition, ())                                                                \
  X(void, SetEditCurPos, (double time, bool moveview, bool seekplay))                             \
  X(MediaItem*, GetSelectedMediaItem, (ReaProject * proj, int selitem))                           \
  X(MediaItem_Take*, GetActiveTake, (MediaItem * item))                                           \
  X(bool, TakeIsMIDI, (MediaItem_Take * take))                                                    \
  X(MediaItem*, GetMediaItemTake_Item, (MediaItem_Take * take))                                   \
  X(double, GetMediaItemInfo_Value, (MediaItem * item, const char* parmname))                     \
  X(const char*, GetTakeName, (MediaItem_Take * take))                                            \
  X(bool, ValidatePtr2, (ReaProject * proj, void* pointer, const char* ctypename))                \
  X(void, Undo_OnStateChange_Item, (ReaProject * proj, const char* name, MediaItem* item))        \
  X(void, UpdateItemInProject, (MediaItem * item))                                                \
  X(void, Main_OnCommand, (int command, int flag))                                                \
  X(void, StuffMIDIMessage, (int mode, int msg1, int msg2, int msg3))                             \
  X(const char*, GetExtState, (const char* section, const char* key))                             \
  X(void, SetExtState, (const char* section, const char* key, const char* value, bool persist))   \
  X(void, DockWindowAddEx, (HWND hwnd, const char* name, const char* identstr, bool allowShow))   \
  X(void, DockWindowRemove, (HWND hwnd))                                                          \
  X(void, DockWindowActivate, (HWND hwnd))                                                        \
  X(bool, AddExtensionsMainMenu, ())                                                              \
  X(void, RefreshToolbar2, (int section_id, int command_id))

#define TABEDITOR_DECLARE_FN(ret, name, args) extern ret(*name) args;
TABEDITOR_API_FUNCS(TABEDITOR_DECLARE_FN)
#undef TABEDITOR_DECLARE_FN

// Resolves every function above. Returns false and lists missing names on failure.
bool LoadReaperApi(reaper_plugin_info_t* rec, std::string& missing);
