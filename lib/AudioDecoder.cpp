#include "AudioDecoder.h"
#include "ComPtr.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"

#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include <neaacdec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cwctype>

std::vector<std::pair<float, float>> AudioBufferData::buildWaveformPeaks (int numBuckets) const
{
    std::vector<std::pair<float, float>> peaks;
    const size_t frames = totalFrames();
    if (numBuckets <= 0 || frames == 0 || channels == 0)
        return peaks;

    peaks.resize (static_cast<size_t> (numBuckets), { 0.0f, 0.0f });
    for (int b = 0; b < numBuckets; ++b)
    {
        const size_t startFrame = (static_cast<size_t> (b) * frames) / static_cast<size_t> (numBuckets);
        size_t endFrame = (static_cast<size_t> (b + 1) * frames) / static_cast<size_t> (numBuckets);
        if (endFrame <= startFrame)
            endFrame = std::min (frames, startFrame + 1);

        float minVal = 1.0f;
        float maxVal = -1.0f;

        // Subsample long buckets so peak extraction stays fast even on multi-hour files
        const size_t span = endFrame - startFrame;
        const size_t step = std::max<size_t> (1, span / 256);

        for (size_t f = startFrame; f < endFrame; f += step)
        {
            float mono = 0.0f;
            const size_t base = f * channels;
            for (uint32_t ch = 0; ch < channels; ++ch)
                mono += samples[base + ch];
            mono /= static_cast<float> (channels);

            minVal = std::min (minVal, mono);
            maxVal = std::max (maxVal, mono);
        }

        if (minVal > maxVal)
        {
            minVal = 0.0f;
            maxVal = 0.0f;
        }
        peaks[static_cast<size_t> (b)] = { std::clamp (minVal, -1.0f, 1.0f), std::clamp (maxVal, -1.0f, 1.0f) };
    }
    return peaks;
}

std::wstring getLowerExtension (const std::wstring& path)
{
    const size_t slash = path.find_last_of (L"\\/");
    const size_t dot = path.find_last_of (L'.');
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash))
        return {};

    std::wstring ext = path.substr (dot);
    for (wchar_t& ch : ext)
        ch = static_cast<wchar_t> (std::towlower (ch));
    return ext;
}

bool isSupportedAudioExtension (const std::wstring& ext)
{
    std::wstring lower = ext;
    for (wchar_t& ch : lower)
        ch = static_cast<wchar_t> (std::towlower (ch));

    static constexpr const wchar_t* kSupported[] = {
        L".wav", L".mp3", L".flac", L".aac", L".m4a", L".ogg", L".aif", L".aiff", L".wma"
    };
    for (const wchar_t* candidate : kSupported)
    {
        if (lower == candidate)
            return true;
    }
    return false;
}

std::wstring findFirstAudioFileInDirectory (const std::wstring& dirPath)
{
    std::wstring baseDir = dirPath;
    if (! baseDir.empty() && baseDir.back() != L'\\' && baseDir.back() != L'/')
        baseDir.push_back (L'\\');
    const std::wstring pattern = baseDir + L"*";

    WIN32_FIND_DATAW fd {};
    HANDLE hFind = FindFirstFileW (pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE)
        return {};

    std::wstring result;
    do
    {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            const std::wstring name (fd.cFileName);
            if (isSupportedAudioExtension (getLowerExtension (name)))
            {
                result = baseDir + name;
                break;
            }
        }
    } while (FindNextFileW (hFind, &fd));

    FindClose (hFind);
    return result;
}

