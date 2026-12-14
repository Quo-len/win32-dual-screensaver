// What both settings windows rely on: value helpers, the Cancel snapshot and the sidebar rows.
#include "ScreensaverRegistry.h"
#include "Settings.h"
#include "settings/SettingsModel.h"
#include <cmath>
#include <cstdio>
#include <iterator>
#include <vector>

using namespace config;

static int failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

static int g_Count = 10;
static float g_Speed = 1.5f;
static bool g_Trails = true;
static int g_Theme = 1;
static const wchar_t* const kThemes[] = { L"Classic", L"Neon", L"Amber" };

static const SettingItem kCount = { L"TestCount", L"Count:", SettingType::Int, &g_Count, 10, 1, 100, 0 };
static const SettingItem kSpeed = { L"TestSpeed", L"Speed: ", SettingType::Float, &g_Speed, 1.5, 0.5, 5.0, 2 };
static const SettingItem kTrails = { L"TestTrails", L"Trails", SettingType::Bool, &g_Trails, 1, 0, 1, 0 };
static const SettingItem kTheme = { L"TestTheme", L"Theme:", SettingType::Int, &g_Theme, 1, 0, 2, 0, nullptr, kThemes, 3 };

static void Noop(const RenderContext&) {}

// Catalog codes put these in Simulations and Math; the unknown code lands in Retro.
// REGISTER_SCREENSAVER allows one saver per file, so the fakes use the registrar directly.
static ScreensaverRegistrar s_matrix(ScreensaverDef{ 0, L"Fake Matrix", "matrix", {}, Noop, { kCount, kSpeed } });
static ScreensaverRegistrar s_unknown(ScreensaverDef{ 1, L"Fake Unknown", "no-such-saver", {}, Noop, { kTrails, kTheme } });
static ScreensaverRegistrar s_donut(ScreensaverDef{ 2, L"Fake Donut", "donut", {}, Noop, {} });
static ScreensaverRegistrar s_gol(ScreensaverDef{ 3, L"Fake Gol", "gol", {}, Noop, {} });

static void TestValues() {
    SetValue(kCount, 2.6);
    Check(g_Count == 3, "int values round to the nearest whole number");
    SetValue(kCount, 500);
    Check(g_Count == 100, "values above the maximum clamp to it");
    SetValue(kCount, -4);
    Check(g_Count == 1, "values below the minimum clamp to it");

    SetValue(kSpeed, 2.3456);
    Check(g_Speed == 2.35f, "float values round to their precision");
    Check(FormatValue(kSpeed) == L"2.35", "floats format with their precision");
    Check(GetValue(kSpeed) == static_cast<double>(2.35f), "GetValue reads the float back");
    Check(std::fabs(StepOf(kSpeed) - 0.01) < 1e-12 && StepOf(kCount) == 1.0, "step is one unit of the last shown digit");

    SetValue(kTrails, 0.0);
    Check(!g_Trails && GetValue(kTrails) == 0.0, "bool values switch off at zero");
    SetValue(kTrails, 0.4);
    Check(g_Trails && GetValue(kTrails) == 1.0, "any other bool value switches on");

    g_Theme = 2;
    Check(FormatDisplayValue(kTheme) == L"Amber", "choices show their names");
    g_Theme = 7;
    Check(FormatDisplayValue(kTheme) == L"7", "a value outside the choices shows the number");
    Check(DisplayLabel(kSpeed) == L"Speed" && DisplayLabel(kTrails) == L"Trails", "labels lose the trailing colon");
}

static void TestCategories() {
    Check(CategoryOf(*ScreensaverRegistry::GetById(0)) == CatSimulations, "catalog code sets the category");
    Check(CategoryOf(*ScreensaverRegistry::GetById(2)) == CatMath, "math saver from the catalog");
    Check(CategoryOf(*ScreensaverRegistry::GetById(1)) == CatRetro, "savers missing from the catalog count as retro");
    Check(FindSaverInfo(*ScreensaverRegistry::GetById(1)) == nullptr, "no catalog entry for an unknown code");
}

static void TestSnapshot() {
    g_ModePrimary = 0;
    g_ModeSecondary = 2;
    g_RandomMode = 1;
    g_RandomPool = 0b1011;
    g_Count = 40;
    g_Speed = 3.0f;
    g_Trails = false;
    g_Theme = 0;
    const Snapshot saved = Snapshot::Capture();
    Check(saved.Matches(Snapshot::Capture()), "a fresh snapshot matches");

    g_ModePrimary = 3;
    g_RandomPool = 0;
    SetValue(kCount, 77);
    SetValue(kSpeed, 4.25);
    SetValue(kTrails, 1);
    SetValue(kTheme, 2);
    Check(!saved.Matches(Snapshot::Capture()), "edits make the snapshot differ (unsaved changes)");

    saved.Restore();
    Check(g_ModePrimary == 0 && g_ModeSecondary == 2 && g_RandomMode == 1 && g_RandomPool == 0b1011,
          "Cancel restores the monitor assignments and the random pool");
    Check(g_Count == 40 && g_Speed == 3.0f && !g_Trails && g_Theme == 0, "Cancel restores every setting");
    Check(saved.Matches(Snapshot::Capture()), "after Cancel nothing is unsaved");
}

static void TestRows() {
    std::vector<ListRow> rows(3);
    const int height = BuildSaverRows(rows, 30, 40);
    // Simulations: header, matrix (0), gol (3); Math: header, donut (2); Retro: header, unknown (1).
    struct Want { bool header; int category; int id; };
    const Want want[] = {
        { true, CatSimulations, -1 }, { false, CatSimulations, 0 }, { false, CatSimulations, 3 },
        { true, CatMath, -1 }, { false, CatMath, 2 },
        { true, CatRetro, -1 }, { false, CatRetro, 1 },
    };
    Check(rows.size() == std::size(want), "one header per non-empty category plus one row per saver");
    int y = 0;
    for (size_t i = 0; i < rows.size() && i < std::size(want); ++i) {
        const int h = want[i].header ? 30 : 40;
        Check(rows[i].isHeader == want[i].header && rows[i].category == want[i].category && rows[i].id == want[i].id,
              "rows follow category order, savers in id order");
        Check(rows[i].y == y && rows[i].h == h, "rows stack without gaps");
        y += h;
    }
    Check(height == y, "returns the height of the whole list");
}

int main() {
    TestValues();
    TestCategories();
    TestSnapshot();
    TestRows();
    if (failures == 0) std::printf("settings model: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
