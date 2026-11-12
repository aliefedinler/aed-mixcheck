"""Plot the CSVs written by mixcheck_tests into PNGs (tests/results/*.png).
Usage: tools/venv/bin/python tests/plot_results.py"""
import csv, glob, os
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

R = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'results')

def read(path):
    with open(path) as fh:
        rows = list(csv.DictReader(fh))
    return {k: [float(r[k]) if r[k] not in ('nan', '') else float('nan') for r in rows] for k in rows[0]}

# Profile responses (48 kHz)
files = sorted(glob.glob(os.path.join(R, 'response_*_48000.csv')))
fig, axes = plt.subplots(len(files), 1, figsize=(10, 3.0 * len(files)), sharex=True)
for ax, f in zip(axes, files):
    d = read(f)
    name = os.path.basename(f)[len('response_'):-len('_48000.csv')].replace('_', ' ')
    ax.semilogx(d['band_hz'], d['table_db'], 'k-', lw=2, label='profile table (analytic)')
    ax.semilogx(d['band_hz'], d['stepped_sine_db'], 'o', ms=4, label='stepped sine')
    ax.semilogx(d['band_hz'], d['pink_noise_db'], 's', ms=3, mfc='none', label='pink noise (1/3 oct)')
    ax.semilogx(d['band_hz'], d['sweep_db'], 'x', ms=4, label='log sweep (1/3 oct)')
    ax.set_title(name); ax.set_ylim(-40, 12); ax.grid(True, which='both', alpha=0.3); ax.set_ylabel('dB')
axes[0].legend(fontsize=8, loc='lower right')
axes[-1].set_xlabel('Hz')
fig.tight_layout(); fig.savefig(os.path.join(R, 'profile_responses_48k.png'), dpi=110)

# HD-25
d = read(os.path.join(R, 'hd25_response_48000.csv'))
fig, ax = plt.subplots(figsize=(10, 4))
ax.semilogx(d['freq_hz'], d['autoeq_reference_db'], 'k-', lw=2, label='AutoEq PEQ (autoeq.peq, preamp incl.)')
ax.semilogx(d['freq_hz'], d['measured_db'], 'o', ms=3, label='plugin output (stepped sine)')
ax.set_title('HD 25 correction (crinacle GRAS 43AG-7 HD 25 Plus -> Harman over-ear)')
ax.grid(True, which='both', alpha=0.3); ax.set_ylabel('dB'); ax.set_xlabel('Hz'); ax.legend()
fig.tight_layout(); fig.savefig(os.path.join(R, 'hd25_response_48k.png'), dpi=110)
print('plots written to', R)
