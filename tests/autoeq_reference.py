"""Generate the HD-25 reference curve with AutoEq's own filter code.

Parses the AutoEq ParametricEQ.txt directly (independent of the C++ table) and
evaluates it with autoeq.peq (the code AutoEq itself uses), writing
tests/results/hd25_autoeq_reference.csv  (freq_hz, gain_db incl. preamp).
Usage: tools/venv/bin/python tests/autoeq_reference.py [fs]
"""
import os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'AutoEq'))
import numpy as np
from autoeq.peq import Peaking, LowShelf, HighShelf

EQ_FILE = os.path.join(ROOT, 'tools', 'AutoEq', 'results', 'crinacle', 'GRAS 43AG-7 over-ear',
                       'Sennheiser HD 25 Plus', 'Sennheiser HD 25 Plus ParametricEQ.txt')
fs = int(sys.argv[1]) if len(sys.argv) > 1 else 48000
# 1/12-octave grid from 20 Hz to 20 kHz
f = 20.0 * 2.0 ** (np.arange(0, int(np.floor(12 * np.log2(1000))) + 1) / 12.0)

text = open(EQ_FILE).read()
preamp = float(re.search(r'Preamp:\s*(-?[\d.]+)\s*dB', text).group(1))
total = np.full(len(f), preamp)
types = {'PK': Peaking, 'LSC': LowShelf, 'HSC': HighShelf}
for m in re.finditer(r'Filter \d+: ON (\w+) Fc (\d+(?:\.\d+)?) Hz Gain (-?[\d.]+) dB Q ([\d.]+)', text):
    cls = types[m.group(1)]
    filt = cls(f, fs, fc=float(m.group(2)), q=float(m.group(4)), gain=float(m.group(3)))
    total += filt.fr

out = os.path.join(ROOT, 'tests', 'results', f'hd25_autoeq_reference_{fs}.csv')
os.makedirs(os.path.dirname(out), exist_ok=True)
with open(out, 'w') as fh:
    fh.write('freq_hz,gain_db\n')
    for fi, gi in zip(f, total):
        fh.write(f'{fi:.4f},{gi:.6f}\n')
print(f'wrote {out}: preamp {preamp} dB, {len(f)} points, max {total.max():.2f} dB, min {total.min():.2f} dB')
