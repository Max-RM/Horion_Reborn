#include "i18n.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

bool uiRussian() {
    static int cached = -1;
    if (cached < 0) {
        LANGID id = GetUserDefaultUILanguage();
        cached = PRIMARYLANGID(id) == LANG_RUSSIAN ? 1 : 0;
    }
    return cached == 1;
}

const wchar_t* trw(const wchar_t* en, const wchar_t* ru) { return uiRussian() ? ru : en; }

const char* tr(const char* en, const char* ru) { return uiRussian() ? ru : en; }