namespace
{
bool readFileBytes (const std::wstring& filePath, std::vector<uint8_t>& outBytes)
{
    HANDLE hFile = CreateFileW (filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
        return false;

    LARGE_INTEGER fileSize {};
    if (! GetFileSizeEx (hFile, &fileSize) || fileSize.QuadPart <= 0 || fileSize.QuadPart > (1LL << 30))
    {
        CloseHandle (hFile);
        return false;
    }

    outBytes.resize (static_cast<size_t> (fileSize.QuadPart));
    size_t totalRead = 0;
    while (totalRead < outBytes.size())
    {
        const DWORD chunk = static_cast<DWORD> (std::min<size_t> (outBytes.size() - totalRead, 64u * 1024u * 1024u));
        DWORD bytesRead = 0;
        if (! ReadFile (hFile, outBytes.data() + totalRead, chunk, &bytesRead, nullptr) || bytesRead == 0)
        {
            CloseHandle (hFile);
            outBytes.clear();
            return false;
        }
        totalRead += bytesRead;
    }

    CloseHandle (hFile);
    return true;
}

// Reads PCM float32 frames either in a single bulk pass (when frame count is known) or in chunks.
template <typename ReadFn>
std::vector<float> readPcmFrames (uint64_t knownFrames, uint32_t channels, ReadFn&& readFn)
{
    std::vector<float> pcm;
    if (knownFrames > 0)
    {
        pcm.resize (static_cast<size_t> (knownFrames * channels));
        const uint64_t framesRead = readFn (knownFrames, pcm.data());
        pcm.resize (static_cast<size_t> (framesRead * channels));
        return pcm;
    }

    constexpr uint64_t kChunkFrames = 8192;
    std::vector<float> chunk (kChunkFrames * channels);
    while (true)
    {
        const uint64_t readFrames = readFn (kChunkFrames, chunk.data());
        if (readFrames == 0)
            break;
        pcm.insert (pcm.end(), chunk.begin(), chunk.begin() + static_cast<ptrdiff_t> (readFrames * channels));
    }
    return pcm;
}

bool decodeWithDrWav (const std::vector<uint8_t>& bytes, AudioBufferData& out)
{
    drwav wav {};
    if (! drwav_init_memory (&wav, bytes.data(), bytes.size(), nullptr))
        return false;

    if (wav.sampleRate > 0 && wav.channels > 0)
    {
        out.sampleRate = wav.sampleRate;
        out.channels = wav.channels;
        out.samples = readPcmFrames (wav.totalPCMFrameCount, wav.channels, [&] (uint64_t n, float* dst) {
            return drwav_read_pcm_frames_f32 (&wav, n, dst);
        });
    }

    drwav_uninit (&wav);
    return ! out.empty();
}

bool decodeWithDrFlac (const std::vector<uint8_t>& bytes, AudioBufferData& out)
{
    drflac* flac = drflac_open_memory (bytes.data(), bytes.size(), nullptr);
    if (flac == nullptr)
        return false;

    if (flac->sampleRate > 0 && flac->channels > 0)
    {
        out.sampleRate = flac->sampleRate;
        out.channels = flac->channels;
        out.samples = readPcmFrames (flac->totalPCMFrameCount, flac->channels, [&] (uint64_t n, float* dst) {
            return drflac_read_pcm_frames_f32 (flac, n, dst);
        });
    }

    drflac_close (flac);
    return ! out.empty();
}

bool decodeWithDrMp3 (const std::vector<uint8_t>& bytes, AudioBufferData& out)
{
    drmp3 mp3 {};
    if (! drmp3_init_memory (&mp3, bytes.data(), bytes.size(), nullptr))
        return false;

    if (mp3.sampleRate > 0 && mp3.channels > 0)
    {
        out.sampleRate = mp3.sampleRate;
        out.channels = mp3.channels;
        out.samples = readPcmFrames (0, mp3.channels, [&] (uint64_t n, float* dst) {
            return drmp3_read_pcm_frames_f32 (&mp3, n, dst);
        });
    }

    drmp3_uninit (&mp3);
    return ! out.empty();
}

bool decodeWithStbVorbis (const std::vector<uint8_t>& bytes, AudioBufferData& out)
{
    int error = 0;
    stb_vorbis* vorbis = stb_vorbis_open_memory (bytes.data(), static_cast<int> (bytes.size()), &error, nullptr);
    if (vorbis == nullptr)
        return false;

    const stb_vorbis_info info = stb_vorbis_get_info (vorbis);
    if (info.sample_rate > 0 && info.channels > 0)
    {
        out.sampleRate = info.sample_rate;
        out.channels = static_cast<uint32_t> (info.channels);
        out.samples = readPcmFrames (0, out.channels, [&] (uint64_t n, float* dst) {
            const int got = stb_vorbis_get_samples_float_interleaved (
                vorbis, info.channels, dst, static_cast<int> (n * out.channels));
            return got > 0 ? static_cast<uint64_t> (got) : 0ULL;
        });
    }

    stb_vorbis_close (vorbis);
    return ! out.empty();
}

uint16_t readBE16 (const uint8_t* p)
{
    return static_cast<uint16_t> ((static_cast<uint16_t> (p[0]) << 8) | p[1]);
}

uint32_t readBE32 (const uint8_t* p)
{
    return (static_cast<uint32_t> (p[0]) << 24)
           | (static_cast<uint32_t> (p[1]) << 16)
           | (static_cast<uint32_t> (p[2]) << 8)
           | static_cast<uint32_t> (p[3]);
}

uint32_t readLE32 (const uint8_t* p)
{
    return static_cast<uint32_t> (p[0])
           | (static_cast<uint32_t> (p[1]) << 8)
           | (static_cast<uint32_t> (p[2]) << 16)
           | (static_cast<uint32_t> (p[3]) << 24);
}

// Decodes 80-bit big-endian IEEE-754 extended float used in AIFF COMM chunks.
double decodeExtended80 (const uint8_t* p)
{
    const int sign = (p[0] & 0x80) ? -1 : 1;
    const int exponent = ((p[0] & 0x7F) << 8) | p[1];
    uint64_t mantissa = 0;
    for (int i = 0; i < 8; ++i)
        mantissa = (mantissa << 8) | p[2 + i];

    if ((exponent == 0 && mantissa == 0) || exponent == 0x7FFF)
        return 0.0;

    return sign * std::ldexp (static_cast<double> (mantissa), exponent - 16383 - 63);
}

bool decodeWithAiff (const std::vector<uint8_t>& bytes, AudioBufferData& out)
{
    if (bytes.size() < 12 || std::memcmp (bytes.data(), "FORM", 4) != 0)
        return false;

    const bool isAiff = std::memcmp (bytes.data() + 8, "AIFF", 4) == 0;
    const bool isAifc = std::memcmp (bytes.data() + 8, "AIFC", 4) == 0;
    if (! isAiff && ! isAifc)
        return false;

    uint16_t numChannels = 0;
    uint32_t numFrames = 0;
    uint16_t sampleBits = 0;
    double sampleRate = 0.0;
    std::array<char, 4> compression { 'N', 'O', 'N', 'E' };
    size_t ssndOffset = 0;
    uint32_t ssndSize = 0;
    bool hasComm = false;
    bool hasSsnd = false;

    size_t pos = 12;
    while (pos + 8 <= bytes.size())
    {
        const uint8_t* hdr = bytes.data() + pos;
        const uint32_t chunkSize = readBE32 (hdr + 4);
        const size_t dataStart = pos + 8;
        if (dataStart > bytes.size())
            break;
        const size_t avail = std::min<size_t> (chunkSize, bytes.size() - dataStart);

        if (std::memcmp (hdr, "COMM", 4) == 0 && avail >= 18)
        {
            const uint8_t* comm = bytes.data() + dataStart;
            numChannels = readBE16 (comm);
            numFrames = readBE32 (comm + 2);
            sampleBits = readBE16 (comm + 6);
            sampleRate = decodeExtended80 (comm + 8);
            if (isAifc && avail >= 22)
                std::memcpy (compression.data(), comm + 18, 4);
            hasComm = true;
        }
        else if (std::memcmp (hdr, "SSND", 4) == 0 && avail >= 8)
        {
            const uint32_t offset = readBE32 (bytes.data() + dataStart);
            if (8 + offset <= avail)
            {
                ssndOffset = dataStart + 8 + offset;
                ssndSize = static_cast<uint32_t> (avail - 8 - offset);
                hasSsnd = true;
            }
        }

        const size_t paddedSize = static_cast<size_t> (chunkSize) + (chunkSize & 1u);
        if (dataStart + paddedSize <= pos)
            break;
        pos = dataStart + paddedSize;
    }

    if (! hasComm || ! hasSsnd || numChannels == 0 || numFrames == 0 || sampleRate <= 0.0)
        return false;

    const bool isNone = std::memcmp (compression.data(), "NONE", 4) == 0;
    const bool isSowt = std::memcmp (compression.data(), "sowt", 4) == 0;
    const bool isFl32 = std::memcmp (compression.data(), "fl32", 4) == 0 || std::memcmp (compression.data(), "FL32", 4) == 0;
    const bool isFl64 = std::memcmp (compression.data(), "fl64", 4) == 0 || std::memcmp (compression.data(), "FL64", 4) == 0;
    if (! isNone && ! isSowt && ! isFl32 && ! isFl64)
        return false;

    const size_t bytesPerSample = (sampleBits + 7) / 8;
    if (bytesPerSample == 0)
        return false;

    const size_t frameStride = bytesPerSample * numChannels;
    const size_t maxFrames = std::min<size_t> (numFrames, ssndSize / frameStride);
    if (maxFrames == 0)
        return false;

    std::vector<float> pcm;
    pcm.reserve (maxFrames * numChannels);
    const uint8_t* src = bytes.data() + ssndOffset;

    for (size_t f = 0; f < maxFrames; ++f)
    {
        for (uint16_t ch = 0; ch < numChannels; ++ch)
        {
            const uint8_t* p = src + (f * numChannels + ch) * bytesPerSample;
            float sample = 0.0f;

            if (isFl32 && bytesPerSample == 4)
            {
                const uint32_t raw = readBE32 (p);
                std::memcpy (&sample, &raw, sizeof (float));
            }
            else if (isFl64 && bytesPerSample == 8)
            {
                const uint64_t raw = (static_cast<uint64_t> (readBE32 (p)) << 32) | readBE32 (p + 4);
                double d = 0.0;
                std::memcpy (&d, &raw, sizeof (double));
                sample = static_cast<float> (d);
            }
            else if (bytesPerSample == 1)
            {
                sample = static_cast<float> (static_cast<int8_t> (p[0])) / 128.0f;
            }
            else if (bytesPerSample == 2)
            {
                const uint16_t u = isSowt ? static_cast<uint16_t> (p[0] | (p[1] << 8)) : readBE16 (p);
                sample = static_cast<float> (static_cast<int16_t> (u)) / 32768.0f;
            }
            else if (bytesPerSample == 3)
            {
                int32_t v = isSowt
                                ? (p[0] | (p[1] << 8) | (p[2] << 16))
                                : ((p[0] << 16) | (p[1] << 8) | p[2]);
                if (v & 0x800000)
                    v |= ~0xFFFFFF;
                sample = static_cast<float> (v) / 8388608.0f;
            }
            else if (bytesPerSample == 4)
            {
                const uint32_t u = isSowt ? readLE32 (p) : readBE32 (p);
                sample = static_cast<float> (static_cast<double> (static_cast<int32_t> (u)) / 2147483648.0);
            }

            pcm.push_back (std::clamp (sample, -1.0f, 1.0f));
        }
    }

    out.sampleRate = static_cast<uint32_t> (std::llround (sampleRate));
    out.channels = numChannels;
    out.samples = std::move (pcm);
    return ! out.empty();
}

struct MFInitializer
{
    bool ok = false;
    MFInitializer() { ok = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_NOSOCKET)); }
    ~MFInitializer()
    {
        if (ok)
            MFShutdown();
    }
};

