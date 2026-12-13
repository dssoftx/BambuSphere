#!/usr/bin/env python3
"""Send a firmware build to a BambuSphere display over Wi-Fi and confirm it runs.

    python3 tools/ota_push.py 192.168.1.50 [build-amoled_1_75/printsphere_idf.bin]

Uses the display's own Web Config upload (/api/ota/upload), the same as
uploading the .bin by hand: settings stay, the new firmware goes into the
other OTA slot and the display restarts into it. Afterwards the firmware ID
the display reports (/api/health "fw_sha") must match the file's, or this
exits non-zero.

If the Web Config PIN lock is on, put the PIN in BAMBUSPHERE_PIN (never in
the repo). Standard library only, so it runs on any machine with Python 3.
"""

import argparse
import http.cookiejar
import json
import os
import sys
import time
import urllib.error
import urllib.request

# esp_image_header_t (24 bytes) + first segment header (8) = esp_app_desc_t.
_APP_DESC_OFFSET = 32
_APP_DESC_MAGIC = 0xABCD5432
_ELF_SHA_OFFSET = 144  # magic, secure_version, reserv[2], version, project, time, date, idf_ver


def image_info(data: bytes) -> dict:
    desc = data[_APP_DESC_OFFSET:]
    if len(desc) < _ELF_SHA_OFFSET + 32 or int.from_bytes(desc[0:4], "little") != _APP_DESC_MAGIC:
        sys.exit("not an ESP-IDF app image (no app description found)")
    text = lambda b: b.split(b"\0", 1)[0].decode("ascii", "replace")
    return {
        "version": text(desc[16:48]),
        "built": f"{text(desc[96:112])} {text(desc[80:96])}",
        "sha": desc[_ELF_SHA_OFFSET:_ELF_SHA_OFFSET + 32].hex(),
    }


def same_build(reported: str, sha: str) -> bool:
    # The display reports a prefix of the ID (CONFIG_APP_RETRIEVE_LEN_ELF_SHA).
    return len(reported) >= 8 and sha.startswith(reported)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("host", help="display address, e.g. 192.168.1.50")
    ap.add_argument("bin", nargs="?", default="build-amoled_1_75/printsphere_idf.bin")
    ap.add_argument("--force", action="store_true", help="send even if the display already runs this build")
    args = ap.parse_args()

    base = f"http://{args.host}"
    data = open(args.bin, "rb").read()
    info = image_info(data)
    print(f"image: {info['version']} built {info['built']}, {len(data):,} bytes, id {info['sha'][:16]}")

    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(http.cookiejar.CookieJar()))

    def health(timeout=5):
        with opener.open(f"{base}/api/health", timeout=timeout) as r:
            return json.load(r)

    try:
        before = health()
    except (urllib.error.URLError, OSError) as e:
        sys.exit(f"display not reachable at {base}: {e}")
    running = before.get("fw_sha", "")
    print(f"display: {before.get('fw_label') or before.get('fw_version', '?')}, id {running[:16] or '?'}")
    if same_build(running, info["sha"]) and not args.force:
        print("already running this build; nothing to do (--force to send anyway)")
        return 0

    if before.get("portal_locked"):
        pin = os.environ.get("BAMBUSPHERE_PIN", "")
        if not pin:
            sys.exit("Web Config is PIN-locked: set BAMBUSPHERE_PIN")
        req = urllib.request.Request(f"{base}/api/unlock", data=json.dumps({"pin": pin}).encode(),
                                     headers={"Content-Type": "application/json"})
        opener.open(req, timeout=10).read()

    print("uploading...")
    req = urllib.request.Request(f"{base}/api/ota/upload", data=data,
                                 headers={"Content-Type": "application/octet-stream"})
    try:
        with opener.open(req, timeout=180) as r:
            reply = json.load(r)
    except urllib.error.HTTPError as e:
        sys.exit(f"upload refused: {e.code} {e.read().decode(errors='replace')}")
    if reply.get("status") != "success":
        sys.exit(f"upload failed: {reply}")
    print("written; display restarting")

    time.sleep(8)
    deadline = time.time() + 120
    while time.time() < deadline:
        try:
            after = health(timeout=3)
        except (urllib.error.URLError, OSError):
            time.sleep(3)
            continue
        if same_build(after.get("fw_sha", ""), info["sha"]):
            print(f"done: display runs {after.get('fw_label') or after.get('fw_version')}")
            return 0
        failed = (f" (it reports the update to {after['fw_update_failed']} failed)"
                  if after.get("fw_update_failed") else "")
        sys.exit(f"display came back on a different build (id {after.get('fw_sha', '?')[:16]}){failed}: "
                 "the new image was rejected or rolled back")
    sys.exit("display did not come back within 2 minutes")


if __name__ == "__main__":
    sys.exit(main())
