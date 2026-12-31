#!/usr/bin/env python3
"""python3 verify_sort.py --test ./parallel_merge_sort  或  python3 verify_sort.py 標準答案檔 你的輸出檔"""
import math
import random
import subprocess
import sys
import tempfile
from collections import Counter
from itertools import zip_longest
from pathlib import Path


def number(line, name, row):
    try:
        value = float(line)
    except ValueError:
        raise ValueError(f"{name} 第 {row} 行不是單一數字") from None
    if not math.isfinite(value):
        raise ValueError(f"{name} 第 {row} 行不是有限數值")
    return value


def compare(expected, actual):
    """逐行比對數值，忽略 3.50 與 3.5 這類格式差異。"""
    size = 0
    with open(expected, 'rb') as ref, open(actual, 'rb') as out:
        for i, (a, b) in enumerate(zip_longest(ref, out), 1):
            if a is None or b is None:
                raise ValueError(f"第 {i} 行起，兩個檔案筆數不同")
            x, y = number(a, expected, i), number(b, actual, i)
            if x != y:
                raise ValueError(f"第 {i} 行的標準答案是 {x!r}，實際輸出是 {y!r}")
            size = i
    print(f"PASS  共 {size} 行，逐行的數值都相同。")


def tests(program):
    rng = random.Random(115)
    mixed = [f"{rng.randint(-50000, 50000)/100:.2f}" for _ in range(10003)]
    cases = [
        ("附例", Path(__file__).with_name("input.dat").read_bytes()),
        ("空檔", b""),
        ("只有一筆", b"-1.125"),
        ("科學記號與 CRLF", b" 1e-5 \r\n-5E+2\r\n+0.0\r\n7.1\r\n -0"),
        ("相同數值", b"4.00\n4\n4.0\n4e0\n" * 30),
        ("已排序", b"-3\n-1\n0\n2\n2\n"),
        ("反向", b"".join(f"{i}.25\n".encode() for i in range(130, -1, -1))),
        ("跨區段合併", ("\n".join(mixed) + "\n").encode()),
    ]
    passed = 0
    with tempfile.TemporaryDirectory() as d:
        src, dst = Path(d) / "in.dat", Path(d) / "out.dat"
        for name, data in cases:
            src.write_bytes(data)
            original = [s.strip() for s in data.splitlines()]
            for nt in (1, 2, 3, 4, 7):
                dst.write_bytes(b"missing output")
                cmd = [program, "-n", str(nt), "-i", str(src), "-o", str(dst)]
                subprocess.run(cmd, check=True, timeout=30)
                out = dst.read_bytes().splitlines()
                nums = [number(s, name, j) for j, s in enumerate(out, 1)]
                if Counter(out) != Counter(original):
                    raise ValueError(f"{name} -n {nt} 有遺漏、多餘或格式改動的資料")
                if any(x > y for x, y in zip(nums, nums[1:])):
                    raise ValueError(f"{name} -n {nt} 未排成遞增順序")
                if name == "附例" and out != Path(__file__).with_name("expected.dat").read_bytes().splitlines():
                    raise ValueError(f"附例 -n {nt} 與預期輸出不符")
                passed += 1
            print(f"PASS  {name}，使用 -n 1、2、3、4、7")
        for n, data in (("0", b"1\n"), ("3", b"1\n2x\n4\n"), ("2", b"nan\n1\n")):
            src.write_bytes(data)
            dst.write_bytes(b"old")
            result = subprocess.run([program, "-n", n, "-i", str(src), "-o", str(dst)],
                                    stderr=subprocess.PIPE, timeout=10)
            if result.returncode <= 0 or dst.read_bytes() != b"old":
                raise ValueError(f"未正確拒絕錯誤參數或資料 -n {n} {data!r}")
            passed += 1
    print(f"PASS  全部 {passed} 組測試通過。")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    try:
        if sys.argv[1] == "--test":
            tests(str(Path(sys.argv[2]).resolve()))
        else:
            compare(sys.argv[1], sys.argv[2])
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"FAIL  {error}")