bool decodeWithWmf (const std::wstring& filePath, AudioBufferData& out)
{
    static MFInitializer mfInit;
    if (! mfInit.ok)
        return false;

    ComPtr<IMFSourceReader> reader;
    if (FAILED (MFCreateSourceReaderFromURL (filePath.c_str(), nullptr, reader.put())) || ! reader)
        return false;

    reader->SetStreamSelection (static_cast<DWORD> (MF_SOURCE_READER_ALL_STREAMS), FALSE);
    reader->SetStreamSelection (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);

    auto configureOutputType = [&reader] (const GUID& subType) -> bool {
        ComPtr<IMFMediaType> type;
        if (FAILED (MFCreateMediaType (type.put())) || ! type)
            return false;
        type->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        type->SetGUID (MF_MT_SUBTYPE, subType);
        return SUCCEEDED (reader->SetCurrentMediaType (
            static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, type.get()));
    };

    const bool isFloat = configureOutputType (MFAudioFormat_Float);
    if (! isFloat && ! configureOutputType (MFAudioFormat_PCM))
        return false;

    ComPtr<IMFMediaType> actualType;
    if (FAILED (reader->GetCurrentMediaType (
            static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), actualType.put()))
        || ! actualType)
    {
        return false;
    }

    UINT32 sampleRate = 0;
    UINT32 numChannels = 0;
    UINT32 bitsPerSample = 0;
    actualType->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &sampleRate);
    actualType->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &numChannels);
    actualType->GetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, &bitsPerSample);
    if (sampleRate == 0 || numChannels == 0)
        return false;

    std::vector<float> pcm;
    while (true)
    {
        DWORD flags = 0;
        LONGLONG timeStamp = 0;
        ComPtr<IMFSample> sample;
        const HRESULT hr = reader->ReadSample (
            static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, &timeStamp, sample.put());
        if (FAILED (hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM))
            break;

        ComPtr<IMFMediaBuffer> buffer;
        if (! sample || FAILED (sample->ConvertToContiguousBuffer (buffer.put())) || ! buffer)
            continue;

        BYTE* pData = nullptr;
        DWORD cbLength = 0;
        if (SUCCEEDED (buffer->Lock (&pData, nullptr, &cbLength)) && pData != nullptr)
        {
            if (isFloat && bitsPerSample == 32)
            {
                const float* floatData = reinterpret_cast<const float*> (pData);
                pcm.insert (pcm.end(), floatData, floatData + (cbLength / sizeof (float)));
            }
            else if (bitsPerSample == 16)
            {
                const int16_t* pcm16 = reinterpret_cast<const int16_t*> (pData);
                const size_t count = cbLength / sizeof (int16_t);
                pcm.reserve (pcm.size() + count);
                for (size_t i = 0; i < count; ++i)
                    pcm.push_back (static_cast<float> (pcm16[i]) / 32768.0f);
            }
            buffer->Unlock();
        }
    }

    if (pcm.empty())
        return false;

    out.sampleRate = sampleRate;
    out.channels = numChannels;
    out.samples = std::move (pcm);
    return ! out.empty();
}

