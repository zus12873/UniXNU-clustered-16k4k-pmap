#!/usr/bin/env bash
# Apply UniXNU + SM8850 + iceland baseline, then clustered Phase 1-4 patches.
# Verifies git apply --check / git apply with zero errors. XNU sources stay in /tmp.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
STUDY=${UNIXNU_STUDY:-/tmp/unixnu-study}
XNU_URL=${XNU_URL:-https://github.com/apple-oss-distributions/xnu.git}
XNU_TAG=${XNU_TAG:-xnu-12377.121.6}
XNU_COMMIT=${XNU_COMMIT:-ac9718fb1af618d5ce8678d0dc6e8a58f252216f}

need_clone() {
  local url=$1 dest=$2
  if [ ! -d "$dest/.git" ]; then
    git clone --depth 1 "$url" "$dest"
  fi
}

mkdir -p "$STUDY"
need_clone https://github.com/UniXNU/UniXNU.git "$STUDY/UniXNU"
need_clone https://github.com/zhangxucheng018/UniXNU-iceland.git "$STUDY/iceland-zhang"
need_clone https://github.com/KMUIPRO/UniXNU-iceland.git "$STUDY/iceland-kmu"
need_clone https://github.com/KMUIPRO/UniXNU-sm8850-common.git "$STUDY/sm8850-kmu"
need_clone https://github.com/UniXNU/ArmSmmu4K.git "$STUDY/ArmSmmu4K"
if [ ! -d "$STUDY/xnu/.git" ]; then
  git clone --depth 1 --branch "$XNU_TAG" "$XNU_URL" "$STUDY/xnu"
fi
got=$(git -C "$STUDY/xnu" rev-parse HEAD)
if [ "$got" != "$XNU_COMMIT" ]; then
  echo "error: xnu HEAD $got != pinned $XNU_COMMIT" >&2
  exit 1
fi

WORK="$STUDY/xnu-verify"
rm -rf "$WORK"
cp -a "$STUDY/xnu" "$WORK"
git -C "$WORK" checkout -B verify >/dev/null

python3 - "$WORK" "$STUDY" "$ROOT" << 'PY'
import subprocess, sys
from pathlib import Path

work = Path(sys.argv[1])
study = Path(sys.argv[2])
root = Path(sys.argv[3])
unixnu = study / "UniXNU"
device = study / "iceland-zhang"
kmu_dev = study / "iceland-kmu"
soc = study / "sm8850-kmu"
profile_roots = {
    "arch": unixnu / "profiles/arch/arm64e",
    "soc": soc,
    "os": unixnu / "profiles/os/macos-27.3-26C5035r",
    "device": device,
}

def resolve_entry(series: Path, entry: str) -> Path:
    prefix, sep, relative = entry.partition(":")
    if sep and prefix in profile_roots:
        return (profile_roots[prefix] / relative).resolve()
    return (series.parent / entry).resolve()

def apply_patch(path: Path, label: str) -> None:
    r = subprocess.run(["git", "apply", "--check", "--verbose", str(path)],
                       cwd=work, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
        raise SystemExit(f"CHECK FAIL {label}: {path}")
    subprocess.run(["git", "apply", str(path)], cwd=work, check=True)
    print(f"OK {label}")

def apply_series(series: Path, skip=None, rewrite=None):
    skip = skip or {}
    rewrite = rewrite or {}
    print(f"=== {series} ===")
    for n, line in enumerate(series.read_text().splitlines(), 1):
        entry = line.strip()
        if not entry or entry.startswith("#"):
            continue
        if entry in skip:
            print(f"SKIP {entry}: {skip[entry]}")
            continue
        path = rewrite.get(entry, resolve_entry(series, entry))
        if not path.is_file():
            raise SystemExit(f"{series}:{n}: missing {path}")
        apply_patch(path, path.name)

apply_series(unixnu / "profiles/arch/arm64e/patches/xnu/series")
apply_series(soc / "patches/xnu-12377/series")
apply_series(unixnu / "profiles/os/macos-27.3-26C5035r/patches/xnu/series")
apply_series(
    device / "patches/xnu-12377/series",
    skip={
        "iceland-wifi-association-event.patch":
            "already applied by UniXNU native-wifi-association-event.patch",
    },
    rewrite={
        "iceland-4k-39bit-va.patch": root / "patches/baseline/iceland-4k-39bit-va-on-unixnu-head.patch",
        "iceland-arm64e-ptmf-workloop.patch": kmu_dev / "patches/xnu-12377/iceland-arm64e-ptmf-workloop.patch",
    },
)

print("=== clustered series ===")
series = root / "patches/xnu-12377/series"
for line in series.read_text().splitlines():
    entry = line.strip()
    if not entry or entry.startswith("#"):
        continue
    apply_patch(series.parent / entry, entry)

print("BASELINE+CLUSTERED APPLY OK")
PY

echo "Running host tests and benchmarks"
make -C "$ROOT" clean test bench
echo "VERIFY COMPLETE"
