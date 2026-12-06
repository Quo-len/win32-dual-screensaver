#pragma once
#include <windows.h>
#include "Font.h"

// The GDI font a FontSpec stands for. The caller deletes it with DeleteObject.
HFONT CreateGdiFont(const FontSpec& spec);
