#!/usr/bin/env python3
"""music.py <out.wav> <length s> <downbeat s> : the trailer's score from the game's own L1 layers (Tools/make_music.py,
100 bpm, 2.4 s bars), all at their most intense, with a bar downbeat at <downbeat>. Muffled (low-passed, drums out)
over the slow-motion hook until HOOK_END, the drums and pulse cut on the last downbeat (END_HIT), the koto and bed ring out."""
import subprocess, sys
OUT, LEN, DOWN = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
HOOK_END = float(sys.argv[4]) if len(sys.argv) > 4 else 1.5
END_HIT = float(sys.argv[5]) if len(sys.argv) > 5 else LEN - 3.6
M = '@DODGE_ROOT@/SoundSource/Music/M_%s_L1.wav'
LOOP = 38.4
off = (-DOWN) % LOOP  # loop time at t = 0
layers = [('Drums', 1.0), ('Pulse', 0.9), ('Koto', 0.85), ('Tension', 0.9), ('Bed', 0.55)]
ins, fc, labels = [], [], []
for i, (name, g) in enumerate(layers):
    ins += ['-stream_loop', '-1', '-i', M % name]
    seek = off if name != 'Bed' else 0.0
    if name in ('Drums', 'Pulse'):
        # Out under the hook (a low thud only), in from HOOK_END; a hit on END_HIT then gone.
        env = "if(lt(t,%.3f),0.0,if(lt(t,%.3f),1,max(0,1-(t-%.3f-0.55)/0.25)))" % (HOOK_END, END_HIT + 0.55, END_HIT)
        env = "if(lt(t,%.3f),0.0,if(lt(t,%.3f),1,if(lt(t,%.3f),1,max(0,1-(t-%.3f)/0.3))))" % (HOOK_END, END_HIT, END_HIT + 0.6, END_HIT + 0.6)
    elif name == 'Tension':
        env = "if(lt(t,%.3f),0.8,if(lt(t,%.3f),1,max(0,1-(t-%.3f)/0.4)))" % (HOOK_END, END_HIT, END_HIT)
    elif name == 'Koto':
        env = "if(lt(t,%.3f),0.5,if(lt(t,%.3f),1,max(0.0,1-(t-%.3f)/3.2)))" % (HOOK_END, END_HIT, END_HIT)
    else:
        env = "if(lt(t,%.3f),1.3,if(lt(t,%.3f),1,max(0,1.2-(t-%.3f)/3.0)))" % (HOOK_END, END_HIT, END_HIT)
    fc.append("[%d:a]atrim=start=%.4f,asetpts=PTS-STARTPTS,atrim=end=%.3f,aresample=48000,aformat=sample_fmts=fltp:channel_layouts=stereo,volume=%.3f,volume='%s':eval=frame[l%d]" % (i, seek, LEN + 0.5, g, env, i))
    labels.append('[l%d]' % i)
fc.append(''.join(labels) + 'amix=inputs=%d:normalize=0[mx]' % len(labels))
# The hook: a low-passed copy crossfaded out over 0.12 s at HOOK_END.
fc.append("[mx]asplit[a][b]")
fc.append("[a]lowpass=f=650,lowpass=f=650,volume='if(lt(t,%.3f),1.6,max(0,1.6-(t-%.3f)/0.12*1.6))':eval=frame[lp]" % (HOOK_END, HOOK_END))
fc.append("[b]volume='if(lt(t,%.3f),0,min(1,(t-%.3f)/0.05))':eval=frame[dry]" % (HOOK_END, HOOK_END))
fc.append("[lp][dry]amix=inputs=2:normalize=0,atrim=end=%.3f[o]" % LEN)
subprocess.run(['ffmpeg', '-v', 'error', '-y'] + ins + ['-filter_complex', ';'.join(fc), '-map', '[o]', '-c:a', 'pcm_f32le', '-ar', '48000', OUT], check=True)
print('music', OUT, LEN, 's, downbeat at', DOWN, 'loop offset', round(off, 3))
