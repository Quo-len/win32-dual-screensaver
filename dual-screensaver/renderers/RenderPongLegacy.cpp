#include "ScreensaverRegistry.h"
#include <algorithm>
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "Settings.h"
#include "../settings/PongSettings.h"

namespace PongLegacy {

struct PongLegacyState {
    float ballX = -1.0f;
    float ballY = -1.0f;
    float ballDX = 0.0f;
    float ballDY = 0.0f;
    float padLeftY = 0.0f;
    float padRightY = 0.0f;
};

void RenderPongLegacy(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& state = data->GetCustomState<PongLegacyState>(32);

    int padWidth = (std::max)(5, width / 70);
    int padHeight = (std::max)(20, height / 6);
    int ballSize = padWidth;

    float speedX = g_PongSpeed;
    float speedY = g_PongSpeed;

    if (state.ballX < 0.0f) {
        state.ballX = (float)(width / 2);
        state.ballY = (float)(height / 2);
        state.ballDX = speedX;
        state.ballDY = speedY;
        state.padLeftY = (float)(height / 2 - padHeight / 2);
        state.padRightY = (float)(height / 2 - padHeight / 2);
    }

    state.ballDX = (state.ballDX > 0) ? speedX : -speedX;
    state.ballDY = (state.ballDY > 0) ? speedY : -speedY;

    state.ballX += state.ballDX;
    state.ballY += state.ballDY;

    if (state.ballY <= 0.0f) { state.ballY = 0.0f; state.ballDY *= -1.0f; }
    else if (state.ballY + ballSize >= height) { state.ballY = (float)(height - ballSize); state.ballDY *= -1.0f; }

    if (state.ballX <= padWidth) { state.ballX = (float)padWidth; state.ballDX *= -1.0f; }
    else if (state.ballX + ballSize >= width - padWidth) { state.ballX = (float)(width - padWidth - ballSize); state.ballDX *= -1.0f; }

    state.padLeftY = state.ballY + (ballSize / 2.0f) - (padHeight / 2.0f);
    state.padRightY = state.ballY + (ballSize / 2.0f) - (padHeight / 2.0f);

    if (state.padLeftY < 0.0f) state.padLeftY = 0.0f;
    if (state.padLeftY > height - padHeight) state.padLeftY = (float)(height - padHeight);
    if (state.padRightY < 0.0f) state.padRightY = 0.0f;
    if (state.padRightY > height - padHeight) state.padRightY = (float)(height - padHeight);

    PixelCanvas canvas;
    canvas.Begin(frame, 0, 0, width, height);
    canvas.FillRect(0, (int)state.padLeftY, padWidth, padHeight, 0xFFFFFF);
    canvas.FillRect(width - padWidth, (int)state.padRightY, padWidth, padHeight, 0xFFFFFF);
    canvas.FillRect((int)state.ballX, (int)state.ballY, ballSize, ballSize, 0xFFFFFF);

    for (int i = 0; i < height; i += padHeight) {
        const int x0 = width / 2 - padWidth / 4;
        const int y0 = i + padHeight / 4;
        canvas.FillRect(x0, y0, width / 2 + padWidth / 4 - x0, i + padHeight * 3 / 4 - y0, 0xFFFFFF);
    }
}

} // namespace PongLegacy

// Register as Screensaver ID 32
REGISTER_SCREENSAVER(
    32,
    L"Pong (Legacy)",
    "pong-legacy",
    { "pong-legacy", "legacy-pong", "pong1972", "pong-old" },
    WRAP_FRAME(PongLegacy::RenderPongLegacy),
    GetPongSettings()
);
