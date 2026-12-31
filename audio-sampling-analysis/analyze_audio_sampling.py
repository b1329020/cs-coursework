# -*- coding: utf-8 -*-
"""

執行: python analyze_audio_sampling.py
輸出: tests/
      exp3/
      figs/
      results.md
"""
import os
import wave

import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

import generate_waveforms as W

plt.rcParams['font.sans-serif'] = ['Microsoft JhengHei', 'Microsoft YaHei', 'SimHei', 'DejaVu Sans']
plt.rcParams['axes.unicode_minus'] = False

HERE = os.path.dirname(os.path.abspath(__file__))
for d in ('tests', 'exp3', 'figs'):
    os.makedirs(os.path.join(HERE, d), exist_ok=True)
P = lambda *a: os.path.join(HERE, *a)

report = []


def peak_freq(path):
    """讀回 WAV，以 FFT (Hann window) 找出能量最大的頻率；同時用 Python 內建 wave 模組交叉驗證檔頭"""
    with wave.open(path, 'rb') as wf:  # 第三方(內建)讀取器能正確開啟 = 格式正確
        assert wf.getnchannels() == 1 and wf.getcomptype() == 'NONE'
        rate_chk = wf.getframerate()
    rate, x = W.read_samples(path)
    assert rate == rate_chk
    x = np.asarray(x)
    X = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    fr = np.fft.rfftfreq(len(x), 1 / rate)
    i = int(np.argmax(X))
    # 拋物線內插讓峰值更精確
    if 0 < i < len(X) - 1:
        a, b, c = np.log(X[i - 1] + 1e-12), np.log(X[i] + 1e-12), np.log(X[i + 1] + 1e-12)
        i = i + 0.5 * (a - c) / (a - 2 * b + c)
    return rate, i * (fr[1] - fr[0]), fr, X


def spectrum_db(fr, X):
    return fr, 20 * np.log10(X / X.max() + 1e-9)


# ---------------------------------------------------------------------------
# 練習題一 測試
# ---------------------------------------------------------------------------
report.append('## 練習題一 測試結果 (Mywav1)\n')
report.append('| k (Hz) | s (Hz) | r (s) | 檔案大小 (bytes) | 檔頭 sampsRate | 取樣點數 | FFT 量測主頻 (Hz) |')
report.append('|---|---|---|---|---|---|---|')
for k, s, r in [(440, 44100, 3), (1000, 22050, 2), (2500, 11025, 2), (261.63, 44100, 1.5), (440, 8000, 2)]:
    out = W.make(1, k, s, r, P('tests', 'Mywav1_k%g_s%d_r%g.wav' % (k, s, r)), quiet=True)
    rate, pk, _, _ = peak_freq(out)
    n = int(round(s * r))
    report.append('| %g | %d | %g | %d | %d | %d | %.2f |' % (k, s, r, os.path.getsize(out), rate, n, pk))

# ---------------------------------------------------------------------------
# 練習題二 測試
# ---------------------------------------------------------------------------
report.append('\n## 練習題二 測試結果 (Mywav2，檔頭取樣頻率皆為 44100)\n')
report.append('| k (Hz) | 模擬 s (Hz) | c=[44100/s] | 44100/s 是否整除 | FFT 量測主頻 (Hz) | 預測 k·44100/(c·s) (Hz) |')
report.append('|---|---|---|---|---|---|')
for k, s in [(440, 22050), (1000, 11025), (1000, 14700), (1000, 8000), (1000, 30000)]:
    out = W.make(2, k, s, 2, P('tests', 'Mywav2_k%g_s%d.wav' % (k, s)), quiet=True)
    _, pk, _, _ = peak_freq(out)
    c = 44100 // s
    report.append('| %g | %d | %d | %s | %.2f | %.2f |' % (k, s, c, '是' if 44100 % s == 0 else '否', pk, k * 44100 / (c * s)))

# ---------------------------------------------------------------------------
# 圖 1：練習題一 取樣示意
# ---------------------------------------------------------------------------
k = 440
t = np.linspace(0, 0.005, 2000)
fig, ax = plt.subplots(figsize=(9, 3.2))
ax.plot(t * 1000, np.cos(2 * np.pi * k * t), color='0.7', label='連續 cos(2π·440·t)')
for s, mk, col in [(44100, '.', 'tab:blue'), (11025, 'o', 'tab:red')]:
    i = np.arange(int(0.005 * s) + 1)
    ax.plot(i / s * 1000, np.cos(2 * np.pi * k * i / s), mk, color=col, ms=4 if s == 44100 else 6,
            label='wav(i)=cos(2πki/s), s=%d' % s)
ax.set_xlabel('時間 (ms)'); ax.set_ylabel('振幅'); ax.set_title('練習題一：以不同取樣頻率 s 對 k=440 Hz 取樣')
ax.legend(loc='upper right', fontsize=8); ax.grid(alpha=.3)
fig.tight_layout(); fig.savefig(P('figs', 'fig1_ex1_sampling.png'), dpi=150); plt.close(fig)

