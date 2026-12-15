#!/usr/bin/env python3
"""Cap long pauses inside each voice clip and list each clip's spoken spans.

vo/<id>.wav -> vo_final/<id>.wav (pauses > KEEP s shortened to KEEP s, optional atempo),
vo_final/lines.json (same schema as el.py, durations updated) and vo_final/spans.json
(non-silent spans per clip, used to place single words like "Nope." on a stamp hit).
Clips in KEEP_PAUSES keep their pauses (the cold open and the three nopes are timed by hand).
"""
import json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'vo'); DST = os.path.join(HERE, '..', 'vo_final')
KEEP = float(os.environ.get('KEEP', '0.5')); TEMPO = float(os.environ.get('TEMPO', '1.0'))
THRESH = '-45dB'
KEEP_PAUSES = {'c01', 'c02', 'c09', 'c14'}

def dur(p):
    return float(subprocess.check_output(['ffprobe', '-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', p]).decode())

def spans(p, d=0.18):
    out = subprocess.run(['ffmpeg', '-hide_banner', '-i', p, '-af', f'silencedetect=n={THRESH}:d={d}', '-f', 'null', '-'],
                         capture_output=True, text=True).stderr
    st = [float(x) for x in re.findall(r'silence_start: ([\d.]+)', out)]
    en = [float(x) for x in re.findall(r'silence_end: ([\d.]+)', out)]
    total = dur(p); sil = list(zip(st, en + [total] * (len(st) - len(en))))
    res, t = [], 0.0
    for a, b in sil:
        if a - t > 0.05: res.append([round(t, 3), round(a, 3)])
        t = b
    if total - t > 0.05: res.append([round(t, 3), round(total, 3)])
    return res

os.makedirs(DST, exist_ok=True)
meta = json.load(open(os.path.join(SRC, 'lines.json')))
allspans = {}
for L in meta['lines']:
    i, o = os.path.join(SRC, L['file']), os.path.join(DST, L['file'])
    af = []
    if L['id'] not in KEEP_PAUSES:
        af.append(f'silenceremove=stop_periods=-1:stop_duration={KEEP}:stop_threshold={THRESH}:stop_silence={KEEP}')
    if TEMPO != 1.0 and L['id'] not in KEEP_PAUSES:
        af.append(f'atempo={TEMPO}')
    cmd = ['ffmpeg', '-loglevel', 'error', '-y', '-i', i] + (['-af', ','.join(af)] if af else []) + ['-ar', '48000', '-ac', '1', o]
    subprocess.check_call(cmd)
    L['dur'] = round(dur(o), 3)
    allspans[L['id']] = spans(o)
json.dump(meta, open(os.path.join(DST, 'lines.json'), 'w'), indent=1)
json.dump(allspans, open(os.path.join(DST, 'spans.json'), 'w'), indent=1)
print(' '.join(f"{L['id']}={L['dur']:.1f}" for L in meta['lines']), ' total', round(sum(L['dur'] for L in meta['lines']), 1))