bool decodeWithFaad2 (const std::vector<uint8_t>& bytes, AudioBufferData& out)
{
    if (bytes.size() < 4)
        return false;

    NeAACDecHandle hDecoder = NeAACDecOpen();
    if (hDecoder == nullptr)
        return false;

    NeAACDecConfigurationPtr config = NeAACDecGetCurrentConfiguration (hDecoder);
    config->outputFormat = FAAD_FMT_FLOAT;
    NeAACDecSetConfiguration (hDecoder, config);

    unsigned long sRate = 0;
    unsigned char chans = 0;
    auto* dataPtr = const_cast<unsigned char*> (bytes.data());
    const unsigned long dataSize = static_cast<unsigned long> (bytes.size());

    // Locate ADTS syncword (0xFFF)
    unsigned long startOffset = 0;
    while (startOffset + 1 < dataSize)
    {
        if (dataPtr[startOffset] == 0xFF && (dataPtr[startOffset + 1] & 0xF6) == 0xF0)
            break;
        ++startOffset;
    }
    if (startOffset >= dataSize)
        startOffset = 0;

    const long initRes = NeAACDecInit (hDecoder, dataPtr + startOffset, dataSize - startOffset, &sRate, &chans);
    if (initRes < 0 || sRate == 0 || chans == 0)
    {
        NeAACDecClose (hDecoder);
        return false;
    }

    std::vector<float> pcm;
    unsigned long curOffset = startOffset + static_cast<unsigned long> (initRes);
    while (curOffset < dataSize)
    {
        NeAACDecFrameInfo frameInfo {};
        void* decoded = NeAACDecDecode (hDecoder, &frameInfo, dataPtr + curOffset, dataSize - curOffset);

        if (frameInfo.bytesconsumed == 0 && frameInfo.error != 0)
        {
            ++curOffset;
            continue;
        }

        curOffset += frameInfo.bytesconsumed;
        if (frameInfo.error == 0 && frameInfo.samples > 0 && decoded != nullptr)
        {
            const float* floatPcm = static_cast<const float*> (decoded);
            pcm.insert (pcm.end(), floatPcm, floatPcm + frameInfo.samples);
        }
    }

    NeAACDecClose (hDecoder);
    if (pcm.empty())
        return false;

    out.sampleRate = static_cast<uint32_t> (sRate);
    out.channels = chans;
    out.samples = std::move (pcm);
    return ! out.empty();
}

