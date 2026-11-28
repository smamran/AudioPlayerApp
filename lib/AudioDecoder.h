#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct AudioBufferData
{
    uint32_t sampleRate = 0;
    uint32_t channels = 0;
    std::vector<float> samples; // Interleaved float32 frames in [-1.0, 1.0]

    size_t totalFrames() const noexcept
    {
        return channels > 0 ? samples.size() / channels : 0;
    }

    double durationSeconds() const noexcept
    {
        return (sampleRate > 0 && channels > 0)
                   ? static_cast<double> (totalFrames()) / static_cast<double> (sampleRate)
                   : 0.0;
    }

    bool empty() const noexcept
    {
        return sampleRate == 0 || channels == 0 || samples.empty();
    }

    // Computes per-bucket (min, max) peaks across all channels for fast waveform rendering.
    std::vector<std::pair<float, float>> buildWaveformPeaks (int numBuckets) const;
};

// Returns true if the extension (with leading dot, case-insensitive) is a supported audio format.
bool isSupportedAudioExtension (const std::wstring& ext);

// Returns the file extension (including leading dot) in lowercase.
std::wstring getLowerExtension (const std::wstring& path);

// Returns the first supported audio file found directly inside dirPath, or empty string if none.
std::wstring findFirstAudioFileInDirectory (const std::wstring& dirPath);

// Decodes an audio file (WAV, MP3, FLAC, AAC, M4A, OGG, AIF/AIFF, WMA) into interleaved float32 PCM.
bool decodeAudioFile (const std::wstring& filePath, AudioBufferData& outData, std::string* outError = nullptr);
