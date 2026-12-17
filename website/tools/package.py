#!/usr/bin/env python3
"""Pack dist/ into a reproducible tarball for mirrors, with its SHA256SUMS.

    python3 build.py && python3 tools/package.py            # writes release/rupaya-site-<commit>.tar.gz

Same dist/ in, same bytes out: entries sorted, owners and times fixed, gzip without a timestamp.
Sign SHA256SUMS like a release (contrib/release/rupx-sign) before publishing it.
"""
import gzip
import hashlib
import io
import json
import sys
import tarfile
from pathlib import Path

SITE = Path(__file__).resolve().parent.parent


def pack(dist, out_dir):
    status = json.loads((dist / "status.json").read_text())
    name = f"rupaya-site-{status['commit']}" + ("-dirty" if status.get("dirty") else "")
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.PAX_FORMAT) as tar:
        for f in sorted(p for p in dist.rglob("*") if p.is_file() and p.name != ".rupaya-site"):
            info = tarfile.TarInfo(f"{name}/{f.relative_to(dist).as_posix()}")
            data = f.read_bytes()
            info.size, info.mtime, info.mode = len(data), 0, 0o644
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            tar.addfile(info, io.BytesIO(data))
    out_dir.mkdir(exist_ok=True)
    tgz = out_dir / f"{name}.tar.gz"
    with open(tgz, "wb") as fh, gzip.GzipFile(filename="", mode="wb", fileobj=fh, mtime=0) as gz:
        gz.write(buf.getvalue())
    digest = hashlib.sha256(tgz.read_bytes()).hexdigest()
    (out_dir / "SHA256SUMS").write_text(f"{digest}  {tgz.name}\n")
    return tgz, digest


if __name__ == "__main__":
    dist = SITE / "dist"
    if not (dist / "status.json").exists():
        sys.exit("build the site first: python3 build.py")
    if json.loads((dist / "status.json").read_text()).get("dirty") and "--allow-dirty" not in sys.argv[1:]:
        sys.exit("refusing to package: the site was built from uncommitted files. Commit them, rebuild, "
                 "or pass --allow-dirty for a test copy")
    tgz, digest = pack(dist, SITE / "release")
    print(f"{digest}  {tgz}")
