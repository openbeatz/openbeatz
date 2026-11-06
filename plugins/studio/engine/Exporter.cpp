// SPDX-License-Identifier: AGPL-3.0-or-later

#include "Exporter.h"

extern "C"
{
#include "layer3.h" // shine MP3 encoder (fetched by CMake)
}

namespace obzstudio
{
// ---- settings -------------------------------------------------------------------------------------

juce::String ExportSettings::extension() const
{
    switch( type )
    {
        case FileType::Aiff: return ".aif";
        case FileType::Flac: return ".flac";
        case FileType::Mp3: return ".mp3";
        default: return ".wav";
    }
}

juce::String ExportSettings::describe() const
{
    static const char* names[] = { "WAV", "AIFF", "FLAC", "MP3" };
    juce::String s = names[(int)type];
    s << " " << juce::String( sampleRate / 1000.0, sampleRate == 44100.0 || sampleRate == 88200.0 ? 1 : 0 ) << " kHz ";
    if( type == FileType::Mp3 ) s << mp3Kbps << " kbps";
    else s << ( bits == 32 ? juce::String( "32-bit float" ) : juce::String( bits ) + "-bit" );
    return s;
}

juce::Array<double> sampleRatesFor( FileType t )
{
    if( t == FileType::Mp3 ) return { 44100.0, 48000.0 };
    return { 44100.0, 48000.0, 88200.0, 96000.0 };
}

juce::Array<int> bitDepthsFor( FileType t )
{
    switch( t )
    {
        case FileType::Wav: return { 16, 24, 32 };
        case FileType::Mp3: return { 16 };
        default: return { 16, 24 };
    }
}

// ---- MP3 (shine) ----------------------------------------------------------------------------------

struct Mp3Writer::Impl
{
    shine_t enc = nullptr;
    std::unique_ptr<juce::FileOutputStream> out;
    int perPass = 1152, filled = 0;
    std::vector<int16_t> frame;
    bool ok = true;

    void flushFrame()
    {
        int written = 0;
        auto* data = shine_encode_buffer_interleaved( enc, frame.data(), &written );
        if( written > 0 && data != nullptr ) ok &= out->write( data, (size_t)written );
        filled = 0;
    }
};

Mp3Writer::Mp3Writer() : impl( std::make_unique<Impl>() ) {}
Mp3Writer::~Mp3Writer() { close(); }

bool Mp3Writer::supportsRate( int sampleRate ) { return sampleRate == 32000 || sampleRate == 44100 || sampleRate == 48000; }

bool Mp3Writer::open( const juce::File& f, int sampleRate, int kbps )
{
    close();
    if( !supportsRate( sampleRate ) || shine_check_config( sampleRate, kbps ) < 0 ) return false;
    f.deleteFile();
    impl->out = std::make_unique<juce::FileOutputStream>( f );
    if( !impl->out->openedOk() ) { impl->out.reset(); return false; }
    shine_config_t cfg;
    shine_set_config_mpeg_defaults( &cfg.mpeg );
    cfg.wave.channels = PCM_STEREO;
    cfg.wave.samplerate = sampleRate;
    cfg.mpeg.mode = STEREO; // shine has no real joint stereo (decoders would read it as mid/side)
    cfg.mpeg.bitr = kbps;
    impl->enc = shine_initialise( &cfg );
    if( impl->enc == nullptr ) { impl->out.reset(); return false; }
    impl->perPass = shine_samples_per_pass( impl->enc );
    impl->frame.assign( (size_t)impl->perPass * 2, 0 );
    impl->filled = 0;
    impl->ok = true;
    return true;
}

bool Mp3Writer::write( const float* l, const float* r, int n )
{
    if( impl->enc == nullptr ) return false;
    // shine (fixed-point) overflows and distorts above about -3 dB, and its files decode ~1 dB louder
    // than what went in. So it gets the sound 4.2 dB down: a full-scale mix decodes at about -3 dB, clean.
    constexpr float Pad = 0.62f * 32767.f;
    for( int i = 0; i < n; ++i )
    {
        impl->frame[(size_t)impl->filled * 2] = (int16_t)juce::jlimit( -32768, 32767, (int)std::lround( l[i] * Pad ) );
        impl->frame[(size_t)impl->filled * 2 + 1] = (int16_t)juce::jlimit( -32768, 32767, (int)std::lround( r[i] * Pad ) );
        if( ++impl->filled == impl->perPass ) impl->flushFrame();
    }
    return impl->ok;
}

bool Mp3Writer::close()
{
    if( impl->enc == nullptr ) return true;
    if( impl->filled > 0 )
    {
        std::fill( impl->frame.begin() + impl->filled * 2, impl->frame.end(), (int16_t)0 );
        impl->flushFrame();
    }
    int written = 0;
    auto* data = shine_flush( impl->enc, &written );
    if( written > 0 && data != nullptr ) impl->ok &= impl->out->write( data, (size_t)written );
    shine_close( impl->enc );
    impl->enc = nullptr;
    impl->out->flush();
    impl->out.reset();
    return impl->ok;
}

// ---- conversion -----------------------------------------------------------------------------------

namespace
{
    // Streams one channel through a windowed-sinc resampler (with a low-pass first when going down).
    struct ChannelResampler
    {
        double ratio = 1.0; // input samples per output sample
        juce::WindowedSincInterpolator interp;
        std::vector<float> fifo;
        juce::IIRFilter lp1, lp2;
        bool filter = false;

