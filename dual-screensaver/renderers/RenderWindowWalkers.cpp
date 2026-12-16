#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "Clock.h"
#include "Random.h"
#include "settings/WalkersSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr int WALKERS_ID = 46;

enum class WalkerAction : uint8_t {
    Walk = 0,
    Fall,
    Sleep,
    Wave,
    Sit,
};

struct Walker {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    int dir = 1;
    int platIdx = -1;
    WalkerAction action = WalkerAction::Fall;
    float stateTimer = 0.0f;
    float waveCooldown = 0.0f;
    float animPhase = 0.0f;
    uint8_t colorIdx = 0;
};

struct ZzzParticle {
    float x = 0.0f;
    float y = 0.0f;
    float vy = 0.0f;
    float age = 0.0f;
    float life = 1.4f;
    char ch = 'z';
    uint8_t colorIdx = 0;
};

struct WalkersState {
    int frameW = 0;
    int frameH = 0;
    std::vector<IRect> platforms;
    std::vector<Walker> walkers;
    std::vector<ZzzParticle> particles;
    uint64_t lastTick = 0;
    bool hadContent = false;
};

inline uint32_t PremulARGB(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t pa = a;
    const uint32_t pr = (static_cast<uint32_t>(r) * pa + 127) / 255;
    const uint32_t pg = (static_cast<uint32_t>(g) * pa + 127) / 255;
    const uint32_t pb = (static_cast<uint32_t>(b) * pa + 127) / 255;
    return (pa << 24) | (pr << 16) | (pg << 8) | pb;
}

inline void BlendPixel(uint32_t& dst, uint32_t srcPremul) {
    const uint32_t sa = srcPremul >> 24;
    if (sa == 0) return;
    if (sa == 255) {
        dst = srcPremul;
        return;
    }
    const uint32_t inv = 255 - sa;
    const uint32_t da = dst >> 24;
    const uint32_t dr = (dst >> 16) & 0xFF;
    const uint32_t dg = (dst >> 8) & 0xFF;
    const uint32_t db = dst & 0xFF;

    const uint32_t sr = (srcPremul >> 16) & 0xFF;
    const uint32_t sg = (srcPremul >> 8) & 0xFF;
    const uint32_t sb = srcPremul & 0xFF;

    const uint32_t oa = (std::min)(255u, sa + ((da * inv + 127) / 255));
    const uint32_t or_ = (std::min)(255u, sr + ((dr * inv + 127) / 255));
    const uint32_t og = (std::min)(255u, sg + ((dg * inv + 127) / 255));
    const uint32_t ob = (std::min)(255u, sb + ((db * inv + 127) / 255));
    dst = (oa << 24) | (or_ << 16) | (og << 8) | ob;
}

// Compact 5x7 bitmap font (5 bits per row, MSB left) for ASCII walker sprites.
const uint8_t* Glyph5x7(char c) {
    static constexpr uint8_t kSpace[7] = { 0, 0, 0, 0, 0, 0, 0 };
    static constexpr uint8_t kLowerO[7] = { 0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E };
    static constexpr uint8_t kUpperO[7] = { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E };
    static constexpr uint8_t kSlash[7]  = { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 };
    static constexpr uint8_t kBack[7]   = { 0x10, 0x08, 0x08, 0x04, 0x02, 0x02, 0x01 };
    static constexpr uint8_t kPipe[7]   = { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 };
    static constexpr uint8_t kDash[7]   = { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 };
    static constexpr uint8_t kUnder[7]  = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F };
    static constexpr uint8_t kLParen[7] = { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 };
    static constexpr uint8_t kRParen[7] = { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 };
    static constexpr uint8_t kCaret[7]  = { 0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00 };
    static constexpr uint8_t kLowerZ[7] = { 0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F };
    static constexpr uint8_t kUpperZ[7] = { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F };
    static constexpr uint8_t kBang[7]   = { 0x04, 0x04, 0x04, 0x04, 0x00, 0x00, 0x04 };
    static constexpr uint8_t kDot[7]    = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06 };

    switch (c) {
    case 'o': return kLowerO;
    case 'O': return kUpperO;
    case '/': return kSlash;
    case '\\': return kBack;
    case '|': return kPipe;
    case '-': return kDash;
    case '_': return kUnder;
    case '(': return kLParen;
    case ')': return kRParen;
    case '^': return kCaret;
    case 'z': return kLowerZ;
    case 'Z': return kUpperZ;
    case '!': return kBang;
    case '.': return kDot;
    default: return kSpace;
    }
}

