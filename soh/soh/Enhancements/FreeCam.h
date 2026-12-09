#ifndef SOH_FREECAM_H
#define SOH_FREECAM_H

#include <stdbool.h>

// Free camera ("photo mode"): fly the camera around with controller 1 while Link stands still.
//   Left stick: move    Right stick / C buttons: look    R / Z: up / down    Hold B: faster    Hold A: slower
// The HUD is hidden while it's on. It turns itself off on cutscenes, scene changes and game over.

#ifdef __cplusplus
extern "C" {
#endif

struct PlayState;

bool FreeCam_IsActive(void);

// Returns false if the free camera can't be turned on right now (not in gameplay, in a cutscene, ...)
bool FreeCam_SetEnabled(bool enabled);

// Called once per frame from Play_Main, before Play_Update: moves the free camera from controller 1, then clears
// controller 1's input so Link (and the pause menu) don't react to it
void FreeCam_HandleInput(struct PlayState* play);

// Called from Camera_Update for the active camera: applies the free camera's position to play->view
void FreeCam_ApplyView(struct PlayState* play);

#ifdef __cplusplus
}
#endif

#endif // SOH_FREECAM_H
