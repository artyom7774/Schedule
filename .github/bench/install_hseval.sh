#!/usr/bin/env bash
# .github/bench/install_hseval.sh
# Ставит HSEval в .github/bench/vendor/hseval (jar-wrapper).
# Требует: java, curl, unzip. URL задаётся через HSEVAL_URL (или кладите jar вручную).
set -euo pipefail

DEST="$(cd "$(dirname "$0")" && pwd)/vendor"
mkdir -p "$DEST"

if [ -x "$DEST/hseval" ]; then
  echo "HSEval already installed at $DEST/hseval"
  exit 0
fi

URL="${HSEVAL_URL:-}"
if [ -z "$URL" ]; then
  echo "HSEVAL_URL is not set; skipping HSEval install" >&2
  echo "  set HSEVAL_URL to the zip URL, or place hseval.jar + hseval wrapper in $DEST manually" >&2
  exit 0
fi

if ! command -v java >/dev/null 2>&1; then
  echo "java not found; HSEval requires Java 8+" >&2
  exit 1
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "downloading HSEval from $URL"
curl -fsSL "$URL" -o "$TMP/hseval.zip"
unzip -q "$TMP/hseval.zip" -d "$TMP"

jar="$(find "$TMP" -maxdepth 3 -name 'hseval*.jar' | head -1 || true)"
exe="$(find "$TMP" -maxdepth 3 -type f -name 'hseval' -perm -u+x | head -1 || true)"

if [ -n "$jar" ]; then
  cp "$jar" "$DEST/hseval.jar"
  cat > "$DEST/hseval" <<'WRAP'
#!/usr/bin/env bash
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
exec java -jar "$DIR/hseval.jar" "$@"
WRAP
  chmod +x "$DEST/hseval"
  echo "installed: $DEST/hseval (jar wrapper)"
elif [ -n "$exe" ]; then
  cp "$exe" "$DEST/hseval"
  chmod +x "$DEST/hseval"
  echo "installed: $DEST/hseval (copied executable)"
else
  echo "no hseval.jar or executable found in archive" >&2
  exit 1
fi