# ---------------------------------------------------------------------------
# 圖 2：練習題二 階梯狀模擬
# ---------------------------------------------------------------------------
k, s = 1000, 11025
x2 = np.array(W.gen_wav2(k, s, 0.003))
i = np.arange(len(x2))
fig, ax = plt.subplots(figsize=(9, 3.2))
t = np.linspace(0, 0.003, 2000)
ax.plot(t * 1000, np.cos(2 * np.pi * k * t), color='0.7', label='連續 1000 Hz')
ax.step(i / 44100 * 1000, x2, where='post', color='tab:green', label='Mywav2：44100 Hz 取樣，每值重複 c=4 次')
n = np.arange(int(0.003 * s) + 1)
ax.plot(n / s * 1000, np.cos(2 * np.pi * k * n / s), 'o', color='tab:red', label='等效 s=11025 的取樣點')
ax.set_xlabel('時間 (ms)'); ax.set_ylabel('振幅'); ax.set_title('練習題二：以 44100 Hz 模擬 s=11025 Hz (wav(i)=cos(2πk[i/c]/s))')
ax.legend(loc='upper right', fontsize=8); ax.grid(alpha=.3)
fig.tight_layout(); fig.savefig(P('figs', 'fig2_ex2_staircase.png'), dpi=150); plt.close(fig)

# ---------------------------------------------------------------------------
# 練習題三：採樣定理實驗 (固定模擬 s = 11025, Nyquist = 5512.5 Hz)
# ---------------------------------------------------------------------------
S = 11025
KS = [1000, 3000, 5000, 6000, 8000, 10025, 11025, 12025, 14000, 19000]
report.append('\n## 練習題三 實驗結果 (以題目二方法模擬 s = 11025 Hz，Nyquist 頻率 = 5512.5 Hz)\n')
report.append('| k (Hz) | k 與 s/2 比較 | 預測 alias = abs(k − s·round(k/s)) (Hz) | Mywav2 量測主頻 (Hz) | Mywav1(s=11025) 量測主頻 (Hz) |')
report.append('|---|---|---|---|---|')
spec = {}
for k in KS:
    f2 = W.make(2, k, S, 2, P('exp3', 'Mywav2_k%d_s%d.wav' % (k, S)), quiet=True)
    f1 = W.make(1, k, S, 2, P('exp3', 'Mywav1_k%d_s%d.wav' % (k, S)), quiet=True)
    _, pk2, fr, X = peak_freq(f2)
    _, pk1, _, _ = peak_freq(f1)
    spec[k] = (fr, X)
    pred = W.alias_freq(k, S)
    # 純直流 (k 為 s 的整數倍) 時，FFT 最大值在 0 Hz
    report.append('| %d | %s | %.1f | %.2f | %.2f |' % (k, '≤ s/2 (足夠)' if k <= S / 2 else '> s/2 (不足)', pred, pk2, pk1))

# 同一組取樣值：8000 Hz 與 3025 Hz 在 s=11025 時完全相同
a = np.array(W.gen_wav2(8000, S, 2)); b = np.array(W.gen_wav2(3025, S, 2))
same = np.max(np.abs(a - b))
W.make(2, 3025, S, 2, P('exp3', 'Mywav2_k3025_s11025.wav'), quiet=True)
qa = open(P('exp3', 'Mywav2_k8000_s11025.wav'), 'rb').read()
qb = open(P('exp3', 'Mywav2_k3025_s11025.wav'), 'rb').read()
report.append('\n- 對照：k=8000 與 k=3025 (s=11025) 的取樣值最大差異 = %.2e；兩個 WAV 檔逐 byte 比較是否完全相同：%s'
              % (same, '是' if qa == qb else '否 (差 %d bytes)' % sum(x != y for x, y in zip(qa, qb))))

