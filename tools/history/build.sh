#!/bin/bash
# The Linux counterpart of build.ps1: hud-history, reproducible and without network code.
#   tools/history/build.sh [output path]     Default: out/linux/hud-history
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=$(realpath -m "${1:-$root/out/linux/hud-history}")
pin() { sed -n "s/^$1 = //p" "$root/tools/pins.txt"; }

module=github.com/markus-wa/demoinfocs-golang/v6
# NewParser's check for a CSTV broadcast reader links net/http: cut it from a copy of parser.go (as build.ps1).
parser_sha256=$(pin demoinfocs_parser_sha256)

GOTOOLCHAIN=$(pin go_toolchain)
export GOTOOLCHAIN CGO_ENABLED=0 GOOS=linux GOARCH=amd64 GOAMD64=v1 GOFLAGS=-mod=readonly GOEXPERIMENT=
cd "$here"
[ "$(go env GOVERSION)" = "$GOTOOLCHAIN" ] || { echo "Go is $(go env GOVERSION), not $GOTOOLCHAIN" >&2; exit 1; }
go mod download
go mod verify

work=$root/out/obj/history
copy=$work/demoinfocs-golang
[ -d "$copy" ] && chmod -R u+w "$copy" && rm -rf "$copy"
mkdir -p "$work" "$(dirname "$out")"
cp -r "$(go list -m -f '{{.Dir}}' $module)" "$copy"
chmod -R u+w "$copy"
parser=$copy/pkg/demoinfocs/parser.go
echo "$parser_sha256  $parser" | sha256sum -c --quiet || { echo "check the patch for this version" >&2; exit 1; }
python3 -I - "$parser" <<'PY'
import sys
path = sys.argv[1]
text = open(path, encoding="utf-8", newline="").read()
for piece in ('\t"github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/cstv"\n',
              '\tif _, ok := demostream.(*cstv.Reader); ok {\n\t\tcfg.Format = config.FormatCSTVBroadcast\n\t}\n\n'):
    assert text.count(piece) == 1, "parser.go doesn't hold this exactly once: " + piece
    text = text.replace(piece, "")
open(path, "w", encoding="utf-8", newline="").write(text)
PY
# Relative: Go's build info records the replacement's path.
printf '%s\n\nreplace %s => %s\n' "$(cat go.mod)" $module "$(realpath --relative-to="$here" "$copy" | sed 's|^[^.]|./&|')" >"$work/go.mod"
cp go.sum "$work/go.sum"

network=$(go list "-modfile=$work/go.mod" -deps . | grep -E '^net$|^net/|/cstv$' || true)
[ -z "$network" ] || { echo "hud-history would contain network code: $network" >&2; exit 1; }
go build "-modfile=$work/go.mod" -trimpath -buildvcs=false '-ldflags=-s -w -buildid=' -o "$out" .
sha256sum "$out"
