#pragma once

// Settings window for the SDL app, laid out and behaving like the Win32 one: saver list and
// random pool, live preview, display assignment and every saver's settings. Saves with
// SaveSettings(). SDL must be initialized. Returns 0, or 1 when no window can be made.
int RunConfigScreen();
