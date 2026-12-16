#include "TransparentSetting.h"

SettingItem TransparentSetting(const wchar_t* key, bool* value) {
    return { key, L"Transparent", SettingType::Bool, value, 0.0, 0, 1, 0,
        L"Draw over the desktop: black parts of the screen become see-through." };
}
