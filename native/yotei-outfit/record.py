"""Start/mark/stop a background passive console recording and fetch its files."""
import argparse
import ftplib
import io
import json
from pathlib import Path
import re
import socket
import subprocess
import sys
import time
import traceback


def ftp_open(host):
    ftp = ftplib.FTP()
    ftp.connect(host, 2121, timeout=30)
    ftp.login()
    return ftp


def remote_bytes(ftp, path):
    data = bytearray()
    ftp.retrbinary("RETR " + path, data.extend)
    return bytes(data)


def worker(args):
    with args.log.open("x", buffering=1) as log:
        try:
            with socket.create_connection((args.host, 9021), timeout=15) as connection:
                connection.sendall(args.elf.read_bytes())
                connection.shutdown(socket.SHUT_WR)
                connection.settimeout(15)
                deadline = time.monotonic() + 360
                while time.monotonic() < deadline:
                    try:
                        data = connection.recv(65536)
                    except socket.timeout:
                        continue
                    if not data:
                        break
                    log.write(data.decode("utf-8", errors="replace"))
                else:
                    raise TimeoutError("recording socket exceeded its six-minute observation limit")
            log.write("\nWORKER EXIT: console stream closed\n")
        except Exception:
            log.write(traceback.format_exc())
            raise


def start(args):
    if not args.elf or not args.elf.is_file():
        raise ValueError("--elf must point to the built passive recorder")
    args.out.mkdir(parents=True, exist_ok=True)
    log = args.out / f"launch-{time.time_ns()}.log"
    command = [sys.executable, str(Path(__file__).resolve()), "worker", "--host", args.host,
               "--elf", str(args.elf.resolve()), "--log", str(log.resolve())]
    process = subprocess.Popen(command, start_new_session=True, stdin=subprocess.DEVNULL,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    deadline = time.monotonic() + 45
    while time.monotonic() < deadline:
        text = log.read_text() if log.exists() else ""
        match = re.search(r"RECORDING READY session=(/data/yotei-outfit/recording-\d{4})", text)
        if match:
            info = {"worker_pid": process.pid, "session": match.group(1), "log": str(log),
                    "baseline": "at least three seconds recorded before READY", "interval_ms": 100,
                    "max_seconds": 300, "game_writes": False}
            log.with_suffix(".json").write_text(json.dumps(info, indent=2) + "\n")
            print(json.dumps(info, indent=2))
            return
        if process.poll() is not None:
            raise RuntimeError("recorder exited before readiness:\n" + text)
        time.sleep(0.25)
    raise TimeoutError(f"readiness not confirmed; inspect {log}. The worker may still be recording.")


def session_path(value):
    if not value or not re.fullmatch(r"/data/yotei-outfit/recording-\d{4}", value):
        raise ValueError("--session must be the exact recording path returned by start")
    return value


def mark_or_stop(args):
    session = session_path(args.session)
    with ftp_open(args.host) as ftp:
        if args.action == "mark":
            try:
                previous = remote_bytes(ftp, session + "/mark")
            except ftplib.error_perm as error:
                if not str(error).startswith("550"):
                    raise
                previous = b""
            content = previous + f"{time.time_ns()} {args.label}\n".encode()
            ftp.storbinary("STOR " + session + "/mark", io.BytesIO(content))
            print(f"Marked recording: {args.label}")
            return
        if args.action == "stop":
            ftp.storbinary("STOR " + session + "/stop", io.BytesIO(b"stop\n"))
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline:
                report = remote_bytes(ftp, session + "/report.txt").decode(errors="replace")
                if any(line.startswith(("COMPLETE RECORDING", "INCOMPLETE RECORDING")) for line in report.splitlines()):
                    break
                time.sleep(0.25)
            else:
                raise TimeoutError("stop requested, but no completion acknowledgement yet")
        destination = args.out / session.rsplit("/", 1)[1]
        destination.mkdir(parents=True, exist_ok=True)
        for name in ("report.txt", "trace.bin"):
            target = destination / name
            partial = target.with_suffix(target.suffix + ".part")
            with partial.open("wb") as stream:
                ftp.retrbinary("RETR " + session + "/" + name, stream.write)
            ftp.voidcmd("TYPE I")
            expected = ftp.size(session + "/" + name)
            if expected is not None and partial.stat().st_size != expected:
                raise ValueError(f"download size mismatch for {name}")
            partial.replace(target)
            print(f"Downloaded {target} ({target.stat().st_size} bytes)")
        print((destination / "report.txt").read_text())
        if any(line.startswith("INCOMPLETE RECORDING") for line in (destination / "report.txt").read_text().splitlines()):
            raise RuntimeError("recording ended incompletely; downloaded files retained for inspection")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("start", "worker", "mark", "stop", "fetch"))
    parser.add_argument("--host", required=True, help="PS5 address (<PS-IP>)")
    parser.add_argument("--elf", type=Path)
    parser.add_argument("--log", type=Path)
    parser.add_argument("--out", type=Path, default=Path("toolchain/yotei-outfit-captures/recordings"))
    parser.add_argument("--session")
    parser.add_argument("--label", default="entered spa")
    args = parser.parse_args()
    if args.action == "worker":
        if not args.log or not args.elf:
            parser.error("worker requires --log and --elf")
        worker(args)
    elif args.action == "start":
        start(args)
    else:
        mark_or_stop(args)


if __name__ == "__main__":
    main()
