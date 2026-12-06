// Forced-included into the portable-code check on Windows: it makes <windows.h> expand to
// nothing, so any Win32 type or call left in portable code fails to compile.
#pragma once
#define _INC_WINDOWS
#define _WINDOWS_
