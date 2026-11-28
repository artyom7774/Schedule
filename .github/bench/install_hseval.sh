#!/usr/bin/env bash
# .github/bench/install_hseval.sh
#
# Ставит HSEval в .github/bench/vendor/hseval (исполняемый файл или обёртка над jar).
#
# Откуда берётся HSEval (по порядку):
#   1. уже установлен:               vendor/hseval (исполняемый)           -> ничего не делаем
#   2. лежит в репозитории:          vendor/hseval.jar                     -> делаем обёртку
#                                    vendor/hseval (без права на запуск)   -> chmod +x
#   3. скачивается по HSEVAL_URL:    .zip | .tar.gz/.tgz/.tar.xz/.tar.bz2 | .jar | голый бинарник
#                                    внутри архива ищется hseval*.jar или файл hseval;
#                                    если нашёлся только исходник с Makefile — он собирается (make)
#
# Переменные окружения:
#   HSEVAL_URL       ссылка на артефакт (http(s):// или file://)
#   HSEVAL_SHA256    ожидаемая контрольная сумма скачанного файла (рекомендуется)
#   HSEVAL_REQUIRED  =1 -> если HSEval поставить не удалось, завершаться с ошибкой
#                    (по умолчанию установка необязательна: нет источника -> exit 0)
#
# Требует: curl; для .zip — unzip; для jar — java; для сборки из исходников — make и компилятор.
set -euo pipefail

DEST="$(cd "$(dirname "$0")" && pwd)/vendor"
mkdir -p "$DEST"

REQUIRED="${HSEVAL_REQUIRED:-0}"
URL="${HSEVAL_URL:-}"
SHA256="${HSEVAL_SHA256:-}"

soft_fail() {            # нет источника / не вышло: ошибка только если HSEVAL_REQUIRED=1
  echo "$1" >&2
  if [ "$REQUIRED" = "1" ]; then
    exit 1
  fi
  exit 0
}

write_jar_wrapper() {    # $1 = путь к jar внутри $DEST
  if ! command -v java >/dev/null 2>&1; then
    soft_fail "java not found; HSEval jar needs Java 8+ (add actions/setup-java)"
  fi
  cat > "$DEST/hseval" <<'WRAP'
#!/usr/bin/env bash
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
JAR="$(ls "$DIR"/hseval*.jar | head -n 1)"
exec java -jar "$JAR" "$@"
WRAP
  chmod +x "$DEST/hseval"
  echo "installed: $DEST/hseval (jar wrapper -> $(basename "$1"))"
}

# 1) уже стоит
if [ -x "$DEST/hseval" ]; then
  echo "HSEval already installed at $DEST/hseval"
  exit 0
fi

# 2) лежит в репозитории
if [ -f "$DEST/hseval" ]; then
  chmod +x "$DEST/hseval"
  echo "installed: $DEST/hseval (from repository, chmod +x)"
  exit 0
fi
local_jar="$(find "$DEST" -maxdepth 1 -type f -iname 'hseval*.jar' | head -n 1 || true)"
if [ -n "$local_jar" ]; then
  write_jar_wrapper "$local_jar"
  exit 0
fi

# 3) скачиваем
if [ -z "$URL" ]; then
  soft_fail "HSEval not found and HSEVAL_URL is not set; skipping.
  Options: set repo variable HSEVAL_URL (zip/tar.gz/jar/binary), or commit hseval.jar / hseval into $DEST"
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "downloading HSEval from $URL"
if ! curl -fsSL --retry 3 --retry-delay 2 "$URL" -o "$TMP/download"; then
  soft_fail "download failed: $URL"
fi

if [ -n "$SHA256" ]; then
  actual="$(sha256sum "$TMP/download" | cut -d' ' -f1)"
  if [ "$actual" != "$SHA256" ]; then
    echo "SHA-256 mismatch for $URL" >&2
    echo "  expected: $SHA256" >&2
    echo "  actual:   $actual" >&2
    exit 1                # неверная сумма — всегда ошибка, даже если HSEval необязателен
  fi
  echo "sha256 ok"
else
  echo "warning: HSEVAL_SHA256 not set; downloaded file is not verified" >&2
fi

# определяем тип по содержимому, а не по расширению в URL
mkdir -p "$TMP/x"
kind="binary"
case "$(file -b "$TMP/download")" in
  Zip\ archive*|*"Java archive"*) kind="zip" ;;
  gzip*|bzip2*|XZ*|POSIX\ tar*)   kind="tar" ;;
esac

if [ "$kind" = "zip" ]; then
  # jar — тоже zip: отличаем по наличию META-INF/MANIFEST.MF в корне
  if unzip -l "$TMP/download" 2>/dev/null | grep -q 'META-INF/MANIFEST.MF' \
     && ! unzip -l "$TMP/download" 2>/dev/null | grep -qiE 'hseval[^ ]*\.jar'; then
    cp "$TMP/download" "$TMP/x/hseval.jar"
  else
    command -v unzip >/dev/null 2>&1 || soft_fail "unzip not found"
    unzip -q "$TMP/download" -d "$TMP/x"
  fi
elif [ "$kind" = "tar" ]; then
  tar -xf "$TMP/download" -C "$TMP/x"
else
  cp "$TMP/download" "$TMP/x/hseval"      # голый бинарник/скрипт
fi

jar="$(find "$TMP/x" -type f -iname 'hseval*.jar' | head -n 1 || true)"
exe="$(find "$TMP/x" -type f -name 'hseval' | head -n 1 || true)"

if [ -n "$jar" ]; then
  cp "$jar" "$DEST/hseval.jar"
  write_jar_wrapper "$DEST/hseval.jar"
  exit 0
fi

if [ -n "$exe" ] && { [ -x "$exe" ] || file -b "$exe" | grep -qiE 'ELF|script|executable'; }; then
  cp "$exe" "$DEST/hseval"
  chmod +x "$DEST/hseval"
  echo "installed: $DEST/hseval (copied executable)"
  exit 0
fi

# только исходники: пробуем собрать
mk="$(find "$TMP/x" -maxdepth 3 -type f \( -name Makefile -o -name makefile \) | head -n 1 || true)"
if [ -n "$mk" ]; then
  echo "no prebuilt HSEval in archive; building from source in $(dirname "$mk")"
  if ! (cd "$(dirname "$mk")" && make -j"$(nproc 2>/dev/null || echo 2)"); then
    soft_fail "make failed"
  fi
  built="$(find "$TMP/x" -type f -name 'hseval' -perm -u+x | head -n 1 || true)"
  if [ -n "$built" ]; then
    cp "$built" "$DEST/hseval"
    chmod +x "$DEST/hseval"
    echo "installed: $DEST/hseval (built from source)"
    exit 0
  fi
fi

echo "archive contents:" >&2
(cd "$TMP/x" && find . -maxdepth 3 | head -n 40) >&2
soft_fail "no hseval.jar, hseval executable or buildable source found in the download"