/**
 * @file        audio/xaudio2/xaudio2_audio_system.cpp
 * @brief       PARCHE LOCAL - UWP: audio output through XAudio2 2.9 (SDL3 has no UWP backend)
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 *
 * One XAudio2 engine, mastering voice and 5.1 float source voice per guest driver, as xenia's XAudio2 driver
 * did. SubmitFrame converts the guest frame (6 channels, big-endian, one after another) to interleaved
 * little-endian and queues it; each buffer the voice finishes returns one permit to the guest's semaphore
 * (AudioSystem pre-releases queued_frames_ of them when the client registers).
 */

#include <rex/audio/xaudio2/xaudio2_audio_system.h>

#include <array>
#include <atomic>
#include <cstring>
#include <memory>

#include <rex/assert.h>
#include <rex/audio/audio_driver.h>
#include <rex/audio/conversion.h>
#include <rex/audio/downmix.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/thread.h>

#include <windows.h>
#include <xaudio2.h>

#pragma comment(lib, "xaudio2.lib")

REXCVAR_DEFINE_BOOL(audio_mute, false, "Audio", "Mute audio output");
REXCVAR_DEFINE_INT32(audio_ganancia_pct, 100, "Audio", "Output gain in percent (100 = as the game mixes it)");

namespace rex::audio::xaudio2 {

namespace {

constexpr uint32_t kChannels = 6;
constexpr uint32_t kChannelSamples = 256;
constexpr uint32_t kFrameSamples = kChannels * kChannelSamples;
constexpr uint32_t kSampleRate = 48000;
// As many buffers as the guest can have queued (AudioSystem::kMaximumQueuedFrames, protected there): a slot is
// never reused while XAudio2 may still read it.
constexpr uint32_t kBufferCount = 64;

class XAudio2AudioDriver final : public AudioDriver, public IXAudio2VoiceCallback {
 public:
  XAudio2AudioDriver(memory::Memory* memory, rex::thread::Semaphore* semaphore)
      : AudioDriver(memory), semaphore_(semaphore) {}
  ~XAudio2AudioDriver() override { Shutdown(); }

  bool Initialize() {
    HRESULT hr = XAudio2Create(&engine_, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) {
      REXLOG_ERROR("XAudio2: XAudio2Create failed ({:#x})", uint32_t(hr));
      return false;
    }
    hr = engine_->CreateMasteringVoice(&master_);
    if (FAILED(hr)) {
      REXLOG_ERROR("XAudio2: CreateMasteringVoice failed ({:#x})", uint32_t(hr));
      return false;
    }
    WAVEFORMATEXTENSIBLE format = {};
    format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    format.Format.nChannels = kChannels;
    format.Format.nSamplesPerSec = kSampleRate;
    format.Format.wBitsPerSample = 32;
    format.Format.nBlockAlign = kChannels * sizeof(float);
    format.Format.nAvgBytesPerSec = kSampleRate * format.Format.nBlockAlign;
    format.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    format.Samples.wValidBitsPerSample = 32;
    format.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY |
                           SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
    format.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    hr = engine_->CreateSourceVoice(&voice_, &format.Format, 0, XAUDIO2_DEFAULT_FREQ_RATIO, this);
    if (FAILED(hr)) {
      REXLOG_ERROR("XAudio2: CreateSourceVoice failed ({:#x})", uint32_t(hr));
      return false;
    }
    voice_->Start();
    XAUDIO2_VOICE_DETAILS detalles = {};
    master_->GetVoiceDetails(&detalles);
    REXLOG_INFO("XAudio2: 5.1 float voice at {} Hz on a {}-channel device", kSampleRate, detalles.InputChannels);
    return true;
  }

  void Shutdown() {
    if (voice_) {
      voice_->Stop();
      voice_->FlushSourceBuffers();
      voice_->DestroyVoice();  // waits for the callbacks in flight
      voice_ = nullptr;
    }
    if (master_) {
      master_->DestroyVoice();
      master_ = nullptr;
    }
    if (engine_) {
      engine_->StopEngine();
      engine_->Release();
      engine_ = nullptr;
    }
  }

  void SubmitFrame(uint32_t frame_ptr) override {
    // Runs inside the guest callback: convert, queue and return.
    if (!voice_) {
      semaphore_->Release(1, nullptr);
      return;
    }
    const auto input = memory_->TranslateVirtual<const float*>(frame_ptr);
    float* output = buffers_[next_].data();
    next_ = (next_ + 1) % kBufferCount;
    const bool mute = REXCVAR_GET(audio_mute) || IsGameOutputSuppressed();
    if (mute) {
      std::memset(output, 0, kFrameSamples * sizeof(float));
    } else {
      const float gain = GetOutputGain() * float(REXCVAR_GET(audio_ganancia_pct)) / 100.0f;
      conversion::sequential_6_BE_to_interleaved_6_LE(output, input, kChannelSamples, GetSurroundMix(), gain);
    }
    XAUDIO2_BUFFER buffer = {};
    buffer.AudioBytes = kFrameSamples * sizeof(float);
    buffer.pAudioData = reinterpret_cast<const BYTE*>(output);
    if (FAILED(voice_->SubmitSourceBuffer(&buffer))) {
      semaphore_->Release(1, nullptr);  // not queued: give the permit back at once
    }
  }

  // IXAudio2VoiceCallback, on XAudio2's thread.
  void STDMETHODCALLTYPE OnBufferEnd(void*) override { semaphore_->Release(1, nullptr); }
  void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
  void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
  void STDMETHODCALLTYPE OnStreamEnd() override {}
  void STDMETHODCALLTYPE OnBufferStart(void*) override {}
  void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
  void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT error) override {
    REXLOG_ERROR("XAudio2: voice error {:#x}", uint32_t(error));
  }

 private:
  rex::thread::Semaphore* semaphore_;
  IXAudio2* engine_ = nullptr;
  IXAudio2MasteringVoice* master_ = nullptr;
  IXAudio2SourceVoice* voice_ = nullptr;
  std::array<std::array<float, kFrameSamples>, kBufferCount> buffers_{};
  uint32_t next_ = 0;
};

}  // namespace

std::unique_ptr<AudioSystem> XAudio2AudioSystem::Create(runtime::FunctionDispatcher* function_dispatcher) {
  return std::make_unique<XAudio2AudioSystem>(function_dispatcher);
}

XAudio2AudioSystem::XAudio2AudioSystem(runtime::FunctionDispatcher* function_dispatcher)
    : AudioSystem(function_dispatcher) {}

XAudio2AudioSystem::~XAudio2AudioSystem() = default;

void XAudio2AudioSystem::Initialize() {
  AudioSystem::Initialize();
}

X_STATUS XAudio2AudioSystem::CreateDriver(size_t, rex::thread::Semaphore* semaphore, AudioDriver** out_driver) {
  assert_not_null(out_driver);
  auto driver = std::make_unique<XAudio2AudioDriver>(memory_, semaphore);
  if (!driver->Initialize()) {
    return X_STATUS_UNSUCCESSFUL;
  }
  *out_driver = driver.release();
  return X_STATUS_SUCCESS;
}

void XAudio2AudioSystem::DestroyDriver(AudioDriver* driver) {
  assert_not_null(driver);
  delete driver;
}

}  // namespace rex::audio::xaudio2
