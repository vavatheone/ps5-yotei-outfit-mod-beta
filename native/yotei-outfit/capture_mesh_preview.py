"""Run one retained mesh replay and capture only after its live hold begins."""
import argparse
from pathlib import Path
import subprocess
import sys
import time
import re


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--host", required=True)
    parser.add_argument("--decoder-path", type=Path, required=True)
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    args.output.mkdir(parents=True, exist_ok=True)
    captured = False
    with (here/"yotei-outfit-mesh-equip-replay.elf").open("rb") as payload, (args.output/"replay.stdout.log").open("x") as log:
        process = subprocess.Popen(["nc", "-w", "100", args.host, "9021"], stdin=payload,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
        # Always drain the payload through restoration, even if capture fails.
        for line in process.stdout:
            print(line, end="", flush=True)
            log.write(line); log.flush()
            hold=re.search(r"; (\d+)-second hold",line)
            if not hold or int(hold.group(1))<15 or captured:
                continue
            captured = True
            time.sleep(3)
            for index in range(2):
                command = [sys.executable, str(here/"screenshot.py"), str(args.output/f"during-{index+1}.png"),
                           "--host", args.host, "--mode", "system", "--download-hdr", "--decoder-path", str(args.decoder_path)]
                try:
                    result = subprocess.run(command, timeout=22, check=False)
                    print(f"Capture {index+1} exit={result.returncode}", flush=True)
                except subprocess.TimeoutExpired:
                    print(f"Capture {index+1} timed out; waiting for normal preview restoration", flush=True)
                    break
                time.sleep(2)
        rc = process.wait(timeout=15)
    if not captured:
        raise SystemExit("Replay did not reach geometry hold; no during-preview screenshot taken")
    raise SystemExit(rc)


if __name__ == "__main__":
    main()