void DrawCharOutlined(const Frame& f, int x0, int y0, char c, int scale, uint32_t fg, uint32_t outline) {
    if (c == ' ') return;
    const uint8_t* rows = Glyph5x7(c);
    auto fillBlock = [&](int bx, int by, int bw, int bh, uint32_t col) {
        const int cx0 = (std::max)(0, bx);
        const int cy0 = (std::max)(0, by);
        const int cx1 = (std::min)(f.width, bx + bw);
        const int cy1 = (std::min)(f.height, by + bh);
        for (int py = cy0; py < cy1; ++py) {
            uint32_t* dst = f.Row(py);
            for (int px = cx0; px < cx1; ++px) {
                BlendPixel(dst[px], col);
            }
        }
    };

    // Outline pass
    for (int gy = 0; gy < 7; ++gy) {
        const uint8_t bits = rows[gy];
        for (int gx = 0; gx < 5; ++gx) {
            if ((bits & (0x10 >> gx)) == 0) continue;
            const int px = x0 + gx * scale;
            const int py = y0 + gy * scale;
            fillBlock(px - 1, py - 1, scale + 2, scale + 2, outline);
        }
    }
    // Foreground pass
    for (int gy = 0; gy < 7; ++gy) {
        const uint8_t bits = rows[gy];
        for (int gx = 0; gx < 5; ++gx) {
            if ((bits & (0x10 >> gx)) == 0) continue;
            fillBlock(x0 + gx * scale, y0 + gy * scale, scale, scale, fg);
        }
    }
}

void DrawBitmap11x15(const Frame& f, int cx, int bottomY, const uint16_t rows[15],
                     int scale, uint32_t fg, uint32_t outline) {
    const int x0 = cx - (11 * scale) / 2;
    const int y0 = bottomY - 15 * scale;
    auto fillBlock = [&](int bx, int by, int bw, int bh, uint32_t col) {
        const int cx0 = (std::max)(0, bx);
        const int cy0 = (std::max)(0, by);
        const int cx1 = (std::min)(f.width, bx + bw);
        const int cy1 = (std::min)(f.height, by + bh);
        for (int py = cy0; py < cy1; ++py) {
            uint32_t* dst = f.Row(py);
            for (int px = cx0; px < cx1; ++px) {
                BlendPixel(dst[px], col);
            }
        }
    };

    for (int gy = 0; gy < 15; ++gy) {
        const uint16_t bits = rows[gy];
        for (int gx = 0; gx < 11; ++gx) {
            if ((bits & (0x400 >> gx)) == 0) continue;
            const int px = x0 + gx * scale;
            const int py = y0 + gy * scale;
            fillBlock(px - 1, py - 1, scale + 2, scale + 2, outline);
        }
    }
    for (int gy = 0; gy < 15; ++gy) {
        const uint16_t bits = rows[gy];
        for (int gx = 0; gx < 11; ++gx) {
            if ((bits & (0x400 >> gx)) == 0) continue;
            fillBlock(x0 + gx * scale, y0 + gy * scale, scale, scale, fg);
        }
    }
}

