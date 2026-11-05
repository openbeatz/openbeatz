#!/usr/bin/env python3
# Checks what an Arturia KeyLab Essential mk3 sends and accepts, on a Mac with the keyboard plugged in.
#   python3 -m pip install --user mido python-rtmidi
#   python3 plugins/stage/tools/keylab_probe.py            # list ports, link, write the screen, log 30 s
#   python3 plugins/stage/tools/keylab_probe.py --port 1   # only send to output port number 1
# While it logs, turn the big knob, press it and press the four buttons under the screen.
# SPDX-License-Identifier: AGPL-3.0-or-later
import sys, time
import mido

H = [0x00, 0x20, 0x6B, 0x7F, 0x42]

def sx(*body):
    return mido.Message("sysex", data=H + list(body))

def text(s):
    return [ord(c) for c in s]

def screen(l1, l2, icon=0x0D):
    return sx(0x04, 0x01, 0x60, 0x1A, 0x01, *text(l1), 0x00, 0x02, *text(l2), 0x00, 0x03, icon, 0x00)

def main():
    ins, outs = mido.get_input_names(), mido.get_output_names()
    print("inputs: ", ins)
    print("outputs:", outs)
    only = None
    if "--port" in sys.argv:
        only = int(sys.argv[sys.argv.index("--port") + 1])
    kl_out = [n for i, n in enumerate(outs) if ("keylab" in n.lower() or "arturia" in n.lower() or "kl " in n.lower()) and (only is None or i == only)]
    kl_in = [n for n in ins if "keylab" in n.lower() or "arturia" in n.lower() or "kl " in n.lower()]
    opened_in = [mido.open_input(n) for n in kl_in]
    for n in kl_out:
        with mido.open_output(n) as o:
            print("sending to", n)
            o.send(sx(0x02, 0x0F, 0x40, 0x5A, 0x01))  # connect
            time.sleep(0.1)
            o.send(sx(0x01, 0x11, 0x40, 0x02))  # which program?
            time.sleep(0.1)
            o.send(screen("Probe", n[-18:]))
            o.send(sx(0x04, 0x01, 0x60, 0x03, 0x11, *text("<Inst"), 0x00, 0x21, *text("Inst>"), 0x00,
                      0x31, *text("<Snd"), 0x00, 0x41, *text("Snd>"), 0x00))
            time.sleep(1.5)
    print("listening 30 s: turn the big knob, press it, press the 4 buttons under the screen")
    end = time.time() + 30
    while time.time() < end:
        for p in opened_in:
            for m in p.iter_pending():
                if m.type in ("clock", "active_sensing"):
                    continue
                print(f"{p.name}: {m.hex() if m.type == 'sysex' else m}")
        time.sleep(0.005)
    for n in kl_out:
        with mido.open_output(n) as o:
            o.send(sx(0x02, 0x0F, 0x40, 0x5A, 0x00))  # give the screen back

if __name__ == "__main__":
    main()
