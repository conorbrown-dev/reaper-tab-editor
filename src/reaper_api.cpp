#include "reaper_api.h"

#define TABEDITOR_DEFINE_FN(ret, name, args) ret(*name) args = nullptr;
TABEDITOR_API_FUNCS(TABEDITOR_DEFINE_FN)
#undef TABEDITOR_DEFINE_FN

bool LoadReaperApi(reaper_plugin_info_t* rec, std::string& missing) {
  missing.clear();
#define TABEDITOR_LOAD_FN(ret, name, args)        \
  *(void**)&name = rec->GetFunc(#name);           \
  if (!name) {                                    \
    missing += #name;                             \
    missing += ' ';                               \
  }
  TABEDITOR_API_FUNCS(TABEDITOR_LOAD_FN)
#undef TABEDITOR_LOAD_FN
  return missing.empty();
}
