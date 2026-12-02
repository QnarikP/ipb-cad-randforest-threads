# runs the program 33 times, drops the first 2 (warm-up), saves the 31 values to csv
# and then does the bootstrapping (B=10000) to get the median and the 95% CI
#
# usage:
#   python3 bootstrap.py opt <folder>            -> serial opt instr version (time + F)
#   python3 bootstrap.py par <folder> 2 4 6 ...   -> parallel version, one run of 33 per N
#
# works with python 3.6 (cluster), no numpy needed

import os
import sys
import time
import random
import statistics
import subprocess
from pathlib import Path

RUNS = 33
WARMUP = 2
B = 10000

out_dir = Path(os.environ.get("OUT_DIR", "/tmp2/cad05"))
out_dir.mkdir(parents=True, exist_ok=True)


def run_once(folder, n_threads):
    env = dict(os.environ)
    if n_threads:
        env["NUM_THREADS"] = str(n_threads)
    p = subprocess.run(["./random-forest", "wdbc.csv", "--seed", "0"], cwd=str(folder), env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
    # stdout has the total time, stderr has F (opt instr) or the accuracy (par)
    return float(p.stdout.split()[0]), float(p.stderr.split()[0])


def collect(folder, n_threads, csv_path, second_name):
    rows = []
    for i in range(RUNS):
        t, x = run_once(folder, n_threads)
        print("  run", i + 1, t, x, flush=True)
        if i >= WARMUP:
            rows.append((t, x))
        if i < RUNS - 1:
            time.sleep(3)
    with csv_path.open("w") as f:
        f.write("time," + second_name + "\n")
        for t, x in rows:
            f.write(str(t) + "," + str(x) + "\n")
    return rows


def boot(values):
    # median of the original sample + CI from the sorted bootstrap medians
    random.seed(0)
    n = len(values)
    medians = []
    for _ in range(B):
        sample = [random.choice(values) for _ in range(n)]
        medians.append(statistics.median(sample))
    medians.sort()
    return statistics.median(values), medians[250], medians[9750]


mode = sys.argv[1]
folder = Path(sys.argv[2]).resolve()
summary = out_dir / (mode + "_summary.csv")

if mode == "opt":
    print("serial opt instr:", folder)
    rows = collect(folder, None, out_dir / "opt.csv", "F")
    with summary.open("w") as f:
        f.write("metric,median,lb,ub\n")
        for name, col in (("time", 0), ("F", 1)):
            m, lb, ub = boot([r[col] for r in rows])
            print(name, "median", m, "CI [", lb, ",", ub, "]")
            f.write(name + "," + str(m) + "," + str(lb) + "," + str(ub) + "\n")

elif mode == "par":
    with summary.open("w") as f:
        f.write("N,median,lb,ub,min_accuracy\n")
    for n in [int(x) for x in sys.argv[3:]]:
        print("par N =", n)
        rows = collect(folder, n, out_dir / ("par_" + str(n) + ".csv"), "accuracy")
        m, lb, ub = boot([r[0] for r in rows])
        acc = min(r[1] for r in rows)
        print("N", n, "median", m, "CI [", lb, ",", ub, "] min accuracy", acc)
        # append after each N so nothing is lost if it stops in the middle
        with summary.open("a") as f:
            f.write(str(n) + "," + str(m) + "," + str(lb) + "," + str(ub) + "," + str(acc) + "\n")

print("csv files in", out_dir)
