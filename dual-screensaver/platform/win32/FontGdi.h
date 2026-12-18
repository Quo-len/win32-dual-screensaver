#pragma once
#include <windows.h>
#include "Font.h"

// The GDI font a FontSpec stands for. The caller deletes it with DeleteObject.
HFONT CreateGdiFont(const FontSpec& spec);

// The average character cell of `font` as GDI measures it on `dc`. Returns false, leaving the
// outputs untouched, when there is no font or the metrics are empty.
bool GdiCellSize(HDC dc, HFONT font, int& cellW, int& cellH);
