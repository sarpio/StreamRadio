#!/usr/bin/env python3
"""Logo stacji z config/stations.txt -> assets/logos.bin (wbudowywany w program).

Adresy logo pochodzą z radio-browser.info (pole "favicon"), dopasowane po adresie strumienia.
Każde logo: kwadrat LOGO_PX x LOGO_PX, przezroczystość na białym tle, JPEG.

Uruchomienie (wymaga Pillow: pip install pillow):
    python3 tools/make_logos.py            # pobiera brakujące
    python3 tools/make_logos.py --refresh  # pobiera wszystko od nowa
Po zmianie: pio run -e app -t upload

Format pliku (little endian):
    "LOGO", u32 liczba wpisów, potem wpisy posortowane po skrócie:
    u32 FNV-1a adresu strumienia, u32 przesunięcie od początku pliku, u32 długość JPEG
    a dalej dane JPEG (wspólne dla stacji z identycznym logo).
"""
import argparse
import concurrent.futures as cf
import hashlib
import io
import json
import struct
import sys
import urllib.request
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
STATIONS = ROOT / "config" / "stations.txt"
OUT = ROOT / "assets" / "logos.bin"
CACHE = ROOT / "tools" / ".logo_cache"
API = "https://de1.api.radio-browser.info/json/stations?hidebroken=true&limit=200000"
UA = "radio-logo-tool/1.0"
LOGO_PX = 64
MAX_DOWNLOAD = 2 * 1024 * 1024


def fnv1a(text: str) -> int:
    h = 0x811C9DC5
    for b in text.encode("utf-8"):
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def read_stations():
    urls = []
    for line in STATIONS.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line[0] in "#[" or "|" not in line:
            continue
        name, url = (part.strip() for part in line.rsplit("|", 1))
        if name and url.startswith("http"):
            urls.append(url)
    return list(dict.fromkeys(urls))


def fetch(url: str, timeout: int = 10) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read(MAX_DOWNLOAD + 1)


def favicons(urls, refresh):
    dump = CACHE / "radio-browser.json"
    if refresh or not dump.exists():
        print("Pobieram listę stacji z radio-browser.info…")
        dump.write_bytes(fetch(API, timeout=120))
    by_url = {}
    for s in json.loads(dump.read_bytes()):
        for key in ("url", "url_resolved"):
            u = (s.get(key) or "").strip()
            if u and s.get("favicon") and u not in by_url:
                by_url[u] = s["favicon"].strip()
    return {u: by_url[u] for u in urls if u in by_url}


def to_jpeg(raw: bytes) -> bytes:
    img = Image.open(io.BytesIO(raw))
    if getattr(img, "n_frames", 1) > 1 and img.format == "ICO":
        img = max((img.ico.getimage(s) for s in img.ico.sizes()), key=lambda i: i.width)
    img = img.convert("RGBA")
    if img.width < 16 or img.height < 16:
        raise ValueError("za małe")
    bbox = img.getchannel("A").getbbox()  # obcięcie przezroczystych marginesów
    if bbox:
        img = img.crop(bbox)
    img.thumbnail((LOGO_PX, LOGO_PX), Image.LANCZOS)
    tile = Image.new("RGBA", (LOGO_PX, LOGO_PX), (255, 255, 255, 255))
    tile.alpha_composite(img, ((LOGO_PX - img.width) // 2, (LOGO_PX - img.height) // 2))
    out = io.BytesIO()
    tile.convert("RGB").save(out, "JPEG", quality=85, optimize=True)
    return out.getvalue()


def logo(favicon_url, refresh):
    path = CACHE / (hashlib.sha1(favicon_url.encode()).hexdigest() + ".jpg")
    miss = path.with_suffix(".miss")
    if not refresh:
        if path.exists():
            return path.read_bytes()
        if miss.exists():
            return None
    try:
        data = to_jpeg(fetch(favicon_url))
        path.write_bytes(data)
        return data
    except Exception:
        miss.touch()
        return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--refresh", action="store_true", help="pobierz wszystko od nowa")
    args = ap.parse_args()
    CACHE.mkdir(parents=True, exist_ok=True)

    urls = read_stations()
    icons = favicons(urls, args.refresh)
    print(f"Stacji: {len(urls)}, z adresem logo: {len(icons)}. Pobieram…")
    found = {}
    with cf.ThreadPoolExecutor(16) as pool:
        jobs = {pool.submit(logo, fav, args.refresh): u for u, fav in icons.items()}
        for job in cf.as_completed(jobs):
            if data := job.result():
                found[jobs[job]] = data

    blobs, entries = {}, []
    for url, data in found.items():
        blobs.setdefault(data, None)
        entries.append((fnv1a(url), data))
    entries.sort(key=lambda e: e[0])
    hashes = [h for h, _ in entries]
    if len(set(hashes)) != len(hashes):
        sys.exit("Kolizja skrótów adresów, zmień funkcję skrótu")

    offset = 8 + 12 * len(entries)
    for data in blobs:
        blobs[data] = offset
        offset += len(data)
    with OUT.open("wb") as f:
        f.write(b"LOGO" + struct.pack("<I", len(entries)))
        for h, data in entries:
            f.write(struct.pack("<III", h, blobs[data], len(data)))
        for data in blobs:
            f.write(data)
    print(f"Logo: {len(entries)} stacji, {len(blobs)} różnych, {OUT.stat().st_size // 1024} kB -> {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
