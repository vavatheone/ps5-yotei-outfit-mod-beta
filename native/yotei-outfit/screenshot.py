"""Request a still from an already-running ps5-mcp helper.

System mode requires an already-open virtual pad and uses its Create button.
"""
import argparse
import base64
import json
import re
import subprocess
import sys
import urllib.request
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--host", required=True, help="PS5 address (<PS-IP>)")
    parser.add_argument("--mode", choices=("native", "system", "latest"), default="native")
    parser.add_argument("--download-hdr", action="store_true", help="download a successfully created JPEG XR capture and decode on the host")
    parser.add_argument("--decoder-path", type=Path)
    args = parser.parse_args()
    payload = {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {
        "name": "screenshot", "arguments": {"mode": args.mode, "format": "png", "max_width": 1280}}}
    request = urllib.request.Request(f"http://{args.host}:7165/mcp", data=json.dumps(payload).encode(),
        headers={"Content-Type": "application/json", "Accept": "application/json"})
    with urllib.request.urlopen(request, timeout=60) as response:
        result = json.load(response)
    if "error" in result:
        raise RuntimeError(result["error"])
    body = result.get("result", {})
    for content in body.get("content", []):
        if content.get("type") == "text":
            print(content.get("text", ""))
    if body.get("isError"):
        text = "\n".join(c.get("text", "") for c in body.get("content", []) if c.get("type") == "text")
        match = re.search(r"(/user/av_contents/photo/[A-Za-z0-9_./-]+\.jxr)\b", text)
        if args.download_hdr and "JPEG XR" in text and match:
            command = [sys.executable, str(Path(__file__).with_name("fetch_screen.py")),
                       match.group(1), str(args.output), "--host", args.host]
            if args.decoder_path:
                command += ["--decoder-path", str(args.decoder_path)]
            subprocess.run(command, check=True)
            return
        raise RuntimeError("screenshot helper reported an error")
    for content in body.get("content", []):
        if content.get("type") == "image":
            data = base64.b64decode(content["data"], validate=True)
            if content.get("mimeType") != "image/png" or not data.startswith(b"\x89PNG\r\n\x1a\n"):
                raise RuntimeError("unexpected screenshot format")
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_bytes(data)
            print(f"Saved {args.mode} screenshot: {args.output} ({len(data)} bytes)")
            return
    raise RuntimeError("screenshot response did not include an image")


if __name__ == "__main__":
    main()