        void setup( double from, double to )
        {
            ratio = from / to;
            filter = to < from;
            if( filter )
            {
                const auto c = juce::IIRCoefficients::makeLowPass( from, 0.45 * to, 0.707 );
                lp1.setCoefficients( c );
                lp2.setCoefficients( c );
            }
            interp.reset();
            fifo.clear();
        }
        void push( const float* in, int n )
        {
            const auto start = fifo.size();
            fifo.insert( fifo.end(), in, in + n );
            if( filter )
            {
                lp1.processSamples( fifo.data() + start, n );
                lp2.processSamples( fifo.data() + start, n );
            }
        }
        int needFor( int outN ) const { return (int)std::ceil( outN * ratio ) + 4; }
        void pull( float* out, int outN )
        {
            const int used = interp.process( ratio, fifo.data(), out, outN, (int)fifo.size(), 0 );
            fifo.erase( fifo.begin(), fifo.begin() + juce::jmin( (int)fifo.size(), used ) );
        }
    };

    struct Ditherer
    {
        juce::Random rnd{ 0x0b5 };
        float lsb = 0.f;
        void setBits( int bits, bool on ) { lsb = on && bits < 32 ? 1.f / (float)( 1 << ( bits - 1 ) ) : 0.f; }
        float operator()( float x )
        {
            if( lsb > 0.f ) x += ( rnd.nextFloat() - rnd.nextFloat() ) * lsb;
            return juce::jlimit( -1.f, 1.f - lsb, x );
        }
    };

    std::unique_ptr<juce::AudioFormatWriter> makeWriter( const juce::File& dest, const ExportSettings& s, double rate, juce::String& err )
    {
        std::unique_ptr<juce::AudioFormat> fmt;
        switch( s.type )
        {
            case FileType::Aiff: fmt = std::make_unique<juce::AiffAudioFormat>(); break;
            case FileType::Flac: fmt = std::make_unique<juce::FlacAudioFormat>(); break;
            default: fmt = std::make_unique<juce::WavAudioFormat>(); break;
        }
        dest.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream>( dest );
        if( !static_cast<juce::FileOutputStream*>( out.get() )->openedOk() ) { err = "Can't write " + dest.getFullPathName(); return nullptr; }
        auto opts = juce::AudioFormatWriterOptions{}.withSampleRate( rate ).withNumChannels( 2 ).withBitsPerSample( s.bits );
        if( s.type == FileType::Wav && s.bits == 32 ) opts = opts.withSampleFormat( juce::AudioFormatWriterOptions::SampleFormat::floatingPoint );
        if( s.type == FileType::Flac ) opts = opts.withQualityOptionIndex( 5 );
        auto w = fmt->createWriterFor( out, opts );
        if( w == nullptr ) err = "This format can't be written at these settings";
        return w;
    }

