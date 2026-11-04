// OpenBeatz FM: one 6-operator FM patch, plus reading and writing the classic .syx patch format
// (32-voice banks and single voices) used by the famous 1983 6-operator FM keyboard and every
// clone/editor since. Plain C++17, no JUCE, so KICK can use it later too.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace openbeat::fm
{

constexpr int kNumOps       = 6;
constexpr int kVoiceBytes   = 155; // one voice, unpacked ("single voice" sysex body)
constexpr int kPackedBytes  = 128; // one voice inside a 32-voice bank
constexpr int kBankVoices   = 32;

// One operator. Value ranges follow the original format (shown in brackets).
struct Operator
{
    uint8_t rate[4]  = { 99, 99, 99, 99 }; // envelope rates R1..R4 [0..99]
    uint8_t level[4] = { 99, 99, 99, 0 };  // envelope levels L1..L4 [0..99]
    uint8_t breakPoint  = 39;              // keyboard level scaling break point [0..99], 39 = C3
    uint8_t leftDepth   = 0;               // [0..99]
    uint8_t rightDepth  = 0;               // [0..99]
    uint8_t leftCurve   = 0;               // 0 -LIN, 1 -EXP, 2 +EXP, 3 +LIN
    uint8_t rightCurve  = 0;
    uint8_t rateScaling = 0;               // [0..7]
    uint8_t ampModSens  = 0;               // [0..3]
    uint8_t velSens     = 0;               // [0..7]
    uint8_t outputLevel = 0;               // [0..99]
    uint8_t fixedFreq   = 0;               // 0 ratio, 1 fixed Hz
    uint8_t coarse      = 1;               // [0..31]
    uint8_t fine        = 0;               // [0..99]
    uint8_t detune      = 7;               // [0..14], 7 = centre
};

struct Patch
{
    Operator op[kNumOps];                  // op[0] is operator 1 ... op[5] is operator 6
    uint8_t  pitchRate[4]  = { 99, 99, 99, 99 };
    uint8_t  pitchLevel[4] = { 50, 50, 50, 50 }; // 50 = no pitch change
    uint8_t  algorithm  = 0;               // [0..31] (shown to people as 1..32)
    uint8_t  feedback   = 0;               // [0..7]
    uint8_t  oscSync    = 1;               // restart oscillators on each note
    uint8_t  lfoSpeed   = 35;
    uint8_t  lfoDelay   = 0;
    uint8_t  lfoPitchDepth = 0;
    uint8_t  lfoAmpDepth   = 0;
    uint8_t  lfoSync    = 1;
    uint8_t  lfoWave    = 0;               // 0 tri, 1 saw down, 2 saw up, 3 square, 4 sine, 5 sample & hold
    uint8_t  pitchModSens = 3;             // [0..7]
    uint8_t  transpose  = 24;              // [0..48], 24 = no transpose
    char     name[11]   = "INIT VOICE";

    std::string displayName() const
    {
        std::string s( name, strnlen( name, 10 ) );
        while( !s.empty() && ( s.back() == ' ' || s.back() == 0 ) ) s.pop_back();
        return s;
    }
    void setName( const std::string& n )
    {
        std::memset( name, ' ', 10 );
        std::memcpy( name, n.data(), std::min<size_t>( 10, n.size() ) );
        name[10] = 0;
    }
};

namespace detail
{
    inline uint8_t clampTo( int v, int hi ) { return (uint8_t)std::clamp( v, 0, hi ); }

    // Bad files are common: clamp every value so a broken patch can't produce nonsense.
    inline void sanitise( Patch& p )
    {
        for( auto& o : p.op )
        {
            for( int i = 0; i < 4; ++i ) { o.rate[i] = clampTo( o.rate[i], 99 ); o.level[i] = clampTo( o.level[i], 99 ); }
            o.breakPoint  = clampTo( o.breakPoint, 99 );
            o.leftDepth   = clampTo( o.leftDepth, 99 );
            o.rightDepth  = clampTo( o.rightDepth, 99 );
            o.leftCurve   = clampTo( o.leftCurve, 3 );
            o.rightCurve  = clampTo( o.rightCurve, 3 );
            o.rateScaling = clampTo( o.rateScaling, 7 );
            o.ampModSens  = clampTo( o.ampModSens, 3 );
            o.velSens     = clampTo( o.velSens, 7 );
            o.outputLevel = clampTo( o.outputLevel, 99 );
            o.fixedFreq   = clampTo( o.fixedFreq, 1 );
            o.coarse      = clampTo( o.coarse, 31 );
            o.fine        = clampTo( o.fine, 99 );
            o.detune      = clampTo( o.detune, 14 );
        }
        for( int i = 0; i < 4; ++i ) { p.pitchRate[i] = clampTo( p.pitchRate[i], 99 ); p.pitchLevel[i] = clampTo( p.pitchLevel[i], 99 ); }
        p.algorithm     = clampTo( p.algorithm, 31 );
        p.feedback      = clampTo( p.feedback, 7 );
        p.oscSync       = clampTo( p.oscSync, 1 );
        p.lfoSpeed      = clampTo( p.lfoSpeed, 99 );
        p.lfoDelay      = clampTo( p.lfoDelay, 99 );
        p.lfoPitchDepth = clampTo( p.lfoPitchDepth, 99 );
        p.lfoAmpDepth   = clampTo( p.lfoAmpDepth, 99 );
        p.lfoSync       = clampTo( p.lfoSync, 1 );
        p.lfoWave       = clampTo( p.lfoWave, 5 );
        p.pitchModSens  = clampTo( p.pitchModSens, 7 );
        p.transpose     = clampTo( p.transpose, 48 );
        for( int i = 0; i < 10; ++i )
        {
            const auto c = (unsigned char)p.name[i];
            if( c < 32 || c > 126 ) p.name[i] = ' ';
        }
        p.name[10] = 0;
    }
}

// --- Unpacked voice: 155 bytes, operator 6 first --------------------------------------------

inline Patch unpackVoice( const uint8_t* d )
{
    Patch p;
    for( int k = 0; k < kNumOps; ++k )
    {
        const uint8_t* s = d + k * 21;
        auto&          o = p.op[5 - k];
        for( int i = 0; i < 4; ++i ) { o.rate[i] = s[i]; o.level[i] = s[4 + i]; }
        o.breakPoint  = s[8];
        o.leftDepth   = s[9];
        o.rightDepth  = s[10];
        o.leftCurve   = s[11];
        o.rightCurve  = s[12];
        o.rateScaling = s[13];
        o.ampModSens  = s[14];
        o.velSens     = s[15];
        o.outputLevel = s[16];
        o.fixedFreq   = s[17];
        o.coarse      = s[18];
        o.fine        = s[19];
        o.detune      = s[20];
    }
    for( int i = 0; i < 4; ++i ) { p.pitchRate[i] = d[126 + i]; p.pitchLevel[i] = d[130 + i]; }
    p.algorithm     = d[134];
    p.feedback      = d[135];
    p.oscSync       = d[136];
    p.lfoSpeed      = d[137];
    p.lfoDelay      = d[138];
    p.lfoPitchDepth = d[139];
    p.lfoAmpDepth   = d[140];
    p.lfoSync       = d[141];
    p.lfoWave       = d[142];
    p.pitchModSens  = d[143];
    p.transpose     = d[144];
    std::memcpy( p.name, d + 145, 10 );
    p.name[10] = 0;
    detail::sanitise( p );
    return p;
}

inline std::array<uint8_t, kVoiceBytes> packVoice( const Patch& p )
{
    std::array<uint8_t, kVoiceBytes> d{};
    for( int k = 0; k < kNumOps; ++k )
    {
        uint8_t*    s = d.data() + k * 21;
        const auto& o = p.op[5 - k];
        for( int i = 0; i < 4; ++i ) { s[i] = o.rate[i]; s[4 + i] = o.level[i]; }
        s[8] = o.breakPoint; s[9] = o.leftDepth; s[10] = o.rightDepth; s[11] = o.leftCurve; s[12] = o.rightCurve;
        s[13] = o.rateScaling; s[14] = o.ampModSens; s[15] = o.velSens; s[16] = o.outputLevel;
        s[17] = o.fixedFreq; s[18] = o.coarse; s[19] = o.fine; s[20] = o.detune;
    }
    for( int i = 0; i < 4; ++i ) { d[126 + i] = p.pitchRate[i]; d[130 + i] = p.pitchLevel[i]; }
    d[134] = p.algorithm; d[135] = p.feedback; d[136] = p.oscSync; d[137] = p.lfoSpeed; d[138] = p.lfoDelay;
    d[139] = p.lfoPitchDepth; d[140] = p.lfoAmpDepth; d[141] = p.lfoSync; d[142] = p.lfoWave;
    d[143] = p.pitchModSens; d[144] = p.transpose;
    for( int i = 0; i < 10; ++i ) d[145 + i] = (uint8_t)( p.name[i] ? p.name[i] : ' ' );
    return d;
}

// --- Packed voice: 128 bytes, as stored in a 32-voice bank ------------------------------------

inline Patch unpackBankVoice( const uint8_t* s )
{
    uint8_t d[kVoiceBytes] = {};
    for( int k = 0; k < kNumOps; ++k )
    {
        const uint8_t* o = s + k * 17;
        uint8_t*       u = d + k * 21;
        for( int i = 0; i < 11; ++i ) u[i] = o[i] & 0x7f;
        u[11] = o[11] & 3;          // left curve
        u[12] = ( o[11] >> 2 ) & 3; // right curve
        u[13] = o[12] & 7;          // rate scaling
        u[20] = ( o[12] >> 3 ) & 15; // detune
        u[14] = o[13] & 3;          // amp mod sens
        u[15] = ( o[13] >> 2 ) & 7; // velocity sens
        u[16] = o[14] & 0x7f;       // output level
        u[17] = o[15] & 1;          // fixed/ratio
        u[18] = ( o[15] >> 1 ) & 31; // coarse
        u[19] = o[16] & 0x7f;       // fine
    }
    for( int i = 0; i < 8; ++i ) d[126 + i] = s[102 + i] & 0x7f;
    d[134] = s[110] & 31;
    d[135] = s[111] & 7;
    d[136] = ( s[111] >> 3 ) & 1;
    d[137] = s[112] & 0x7f;
    d[138] = s[113] & 0x7f;
    d[139] = s[114] & 0x7f;
    d[140] = s[115] & 0x7f;
    d[141] = s[116] & 1;
    d[142] = ( s[116] >> 1 ) & 7;
    d[143] = ( s[116] >> 4 ) & 7;
    d[144] = s[117] & 0x7f;
    for( int i = 0; i < 10; ++i ) d[145 + i] = s[118 + i] & 0x7f;
    return unpackVoice( d );
}

inline std::array<uint8_t, kPackedBytes> packBankVoice( const Patch& p )
{
    const auto d = packVoice( p );
    std::array<uint8_t, kPackedBytes> s{};
    for( int k = 0; k < kNumOps; ++k )
    {
        uint8_t*       o = s.data() + k * 17;
        const uint8_t* u = d.data() + k * 21;
        for( int i = 0; i < 11; ++i ) o[i] = u[i];
        o[11] = (uint8_t)( ( u[11] & 3 ) | ( ( u[12] & 3 ) << 2 ) );
        o[12] = (uint8_t)( ( u[13] & 7 ) | ( ( u[20] & 15 ) << 3 ) );
        o[13] = (uint8_t)( ( u[14] & 3 ) | ( ( u[15] & 7 ) << 2 ) );
        o[14] = u[16];
        o[15] = (uint8_t)( ( u[17] & 1 ) | ( ( u[18] & 31 ) << 1 ) );
        o[16] = u[19];
    }
    for( int i = 0; i < 8; ++i ) s[102 + i] = d[126 + i];
    s[110] = d[134];
    s[111] = (uint8_t)( ( d[135] & 7 ) | ( ( d[136] & 1 ) << 3 ) );
    s[112] = d[137]; s[113] = d[138]; s[114] = d[139]; s[115] = d[140];
    s[116] = (uint8_t)( ( d[141] & 1 ) | ( ( d[142] & 7 ) << 1 ) | ( ( d[143] & 7 ) << 4 ) );
    s[117] = d[144];
    for( int i = 0; i < 10; ++i ) s[118 + i] = d[145 + i];
    return s;
}

// --- Whole files ------------------------------------------------------------------------------

// Reads every patch it can find in a .syx file: 32-voice banks, single voices, several messages
// in one file, and the common "headerless" 4096-byte bank dumps. Checksums are not enforced
// because many files floating around have wrong ones but play fine.
inline std::vector<Patch> readSysex( const uint8_t* data, size_t size )
{
    std::vector<Patch> out;
    size_t i = 0;
    while( i + 6 <= size )
    {
        if( data[i] == 0xF0 && data[i + 1] == 0x43 )
        {
            const uint8_t format = data[i + 3];
            const size_t  count  = ( (size_t)data[i + 4] << 7 ) | data[i + 5];
            if( format == 9 && count == 4096 && i + 6 + 4096 <= size )
            {
                for( int v = 0; v < kBankVoices; ++v ) out.push_back( unpackBankVoice( data + i + 6 + v * kPackedBytes ) );
                i += 6 + 4096;
                continue;
            }
            if( format == 0 && count == kVoiceBytes && i + 6 + kVoiceBytes <= size )
            {
                out.push_back( unpackVoice( data + i + 6 ) );
                i += 6 + kVoiceBytes;
                continue;
            }
        }
        ++i;
    }
    if( out.empty() && ( size == 4096 || size == 4096 + 8 ) ) // raw bank without (or with a stripped) header
    {
        const uint8_t* b = data + ( size == 4096 ? 0 : 6 );
        for( int v = 0; v < kBankVoices; ++v ) out.push_back( unpackBankVoice( b + v * kPackedBytes ) );
    }
    return out;
}

inline uint8_t sysexChecksum( const uint8_t* d, size_t n )
{
    int sum = 0;
    for( size_t i = 0; i < n; ++i ) sum += d[i];
    return (uint8_t)( ( 128 - ( sum & 127 ) ) & 127 );
}

// A 32-voice bank file (fewer patches are padded with copies of the init voice).
inline std::vector<uint8_t> writeBankSysex( const std::vector<Patch>& patches )
{
    std::vector<uint8_t> f = { 0xF0, 0x43, 0x00, 0x09, 0x20, 0x00 };
    for( int v = 0; v < kBankVoices; ++v )
    {
        const auto s = packBankVoice( v < (int)patches.size() ? patches[(size_t)v] : Patch{} );
        f.insert( f.end(), s.begin(), s.end() );
    }
    f.push_back( sysexChecksum( f.data() + 6, 4096 ) );
    f.push_back( 0xF7 );
    return f;
}

inline std::vector<uint8_t> writeVoiceSysex( const Patch& p )
{
    std::vector<uint8_t> f = { 0xF0, 0x43, 0x00, 0x00, 0x01, 0x1B };
    const auto d = packVoice( p );
    f.insert( f.end(), d.begin(), d.end() );
    f.push_back( sysexChecksum( d.data(), d.size() ) );
    f.push_back( 0xF7 );
    return f;
}

} // namespace openbeat::fm
