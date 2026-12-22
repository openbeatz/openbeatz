#!/usr/bin/env python3
# Writes plugins/mpcinst/mpc/OB<Name>/{plugin.json, src/main.cpp} for every OB instrument plugin.
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Knobs: K1-K3 and SHIFT K2-K3 are five of the instrument's settings (indexes into obloops::Keys::settings, the
# same order as OB Loops' knobs); SHIFT K1 is always Sound. Parameter n of setting k is 2 + k.
# NEVER change a released plugin's uid or parameter order.
import json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
MPC = os.path.join(HERE, '..', 'mpc')
VERSION = '1.3.0'

# enum name, plugin name, uid, [K1, K2, K3, SHIFT K2, SHIFT K3] settings, labels for them, what it is
INSTRUMENTS = [
    ('EPiano',  'OB E-Piano', 'OiEp', [0, 1, 4, 6, 11],  ['Tone', 'Bark', 'Trem', 'Drive', 'Volume'], 'Electric piano (tine, reed and grand models).'),
    ('Wurly',   'OB Wurly',   'OiWu', [0, 1, 4, 6, 11],  ['Tone', 'Bark', 'Trem', 'Drive', 'Volume'], 'Reed electric piano: the recorded reed piano (OB Instruments/reed3_worlitzer.obzbank on the card), else the reed model.'),
    ('Clav',    'OB Clav',    'OiCl', [0, 1, 2, 3, 11],  ['Pickup', 'Tip', 'Mute', 'Bright', 'Volume'], 'Funk clav model.'),
    ('Piano',   'OB Piano',   'OiPn', [0, 1, 3, 4, 5],   ['Tone', 'Felt', 'Room', 'Lofi', 'Volume'], 'Acoustic grand. Needs piano.obzpiano in "OB Loops/Instruments" on the card.'),
    ('Organ',   'OB Organ',   'OiOr', [0, 2, 3, 9, 10],  ["16'", "8'", "4'", 'Perc', 'Drive'], 'Tonewheel organ with rotary speaker (mod wheel or pedal: slow/fast).'),
    ('Reel',    'OB Reel',    'OiRl', [0, 1, 2, 8, 11],  ['Blend', 'Tone', 'Wow', 'Room', 'Volume'], 'Tape-replay keyboard: strings, flutes, choir.'),
    ('Mallets', 'OB Mallets', 'OiMl', [0, 1, 3, 5, 7],   ['Mallet', 'Decay', 'Motor', 'Room', 'Volume'], 'Vibes, marimba, kalimba, bells.'),
    ('Strings', 'OB Strings', 'OiSt', [0, 1, 3, 4, 7],   ['Attack', 'Release', 'Ensemble', 'Phaser', 'Volume'], 'String machine.'),
    ('Bass',    'OB Bass',    'OiBs', [0, 1, 3, 8, 7],   ['Tone', 'Growl', 'Sustain', 'Style', 'Volume'], 'Electric bass: finger, pick, muted, slap.'),
    ('Boom',    'OB Boom',    'OiBm', [0, 1, 2, 3, 14],  ['Decay', 'Punch', 'Drive', 'Tone', 'Volume'], '808-style bass.'),
    ('Mono',    'OB Mono',    'OiMo', [0, 1, 2, 3, 11],  ['Cutoff', 'Emphasis', 'Contour', 'Drive', 'Volume'], '70s-style mono bass/lead synth.'),
    ('Duo',     'OB Duo',     'OiDu', [0, 1, 2, 3, 11],  ['Cutoff', 'Reso', 'Contour', 'Mod Spd', 'Volume'], 'Two-oscillator synth.'),
    ('Poly',    'OB Poly',    'OiPo', [0, 1, 2, 7, 11],  ['Cutoff', 'Reso', 'Env', 'Space', 'Volume'], 'Warm 80s-style poly synth.'),
    ('Penta',   'OB Penta',   'OiPe', [0, 1, 2, 10, 11], ['Cutoff', 'Reso', 'Filt Env', 'Space', 'Volume'], 'Classic 2-oscillator poly synth.'),
    ('FM',      'OB FM',      'OiFm', [0, 2, 4, 5, 3],   ['Tone', 'Decay', 'Warmth', 'Chorus', 'Release'], '6-operator FM synth.'),
    ('Talker',  'OB Talker',  'OiTk', [0, 1, 6, 8, 7],   ['Buzz', 'Formant', 'Dry Vox', 'Mode', 'Volume'], 'Talk box / vocoder: use in Input FX, sing into the mic and play the keys.'),
    ('Drums',   'OB Drums',   'OiDr', [1, 2, 3, 5, 7],   ['Kick Dcy', 'Snappy', 'Hat Dcy', 'Drive', 'Volume'], 'Drum synth on notes 36-51 (listens to every MIDI channel).'),
]

def main():
    keys = json.load(open(sys.argv[1])) if len(sys.argv) > 1 else None
    names_by_enum = {'EPiano': 'E-Piano'}
    for enum, name, uid, picks, labels, desc in INSTRUMENTS:
        if keys:  # check the picks point at real settings
            st = keys[names_by_enum.get(enum, enum)]['settings']
            for p, l in zip(picks, labels):
                assert st[p] not in ('', '-'), (enum, p)
                print(f'{name:12s} {l:9s} -> {st[p]}')
        assert all(len(l) <= 8 for l in labels), labels
        folder = os.path.join(MPC, 'OB' + enum)
        os.makedirs(os.path.join(folder, 'src'), exist_ok=True)
        slug = name.lower().replace(' ', '-')
        k = lambda i: {'parameter': 2 + picks[i], 'label': labels[i]}
        pj = {
            'name': name, 'manufacturer': 'OpenBeatz', 'version': VERSION, 'sdk-version': '1.2', 'format': 'vst2',
            'kind': 'effect', 'uid': uid, 'numInputs': 2, 'numOutputs': 2, 'category': 'Effect', 'shortName': name,
            'knobs': [k(0), k(1), k(2)],
            'shiftKnobs': [{'parameter': 1, 'label': 'Sound'}, k(3), k(4)],
            'file32': f'VST/{slug}-arm32.so', 'file64': f'VST/{slug}-arm64.so',
            'description': desc + ' An OpenBeatz instrument for the MPC Sample: load it in Knob FX and play it from a MIDI '
                           'keyboard. To record it into a pad: Input Configuration (SHIFT + SAMPLE) Monitor On, Rec Input Effects On. Knobs: ' + ', '.join(labels[:3]) + '; with SHIFT: Sound, '
                           + ', '.join(labels[3:]) + '.',
            'author': 'OpenBeatz', 'url': '', 'license': 'AGPL-3.0-or-later',
        }
        json.dump(pj, open(os.path.join(folder, 'plugin.json'), 'w'), indent=2)
        a, b, c, d = uid
        ver = int(VERSION.replace('.', '')) * 10 if VERSION.count('.') == 2 else 1000
        open(os.path.join(folder, 'src', 'main.cpp'), 'w').write(
            f'// {name} for MPC hardware. Generated by tools/gen_inst.py.\n'
            '// SPDX-License-Identifier: AGPL-3.0-or-later\n'
            '#include "../../common/KeysPlugin.h"\n\n'
            f"OBINST_PLUGIN( OB{enum}Plugin, {enum}, \"{name}\", '{a}', '{b}', '{c}', '{d}', {ver} )\n")

if __name__ == '__main__':
    main()
