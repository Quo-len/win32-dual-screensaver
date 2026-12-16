#pragma once
#include "SettingItem.h"

// The "Transparent" checkbox for savers that draw on black and can also run over the desktop.
// Pass the same bool to REGISTER_SCREENSAVER as its transparentOption.
SettingItem TransparentSetting(const wchar_t* key, bool* value);
