#!/usr/bin/env bash
# Construction locale d'Imagine.
set -euo pipefail

ROOT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
BUILD_DIR=${IMAGINE_BUILD_DIR:-"$ROOT_DIR/build"}
BUILD_TYPE=${CMAKE_BUILD_TYPE:-Release}
RUN_TESTS=0
EXTRA=()

usage() {
    cat <<'USAGE'
Usage: ./build.sh [options]

Options:
  --debug     Construire en mode Debug
  --test      Lancer CTest après la compilation
  --sanitize  Construire avec ASan et UBSan (dossier build-sanitized)
  -h, --help  Afficher cette aide

Variables utiles:
  IMAGINE_BUILD_DIR   Dossier de compilation personnalisé
  CMAKE_BUILD_TYPE    Release ou Debug
USAGE
}

while (($#)); do
    case "$1" in
        --debug) BUILD_TYPE=Debug ;;
        --test) RUN_TESTS=1 ;;
        --sanitize)
            BUILD_TYPE=Debug
            EXTRA+=(-DIMAGINE_SANITIZE=ON)
            if [[ -z "${IMAGINE_BUILD_DIR+x}" ]]; then BUILD_DIR="$ROOT_DIR/build-sanitized"; fi
            ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Option inconnue : $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

if command -v ninja >/dev/null 2>&1; then GENERATOR=Ninja; else GENERATOR="Unix Makefiles"; fi

echo "== Configuration ($BUILD_TYPE, $GENERATOR)"
cmake -S "$ROOT_DIR" -B "$BUILD_DIR" -G "$GENERATOR" "-DCMAKE_BUILD_TYPE=$BUILD_TYPE" "${EXTRA[@]}"

echo "== Compilation"
cmake --build "$BUILD_DIR" --parallel

if ((RUN_TESTS)); then
    echo "== Tests"
    ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0:halt_on_error=1} ctest --test-dir "$BUILD_DIR" --output-on-failure
fi

echo "Imagine est disponible dans : $BUILD_DIR/imagine"
