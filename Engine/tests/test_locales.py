"""Check both editor catalogs, optionally exercising the compiled language service."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FORMAT = re.compile(r"%(?:[-+0#]*\d*(?:\.\d+)?(?:ll|l|z|h)?[diuoxXfFeEgGscpaA%])|\{\w+\}")


def catalog(code):
    path = ROOT / "addons/editor/locales" / (code + ".json")
    pairs = json.loads(path.read_bytes(), object_pairs_hook=list)
    seen = {}
    for key, text in pairs:
        if key in seen or not isinstance(text, str) or not text.strip():
            raise ValueError(f"{path}: duplicate or empty key {key}")
        seen[key] = text
    return seen


def check():
    en, de = catalog("en"), catalog("de")
    if en.keys() != de.keys():
        raise ValueError(en.keys() ^ de.keys())
    for key in en:
        if FORMAT.findall(en[key]) != FORMAT.findall(de[key]):
            raise ValueError(f"Different placeholders for {key}")
    for directory in ("addons", "../Examples/addons", "optional"):
        for path in (ROOT / directory).glob("*/addon.manifest"):
            addon = path.read_text(encoding="utf-8-sig").split("|")[0]
            for field in ("name", "description"):
                if f"module.{addon}.{field}" not in en:
                    raise ValueError(f"Missing built-in add-on {field}: {addon}")
    for directory in ("addons/manager", "optional", "addons/editor"):
        for path in (ROOT / directory).rglob("*"):
            if path.suffix not in {".hpp", ".cpp"}:
                continue
            for key in re.findall(r'(?:Translate|TranslateLabel|notice|LocalizedLabel)\("([\w.]+)"', path.read_text(encoding="utf-8-sig")):
                if key not in en:
                    raise ValueError(f"{path}: missing key {key}")
    print(f"PASS {len(en)} matching English and German keys, formats and built-in add-ons")


def round_trip(binary):
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
        env = dict(os.environ, LOCALAPPDATA=temp, APPDATA=temp, XDG_CONFIG_HOME=temp, TMPDIR=temp,
                   TMP=temp, TEMP=temp, KROM_VISIBLE_TEST_CACHE="1")
        for before, after in (("en", "de"), ("de", "en"), ("en", "en")):
            subprocess.run([binary.resolve(), "--test-locale", temp, before, after],
                           env=env, cwd=temp, check=True, timeout=60)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--binary", type=Path)
    args = cli.parse_args()
    check()
    if args.binary:
        round_trip(args.binary)