    // Shared by file and buffer exports: read(n) fills in[2] with up to n source samples, returns how many.
    juce::String convert( std::function<int( float**, int )> read, juce::int64 total, double fromRate, float peak, const juce::File& dest,
                          const ExportSettings& sIn, std::atomic<float>* progress, std::atomic<bool>* cancel )
    {
        auto s = sIn;
        const double toRate = s.sampleRate > 0 ? s.sampleRate : fromRate;
        if( s.type == FileType::Mp3 ) s.bits = 16;
        if( s.type != FileType::Wav && s.bits == 32 ) s.bits = 24;
        const float gain = s.normalise && peak > 1.0e-6f ? juce::Decibels::decibelsToGain( -0.3f ) / peak : 1.f;

        juce::String err;
        std::unique_ptr<juce::AudioFormatWriter> writer;
        Mp3Writer mp3;
        if( s.type == FileType::Mp3 )
        {
            if( !mp3.open( dest, (int)toRate, s.mp3Kbps ) ) return "MP3 needs 44.1 or 48 kHz and 128-320 kbps";
        }
        else if( ( writer = makeWriter( dest, s, toRate, err ) ) == nullptr ) return err;

        const bool convertRate = std::abs( toRate - fromRate ) > 0.5;
        std::array<ChannelResampler, 2> rs;
        for( auto& r : rs ) r.setup( fromRate, toRate );
        Ditherer dither;
        dither.setBits( s.bits, s.dither );

        constexpr int Chunk = 8192;
        juce::AudioBuffer<float> in( 2, Chunk ), out( 2, Chunk * 4 + 16 );
        const juce::int64 outTotal = convertRate ? (juce::int64)std::llround( (double)total * toRate / fromRate ) : total;
        int skip = convertRate ? (int)std::lround( juce::WindowedSincInterpolator::getBaseLatency() / rs[0].ratio ) : 0;
        juce::int64 done = 0, readSoFar = 0;
        bool eof = false;
        while( done < outTotal )
        {
            if( cancel != nullptr && cancel->load() ) { writer.reset(); mp3.close(); dest.deleteFile(); return "Cancelled"; }
            int produced = 0;
            if( !convertRate )
            {
                float* ptrs[2] = { out.getWritePointer( 0 ), out.getWritePointer( 1 ) };
                produced = read( ptrs, (int)juce::jmin<juce::int64>( Chunk, outTotal - done ) );
                if( produced <= 0 ) break;
            }
            else
            {
                const int want = (int)juce::jmin<juce::int64>( Chunk, outTotal - done + skip );
                while( (int)rs[0].fifo.size() < rs[0].needFor( want ) && !eof )
                {
                    float* ptrs[2] = { in.getWritePointer( 0 ), in.getWritePointer( 1 ) };
                    const int got = read( ptrs, Chunk );
                    if( got <= 0 ) { eof = true; break; }
                    readSoFar += got;
                    for( int ch = 0; ch < 2; ++ch ) rs[(size_t)ch].push( in.getReadPointer( ch ), got );
                }
                if( eof )
                    for( auto& r : rs ) // zeros at the end, so the last samples come out
                        if( (int)r.fifo.size() < r.needFor( want ) ) r.fifo.resize( (size_t)r.needFor( want ), 0.f );
                for( int ch = 0; ch < 2; ++ch ) rs[(size_t)ch].pull( out.getWritePointer( ch ), want );
                produced = want;
                if( skip > 0 )
                {
                    const int k = juce::jmin( skip, produced );
                    for( int ch = 0; ch < 2; ++ch )
                        std::memmove( out.getWritePointer( ch ), out.getReadPointer( ch ) + k, sizeof( float ) * (size_t)( produced - k ) );
                    produced -= k;
                    skip -= k;
                }
            }
            for( int ch = 0; ch < 2; ++ch )
            {
                auto* d = out.getWritePointer( ch );
                for( int i = 0; i < produced; ++i ) d[i] = s.bits == 32 ? d[i] * gain : dither( d[i] * gain );
            }
            bool ok = true;
            if( produced > 0 )
            {
                if( writer != nullptr ) ok = writer->writeFromFloatArrays( out.getArrayOfReadPointers(), 2, produced );
                else ok = mp3.write( out.getReadPointer( 0 ), out.getReadPointer( 1 ), produced );
            }
            if( !ok ) { writer.reset(); mp3.close(); return "Writing failed (disk full?)"; }
            done += produced;
            if( progress != nullptr ) progress->store( (float)done / (float)juce::jmax<juce::int64>( 1, outTotal ) );
        }
        juce::ignoreUnused( readSoFar );
        if( writer != nullptr ) { writer->flush(); writer.reset(); }
        else if( !mp3.close() ) return "Writing the MP3 failed";
        if( progress != nullptr ) progress->store( 1.f );
        return {};
    }
}

juce::String exportAudio( const juce::File& source, const juce::File& dest, const ExportSettings& s,
                          std::atomic<float>* progress, std::atomic<bool>* cancel )
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader( fm.createReaderFor( source ) );
    if( reader == nullptr ) return "Can't read " + source.getFileName();
    float peak = 0.f;
    if( s.normalise )
    {
        juce::Range<float> lv[2];
        reader->readMaxLevels( 0, reader->lengthInSamples, lv, 2 );
        for( auto& r : lv ) peak = juce::jmax( peak, std::abs( r.getStart() ), std::abs( r.getEnd() ) );
    }
    juce::int64 at = 0;
    const auto total = reader->lengthInSamples;
    auto read = [&]( float** dst, int n ) {
        n = (int)juce::jmin<juce::int64>( n, total - at );
        if( n <= 0 ) return 0;
        reader->read( dst, 2, at, n );
        if( reader->numChannels == 1 ) std::memcpy( dst[1], dst[0], sizeof( float ) * (size_t)n );
        at += n;
        return n;
    };
    return convert( read, total, reader->sampleRate, peak, dest, s, progress, cancel );
}

