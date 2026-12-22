#include "ui/i18n.h"

const char* tr(Language lang, StringId id) {
  static const char* const table[kStrCount][kLanguageCount] = {
#define X(id, en, fr) {en, fr},
      JELLYPS3_STRINGS(X)
#undef X
  };
  return table[id][lang];
}
