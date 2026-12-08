// UWP (Xbox One): SDL3 audio stream calls of the cutscene player on XAudio2 (see nfsmw_flujo_audio_uwp.h).

#include "nfsmw_flujo_audio_uwp.h"

#include <atomic>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <windows.h>
#include <xaudio2.h>

#pragma comment(lib, "xaudio2.lib")

namespace {

thread_local std::string g_error;

}  // namespace

struct SDL_AudioStream final : public IXAudio2VoiceCallback {
  IXAudio2* motor = nullptr;
  IXAudio2MasteringVoice* maestra = nullptr;
  IXAudio2SourceVoice* voz = nullptr;
  std::atomic<int> en_cola{0};
  // Each submitted block lives until the voice says it has finished with it (OnBufferEnd, in order).
  std::mutex mutex;
  std::deque<std::vector<uint8_t>> bloques;

  void STDMETHODCALLTYPE OnBufferEnd(void*) override {
    std::lock_guard<std::mutex> guard(mutex);
    if (!bloques.empty()) {
      en_cola.fetch_sub(int(bloques.front().size()), std::memory_order_acq_rel);
      bloques.pop_front();
    }
  }
  void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
  void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
  void STDMETHODCALLTYPE OnStreamEnd() override {}
  void STDMETHODCALLTYPE OnBufferStart(void*) override {}
  void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
  void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override {}
};

SDL_AudioStream* SDL_OpenAudioDeviceStream(uint32_t, const SDL_AudioSpec* spec, void*, void*) {
  if (!spec || spec->format != SDL_AUDIO_F32LE || spec->channels <= 0 || spec->freq <= 0) {
    g_error = "formato no admitido";
    return nullptr;
  }
  auto flujo = std::make_unique<SDL_AudioStream>();
  HRESULT hr = XAudio2Create(&flujo->motor, 0, XAUDIO2_DEFAULT_PROCESSOR);
  if (SUCCEEDED(hr)) hr = flujo->motor->CreateMasteringVoice(&flujo->maestra);
  if (SUCCEEDED(hr)) {
    WAVEFORMATEX formato = {};
    formato.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    formato.nChannels = WORD(spec->channels);
    formato.nSamplesPerSec = DWORD(spec->freq);
    formato.wBitsPerSample = 32;
    formato.nBlockAlign = WORD(spec->channels * sizeof(float));
    formato.nAvgBytesPerSec = formato.nSamplesPerSec * formato.nBlockAlign;
    hr = flujo->motor->CreateSourceVoice(&flujo->voz, &formato, 0, XAUDIO2_MAX_FREQ_RATIO, flujo.get());
  }
  if (FAILED(hr)) {
    g_error = "XAudio2 fallo con " + std::to_string(uint32_t(hr));
    SDL_DestroyAudioStream(flujo.release());
    return nullptr;
  }
  return flujo.release();
}

bool SDL_ResumeAudioStreamDevice(SDL_AudioStream* flujo) {
  return flujo && SUCCEEDED(flujo->voz->Start());
}

bool SDL_PutAudioStreamData(SDL_AudioStream* flujo, const void* datos, int bytes) {
  if (!flujo || bytes <= 0) {
    return bytes == 0;
  }
  XAUDIO2_BUFFER bufer = {};
  {
    std::lock_guard<std::mutex> guard(flujo->mutex);
    flujo->bloques.emplace_back(static_cast<const uint8_t*>(datos), static_cast<const uint8_t*>(datos) + bytes);
    bufer.AudioBytes = UINT32(bytes);
    bufer.pAudioData = flujo->bloques.back().data();
    flujo->en_cola.fetch_add(bytes, std::memory_order_acq_rel);
  }
  if (FAILED(flujo->voz->SubmitSourceBuffer(&bufer))) {
    std::lock_guard<std::mutex> guard(flujo->mutex);
    flujo->en_cola.fetch_sub(bytes, std::memory_order_acq_rel);
    flujo->bloques.pop_back();
    g_error = "SubmitSourceBuffer fallo";
    return false;
  }
  return true;
}

int SDL_GetAudioStreamQueued(SDL_AudioStream* flujo) {
  return flujo ? flujo->en_cola.load(std::memory_order_acquire) : 0;
}

bool SDL_ClearAudioStream(SDL_AudioStream* flujo) {
  // The flushed buffers still get their OnBufferEnd, which frees them and lowers the count.
  return flujo && SUCCEEDED(flujo->voz->FlushSourceBuffers());
}

void SDL_DestroyAudioStream(SDL_AudioStream* flujo) {
  if (!flujo) {
    return;
  }
  if (flujo->voz) {
    flujo->voz->Stop();
    flujo->voz->DestroyVoice();  // waits for the callbacks in flight
  }
  if (flujo->maestra) flujo->maestra->DestroyVoice();
  if (flujo->motor) flujo->motor->Release();
  delete flujo;
}

const char* SDL_GetError() {
  return g_error.c_str();
}
