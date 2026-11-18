#pragma once
#ifdef __cplusplus

#include <cstddef>
#include <cstdint>
#include <string>

// Plays arbitrary sound files (wav, mp3, flac, ogg vorbis) on top of the game's own audio.
//
// The files are read from the loaded archives, so anything placed in soh/assets/custom/ ends up in soh.o2r
// (e.g. soh/assets/custom/sounds/dice/good_roll.mp3 -> "sounds/dice/good_roll.mp3"). A mod .o2r can also
// provide or override them.
//
// Sounds are decoded once on first use and cached. They are mixed straight into the final output on the audio
// thread, so they don't use any of the game's sequence players and can overlap with each other freely.
namespace CustomSfx {

// Starts playing a sound. volume is a plain multiplier (1.0 = as recorded).
// Returns false if the file couldn't be found or decoded (an error is logged once per file).
bool Play(const std::string& path, float volume = 1.0f);

// Stops every custom sound that is currently playing.
void StopAll();

// Audio thread only. Adds the playing sounds into one block of the game's output:
// interleaved stereo, signed 16-bit, 32 kHz.
void MixIntoGameAudio(int16_t* samples, size_t numFrames);

} // namespace CustomSfx

#endif