void DrawWalkerSprite(const Frame& f, const Walker& wk, int scale, uint32_t fg, uint32_t outline) {
    static constexpr uint16_t kWalkWide[15] = {
        0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8, 0x124, 0x222,
        0x020, 0x050, 0x088, 0x104, 0x104, 0x104, 0x000
    };
    static constexpr uint16_t kWalkLiftR[15] = {
        0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8, 0x0A4, 0x0A2,
        0x020, 0x050, 0x048, 0x044, 0x04C, 0x040, 0x000
    };
    static constexpr uint16_t kWalkPass[15] = {
        0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8, 0x0A8, 0x0A8,
        0x020, 0x020, 0x020, 0x020, 0x020, 0x070, 0x000
    };
    static constexpr uint16_t kWalkLiftL[15] = {
        0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8, 0x128, 0x228,
        0x020, 0x050, 0x090, 0x110, 0x190, 0x010, 0x000
    };
    static constexpr uint16_t kFall[15] = {
        0x070, 0x088, 0x28A, 0x272, 0x124, 0x0F8, 0x020, 0x020,
        0x020, 0x050, 0x088, 0x104, 0x088, 0x000, 0x000
    };
    static constexpr uint16_t kWaveA[15] = {
        0x070, 0x088, 0x28A, 0x272, 0x124, 0x0F8, 0x020, 0x020,
        0x020, 0x050, 0x088, 0x104, 0x104, 0x104, 0x000
    };
    static constexpr uint16_t kWaveB[15] = {
        0x070, 0x088, 0x288, 0x270, 0x120, 0x0F8, 0x024, 0x022,
        0x020, 0x050, 0x088, 0x104, 0x104, 0x104, 0x000
    };
    static constexpr uint16_t kSit[15] = {
        0x000, 0x000, 0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8,
        0x124, 0x124, 0x0F8, 0x088, 0x088, 0x088, 0x0C8
    };
    static constexpr uint16_t kSleep[15] = {
        0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x0F0, 0x108,
        0x168, 0x108, 0x0F0, 0x1F8, 0x204, 0x204, 0x3FE
    };

    const int cx = static_cast<int>(std::lround(wk.x));
    const int by = static_cast<int>(std::lround(wk.y));

    if (wk.action == WalkerAction::Sleep) {
        DrawBitmap11x15(f, cx, by, kSleep, scale, fg, outline);
    } else if (wk.action == WalkerAction::Sit) {
        DrawBitmap11x15(f, cx, by + 4 * scale, kSit, scale, fg, outline);
    } else if (wk.action == WalkerAction::Wave) {
        const bool up = (static_cast<int>(wk.animPhase * 2.0f) & 1) == 0;
        DrawBitmap11x15(f, cx, by, up ? kWaveA : kWaveB, scale, fg, outline);
        DrawCharOutlined(f, cx - 2 * scale, by - 23 * scale, up ? '!' : '^', scale, fg, outline);
    } else if (wk.action == WalkerAction::Fall) {
        DrawBitmap11x15(f, cx, by, kFall, scale, fg, outline);
    } else {
        static constexpr const uint16_t* kCycle[4] = { kWalkWide, kWalkLiftR, kWalkPass, kWalkLiftL };
        const int step = static_cast<int>(wk.animPhase * 1.4f) & 3;
        DrawBitmap11x15(f, cx, by, kCycle[step], scale, fg, outline);
    }
}

void WalkerPalette(uint8_t idx, uint8_t& r, uint8_t& g, uint8_t& b) {
    static constexpr uint8_t kPal[][3] = {
        { 115, 245, 235 }, // mint cyan
        { 255, 210, 110 }, // warm gold
        { 255, 135, 165 }, // coral pink
        { 170, 255, 125 }, // lime
        { 195, 165, 255 }, // lavender
        { 255, 245, 220 }, // cream white
    };
    const uint8_t* c = kPal[idx % 6];
    r = c[0];
    g = c[1];
    b = c[2];
}

void InitPlatforms(WalkersState& s, const ScreenData* data, int w, int h) {
    s.frameW = w;
    s.frameH = h;
    s.platforms.clear();

    if (data && !data->desktopPlatforms.empty()) {
        s.platforms = data->desktopPlatforms;
    } else {
        // Fallback mock window platforms for headless tests, preview, and non-Win32 hosts.
        s.platforms.push_back({ w / 10, h / 5, w * 4 / 9, h * 3 / 4 });
        s.platforms.push_back({ w / 2, h / 3, w * 9 / 10, h * 4 / 5 });
        s.platforms.push_back({ w / 4, h * 3 / 5, w * 3 / 5, h - 48 });
        s.platforms.push_back({ 0, h - (std::max)(24, h / 22), w, h });
    }
}

