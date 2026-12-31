"""""

k = 聲音頻率 Hz, s = 取樣頻率 Hz, r = 秒數
    python generate_waveforms.py 1 k s r
    python generate_waveforms.py 2 k s r
    python generate_waveforms.py info 檔名.wav
    python generate_waveforms.py
選項:
    -o 檔名     指定輸出檔名
    -a 振幅     0~1，預設 0.8
    -b 位元數   8 或 16，預設 16
"""
import argparse
import math
import struct
import sys
from array import array

STD_RATE = 44100



# 1. 取樣值

def f(k, t):
    """頻率為 k (Hz) 的 cosine 波在時間 t (sec) 的振幅：f(k,t) = cos(2*pi*k*t)"""
    return math.cos(2.0 * math.pi * k * t)


def gen_wav1(k, s, r):
    """練習題一：wav(i) = f(k, i/s) = cos(2*pi*k*i/s), i = 0,1,...,N-1, N = s*r"""
    n = int(round(s * r))
    return [f(k, i / s) for i in range(n)]


def gen_wav2(k, s, r):
    """練習題二：以 44100 的取樣頻率模擬取樣頻率 s (s <= 44100)
         c = floor(44100 / s)
         wav(i) = f(k, floor(i/c) / s) = cos(2*pi*k*floor(i/c)/s)
       每個 s 頻取樣值重複 c 次 (階梯狀)，但檔頭的取樣頻率記為 44100。
    """
    if s > STD_RATE:
        raise ValueError("練習題二要求 s <= 44100")
    c = STD_RATE // s
    n = int(round(STD_RATE * r))
    return [f(k, (i // c) / s) for i in range(n)]



# 2. 量化 + 包裝 WAV (RIFF) 檔

def quantize(samples, bits, amp):
    """把 [-1,1] 的實數量化成 PCM 整數。
       16-bit: 有號整數 -32768..32767
        8-bit: 無號整數 0..255 (128 為零點)，與課本 Sec1.wav 相同"""
    if bits == 16:
        full = 32767
        a = array('h', (max(-32768, min(32767, int(round(x * amp * full)))) for x in samples))
        if sys.byteorder == 'big':  # WAV 一律 little-endian
            a.byteswap()
        return a.tobytes()
    elif bits == 8:
        return bytes(max(0, min(255, int(round(x * amp * 127)) + 128)) for x in samples)
    raise ValueError("bits 只能是 8 或 16")


def build_wav(data, rate, bits, chans=1):
    """依照課堂 WAV File Format 表格逐欄位組出檔頭 (共 44 bytes)，全部為 little-endian"""
    bpsample = chans * bits // 8          # Bpsample = chans x bpchan / 8
    bpsec = rate * bpsample               # Bpsec    = sampsRate x Bpsample
    dlength = len(data)                   # data sub-chunk 長度
    pad = b'\x00' if dlength % 2 else b''  # RIFF chunk 需對齊偶數 byte
    flength = 16                          # PCM 的 fmt sub-chunk 長度固定 16
    length = 4 + (8 + flength) + (8 + dlength + len(pad))  # = 檔案總長 - 8

    header = b''.join([
        b'RIFF',                          # 'RIFF'     4 bytes
        struct.pack('<I', length),        # <length>   4 bytes
        b'WAVE',                          # 'WAVE'     4 bytes
        b'fmt ',                          # 'fmt '     4 bytes
        struct.pack('<I', flength),       # flength    4 bytes
        struct.pack('<H', 1),             # format     2 bytes (PCM = 1)
        struct.pack('<H', chans),         # chans      2 bytes (Mono = 1)
        struct.pack('<I', rate),          # sampsRate  4 bytes
        struct.pack('<I', bpsec),         # Bpsec      4 bytes
        struct.pack('<H', bpsample),      # Bpsample   2 bytes
        struct.pack('<H', bits),          # bpchan     2 bytes
        b'data',                          # 'data'     4 bytes
        struct.pack('<I', dlength),       # dlength    4 bytes
    ])
    assert len(header) == 44
    return header + data + pad


def write_wav(path, samples, rate, bits=16, amp=0.8):
    blob = build_wav(quantize(samples, bits, amp), rate, bits)
    with open(path, 'wb') as fp:
        fp.write(blob)
    return len(blob)



# 3. 讀回 / 檢查 WAV 檔 (二進位展開)

def hexdump(blob, nbytes=64):
    lines = []
    for off in range(0, min(nbytes, len(blob)), 16):
        chunk = blob[off:off + 16]
        hx = ' '.join('%02X' % b for b in chunk)
        asc = ''.join(chr(b) if 32 <= b < 127 else '.' for b in chunk)
        lines.append('%08Xh: %-47s ; %s' % (off, hx, asc))
    return '\n'.join(lines)


def parse_header(blob):
    """依序解析 44-byte 標準 PCM 檔頭，傳回欄位 dict"""
    h = {}
    h['RIFF'] = blob[0:4]
    h['length'], = struct.unpack('<I', blob[4:8])
    h['WAVE'] = blob[8:12]
    h['fmt'] = blob[12:16]
    h['flength'], = struct.unpack('<I', blob[16:20])
    (h['format'], h['chans'], h['sampsRate'], h['Bpsec'],
     h['Bpsample'], h['bpchan']) = struct.unpack('<HHIIHH', blob[20:36])
    h['data'] = blob[36:40]
    h['dlength'], = struct.unpack('<I', blob[40:44])
    return h


def read_samples(path):
    """讀回 WAV，傳回 (取樣頻率, [-1,1] 浮點取樣值 list)"""
    with open(path, 'rb') as fp:
        blob = fp.read()
    h = parse_header(blob)
    raw = blob[44:44 + h['dlength']]
    if h['bpchan'] == 16:
        a = array('h')
        a.frombytes(raw)
        if sys.byteorder == 'big':
            a.byteswap()
        return h['sampsRate'], [x / 32768.0 for x in a]
    return h['sampsRate'], [(b - 128) / 128.0 for b in raw]


def inspect(path):
    with open(path, 'rb') as fp:
        blob = fp.read()
    h = parse_header(blob)
    size = len(blob)
    print('檔案: %s   (%d bytes)' % (path, size))
    print(hexdump(blob, 64))
    print()

    def chk(ok):
        return 'OK' if ok else '** 錯誤 **'

    bps = h['chans'] * h['bpchan'] // 8
    rows = [
        ("'RIFF'", h['RIFF'], chk(h['RIFF'] == b'RIFF')),
        ('<length>', h['length'], chk(h['length'] == size - 8) + '  (= 檔案長度 - 8 = %d)' % (size - 8)),
        ("'WAVE'", h['WAVE'], chk(h['WAVE'] == b'WAVE')),
        ("'fmt '", h['fmt'], chk(h['fmt'] == b'fmt ')),
        ('flength', h['flength'], chk(h['flength'] == 16)),
        ('format', h['format'], chk(h['format'] == 1) + '  (1 = PCM)'),
        ('chans', h['chans'], chk(h['chans'] == 1) + '  (1 = Mono)'),
        ('sampsRate', h['sampsRate'], ''),
        ('Bpsec', h['Bpsec'], chk(h['Bpsec'] == h['sampsRate'] * bps) + '  (= sampsRate x Bpsample)'),
        ('Bpsample', h['Bpsample'], chk(h['Bpsample'] == bps) + '  (= chans x bpchan / 8)'),
        ('bpchan', h['bpchan'], ''),
        ("'data'", h['data'], chk(h['data'] == b'data')),
        ('dlength', h['dlength'], chk(h['dlength'] in (size - 44, size - 45)) + '  (= 檔案長度 - 44)'),
    ]
    for name, val, note in rows:
        print('  %-10s = %-14s %s' % (name, val, note))
    nsamp = h['dlength'] // max(1, h['Bpsample'])
    print('  取樣點數 = %d, 時間長度 = %.4f 秒' % (nsamp, nsamp / h['sampsRate']))


# ---------------------------------------------------------------------------
# 4. 命令列 / 互動介面
# ---------------------------------------------------------------------------
def make(mode, k, s, r, out=None, bits=16, amp=0.8, quiet=False):
    if mode == 1:
        samples, rate, out = gen_wav1(k, s, r), s, out or 'Mywav1.wav'
    else:
        samples, rate, out = gen_wav2(k, s, r), STD_RATE, out or 'Mywav2.wav'
    size = write_wav(out, samples, rate, bits, amp)
    if not quiet:
        extra = '' if mode == 1 else ' (c = %d, 模擬 s = %d)' % (STD_RATE // s, s)
        print('已產生 %s : k=%g Hz, 檔頭取樣頻率=%d Hz%s, r=%g 秒, %d 點, %d-bit, %d bytes'
              % (out, k, rate, extra, r, len(samples), bits, size))
        if k > s / 2:
            print('  [注意] k > s/2 (Nyquist 頻率 %.1f Hz)，取樣不足，將聽到 alias 頻率 %.2f Hz'
                  % (s / 2, alias_freq(k, s)))
    return out


def alias_freq(k, s):
    """取樣頻率 s 下，頻率 k 被記錄成的頻率 (折疊到 0 ~ s/2)：|k - s*round(k/s)|"""
    return abs(k - s * round(k / s))


def interactive(bits, amp):
    print('=== WAV 波形產生器 互動模式 (直接按 Enter 離開) ===')
    while True:
        m = input('\n題號 (1 = Mywav1, 2 = Mywav2, i = 檢查檔案): ').strip()
        if not m:
            return
        try:
            if m == 'i':
                inspect(input('檔名: ').strip() or 'Mywav1.wav')
                continue
            k = float(input('  聲音頻率 k (Hz): '))
            s = int(input('  取樣頻率 s (Hz): '))
            r = float(input('  秒數 r (sec)   : '))
            out = make(int(m), k, s, r, bits=bits, amp=amp)
            inspect(out)
        except Exception as e:  # Demo 時輸入錯誤不要讓程式中斷
            print('輸入錯誤:', e)


def main():
    p = argparse.ArgumentParser(description='WAV 波形產生器')
    p.add_argument('mode', nargs='?', help='1, 2 或 info')
    p.add_argument('args', nargs='*', help='k s r  (或 info 時的檔名)')
    p.add_argument('-o', '--out')
    p.add_argument('-a', '--amp', type=float, default=0.8)
    p.add_argument('-b', '--bits', type=int, default=16, choices=(8, 16))
    a = p.parse_args()

    if a.mode is None:
        interactive(a.bits, a.amp)
    elif a.mode == 'info':
        for path in a.args or ['Mywav1.wav']:
            inspect(path)
    elif a.mode in ('1', '2') and len(a.args) == 3:
        k, s, r = float(a.args[0]), int(a.args[1]), float(a.args[2])
        make(int(a.mode), k, s, r, a.out, a.bits, a.amp)
    else:
        p.print_help()


if __name__ == '__main__':
    main()
