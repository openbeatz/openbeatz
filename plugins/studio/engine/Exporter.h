// OpenBeatz Studio exporter: turns a take (the 32-bit float WAV the take recorder wrote) into the file
// you want: WAV, AIFF, FLAC or MP3, at the sample rate and bit depth you pick. Also loads audio files
// for clips at the session's rate. No screen; runs on a background thread.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <functional>

namespace obzstudio
{
enum class FileType { Wav, Aiff, Flac, Mp3 };

struct ExportSettings
{
    FileType type = FileType::Wav;
    double sampleRate = 0;   // 0 = same as the take
    int bits = 24;           // 16, 24 or 32 (32 = float, WAV only)
    int mp3Kbps = 320;       // 128, 192, 256 or 320
    bool normalise = false;  // loudest peak to -0.3 dB
    bool dither = true;      // TPDF dither when going to 16 or 24 bits

    juce::String extension() const;
    juce::String describe() const; // "WAV 48 kHz 24-bit"
};

// The choices the export screen offers for a file type.
juce::Array<double> sampleRatesFor( FileType t );
juce::Array<int> bitDepthsFor( FileType t );

// Converts source -> dest. progress (0-1) may be polled from another thread; cancel stops it.
// Returns an empty string when it worked, otherwise what went wrong.
juce::String exportAudio( const juce::File& source, const juce::File& dest, const ExportSettings& s,
                          std::atomic<float>* progress = nullptr, std::atomic<bool>* cancel = nullptr );

// Same, from a buffer already in memory (a clip).
juce::String exportBuffer( const juce::AudioBuffer<float>& audio, double rate, const juce::File& dest, const ExportSettings& s );

// Reads any audio file JUCE knows (WAV, AIFF, FLAC, MP3, Ogg, and on Apple M4A / CAF) and converts it to
// stereo at targetRate. Returns false (and an empty buffer) if the file can't be read.
bool loadAudioFile( const juce::File& f, double targetRate, juce::AudioBuffer<float>& out, double maxSeconds = 600.0 );

// High quality sample-rate conversion of a whole buffer.
juce::AudioBuffer<float> resample( const juce::AudioBuffer<float>& in, double fromRate, double toRate );

// MP3 writer (shine encoder, LGPL): 16-bit stereo interleaved in, MP3 out. 32 / 44.1 / 48 kHz.
class Mp3Writer
{
public:
    Mp3Writer();
    ~Mp3Writer();
    bool open( const juce::File& f, int sampleRate, int kbps );
    bool write( const float* l, const float* r, int n ); // -1..1 floats (already dithered / limited)
    bool close();
    static bool supportsRate( int sampleRate );

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace obzstudio