# 掃頻 (chirp) 示範：0 → 22050 Hz，8 秒
def chirp(s, r=8.0, k1=22050.0):
    c = 44100 // s
    i = np.arange(int(44100 * r))
    t = (i // c) / s
    return np.cos(2 * np.pi * (k1 / (2 * r)) * t * t)

for s, name in [(44100, 'chirp_0to22050_s44100.wav'), (S, 'chirp_0to22050_s11025.wav')]:
    W.write_wav(P('exp3', name), chirp(s).tolist(), 44100)

# 圖 3：時域上的 alias (k=8000, s=11025 → 3025)
k = 8000; fa = W.alias_freq(k, S)
t = np.linspace(0, 0.0015, 4000)
n = np.arange(int(0.0015 * S) + 1)
fig, ax = plt.subplots(figsize=(9, 3.4))
ax.plot(t * 1000, np.cos(2 * np.pi * k * t), color='tab:blue', lw=1, label='原始 k = 8000 Hz')
ax.plot(t * 1000, np.cos(2 * np.pi * fa * t), color='tab:orange', lw=2, label='alias = 11025 - 8000 = 3025 Hz')
ax.plot(n / S * 1000, np.cos(2 * np.pi * k * n / S), 'o', color='tab:red', ms=7, label='s = 11025 的取樣點 (兩者共用)')
ax.set_xlabel('時間 (ms)'); ax.set_ylabel('振幅'); ax.set_title('練習題三：取樣不足時 8000 Hz 與 3025 Hz 得到相同的取樣點')
ax.legend(loc='upper right', fontsize=8); ax.grid(alpha=.3)
fig.tight_layout(); fig.savefig(P('figs', 'fig3_alias_time.png'), dpi=150); plt.close(fig)

# 圖 4：各 k 的頻譜 (Mywav2 檔)
show = [3000, 5000, 6000, 8000, 12025, 19000]
fig, axs = plt.subplots(len(show), 1, figsize=(9, 10), sharex=True)
for ax, k in zip(axs, show):
    fr, Xd = spectrum_db(*spec[k])
    ax.plot(fr, Xd, lw=.8)
    ax.axvline(k, color='tab:blue', ls=':', lw=1.2)
    ax.axvline(W.alias_freq(k, S), color='tab:red', ls='--', lw=1.2)
    ax.axvline(S / 2, color='k', lw=.8, alpha=.4)
    ax.set_ylim(-80, 5); ax.set_ylabel('dB')
    ax.text(0.99, 0.75, 'k=%d → 預測 %.0f Hz' % (k, W.alias_freq(k, S)), transform=ax.transAxes, ha='right', fontsize=9,
            bbox=dict(fc='w', ec='0.8'))
axs[0].set_title('練習題三：Mywav2 (模擬 s=11025) 的頻譜 — 藍點線: 原始 k，紅虛線: 預測 alias，灰線: s/2')
axs[-1].set_xlabel('頻率 (Hz)'); axs[-1].set_xlim(0, 22050)
fig.tight_layout(); fig.savefig(P('figs', 'fig4_ex3_spectra.png'), dpi=150); plt.close(fig)

# 圖 5：alias 頻率 vs k (折疊曲線)
kk = np.linspace(0, 22050, 2000)
fig, ax = plt.subplots(figsize=(9, 3.6))
ax.plot(kk, np.abs(kk - S * np.round(kk / S)), color='tab:red', label='預測 abs(k - s·round(k/s))')
ax.plot(kk, kk, color='0.7', ls=':', label='若無 alias (記錄頻率 = k)')
meas = [peak_freq(P('exp3', 'Mywav1_k%d_s%d.wav' % (k, S)))[1] for k in KS]
ax.plot(KS, meas, 'o', color='tab:blue', label='由產生的音檔量測')
ax.axhline(S / 2, color='k', alpha=.3); ax.text(200, S / 2 + 150, 'Nyquist = s/2 = 5512.5 Hz', fontsize=8)
ax.set_xlim(0, 22050); ax.set_ylim(0, 8000)
ax.set_xlabel('原始聲音頻率 k (Hz)'); ax.set_ylabel('被記錄的頻率 (Hz)')
ax.set_title('練習題三：s = 11025 Hz 時，記錄頻率隨 k 在 0 ~ s/2 之間來回折疊')
ax.legend(fontsize=8, loc='upper right'); ax.grid(alpha=.3)
fig.tight_layout(); fig.savefig(P('figs', 'fig5_fold_curve.png'), dpi=150); plt.close(fig)

# 圖 6：掃頻聲譜圖對照
fig, axs = plt.subplots(1, 2, figsize=(10, 3.6), sharey=True)
for ax, (s, title) in zip(axs, [(44100, '取樣足夠 (s = 44100)'), (S, '取樣不足 (模擬 s = 11025)')]):
    ax.specgram(chirp(s), NFFT=2048, Fs=44100, noverlap=1024, cmap='magma', vmin=-120)
    ax.set_title('掃頻 0→22050 Hz：' + title, fontsize=10); ax.set_xlabel('時間 (s)')
    if s == S:
        ax.axhline(S / 2, color='c', ls='--', lw=1)
axs[0].set_ylabel('頻率 (Hz)')
fig.tight_layout(); fig.savefig(P('figs', 'fig6_chirp_spectrogram.png'), dpi=150); plt.close(fig)

# 頻譜細節：Mywav2 的鏡像 (zero-order hold) 強度
fr, X = spec[8000]
def level(f0):
    j = int(round(f0 / (fr[1] - fr[0])))
    return 20 * np.log10(X[j - 3:j + 4].max() / X.max())
report.append('- Mywav2 (k=8000, s=11025) 頻譜中各成分相對強度：3025 Hz = %.1f dB，8000 Hz = %.1f dB，14050 Hz = %.1f dB，19025 Hz = %.1f dB'
              % (level(3025), level(8000), level(14050), level(19025)))

with open(P('results.md'), 'w', encoding='utf-8') as fp:
    fp.write('\n'.join(report) + '\n')
print('\n'.join(report))
