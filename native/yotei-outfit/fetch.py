"""Download outfit probe captures through FTP, verifying remote byte counts."""
import argparse
import ftplib
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=int)
    parser.add_argument("--host", required=True, help="PS5 address (<PS-IP>)")
    parser.add_argument("--port", type=int, default=2121)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    with ftplib.FTP() as ftp:
        ftp.connect(args.host, args.port, timeout=30)
        ftp.login()
        ftp.voidcmd("TYPE I")
        for number in args.captures:
            if not 1 <= number < 10000:
                parser.error("capture number must be in 1..9999")
            directory = f"capture-{number:04d}"
            local = args.out / directory
            local.mkdir(parents=True, exist_ok=True)
            for name in ("report.txt", "memory.snap"):
                remote = f"/data/yotei-outfit/{directory}/{name}"
                ftp.voidcmd("TYPE I")
                size = ftp.size(remote)
                destination = local / name
                if size is not None and destination.exists() and destination.stat().st_size == size:
                    print(f"already downloaded: {destination} ({size} bytes)", flush=True)
                    continue
                temporary = destination.with_suffix(destination.suffix + ".part")
                with temporary.open("wb") as output:
                    ftp.retrbinary("RETR " + remote, output.write, blocksize=1 << 20)
                if size is not None and temporary.stat().st_size != size:
                    raise RuntimeError(f"short FTP transfer: {remote}")
                temporary.replace(destination)
                print(f"downloaded: {destination} ({destination.stat().st_size} bytes)", flush=True)


if __name__ == "__main__":
    main()
