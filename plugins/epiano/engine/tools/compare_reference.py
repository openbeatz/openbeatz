# Compares our piano with reference recordings, note by note and touch by touch:
# overtones (2nd/3rd vs fundamental) over time, decay rate, early drop, attack, inharmonic
# energy. Reference files: mono or stereo WAV at 48 kHz named like A_062__D4_1.wav
# (MIDI note, name, layer 1 = hardest .. 5 = softest).
# Usage: python3 compare_reference.py <our_dir> <reference_dir>
# SPDX-License-Identifier: AGPL-3.0-or-later
import numpy as np, wave, glob, os, sys, re
FS=48000
REF=sys.argv[2] if len(sys.argv) > 2 else 'reference'  # folder of reference WAVs
def load(p):
    w=wave.open(p); x=np.frombuffer(w.readframes(w.getnframes()),np.int16).astype(float)/32768
    if w.getnchannels()==2: x=x.reshape(-1,2).mean(1)
    return x
def onset(x):
    a=np.abs(x); th=a.max()*0.05; return int(np.argmax(a>th))
def harm(x,a,n,f):
    if a+n>len(x): return 1e-9
    seg=x[a:a+n]*np.hanning(n); t=np.arange(n)/FS
    return abs(np.sum(seg*np.exp(-2j*np.pi*f*t)))/n*4+1e-9
def feats(x,note):
    f0=440*2**((note-69)/12); o=onset(x)
    n=max(int(FS*6/f0), 2048)  # ~6 periods min 43ms
    out={}
    for tag,t in [('20ms',0.02),('150ms',0.15),('600ms',0.6),('2s',2.0)]:
        a=o+int(t*FS)
        h=[harm(x,a,n,k*f0) for k in range(1,7)]
        out[tag]=[20*np.log10(h[k]/h[0]) for k in range(1,6)]
        out[tag+'_H1']=20*np.log10(h[0])
    # decay of H1: dB/s between 0.3s and 2.5s
    h1=[20*np.log10(harm(x,o+int(t*FS),n,f0)) for t in np.linspace(0.3,2.5,8)]
    out['dec1']=np.polyfit(np.linspace(0.3,2.5,8),h1,1)[0]
    h2=[20*np.log10(harm(x,o+int(t*FS),n,2*f0)) for t in np.linspace(0.3,2.5,8)]
    out['dec2']=np.polyfit(np.linspace(0.3,2.5,8),h2,1)[0]
    # early fast drop: H1 level 20ms vs 300ms
    out['drop']=out['20ms_H1']-20*np.log10(harm(x,o+int(0.3*FS),n,f0))
    # attack: time from onset to peak envelope
    env=np.convolve(np.abs(x[o:o+FS//5]),np.ones(48)/48,'same'); out['tpk']=np.argmax(env)/FS*1000
    # inharmonic energy in first 40ms: spectrum minus harmonic bins
    seg=x[o:o+int(0.04*FS)]; S=np.abs(np.fft.rfft(seg*np.hanning(len(seg)),8192))**2; fr=np.fft.rfftfreq(8192,1/FS)
    mask=np.ones_like(S,bool)
    for k in range(1,60): mask&=np.abs(fr-k*f0)>max(30,f0*0.06)
    out['inh']=10*np.log10(S[mask&(fr>100)].sum()/S.sum()+1e-12)
    return out
def table(paths):
    rows={}
    for p in paths:
        m=re.search(r'_(\d{3})_+[A-G]?b?\d?_?(\d)',os.path.basename(p))
        note=int(m.group(1)); layer=int(m.group(2))
        rows[(note,layer)]=feats(load(p),note)
    return rows
ref=table(sorted(glob.glob(REF + '/A_*.wav')))
ours=table(sorted(glob.glob(sys.argv[1]+'/O_*.wav')))
def show(key,label):
    print(f"\n== {label}  (ref | ours), layers 5=soft .. 1=hard")
    for note in sorted(set(n for n,_ in ref)):
        line=f"{note:3d}:"
        for L in [5,3,1]:
            if (note,L) in ref and (note,L) in ours:
                r=ref[(note,L)]; o=ours[(note,L)]
                rv=key(r); ov=key(o)
                line+=f"  L{L} {rv:6.1f}|{ov:6.1f}"
        print(line)
show(lambda d:d['150ms'][0],'H2 rel H1 @150ms dB')
show(lambda d:d['150ms'][1],'H3 rel H1 @150ms dB')
show(lambda d:d['20ms'][0],'H2 rel H1 @20ms dB')
show(lambda d:d['2s'][0],'H2 rel H1 @2s dB')
show(lambda d:d['dec1'],'H1 decay dB/s')
show(lambda d:d['drop'],'H1 drop 20ms->300ms dB')
show(lambda d:d['tpk'],'attack peak ms')
show(lambda d:d['inh'],'inharmonic energy first 40ms dB')
show(lambda d:d['150ms_H1'],'H1 level @150ms dB (abs)')
