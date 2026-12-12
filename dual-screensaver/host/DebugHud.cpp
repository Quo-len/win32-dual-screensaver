#include "Host.h"
#include "HostScreen.h"
#include "Settings.h"
#include "utils/SystemMetrics.h"
#include <cstdio>
#include <cstring>

void DrawDebugHUD(HDC hdc, HostScreen* data, int width, int height, int mode)
{
	const int boxW = 310;
	const int boxH = 158;
	const int boxX = width - boxW - 20;
	const int boxY = 20;

	// Background card (cached GDI objects)
	if (!data->hudBgBrush) data->hudBgBrush = CreateSolidBrush(RGB(15, 20, 28));
	if (!data->hudBorderPen) data->hudBorderPen = CreatePen(PS_SOLID, 1, RGB(55, 75, 110));
	if (!data->hudFont) {
		data->hudFont = CreateFontA(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
			FIXED_PITCH | FF_MODERN, "Consolas");
	}
	HGDIOBJ oldBrush = SelectObject(hdc, data->hudBgBrush);
	HGDIOBJ oldPen = SelectObject(hdc, data->hudBorderPen);
	RoundRect(hdc, boxX, boxY, boxX + boxW, boxY + boxH, 8, 8);
	SelectObject(hdc, oldBrush);
	SelectObject(hdc, oldPen);

	HGDIOBJ oldFont = SelectObject(hdc, data->hudFont);
	SetBkMode(hdc, TRANSPARENT);

	// One text line per call, 20 px apart.
	int y = boxY + 10;
	auto line = [&](COLORREF color, const char* text) {
		SetTextColor(hdc, color);
		TextOutA(hdc, boxX + 12, y, text, static_cast<int>(strlen(text)));
		y += 20;
	};

	const ProcessMetrics pm = SystemMetrics::GetCurrentMetrics();
	const double avgMs = data->avgRenderTimeMs;
	const double maxFps = (avgMs > 0.001) ? (1000.0 / avgMs) : 9999.0;
	const COLORREF perfColor = (avgMs > 16.67) ? RGB(255, 90, 90) : (avgMs > 8.0 ? RGB(255, 180, 50) : RGB(80, 230, 120));
	char modeName[64];
	WideCharToMultiByte(CP_UTF8, 0, g_modeNames[mode], -1, modeName, sizeof(modeName), NULL, NULL);

	char buf[128];
	line(RGB(255, 205, 50), "[F5] PERFORMANCE HUD");
	sprintf_s(buf, "Mode: %s (#%02d)", modeName, mode);
	line(RGB(220, 230, 245), buf);
	sprintf_s(buf, "Render: %.2f ms (Avg: %.2f ms)", data->lastRenderTimeMs, avgMs);
	line(perfColor, buf);
	sprintf_s(buf, "FPS: %.0f / 30 (Max: %.0f)", data->currentFps, maxFps);
	line(RGB(180, 200, 220), buf);
	sprintf_s(buf, "CPU: %.1f%% | RAM: %.1f MB", pm.cpuPercent, pm.ramMB);
	line(RGB(130, 210, 255), buf);
	sprintf_s(buf, "GPU: ~0%% (GDI) | VRAM: %.1f MB", pm.vramMB);
	line(RGB(180, 160, 255), buf);
	sprintf_s(buf, "GDI: %lu objs | Res: %dx%d", pm.gdiHandles, width, height);
	line(RGB(140, 170, 200), buf);

	SelectObject(hdc, oldFont);
}
