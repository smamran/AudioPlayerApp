#include "AudioEngine.h"
#include "ComPtr.h"

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>

struct AudioEngine::WasapiState
{
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> audioClient;
    ComPtr<IAudioRenderClient> renderClient;
    HANDLE eventHandle = nullptr;
    UINT32 bufferFrameCount = 0;
    uint32_t deviceSampleRate = 0;
    uint32_t deviceChannels = 0;
    bool usingResampler = false;
    double resamplerPos = 0.0;

    ~WasapiState()
    {
        if (audioClient)
            audioClient->Stop();
        renderClient.reset();
        audioClient.reset();
        device.reset();
        enumerator.reset();
        if (eventHandle != nullptr)
        {
            CloseHandle (eventHandle);
            eventHandle = nullptr;
        }
    }
};

namespace
{
WAVEFORMATEXTENSIBLE makeFloatFormat (uint32_t sampleRate, uint32_t channels)
{
    static constexpr GUID kSubTypeIeeeFloat = {
        0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
    };

    WAVEFORMATEXTENSIBLE wf {};
    wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wf.Format.nChannels = static_cast<WORD> (channels);
    wf.Format.nSamplesPerSec = sampleRate;
    wf.Format.wBitsPerSample = 32;
    wf.Format.nBlockAlign = static_cast<WORD> (channels * sizeof (float));
    wf.Format.nAvgBytesPerSec = sampleRate * wf.Format.nBlockAlign;
    wf.Format.cbSize = sizeof (WAVEFORMATEXTENSIBLE) - sizeof (WAVEFORMATEX);
    wf.Samples.wValidBitsPerSample = 32;
    wf.dwChannelMask = (channels == 1) ? SPEAKER_FRONT_CENTER : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    wf.SubFormat = kSubTypeIeeeFloat;
    return wf;
}
} // namespace

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine()
{
    shutdown();
}

void AudioEngine::stopRenderThread()
{
    stopThread_.store (true);
    playing_.store (false);

    if (wasapi_ && wasapi_->eventHandle != nullptr)
        SetEvent (wasapi_->eventHandle);

    if (renderThread_.joinable())
        renderThread_.join();
}

void AudioEngine::shutdown()
{
    stopRenderThread();

    std::lock_guard<std::mutex> lock (engineMutex_);
    wasapi_.reset();
    audio_ = AudioBufferData {};
    totalFrames_.store (0);
    sourceSampleRate_.store (0);
    currentFrame_.store (0);
    state_.store (TransportState::Stopped);
}

bool AudioEngine::initWasapiStream (uint32_t sampleRate, uint32_t channels)
{
    wasapi_.reset();

    auto ws = std::make_unique<WasapiState>();
    ws->eventHandle = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    if (ws->eventHandle == nullptr)
        return false;

    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof (IMMDeviceEnumerator), reinterpret_cast<void**> (ws->enumerator.put())))
        || ! ws->enumerator)
    {
        return false;
    }

    if (FAILED (ws->enumerator->GetDefaultAudioEndpoint (eRender, eConsole, ws->device.put())) || ! ws->device)
        return false;

    if (FAILED (ws->device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr,
                                      reinterpret_cast<void**> (ws->audioClient.put())))
        || ! ws->audioClient)
    {
        return false;
    }

    const uint32_t targetChannels = std::clamp<uint32_t> (channels, 1, 2);
    WAVEFORMATEXTENSIBLE requestedFmt = makeFloatFormat (sampleRate, targetChannels);
    constexpr REFERENCE_TIME kBufferDuration = 1000000; // 100 ms in 100-ns units

    // Prefer WASAPI automatic sample-rate conversion to match source rate directly
    HRESULT hr = ws->audioClient->Initialize (
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        kBufferDuration, 0, &requestedFmt.Format, nullptr);

    if (SUCCEEDED (hr))
    {
        ws->deviceSampleRate = sampleRate;
        ws->deviceChannels = targetChannels;
        ws->usingResampler = false;
    }
    else
    {
        WAVEFORMATEX* mixFmt = nullptr;
        if (FAILED (ws->audioClient->GetMixFormat (&mixFmt)) || mixFmt == nullptr)
            return false;

        const uint32_t devRate = mixFmt->nSamplesPerSec;
        const uint32_t devCh = std::clamp<uint32_t> (mixFmt->nChannels, 1, 2);
        CoTaskMemFree (mixFmt);

        WAVEFORMATEXTENSIBLE fallbackFmt = makeFloatFormat (devRate, devCh);
        if (FAILED (ws->audioClient->Initialize (
                AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                kBufferDuration, 0, &fallbackFmt.Format, nullptr)))
        {
            return false;
        }

        ws->deviceSampleRate = devRate;
        ws->deviceChannels = devCh;
        ws->usingResampler = (devRate != sampleRate);
    }

    if (FAILED (ws->audioClient->SetEventHandle (ws->eventHandle)))
        return false;

    if (FAILED (ws->audioClient->GetBufferSize (&ws->bufferFrameCount)) || ws->bufferFrameCount == 0)
        return false;

    if (FAILED (ws->audioClient->GetService (__uuidof (IAudioRenderClient),
                                            reinterpret_cast<void**> (ws->renderClient.put())))
        || ! ws->renderClient)
    {
        return false;
    }

    if (FAILED (ws->audioClient->Start()))
        return false;

    wasapi_ = std::move (ws);
    return true;
}

