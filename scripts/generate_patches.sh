#!/usr/bin/env bash
# Generate ordered clustered patches from a prepared baseline tree.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
BASE=${1:-/tmp/unixnu-study/xnu-baseline}
OUT="$ROOT/patches/xnu-12377"
WORK=/tmp/unixnu-study/xnu-gen
rm -rf "$WORK"
cp -a "$BASE" "$WORK"
git -C "$WORK" reset --hard HEAD >/dev/null
git -C "$WORK" clean -fd >/dev/null

python3 "$ROOT/scripts/apply_clustered_edits.py" "$WORK" --phase 1
git -C "$WORK" add -A
git -C "$WORK" diff --cached --no-renames > "$OUT/0001-phase1-clustered-16k-on-4k.patch"
git -C "$WORK" commit -m "phase1" >/dev/null || git -C "$WORK" -c user.email=dev@local -c user.name=dev commit -m phase1 >/dev/null

python3 "$ROOT/scripts/apply_clustered_edits.py" "$WORK" --phase 2
git -C "$WORK" add -A
git -C "$WORK" diff --cached --no-renames > "$OUT/0002-phase2-slab-tlbi-carveout.patch"
git -C "$WORK" -c user.email=dev@local -c user.name=dev commit -m phase2 >/dev/null

python3 "$ROOT/scripts/apply_clustered_edits.py" "$WORK" --phase 3
git -C "$WORK" add -A
git -C "$WORK" diff --cached --no-renames > "$OUT/0003-phase3-bbm-fault-retry.patch"
git -C "$WORK" -c user.email=dev@local -c user.name=dev commit -m phase3 >/dev/null

cat > "$OUT/series" << 'EOF'
# Clustered 16K-on-4K patches, applied after UniXNU + SM8850 + iceland baseline.
0001-phase1-clustered-16k-on-4k.patch
0002-phase2-slab-tlbi-carveout.patch
0003-phase3-bbm-fault-retry.patch
EOF
echo "generated patches in $OUT"
wc -l "$OUT"/*.patch
