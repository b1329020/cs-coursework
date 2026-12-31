#!/usr/bin/env python3
"""選用練習：python3 benchmark_sort.py ./parallel_merge_sort [資料筆數]。時間包含讀檔和寫檔。"""
import random
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def main(exe, size):
    if size < 1:
        sys.exit("資料筆數必須大於 0")
    rng = random.Random(115)
    # 產生 -500.00 到 500.00 的資料，另以每個數值的出現次數核對輸出。
    choices = [f"{x / 100:.2f}\n".encode() for x in range(-50000, 50001)]
    counts = [0] * len(choices)
    with tempfile.TemporaryDirectory() as d:
        src = Path(d) / "bench.in"
        dst = Path(d) / "bench.out"
        with src.open("wb") as f:
            for _ in range(size):
                k = rng.randrange(len(choices))
                counts[k] += 1
                f.write(choices[k])
        expected = b"".join(x * c for x, c in zip(choices, counts))
        def run(n):
            cmd = [exe, "-n", str(n), "-i", str(src), "-o", str(dst)]
            start = time.perf_counter()
            subprocess.run(cmd, check=True)
            seconds = time.perf_counter() - start
            if dst.read_bytes() != expected:
                sys.exit(f"FAIL  -n {n} 的輸出與預期不符")
            return seconds
        print(f"{size} 筆，每個設定先暖機一次，接著測五次，單位為秒。")
        times = {1: [], 2: [], 4: [], 8: []}
        for n in times:
            run(n)
        for _ in range(5):
            for n in times:
                times[n].append(run(n))
        base = statistics.median(times[1])
        for n, values in times.items():
            median = statistics.median(values)
            print(f"-n {n}  中位數 {median:.4f} 秒  加速比 {base/median:.2f} 倍",
                  "  各次", " ".join(f"{v:.4f}" for v in values))
        print("PASS  共 24 次執行，輸出均與預期逐位元組相同。")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    main(str(Path(sys.argv[1]).resolve()), int(sys.argv[2]) if len(sys.argv) == 3 else 1000000)