juce::String exportBuffer( const juce::AudioBuffer<float>& audio, double rate, const juce::File& dest, const ExportSettings& s )
{
    const float peak = audio.getMagnitude( 0, audio.getNumSamples() );
    juce::int64 at = 0;
    const juce::int64 total = audio.getNumSamples();
    auto read = [&]( float** dst, int n ) {
        n = (int)juce::jmin<juce::int64>( n, total - at );
        if( n <= 0 ) return 0;
        for( int ch = 0; ch < 2; ++ch )
            std::memcpy( dst[ch], audio.getReadPointer( juce::jmin( ch, audio.getNumChannels() - 1 ), (int)at ), sizeof( float ) * (size_t)n );
        at += n;
        return n;
    };
    return convert( read, total, rate, peak, dest, s, nullptr, nullptr );
}

juce::AudioBuffer<float> resample( const juce::AudioBuffer<float>& in, double fromRate, double toRate )
{
    if( std::abs( fromRate - toRate ) < 0.5 || in.getNumSamples() == 0 ) return in;
    const int n = in.getNumSamples();
    const int outN = (int)std::llround( (double)n * toRate / fromRate );
    juce::AudioBuffer<float> out( in.getNumChannels(), outN );
    for( int ch = 0; ch < in.getNumChannels(); ++ch )
    {
        ChannelResampler r;
        r.setup( fromRate, toRate );
        r.push( in.getReadPointer( ch ), n );
        const int skip = (int)std::lround( juce::WindowedSincInterpolator::getBaseLatency() / r.ratio );
        r.fifo.resize( r.fifo.size() + (size_t)r.needFor( skip ) + 64, 0.f );
        std::vector<float> tmp( (size_t)( outN + skip ) );
        r.pull( tmp.data(), outN + skip );
        std::memcpy( out.getWritePointer( ch ), tmp.data() + skip, sizeof( float ) * (size_t)outN );
    }
    return out;
}

bool loadAudioFile( const juce::File& f, double targetRate, juce::AudioBuffer<float>& out, double maxSeconds )
{
    out.setSize( 2, 0 );
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader( fm.createReaderFor( f ) );
    if( reader == nullptr || reader->lengthInSamples <= 0 ) return false;
    const auto len = (int)juce::jmin<juce::int64>( reader->lengthInSamples, (juce::int64)( maxSeconds * reader->sampleRate ) );
    juce::AudioBuffer<float> raw( 2, len );
    reader->read( &raw, 0, len, 0, true, reader->numChannels > 1 );
    if( reader->numChannels == 1 ) raw.copyFrom( 1, 0, raw, 0, 0, len );
    out = resample( raw, reader->sampleRate, targetRate );
    return true;
}
} // namespace obzstudio
