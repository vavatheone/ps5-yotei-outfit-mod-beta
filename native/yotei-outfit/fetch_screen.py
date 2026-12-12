"""Download a specific console screenshot and decode JPEG XR on the host.

JPEG XR support requires imagecodecs. Floating-point HDR screenshots are
tone-mapped for inspection; the original capture is retained alongside PNG.
"""
import argparse
import ftplib
from pathlib import Path
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("remote", help="exact screenshot path returned by the console")
    parser.add_argument("output", type=Path, help="PNG output path")
    parser.add_argument("--host", required=True, help="PS5 address (<PS-IP>)")
    parser.add_argument("--decoder-path", type=Path)
    args = parser.parse_args()
    if not args.remote.startswith("/user/av_contents/photo/"):
        parser.error("expected an exact console photo path")
    if args.decoder_path:
        sys.path.insert(0, str(args.decoder_path))
    import imagecodecs
    import numpy as np
    from PIL import Image

    args.output.parent.mkdir(parents=True, exist_ok=True)
    original = args.output.with_suffix(Path(args.remote).suffix)
    if original == args.output:
        parser.error("decoded output and source capture must have different extensions")
    with ftplib.FTP() as ftp:
        ftp.connect(args.host, 2121, timeout=30)
        ftp.login()
        with original.open("wb") as stream:
            ftp.retrbinary("RETR " + args.remote, stream.write)
    pixels = imagecodecs.jpegxr_decode(original.read_bytes())
    print(f"Decoded {original}: shape={pixels.shape} dtype={pixels.dtype} "
          f"range=[{np.nanmin(pixels)}, {np.nanmax(pixels)}]")
    if pixels.ndim != 3 or pixels.shape[2] not in (3, 4):
        raise ValueError("unexpected screenshot channel layout")
    rgb = pixels[:, :, :3]
    if np.issubdtype(rgb.dtype, np.floating):
        # Inspection preview, not a calibrated HDR presentation: retain detail
        # above SDR white, then encode approximately into sRGB.
        rgb = np.nan_to_num(rgb.astype(np.float32), nan=0.0, posinf=16.0, neginf=0.0)
        rgb = np.maximum(rgb, 0)
        rgb = rgb / (1.0 + rgb)
        rgb = np.where(rgb <= 0.0031308, rgb * 12.92, 1.055 * rgb ** (1 / 2.4) - 0.055)
        rgb = np.rint(np.clip(rgb, 0, 1) * 255).astype(np.uint8)
        print("Applied inspection-only HDR tone mapping; original JPEG XR retained")
    elif rgb.dtype != np.uint8:
        maximum = np.iinfo(rgb.dtype).max
        rgb = np.rint(rgb.astype(np.float32) * (255.0 / maximum)).clip(0, 255).astype(np.uint8)
    image = Image.fromarray(rgb)
    image.thumbnail((1600, 1600))
    image.save(args.output)
    print(f"Saved screenshot preview: {args.output}")


if __name__ == "__main__":
    main()