void SpawnWalker(Walker& wk, const WalkersState& s, int w) {
    const int nPlat = static_cast<int>(s.platforms.size());
    const int pPick = Rand() % nPlat;
    const IRect& plat = s.platforms[pPick];
    const int span = (std::max)(1, plat.right - plat.left - 24);
    const int rx = plat.left + 12 + (Rand() % span);
    const int dir = (Rand() % 2) == 0 ? 1 : -1;
    const uint8_t col = static_cast<uint8_t>(Rand() % 6);
    const float timer = 2.5f + static_cast<float>(Rand() % 45) * 0.1f;

    wk.x = static_cast<float>(std::clamp(rx, 16, (std::max)(16, w - 16)));
    wk.y = static_cast<float>(plat.top);
    wk.dir = dir;
    wk.vx = dir * 55.0f;
    wk.vy = 0.0f;
    wk.platIdx = pPick;
    wk.action = WalkerAction::Walk;
    wk.stateTimer = timer;
    wk.waveCooldown = 1.5f;
    wk.animPhase = static_cast<float>(Rand() % 100) * 0.05f;
    wk.colorIdx = col;
}

} // namespace

void RenderWindowWalkers(const Frame& frame, ScreenData* data) {
    if (frame.width <= 0 || frame.height <= 0 || !data) return;

    auto& s = data->GetCustomState<WalkersState>(WALKERS_ID);
    const uint64_t now = NowMs();
    if (s.frameW != frame.width || s.frameH != frame.height || s.platforms.empty()) {
        InitPlatforms(s, data, frame.width, frame.height);
        s.walkers.clear();
        s.particles.clear();
        s.lastTick = now;
    }

    const float dt = static_cast<float>((std::min<uint64_t>)(now - s.lastTick, 150)) / 1000.0f;
    s.lastTick = now;

    const int targetCount = std::clamp(g_WalkersCount, 2, 20);
    const float speed = static_cast<float>(std::clamp(g_WalkersSpeed, 0.5, 2.5));
    const int baseScale = std::clamp(g_WalkersScale, 1, 4);
    const int scale = (std::max)(1, (baseScale * (std::max)(360, frame.height)) / 720);

    while (static_cast<int>(s.walkers.size()) < targetCount) {
        Walker wk;
        SpawnWalker(wk, s, frame.width);
        s.walkers.push_back(wk);
    }
    if (static_cast<int>(s.walkers.size()) > targetCount) {
        s.walkers.resize(targetCount);
    }

    const float walkSpeed = 88.0f * speed * (static_cast<float>(scale) * 0.65f);
    const float gravity = 520.0f * (static_cast<float>(scale) * 0.65f);
    const float jumpVel = -220.0f * (static_cast<float>(scale) * 0.65f);

    auto tryJumpUp = [&](Walker& wk) -> bool {
        if (s.platforms.size() < 2) return false;
        int bestIdx = -1;
        float bestDist = 1e9f;
        for (int p = 0; p < static_cast<int>(s.platforms.size()); ++p) {
            const IRect& cand = s.platforms[p];
            if (cand.top >= wk.y - 24.0f || cand.top < 28) continue;
            const float dy = wk.y - static_cast<float>(cand.top);
            if (dy > frame.height * 0.55f) continue;
            const float cx = std::clamp(wk.x, static_cast<float>(cand.left + 16), static_cast<float>(cand.right - 16));
            const float dx = std::abs(cx - wk.x);
            if (dx > frame.width * 0.35f) continue;
            const float score = dy + dx * 0.6f;
            if (score < bestDist) {
                bestDist = score;
                bestIdx = p;
            }
        }
        if (bestIdx < 0) return false;
        const IRect& target = s.platforms[bestIdx];
        const float tx = std::clamp(wk.x, static_cast<float>(target.left + 16), static_cast<float>(target.right - 16));
        const float dy = wk.y - static_cast<float>(target.top);
        const float needVy = -std::sqrt(2.0f * gravity * (dy + 22.0f * scale));
        const float flightTime = std::abs(needVy) / gravity;
        wk.action = WalkerAction::Fall;
        wk.platIdx = -1;
        wk.vy = needVy;
        wk.vx = (tx - wk.x) / (std::max)(0.25f, flightTime);
        if (std::abs(wk.vx) > 4.0f) wk.dir = wk.vx >= 0.0f ? 1 : -1;
        return true;
    };

    // Update each walker's state machine
    for (size_t i = 0; i < s.walkers.size(); ++i) {
        Walker& wk = s.walkers[i];
        wk.animPhase += dt * 6.0f * speed;
        if (wk.waveCooldown > 0.0f) wk.waveCooldown -= dt;

        if (wk.action == WalkerAction::Walk) {
            if (wk.platIdx < 0 || wk.platIdx >= static_cast<int>(s.platforms.size())) {
                wk.action = WalkerAction::Fall;
                continue;
            }
            const IRect& plat = s.platforms[wk.platIdx];
            wk.x += wk.dir * walkSpeed * dt;
            wk.y = static_cast<float>(plat.top);
            wk.stateTimer -= dt;

            // Check nearby walkers on the same platform to wave at each other
            if (wk.waveCooldown <= 0.0f) {
                for (size_t j = i + 1; j < s.walkers.size(); ++j) {
                    Walker& other = s.walkers[j];
                    if (other.action == WalkerAction::Walk && other.platIdx == wk.platIdx &&
                        other.waveCooldown <= 0.0f && std::abs(other.x - wk.x) < 54.0f * scale) {
                        wk.action = WalkerAction::Wave;
                        wk.stateTimer = 1.1f;
                        wk.waveCooldown = 4.0f;
                        other.action = WalkerAction::Wave;
                        other.stateTimer = 1.1f;
                        other.waveCooldown = 4.0f;
                        break;
                    }
                }
                if (wk.action == WalkerAction::Wave) continue;
            }

            // Reached platform edge: jump off, sit dangling legs, or turn around
            const float margin = 8.0f * scale;
            if (wk.x <= plat.left + margin || wk.x >= plat.right - margin) {
                const bool isFloor = (wk.platIdx + 1 == static_cast<int>(s.platforms.size()));
                const int edgeRoll = Rand() % 100;
                if (!isFloor && edgeRoll < 55) {
                    wk.action = WalkerAction::Fall;
                    wk.platIdx = -1;
                    wk.vx = wk.dir * walkSpeed * 1.1f;
                    wk.vy = jumpVel * 0.75f;
                } else if (!isFloor && edgeRoll < 75) {
                    wk.x = std::clamp(wk.x, plat.left + margin, plat.right - margin);
                    wk.action = WalkerAction::Sit;
                    wk.stateTimer = 1.6f + static_cast<float>(Rand() % 20) * 0.1f;
                } else {
                    wk.x = std::clamp(wk.x, plat.left + margin, plat.right - margin);
                    wk.dir = -wk.dir;
                }
            } else if (wk.stateTimer <= 0.0f) {
                const int roll = Rand() % 100;
                if (roll < 32 && tryJumpUp(wk)) {
                    continue;
                } else if (roll < 55) {
                    // Playful hop in stride
                    wk.action = WalkerAction::Fall;
                    wk.platIdx = -1;
                    wk.vx = wk.dir * walkSpeed * 0.9f;
                    wk.vy = jumpVel * 0.85f;
                } else if (roll < 74) {
                    wk.action = WalkerAction::Sleep;
                    wk.stateTimer = 2.0f + static_cast<float>(Rand() % 22) * 0.1f;
                } else if (roll < 86 && wk.platIdx + 1 < static_cast<int>(s.platforms.size())) {
                    wk.action = WalkerAction::Fall;
                    wk.platIdx = -1;
                    wk.vx = wk.dir * walkSpeed * 0.85f;
                    wk.vy = jumpVel * 0.95f;
                } else {
                    if ((Rand() % 3) == 0) wk.dir = -wk.dir;
                    wk.stateTimer = 1.1f + static_cast<float>(Rand() % 18) * 0.1f;
                }
            }
        } else if (wk.action == WalkerAction::Sit) {
            wk.stateTimer -= dt;
            if (wk.stateTimer <= 0.0f) {
                if ((Rand() % 2) == 0 && wk.platIdx + 1 < static_cast<int>(s.platforms.size())) {
                    wk.action = WalkerAction::Fall;
                    wk.platIdx = -1;
                    wk.vx = wk.dir * walkSpeed * 0.9f;
                    wk.vy = jumpVel * 0.7f;
                } else {
                    wk.dir = -wk.dir;
                    wk.action = WalkerAction::Walk;
                    wk.stateTimer = 1.2f + static_cast<float>(Rand() % 18) * 0.1f;
                }
            }
        } else if (wk.action == WalkerAction::Sleep) {
            wk.stateTimer -= dt;
            if ((Rand() % 100) < 6 && s.particles.size() < 40) {
                ZzzParticle zp;
                zp.x = wk.x + 8.0f * scale;
                zp.y = wk.y - 16.0f * scale;
                zp.vy = -22.0f * scale;
                zp.ch = (Rand() % 2) == 0 ? 'z' : 'Z';
                zp.colorIdx = wk.colorIdx;
                s.particles.push_back(zp);
            }
            if (wk.stateTimer <= 0.0f) {
                wk.action = WalkerAction::Walk;
                wk.stateTimer = 1.2f + static_cast<float>(Rand() % 18) * 0.1f;
            }
        } else if (wk.action == WalkerAction::Wave) {
            wk.stateTimer -= dt;
            if (wk.stateTimer <= 0.0f) {
                wk.action = WalkerAction::Walk;
                wk.stateTimer = 1.2f + static_cast<float>(Rand() % 18) * 0.1f;
            }
        } else { // Fall
            const float prevY = wk.y;
            wk.x += wk.vx * dt;
            wk.vy += gravity * dt;
            wk.y += wk.vy * dt;

            if (wk.x < 12.0f) {
                wk.x = 12.0f;
                wk.vx = std::abs(wk.vx);
                wk.dir = 1;
            } else if (wk.x > frame.width - 12.0f) {
                wk.x = frame.width - 12.0f;
                wk.vx = -std::abs(wk.vx);
                wk.dir = -1;
            }

            if (wk.vy > 0.0f) {
                for (int p = 0; p < static_cast<int>(s.platforms.size()); ++p) {
                    const IRect& plat = s.platforms[p];
                    if (wk.x >= plat.left && wk.x <= plat.right &&
                        prevY <= plat.top + 3.0f && wk.y >= plat.top) {
                        wk.y = static_cast<float>(plat.top);
                        wk.vy = 0.0f;
                        wk.platIdx = p;
                        wk.action = WalkerAction::Walk;
                        wk.stateTimer = 1.0f + static_cast<float>(Rand() % 18) * 0.1f;
                        break;
                    }
                }
            }
            if (wk.y > frame.height + 40.0f) {
                SpawnWalker(wk, s, frame.width);
                wk.y = -10.0f;
                wk.action = WalkerAction::Fall;
                wk.platIdx = -1;
            }
        }
    }

    // Update floating 'z'/'Z' particles
    for (size_t i = 0; i < s.particles.size();) {
        ZzzParticle& p = s.particles[i];
        p.age += dt;
        if (p.age >= p.life) {
            s.particles.erase(s.particles.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        p.y += p.vy * dt;
        p.x += std::sin(p.age * 4.0f) * 6.0f * dt;
        ++i;
    }

    // Draw walkers
    const uint32_t outline = PremulARGB(215, 10, 12, 18);
    for (const Walker& wk : s.walkers) {
        uint8_t r = 0, g = 0, b = 0;
        WalkerPalette(wk.colorIdx, r, g, b);
        const uint32_t fg = PremulARGB(248, r, g, b);
        DrawWalkerSprite(frame, wk, scale, fg, outline);
    }

    // Draw floating 'z'/'Z' particles
    for (const ZzzParticle& p : s.particles) {
        const float env = 1.0f - (p.age / p.life);
        const uint8_t a = static_cast<uint8_t>(std::clamp(env * 235.0f, 0.0f, 255.0f));
        if (a == 0) continue;
        uint8_t r = 0, g = 0, b = 0;
        WalkerPalette(p.colorIdx, r, g, b);
        DrawCharOutlined(frame, static_cast<int>(p.x), static_cast<int>(p.y), p.ch, scale,
                         PremulARGB(a, r, g, b), PremulARGB(static_cast<uint8_t>(a * 3 / 4), 10, 12, 18));
    }

    data->dirtyAll = true;
    s.hadContent = true;
}

REGISTER_SCREENSAVER(
    WALKERS_ID,
    L"Window Walkers",
    "walkers",
    { "walkers", "walk", "pet", "shimeji" },
    WRAP_FRAME(RenderWindowWalkers),
    GetWalkersSettings(),
    false,
    true
);
