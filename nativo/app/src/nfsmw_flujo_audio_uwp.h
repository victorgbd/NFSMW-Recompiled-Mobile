#pragma once

/*
 * UWP (Xbox One): the few SDL3 audio stream calls the WMV3 cutscene player uses (nfsmw_video_wmv3.cpp), on
 * XAudio2. SDL3 has no UWP backend; this keeps the player's code as it is on every other platform.
 *
 * Only what the player needs: one playback stream of interleaved float samples, how many bytes are still
 * queued, clearing it and closing it. XAudio2 resamples to the device like SDL does.
 */

#include <cstdint>

struct SDL_AudioStream;

enum SDL_AudioFormat : uint32_t { SDL_AUDIO_F32LE = 0x8120 };
constexpr uint32_t SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK = 0xFFFFFFFFu;

struct SDL_AudioSpec {
  SDL_AudioFormat format = SDL_AUDIO_F32LE;
  int channels = 0;
  int freq = 0;
};

// Null if XAudio2 cannot open a voice (SDL_GetError says why). The callback arguments must be null.
SDL_AudioStream* SDL_OpenAudioDeviceStream(uint32_t device, const SDL_AudioSpec* spec, void* callback,
                                           void* userdata);
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream* stream);
bool SDL_PutAudioStreamData(SDL_AudioStream* stream, const void* data, int bytes);
// Bytes submitted that the voice has not finished playing.
int SDL_GetAudioStreamQueued(SDL_AudioStream* stream);
bool SDL_ClearAudioStream(SDL_AudioStream* stream);
void SDL_DestroyAudioStream(SDL_AudioStream* stream);
const char* SDL_GetError();
