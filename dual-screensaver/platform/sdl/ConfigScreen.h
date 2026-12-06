#pragma once

// Settings window for the SDL app: picks the modes and edits the settings of the chosen savers,
// built from the same SettingItem lists as the Win32 dialog. Saves with SaveSettings().
// SDL must be initialized. Returns 0.
int RunConfigScreen();
