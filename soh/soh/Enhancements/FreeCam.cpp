#include "FreeCam.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// z64.h pulls in C++ headers when compiled as C++, so it can't go inside extern "C" (GCC rejects that)
#include "z64.h"

extern "C" {
#include "macros.h"
#include "functions.h"
#include "variables.h"
extern PlayState* gPlayState;
}

namespace {

constexpr float MOVE_SPEED = 12.0f;  // units per game frame at full stick (about Link's running speed)
constexpr float FAST_MULTIPLIER = 3.0f;
constexpr float SLOW_MULTIPLIER = 0.3f;
constexpr float LOOK_SPEED = 0.06f;  // radians per game frame at full stick
constexpr float MAX_PITCH = 1.5f;    // just under straight up/down
constexpr float STICK_MAX = 80.0f;
constexpr float STICK_DEADZONE = 0.1f;

bool sActive = false;
PlayState* sPlay = nullptr; // the play state / scene the free camera was turned on in
s16 sSceneNum = -1;

Vec3f sEye;
float sYaw = 0.0f;   // 0 = looking along +Z
float sPitch = 0.0f; // positive = looking up
float sFov = 60.0f;

float StickAxis(s8 value) {
    float v = std::clamp(value / STICK_MAX, -1.0f, 1.0f);
    return (std::fabs(v) < STICK_DEADZONE) ? 0.0f : v;
}

Vec3f Forward() {
    return { std::sin(sYaw) * std::cos(sPitch), std::sin(sPitch), std::cos(sYaw) * std::cos(sPitch) };
}

bool CanUseFreeCam(PlayState* play) {
    return play != nullptr && gSaveContext.gameMode == GAMEMODE_NORMAL && play->csCtx.state == CS_STATE_IDLE &&
           play->gameOverCtx.state == GAMEOVER_INACTIVE && play->pauseCtx.state == 0;
}

} // namespace

extern "C" bool FreeCam_IsActive(void) {
    return sActive && gPlayState != nullptr && gPlayState == sPlay;
}

extern "C" bool FreeCam_SetEnabled(bool enabled) {
    if (!enabled) {
        sActive = false;
        sPlay = nullptr;
        return true;
    }

    if (sActive) {
        return true;
    }

    if (!CanUseFreeCam(gPlayState)) {
        return false;
    }

    // Start from wherever the game camera currently is
    const View& view = gPlayState->view;
    sEye = view.eye;
    const float dx = view.lookAt.x - view.eye.x;
    const float dy = view.lookAt.y - view.eye.y;
    const float dz = view.lookAt.z - view.eye.z;
    sYaw = std::atan2(dx, dz);
    sPitch = std::clamp(std::atan2(dy, std::sqrt(dx * dx + dz * dz)), -MAX_PITCH, MAX_PITCH);
    sFov = (view.fovy > 0.0f) ? view.fovy : 60.0f;

    sPlay = gPlayState;
    sSceneNum = gPlayState->sceneNum;
    sActive = true;
    return true;
}

extern "C" void FreeCam_HandleInput(PlayState* play) {
    if (!sActive) {
        return;
    }

    // Turn off on scene changes, cutscenes, game over etc. (the game camera takes back over)
    if (play != sPlay || play->sceneNum != sSceneNum || !CanUseFreeCam(play)) {
        FreeCam_SetEnabled(false);
        return;
    }

    Input* input = &play->state.input[0];
    const OSContPad pad = input->cur;

    // Look: right stick, or the C buttons for keyboard / N64-style setups
    float lookX = StickAxis(pad.right_stick_x);
    float lookY = StickAxis(pad.right_stick_y);
    if (CHECK_BTN_ALL(pad.button, BTN_CLEFT)) {
        lookX -= 1.0f;
    }
    if (CHECK_BTN_ALL(pad.button, BTN_CRIGHT)) {
        lookX += 1.0f;
    }
    if (CHECK_BTN_ALL(pad.button, BTN_CUP)) {
        lookY += 1.0f;
    }
    if (CHECK_BTN_ALL(pad.button, BTN_CDOWN)) {
        lookY -= 1.0f;
    }
    sYaw -= std::clamp(lookX, -1.0f, 1.0f) * LOOK_SPEED; // stick right turns right
    sPitch = std::clamp(sPitch + std::clamp(lookY, -1.0f, 1.0f) * LOOK_SPEED, -MAX_PITCH, MAX_PITCH);

    // Move: left stick flies along the view direction / strafes, R and Z go straight up and down
    float speed = MOVE_SPEED;
    if (CHECK_BTN_ALL(pad.button, BTN_B)) {
        speed *= FAST_MULTIPLIER;
    } else if (CHECK_BTN_ALL(pad.button, BTN_A)) {
        speed *= SLOW_MULTIPLIER;
    }

    const float moveForward = StickAxis(pad.stick_y);
    const float moveRight = StickAxis(pad.stick_x);
    float moveUp = 0.0f;
    if (CHECK_BTN_ALL(pad.button, BTN_R)) {
        moveUp += 1.0f;
    }
    if (CHECK_BTN_ALL(pad.button, BTN_Z)) {
        moveUp -= 1.0f;
    }

    const Vec3f forward = Forward();
    const Vec3f right = { -std::cos(sYaw), 0.0f, std::sin(sYaw) }; // horizontal, screen-right
    sEye.x += (forward.x * moveForward + right.x * moveRight) * speed;
    sEye.y += (forward.y * moveForward + moveUp) * speed;
    sEye.z += (forward.z * moveForward + right.z * moveRight) * speed;

    // Link doesn't get any of this input
    memset(&input->cur, 0, sizeof(input->cur));
    memset(&input->press, 0, sizeof(input->press));
    memset(&input->rel, 0, sizeof(input->rel));
}

extern "C" void FreeCam_ApplyView(PlayState* play) {
    const Vec3f forward = Forward();
    Vec3f eye = sEye;
    Vec3f at = { sEye.x + forward.x * 100.0f, sEye.y + forward.y * 100.0f, sEye.z + forward.z * 100.0f };
    Vec3f up = { 0.0f, 1.0f, 0.0f };

    play->view.fovy = sFov;
    func_800AA358(&play->view, &eye, &at, &up);
}