bool AudioEngine::loadAudio (AudioBufferData data)
{
    if (data.empty())
        return false;

    stopRenderThread();

    {
        std::lock_guard<std::mutex> lock (engineMutex_);
        wasapi_.reset();
        audio_ = std::move (data);
        totalFrames_.store (audio_.totalFrames());
        sourceSampleRate_.store (audio_.sampleRate);
        currentFrame_.store (0);
        state_.store (TransportState::Stopped);

        initWasapiStream (audio_.sampleRate, audio_.channels);
    }

    stopThread_.store (false);
    renderThread_ = std::thread (&AudioEngine::renderLoop, this);
    return true;
}

void AudioEngine::play()
{
    if (! hasAudio())
        return;

    if (currentFrame_.load() >= totalFrames_.load())
        currentFrame_.store (0);

    playing_.store (true);
    state_.store (TransportState::Playing);
    if (wasapi_ && wasapi_->eventHandle != nullptr)
        SetEvent (wasapi_->eventHandle);
}

void AudioEngine::pause()
{
    if (! hasAudio())
        return;

    playing_.store (false);
    state_.store (TransportState::Paused);
}

void AudioEngine::stop()
{
    playing_.store (false);
    currentFrame_.store (0);
    state_.store (TransportState::Stopped);

    std::lock_guard<std::mutex> lock (engineMutex_);
    if (wasapi_)
        wasapi_->resamplerPos = 0.0;
}

void AudioEngine::setVolume (float vol) noexcept
{
    volume_.store (std::clamp (vol, 0.0f, 1.0f));
}

void AudioEngine::setPositionSeconds (double seconds) noexcept
{
    const size_t frames = totalFrames_.load();
    const uint32_t sr = sourceSampleRate_.load();
    if (frames == 0 || sr == 0)
        return;

    const double clamped = std::max (0.0, seconds);
    const size_t targetFrame = std::min<size_t> (frames, static_cast<size_t> (clamped * static_cast<double> (sr)));
    currentFrame_.store (targetFrame);

    if (wasapi_)
        wasapi_->resamplerPos = static_cast<double> (targetFrame);
}

double AudioEngine::getPositionSeconds() const noexcept
{
    const uint32_t sr = sourceSampleRate_.load();
    return sr > 0 ? static_cast<double> (currentFrame_.load()) / static_cast<double> (sr) : 0.0;
}

double AudioEngine::getDurationSeconds() const noexcept
{
    const uint32_t sr = sourceSampleRate_.load();
    return sr > 0 ? static_cast<double> (totalFrames_.load()) / static_cast<double> (sr) : 0.0;
}

void AudioEngine::notifyPlaybackFinished()
{
    playing_.store (false);
    currentFrame_.store (0);
    state_.store (TransportState::Stopped);
    if (HWND hwnd = notifyHwnd_.load())
        PostMessageW (hwnd, WM_APP_PLAYBACK_FINISHED, 0, 0);
}

void AudioEngine::renderSilentTick()
{
    if (playing_.load())
    {
        const size_t sr = sourceSampleRate_.load();
        const size_t total = totalFrames_.load();
        if (sr > 0 && total > 0)
        {
            const size_t next = currentFrame_.load() + (sr / 50);
            if (next < total)
                currentFrame_.store (next);
            else if (looping_.load())
                currentFrame_.store (0);
            else
                notifyPlaybackFinished();
        }
    }
    Sleep (20);
}

