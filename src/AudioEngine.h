#pragma once

#include "AudioDecoder.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

constexpr UINT WM_APP_PLAYBACK_FINISHED = WM_APP + 101;

class AudioEngine
{
public:
    enum class TransportState
    {
        Stopped,
        Playing,
        Paused
    };

    AudioEngine();
    ~AudioEngine();

    AudioEngine (const AudioEngine&) = delete;
    AudioEngine& operator= (const AudioEngine&) = delete;

    void setNotifyWindow (HWND hwnd) noexcept { notifyHwnd_.store (hwnd); }

    // Loads decoded audio into the engine, resets position to 0, and leaves transport Stopped.
    bool loadAudio (AudioBufferData data);
    void shutdown();

    void play();
    void pause();
    void stop();

    void setLooping (bool loop) noexcept { looping_.store (loop); }
    bool isLooping() const noexcept { return looping_.load(); }

    void setVolume (float vol) noexcept;
    float getVolume() const noexcept { return volume_.load(); }

    void setPositionSeconds (double seconds) noexcept;
    double getPositionSeconds() const noexcept;
    double getDurationSeconds() const noexcept;

    bool hasAudio() const noexcept { return totalFrames_.load() > 0; }
    TransportState getState() const noexcept { return state_.load(); }

    const AudioBufferData& getAudioData() const noexcept { return audio_; }

private:
    struct WasapiState;

    bool initWasapiStream (uint32_t sampleRate, uint32_t channels);
    void stopRenderThread();
    void renderLoop();
    void renderSilentTick();
    bool fillWasapiBuffer (UINT32 framesAvailable, float* out);
    void notifyPlaybackFinished();

    mutable std::mutex engineMutex_;
    AudioBufferData audio_;

    std::atomic<HWND> notifyHwnd_ { nullptr };
    std::atomic<TransportState> state_ { TransportState::Stopped };
    std::atomic<bool> playing_ { false };
    std::atomic<bool> looping_ { false };
    std::atomic<float> volume_ { 0.8f };
    std::atomic<size_t> currentFrame_ { 0 };
    std::atomic<size_t> totalFrames_ { 0 };
    std::atomic<uint32_t> sourceSampleRate_ { 0 };
    std::atomic<bool> stopThread_ { false };

    std::unique_ptr<WasapiState> wasapi_;
    std::thread renderThread_;
};
