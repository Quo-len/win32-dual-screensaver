#include "ScreensaverRegistry.h"
#include <cstdio>
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "Settings.h"
#include "../settings/SortSettings.h"
#include <vector>
#include <algorithm>
#include "Random.h"

namespace RandomSortLegacy {

struct SortStateLegacy {
    std::vector<int> sortArray;
    int sortState = 0;
    int sortAlgo = 0;
    int sortI = 0, sortJ = 0, sortMin = 0;
    bool sortFlag = false;
    int sortSweepIdx = 0;
    int sortWait = 0;
    int sortRed1 = -1, sortRed2 = -1;
    char sortAlgoName[32] = { 0 };
    GlyphAtlas atlas;
    FontSpec atlasFont;
    int sortSubState = 0;
    std::vector<int> sortStack;
    std::vector<int> sortOutput;
    int sortGap = 0;
    int sortCurrSize = 1;
    int sortLeftStart = 0;
    int sortExp = 1;
    long long sortComparisons = 0;
    long long sortSwaps = 0;
};

void RenderRandomSortLegacy(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& state = data->GetCustomState<SortStateLegacy>(33);
    int numItems = g_SortItemCount;
    if (numItems < 10) numItems = 10;
    if (numItems > 200) numItems = 200;

    if (state.sortArray.size() != (size_t)numItems || state.sortState == 0) {
        state.sortArray.clear();
        for (int i = 1; i <= numItems; i++) state.sortArray.push_back(i);
        for (int i = numItems - 1; i > 0; i--) {
            int j = Rand() % (i + 1);
            std::swap(state.sortArray[i], state.sortArray[j]);
        }
        state.sortState = 1;
        state.sortAlgo = Rand() % 9;
        state.sortI = 0; state.sortJ = 0; state.sortMin = 0; state.sortFlag = false;
        state.sortRed1 = -1; state.sortRed2 = -1;
        state.sortSubState = 0; state.sortStack.clear(); state.sortOutput.clear();
        state.sortComparisons = 0; state.sortSwaps = 0;

        if (state.sortAlgo == 0) snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Bubble Sort");
        else if (state.sortAlgo == 1) { snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Selection Sort"); state.sortJ = 1; }
        else if (state.sortAlgo == 2) { snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Insertion Sort"); state.sortI = 1; state.sortJ = 1; }
        else if (state.sortAlgo == 3) { snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Odd-Even Sort"); }
        else if (state.sortAlgo == 4) { snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Shell Sort"); state.sortGap = numItems / 2; state.sortI = state.sortGap; state.sortJ = state.sortGap; }
        else if (state.sortAlgo == 5) { snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Quick Sort"); state.sortStack.push_back(0); state.sortStack.push_back(numItems - 1); }
        else if (state.sortAlgo == 6) { snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Merge Sort (In-Place)"); state.sortCurrSize = 1; state.sortLeftStart = 0; }
        else if (state.sortAlgo == 7) { snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Heap Sort"); state.sortI = numItems / 2 - 1; }
        else if (state.sortAlgo == 8) { snprintf(state.sortAlgoName, sizeof(state.sortAlgoName), "%s", "Radix Sort (LSD)"); state.sortExp = 1; state.sortMin = numItems; }
    }

    int stepsPerFrame = (state.sortAlgo == 2 || state.sortAlgo == 6) ? 1 : 4;

    if (state.sortState == 1) {
        for (int step = 0; step < stepsPerFrame && state.sortState == 1; step++) {
            state.sortRed1 = -1; state.sortRed2 = -1;

            if (state.sortAlgo == 0) {
                if (state.sortI < numItems - 1) {
                    if (state.sortJ < numItems - state.sortI - 1) {
                        state.sortRed1 = state.sortJ; state.sortRed2 = state.sortJ + 1;
                        state.sortComparisons++;
                        if (state.sortArray[state.sortJ] > state.sortArray[state.sortJ + 1]) {
                            std::swap(state.sortArray[state.sortJ], state.sortArray[state.sortJ + 1]);
                            state.sortSwaps++;
                        }
                        state.sortJ++;
                    }
                    else { state.sortJ = 0; state.sortI++; }
                }
                else { state.sortState = 2; state.sortSweepIdx = 0; }
            }
            else if (state.sortAlgo == 1) {
                if (state.sortI < numItems - 1) {
                    if (state.sortJ < numItems) {
                        state.sortRed1 = state.sortJ; state.sortRed2 = state.sortMin;
                        state.sortComparisons++;
                        if (state.sortArray[state.sortJ] < state.sortArray[state.sortMin]) state.sortMin = state.sortJ;
                        state.sortJ++;
                    }
                    else {
                        std::swap(state.sortArray[state.sortI], state.sortArray[state.sortMin]);
                        state.sortSwaps++;
                        state.sortI++; state.sortMin = state.sortI; state.sortJ = state.sortI + 1;
                    }
                }
                else { state.sortState = 2; state.sortSweepIdx = 0; }
            }
            else if (state.sortAlgo == 2) {
                if (state.sortI < numItems) {
                    state.sortComparisons++;
                    if (state.sortJ > 0 && state.sortArray[state.sortJ - 1] > state.sortArray[state.sortJ]) {
                        state.sortRed1 = state.sortJ; state.sortRed2 = state.sortJ - 1;
                        std::swap(state.sortArray[state.sortJ], state.sortArray[state.sortJ - 1]);
                        state.sortSwaps++;
                        state.sortJ--;
                    }
                    else { state.sortI++; state.sortJ = state.sortI; }
                }
                else { state.sortState = 2; state.sortSweepIdx = 0; }
            }
            else if (state.sortAlgo == 3) {
                if (state.sortI == 0 || state.sortI == 1) {
                    if (state.sortJ < numItems - 1) {
                        state.sortRed1 = state.sortJ; state.sortRed2 = state.sortJ + 1;
                        state.sortComparisons++;
                        if (state.sortArray[state.sortJ] > state.sortArray[state.sortJ + 1]) {
                            std::swap(state.sortArray[state.sortJ], state.sortArray[state.sortJ + 1]);
                            state.sortSwaps++;
                            state.sortFlag = true;
                        }
                        state.sortJ += 2;
                    }
                    else {
                        if (state.sortI == 0) { state.sortI = 1; state.sortJ = 1; }
                        else {
                            if (!state.sortFlag) { state.sortState = 2; state.sortSweepIdx = 0; }
                            else { state.sortI = 0; state.sortJ = 0; state.sortFlag = false; }
                        }
                    }
                }
            }
            else if (state.sortAlgo == 4) {
                if (state.sortGap == 0) { state.sortState = 2; state.sortSweepIdx = 0; break; }
                if (state.sortI < numItems) {
                    state.sortComparisons++;
                    if (state.sortJ >= state.sortGap && state.sortArray[state.sortJ - state.sortGap] > state.sortArray[state.sortJ]) {
                        state.sortRed1 = state.sortJ; state.sortRed2 = state.sortJ - state.sortGap;
                        std::swap(state.sortArray[state.sortJ], state.sortArray[state.sortJ - state.sortGap]);
                        state.sortSwaps++;
                        state.sortJ -= state.sortGap;
                    }
                    else { state.sortI++; state.sortJ = state.sortI; }
                }
                else {
                    state.sortGap /= 2; state.sortI = state.sortGap; state.sortJ = state.sortGap;
                }
            }
            else if (state.sortAlgo == 5) {
                if (state.sortSubState == 0) {
                    if (state.sortStack.empty()) { state.sortState = 2; state.sortSweepIdx = 0; break; }
                    int h = state.sortStack.back(); state.sortStack.pop_back();
                    int l = state.sortStack.back(); state.sortStack.pop_back();
                    state.sortMin = state.sortArray[h];
                    state.sortI = l - 1; state.sortJ = l;
                    state.sortStack.push_back(l); state.sortStack.push_back(h);
                    state.sortSubState = 1;
                }
                else if (state.sortSubState == 1) {
                    int h = state.sortStack.back();
                    if (state.sortJ < h) {
                        state.sortRed1 = state.sortJ; state.sortRed2 = h;
                        state.sortComparisons++;
                        if (state.sortArray[state.sortJ] < state.sortMin) {
                            state.sortI++;
                            std::swap(state.sortArray[state.sortI], state.sortArray[state.sortJ]);
                            state.sortSwaps++;
                            state.sortRed1 = state.sortI;
                        }
                        state.sortJ++;
                    }
                    else { state.sortSubState = 2; }
                }
                else if (state.sortSubState == 2) {
                    int h = state.sortStack.back(); state.sortStack.pop_back();
                    int l = state.sortStack.back(); state.sortStack.pop_back();
                    state.sortI++;
                    std::swap(state.sortArray[state.sortI], state.sortArray[h]);
                    state.sortSwaps++;
                    state.sortRed1 = state.sortI; state.sortRed2 = h;
                    int p = state.sortI;
                    if (p - 1 > l) { state.sortStack.push_back(l); state.sortStack.push_back(p - 1); }
                    if (p + 1 < h) { state.sortStack.push_back(p + 1); state.sortStack.push_back(h); }
                    state.sortSubState = 0;
                }
            }
            else if (state.sortAlgo == 6) {
                if (state.sortCurrSize >= numItems) { state.sortState = 2; state.sortSweepIdx = 0; break; }
                if (state.sortSubState == 0) {
                    if (state.sortLeftStart < numItems - 1) {
                        int mid = state.sortLeftStart + state.sortCurrSize - 1;
                        if (mid >= numItems - 1) mid = numItems - 1;
                        state.sortI = state.sortLeftStart; state.sortJ = mid + 1; state.sortMin = mid;
                        state.sortSubState = 1;
                    }
                    else {
                        state.sortCurrSize *= 2; state.sortLeftStart = 0;
                    }
                }
                else if (state.sortSubState == 1) {
                    int rightEnd = state.sortLeftStart + 2 * state.sortCurrSize - 1;
                    if (rightEnd >= numItems - 1) rightEnd = numItems - 1;
                    if (state.sortI <= state.sortMin && state.sortJ <= rightEnd) {
                        state.sortRed1 = state.sortI; state.sortRed2 = state.sortJ;
                        state.sortComparisons++;
                        if (state.sortArray[state.sortI] <= state.sortArray[state.sortJ]) {
                            state.sortI++;
                        }
                        else {
                            int val = state.sortArray[state.sortJ];
                            for (int k = state.sortJ; k > state.sortI; k--) {
                                state.sortArray[k] = state.sortArray[k - 1];
                                state.sortSwaps++;
                            }
                            state.sortArray[state.sortI] = val;
                            state.sortSwaps++;
                            state.sortI++; state.sortMin++; state.sortJ++;
                        }
                    }
                    else {
                        state.sortLeftStart += 2 * state.sortCurrSize;
                        state.sortSubState = 0;
                    }
                }
            }
            else if (state.sortAlgo == 7) {
                if (state.sortSubState == 0) {
                    if (state.sortI >= 0) { state.sortJ = state.sortI; state.sortSubState = 1; }
                    else { state.sortI = numItems - 1; state.sortSubState = 2; }
                }
                else if (state.sortSubState == 1 || state.sortSubState == 3) {
                    int largest = state.sortJ, l = 2 * state.sortJ + 1, r = 2 * state.sortJ + 2;
                    int limit = (state.sortSubState == 1) ? numItems : state.sortI;

                    state.sortComparisons++;
                    if (l < limit && state.sortArray[l] > state.sortArray[largest]) largest = l;
                    state.sortComparisons++;
                    if (r < limit && state.sortArray[r] > state.sortArray[largest]) largest = r;

                    state.sortRed1 = state.sortJ; state.sortRed2 = largest;
                    if (largest != state.sortJ) {
                        std::swap(state.sortArray[state.sortJ], state.sortArray[largest]);
                        state.sortSwaps++;
                        state.sortJ = largest;
                    }
                    else {
                        state.sortI--;
                        state.sortSubState = (state.sortSubState == 1) ? 0 : 2;
                    }
                }
                else if (state.sortSubState == 2) {
                    if (state.sortI > 0) {
                        state.sortRed1 = 0; state.sortRed2 = state.sortI;
                        std::swap(state.sortArray[0], state.sortArray[state.sortI]);
                        state.sortSwaps++;
                        state.sortJ = 0; state.sortSubState = 3;
                    }
                    else { state.sortState = 2; state.sortSweepIdx = 0; }
                }
            }
            else if (state.sortAlgo == 8) {
                if (state.sortMin / state.sortExp <= 0) { state.sortState = 2; state.sortSweepIdx = 0; break; }
                if (state.sortSubState == 0) {
                    std::vector<int> count(10, 0);
                    for (int i = 0; i < numItems; i++) count[(state.sortArray[i] / state.sortExp) % 10]++;
                    for (int i = 1; i < 10; i++) count[i] += count[i - 1];
                    state.sortStack = count;
                    state.sortOutput.assign(numItems, 0);
                    state.sortI = numItems - 1;
                    state.sortSubState = 1;
                }
                else if (state.sortSubState == 1) {
                    if (state.sortI >= 0) {
                        int idx = (state.sortArray[state.sortI] / state.sortExp) % 10;
                        state.sortStack[idx]--;
                        state.sortOutput[state.sortStack[idx]] = state.sortArray[state.sortI];
                        state.sortSwaps++;
                        state.sortRed1 = state.sortI; state.sortI--;
                    }
                    else { state.sortI = 0; state.sortSubState = 2; }
                }
                else if (state.sortSubState == 2) {
                    if (state.sortI < numItems) {
                        state.sortArray[state.sortI] = state.sortOutput[state.sortI];
                        state.sortSwaps++;
                        state.sortRed1 = state.sortI; state.sortI++;
                    }
                    else { state.sortExp *= 10; state.sortSubState = 0; }
                }
            }
        }
    }
    else if (state.sortState == 2) {
        state.sortRed1 = -1; state.sortRed2 = -1;
        state.sortSweepIdx += 2;
        if (state.sortSweepIdx >= numItems) {
            state.sortState = 3;
            state.sortWait = 0;
        }
    }
    else if (state.sortState == 3) {
        state.sortWait++;
        if (state.sortWait > 60) state.sortState = 0;
    }

    double barWidthDouble = (double)width / numItems;
    int maxBarHeight = height - 150;

    PixelCanvas canvas;
    canvas.Begin(frame, 0, 0, width, height);

    for (int i = 0; i < numItems; i++) {
        uint32_t color = 0xC8C8C8;
        if (state.sortState == 1 && (i == state.sortRed1 || i == state.sortRed2)) color = 0xFF3232;
        else if (state.sortState == 2 && i <= state.sortSweepIdx) color = 0x32DC32;
        else if (state.sortState == 3) color = 0x32DC32;

        int barH = (state.sortArray[i] * maxBarHeight) / numItems;

        int left = (int)(i * barWidthDouble);
        int right = (int)((i + 1) * barWidthDouble);

        if (right - left > 2) {
            right -= 1;
        }

        canvas.FillRect(left, height - barH, right - left, barH, color);
    }

    if (state.atlasFont != data->termFont) {
        state.atlas.Build(data->termFont, L' ', 95);
        state.atlasFont = data->termFont;
    }

    char txt[128];
    snprintf(txt, sizeof(txt), "Algorithm: %s | Status: %s | Swaps: %lld | Comparisons: %lld",
        state.sortAlgoName,
        (state.sortState >= 2) ? "SORTED!" : "Sorting...",
        state.sortSwaps,
        state.sortComparisons);

    const FontMetrics fm = MeasureFont(data->termFont);
    state.atlas.DrawString(canvas, (width - (int)strlen(txt) * fm.charWidth) / 2, 30, txt, 0x969696);
}

} // namespace RandomSortLegacy

// Register as Screensaver ID 33
REGISTER_SCREENSAVER(
    33,
    L"Sorting Algorithms (Legacy)",
    "sort-legacy",
    { "sort-legacy", "legacy-sort", "sort-old" },
    WRAP_FRAME(RandomSortLegacy::RenderRandomSortLegacy),
    GetSortSettings()
);