bool AudioEngine::fillWasapiBuffer (UINT32 framesAvailable, float* out)
{
    const float vol = volume_.load();
    const uint32_t srcCh = audio_.channels;
    const uint32_t outCh = wasapi_->deviceChannels;
    const size_t srcTotalFrames = audio_.totalFrames();
    const bool loop = looping_.load();
    bool reachedEnd = false;

    auto readChannel = [&] (size_t frameIdx, uint32_t ch) -> float {
        if (srcCh == 1)
            return audio_.samples[frameIdx];
        if (srcCh > 2 && outCh == 2)
            return 0.5f * (audio_.samples[frameIdx * srcCh + ch] + audio_.samples[frameIdx * srcCh + ((ch + 2) % srcCh)]);
        return audio_.samples[frameIdx * srcCh + std::min (ch, srcCh - 1)];
    };

    const double step = wasapi_->usingResampler
                            ? (static_cast<double> (audio_.sampleRate) / static_cast<double> (wasapi_->deviceSampleRate))
                            : 1.0;

    double pos = static_cast<double> (currentFrame_.load());
    if (wasapi_->usingResampler && std::abs (wasapi_->resamplerPos - pos) < 2.0)
        pos = wasapi_->resamplerPos;

    for (UINT32 f = 0; f < framesAvailable; ++f)
    {
        if (pos >= static_cast<double> (srcTotalFrames))
        {
            if (loop)
            {
                pos = 0.0;
            }
            else
            {
                std::memset (out + static_cast<size_t> (f) * outCh, 0,
                             static_cast<size_t> (framesAvailable - f) * outCh * sizeof (float));
                reachedEnd = true;
                break;
            }
        }

        const size_t i0 = static_cast<size_t> (pos);
        const size_t i1 = std::min (i0 + 1, srcTotalFrames - 1);
        const float frac = wasapi_->usingResampler ? static_cast<float> (pos - static_cast<double> (i0)) : 0.0f;

        for (uint32_t ch = 0; ch < outCh; ++ch)
        {
            const float s0 = readChannel (i0, ch);
            const float s = (frac > 0.0f) ? (s0 + (readChannel (i1, ch) - s0) * frac) : s0;
            out[static_cast<size_t> (f) * outCh + ch] = std::clamp (s * vol, -1.0f, 1.0f);
        }
        pos += step;
    }

    wasapi_->resamplerPos = reachedEnd ? 0.0 : pos;
    currentFrame_.store (reachedEnd ? 0 : std::min (srcTotalFrames, static_cast<size_t> (pos)));
    return reachedEnd;
}

void AudioEngine::renderLoop()
{
    CoInitializeEx (nullptr, COINIT_MULTITHREADED);

    while (! stopThread_.load())
    {
        HANDLE evt = nullptr;
        {
            std::lock_guard<std::mutex> lock (engineMutex_);
            if (wasapi_)
                evt = wasapi_->eventHandle;
        }

        if (evt == nullptr)
        {
            renderSilentTick();
            continue;
        }

        WaitForSingleObject (evt, 25);
        if (stopThread_.load())
            break;

        std::lock_guard<std::mutex> lock (engineMutex_);
        if (! wasapi_ || ! wasapi_->audioClient || ! wasapi_->renderClient)
            continue;

        UINT32 padding = 0;
        const HRESULT padHr = wasapi_->audioClient->GetCurrentPadding (&padding);
        if (FAILED (padHr))
        {
            if (padHr == AUDCLNT_E_DEVICE_INVALIDATED && ! audio_.empty())
                initWasapiStream (audio_.sampleRate, audio_.channels);
            continue;
        }

        const UINT32 framesAvailable = wasapi_->bufferFrameCount - padding;
        if (framesAvailable == 0)
            continue;

        BYTE* rawOut = nullptr;
        if (FAILED (wasapi_->renderClient->GetBuffer (framesAvailable, &rawOut)) || rawOut == nullptr)
            continue;

        float* out = reinterpret_cast<float*> (rawOut);
        if (! playing_.load() || audio_.empty())
        {
            std::memset (out, 0, static_cast<size_t> (framesAvailable) * wasapi_->deviceChannels * sizeof (float));
            wasapi_->renderClient->ReleaseBuffer (framesAvailable, AUDCLNT_BUFFERFLAGS_SILENT);
            continue;
        }

        const bool reachedEnd = fillWasapiBuffer (framesAvailable, out);
        wasapi_->renderClient->ReleaseBuffer (framesAvailable, 0);

        if (reachedEnd)
            notifyPlaybackFinished();
    }

    CoUninitialize();
}
