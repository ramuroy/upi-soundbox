#!/usr/bin/env python3
"""Gets the datasheets again on a new PC. The PDF files are not in the public repository; the manifests are.

    python3 fetch.py             download what is missing into this folder
    python3 fetch.py --check     only compare the files that are here with the manifests
    python3 fetch.py --into DIR  use another folder

File names, addresses and SHA-256 checksums come from the manifest files beside this script. A download is kept only if
its checksum is the recorded one, so a newer revision or an error page never slips in. What cannot be fetched is listed
with its address: open that in a browser, save the PDF under the given name, and run --check. Never overwrites a file.
Needs Python and curl.
"""
import argparse
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
OLD = {"ti-TPS6216x-SLVSAM2E.pdf"}      # parts no longer used live in superseded/
AGENT = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36"


def library() -> dict[str, tuple[str, list[str]]]:
    """File name -> checksum and addresses, from every manifest line that names the file."""
    sums: dict[str, str] = {}
    urls: dict[str, list[str]] = {}
    for manifest in sorted(HERE.glob("manifest*.md")):
        for line in manifest.read_text(encoding="utf-8").splitlines():
            names = re.findall(r"`(?:superseded/)?([\w.()+-]+\.pdf)`", line)
            if not line.startswith("|") or not names:
                continue
            for digest in re.findall(r"`([0-9a-f]{64})`", line):
                sums.setdefault(names[0], digest)
            for url in re.findall(r"https?://[^\s|>`<]+", line):
                urls.setdefault(names[0], [])
                url = url.rstrip(".,;")
                url = url[:-1] if url.endswith(")") and "(" not in url else url
                if url not in urls[names[0]]:
                    urls[names[0]].append(url)
    return {n: (s, urls.get(n, [])) for n, s in sorted(sums.items())}


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="download nothing")
    ap.add_argument("--into", type=Path, default=HERE)
    args = ap.parse_args()
    files = library()
    good, wrong, missing = 0, [], []
    for name, (want, urls) in files.items():
        here = [p for p in (args.into / name, args.into / "superseded" / name) if p.exists()]
        if here:
            if digest(here[0]) == want:
                good += 1
            else:
                wrong.append(name)
            continue
        got = False
        if not args.check:
            for url in urls:
                with tempfile.TemporaryDirectory() as tmp:
                    part = Path(tmp) / "download"
                    subprocess.run(["curl", "-sSL", "--fail", "--max-time", "120", "--retry", "1", "-A", AGENT, "-o", str(part), url],
                                   check=False, stderr=subprocess.DEVNULL)
                    if part.exists() and digest(part) == want:
                        folder = args.into / "superseded" if name in OLD else args.into
                        folder.mkdir(exist_ok=True)
                        (folder / name).write_bytes(part.read_bytes())
                        got = True
                        break
        if got:
            good += 1
            print(f"got      {name}", flush=True)
        else:
            missing.append((name, urls))
    for name in wrong:
        print(f"WRONG    {name}: not the recorded file")
    for name, urls in missing:
        print(f"MISSING  {name}\n         " + "\n         ".join(urls))
    print(f"{good} of {len(files)} files are here and match the manifests, {len(wrong)} differ, {len(missing)} missing")
    return 1 if wrong or missing else 0


if __name__ == "__main__":
    sys.exit(main())
