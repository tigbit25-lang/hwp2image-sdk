#!/usr/bin/env python3
# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.

"""같은 PC에서 DLL(C#)과 JAR(Java)의 속도와 최대 메모리를 잰다 (Windows 전용).

    python run_bench.py <설정.json> <문서 폴더> <작업 폴더> <png|jpg|tif|pdf|vpdf|parallel|cold>

설정.json 은 {"이름": ["실행 파일", "인자", ...]} 이고 뒤에 Bench 의 인자가 붙는다.
결과는 작업 폴더의 results.json 에 쓴다.
"""
import ctypes
import ctypes.wintypes as wt
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time


class Counters(ctypes.Structure):
    _fields_ = [("cb", wt.DWORD), ("PageFaultCount", wt.DWORD)] + [
        (n, ctypes.c_size_t) for n in (
            "PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage", "QuotaPagedPoolUsage",
            "QuotaPeakNonPagedPoolUsage", "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage")]


def run(cmd):
    """끝난 프로세스의 핸들에서 최대 메모리를 읽으므로 중간에 표본을 뽑지 않아도 정확하다."""
    t0 = time.perf_counter()
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    out, err = p.communicate()
    wall = (time.perf_counter() - t0) * 1000
    c = Counters()
    c.cb = ctypes.sizeof(c)
    get = ctypes.windll.kernel32.K32GetProcessMemoryInfo
    get.argtypes = [wt.HANDLE, ctypes.POINTER(Counters), wt.DWORD]
    if not get(int(p._handle), ctypes.byref(c), c.cb):
        raise ctypes.WinError()
    text = out.decode("utf-8", "replace").splitlines()
    return {"code": p.returncode, "wall_ms": round(wall, 1), "peak_mb": round(c.PeakWorkingSetSize / 1048576, 1),
            "commit_mb": round(c.PeakPagefileUsage / 1048576, 1),
            "rounds": [float(x.split(",")[2]) for x in text if x.startswith("#round")],
            "docs": [x for x in text if not x.startswith("#")], "err": err.decode("utf-8", "replace")[-600:]}


def digest(folder):
    out = {}
    for name in sorted(os.listdir(folder)):
        with open(os.path.join(folder, name), "rb") as f:
            out[name] = hashlib.sha256(f.read()).hexdigest()
    return out


def main():
    engines = json.load(open(sys.argv[1], encoding="utf-8"))
    docs, work = os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
    os.makedirs(work, exist_ok=True)
    files = sorted(os.path.join(docs, f) for f in os.listdir(docs) if f.lower().endswith((".hwp", ".hwpx")))
    results = {"runs": [], "identical": {}}
    out = os.path.join(work, "out")

    def listing(name, paths):
        path = os.path.join(work, name + ".txt")
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(paths) + "\n")
        return path

    def record(kind, engine, fmt, listed, rounds, threads, keep=False):
        shutil.rmtree(out, ignore_errors=True)
        r = run(engines[engine] + [listed, out, fmt, "150", str(rounds), str(threads)])
        r.update(kind=kind, engine=engine, format=fmt, threads=threads, list=os.path.basename(listed)[:-4])
        results["runs"].append(r)
        print(kind, engine, fmt, r["list"], "code", r["code"], "wall", r["wall_ms"], "peak", r["peak_mb"], r["rounds"], r["err"], flush=True)
        return digest(out) if keep else None

    main_engines = [e for e in engines if not e.endswith("-heap")]
    everything = listing("all", [f for f in files if "big" not in os.path.basename(f)])
    part = sys.argv[4]
    # 1) 한 프로그램 안에서 계속 변환 (서버처럼 쓸 때)
    if part in ("png", "jpg", "tif", "pdf", "vpdf"):
        fmt = part
        sums = {}
        for e in main_engines:
            sums[e] = record("warm", e, fmt, everything, 3, 1, keep=True)
        base = sums[main_engines[0]]
        results["identical"][fmt] = {e: [sum(base.get(k) == v for k, v in s.items()), len(s), len(base)] for e, s in sums.items()}
        print(fmt, results["identical"][fmt], flush=True)
    # 2) 네 문서를 동시에 변환
    for e in engines:
        if part == "parallel":
            record("parallel", e, "png", everything, 3, 4)
    for e in engines:
        if part == "png" and e.endswith("-heap"):
            record("warm", e, "png", everything, 3, 1)
    # 3) 문서 하나마다 프로그램을 새로 실행. 순서 때문에 생기는 차이를 줄이려고 번갈아 5번 잰다.
    for f in files if part == "cold" else []:
        name = os.path.basename(f)
        if name in ("law-form-01.hwp", "law-form-03.hwp", "law-form-145.hwp", "sample.hwpx") or "big" in name:
            one = listing(name.replace(".", "_"), [f])
            for fmt in ("png", "vpdf"):
                for _ in range(2 if "big" in name else 5):
                    for e in main_engines:
                        record("cold", e, fmt, one, 1, 1)
    json.dump(results, open(os.path.join(work, "results.json"), "w", encoding="utf-8"), ensure_ascii=False)


if __name__ == "__main__":
    main()