using ByteDecoderFn = bool (*) (const std::vector<uint8_t>&, AudioBufferData&);

struct ExtensionDecoderEntry
{
    const wchar_t* ext;
    ByteDecoderFn primaryByteDecoder;
    bool allowWmfPrimary;
    bool allowWmfFallback;
};

constexpr ExtensionDecoderEntry kDecoderTable[] = {
    { L".wav",  decodeWithDrWav,     false, true  },
    { L".mp3",  decodeWithDrMp3,     false, true  },
    { L".flac", decodeWithDrFlac,    false, true  },
    { L".ogg",  decodeWithStbVorbis, false, true  },
    { L".aif",  decodeWithAiff,      false, false },
    { L".aiff", decodeWithAiff,      false, false },
    { L".aac",  decodeWithFaad2,     true,  false },
    { L".m4a",  decodeWithFaad2,     true,  false },
    { L".wma",  nullptr,             true,  false },
};
} // namespace

bool decodeAudioFile (const std::wstring& filePath, AudioBufferData& outData, std::string* outError)
{
    outData = AudioBufferData {};
    const std::wstring ext = getLowerExtension (filePath);

    std::vector<uint8_t> bytes;
    const bool haveBytes = readFileBytes (filePath, bytes);

    for (const auto& entry : kDecoderTable)
    {
        if (ext != entry.ext)
            continue;

        if (entry.allowWmfPrimary && decodeWithWmf (filePath, outData))
            return true;
        if (haveBytes && entry.primaryByteDecoder != nullptr && entry.primaryByteDecoder (bytes, outData))
            return true;
        if (entry.allowWmfFallback && decodeWithWmf (filePath, outData))
            return true;
        break;
    }

    // Fallback chain for misnamed or unrecognized extensions
    if (decodeWithWmf (filePath, outData))
        return true;

    if (haveBytes)
    {
        static constexpr ByteDecoderFn kFallbacks[] = {
            decodeWithDrWav, decodeWithDrFlac, decodeWithDrMp3,
            decodeWithStbVorbis, decodeWithAiff, decodeWithFaad2
        };
        for (ByteDecoderFn fn : kFallbacks)
        {
            if (fn (bytes, outData))
                return true;
        }
    }

    if (outError != nullptr)
        *outError = haveBytes ? "Unsupported or corrupted audio file." : "Failed to read audio file.";
    return false;
}
