#!/bin/sh
# Host-only test run for bolide-music: the Qt tests (library scan and limit,
# audio session and output against a fake pactl), a source lint for idle work,
# and a QML syntax check. Touches no device.
#
#   tests/run.sh          everything
#   tests/run.sh qt       only the Qt tests
#   tests/run.sh lint     only the source lint
set -eu

BASE=$(cd "$(dirname "$0")/.." && pwd)
WHAT=${1:-all}
BUILD=${BOLIDE_MUSIC_TEST_BUILD:-${TMPDIR:-/tmp}/bolide-music-tests}

run_qt() {
    chmod +x "$BASE/tests/fake-pactl.sh"
    cmake -S "$BASE/tests" -B "$BUILD" >/dev/null
    cmake --build "$BUILD" -j"$(nproc)"
    QT_QPA_PLATFORM=offscreen ctest --test-dir "$BUILD" --output-on-failure
}

# No timer, animation or other idle work in the QML: the only Timer is the
# 60 s idle release in main.qml, and it must run only while playback is paused.
run_lint() {
    bad=0
    if grep -nE '^\s*([A-Za-z]*Animation|Behavior|Transition|ParticleSystem|Canvas|ShaderEffect|WorkerScript)\b' \
        "$BASE"/src/*.qml; then
        echo "lint: forbidden idle-work element in src/*.qml" >&2
        bad=1
    fi
    if grep -nE '^\s*Timer\b' "$BASE"/src/*.qml | grep -v '/main\.qml:'; then
        echo "lint: Timer outside main.qml" >&2
        bad=1
    fi
    if [ "$(grep -cE '^\s*Timer\b' "$BASE/src/main.qml")" -gt 1 ]; then
        echo "lint: more than one Timer in main.qml" >&2
        bad=1
    fi
    if grep -nE 'running:\s*true' "$BASE"/src/*.qml; then
        echo "lint: a Timer must be bound to state, never running: true" >&2
        bad=1
    fi
    if grep -nE '(opacity|color):.*(Qt\.rgba|"#[0-9A-Fa-f]{8}")' "$BASE"/src/*.qml; then
        echo "lint: transparency in foreground colours" >&2
        bad=1
    fi
    [ "$bad" -eq 0 ] && echo "lint ok"
    return "$bad"
}

case "$WHAT" in
    qt) run_qt ;;
    lint) run_lint ;;
    all) run_qt; run_lint ;;
    *) echo "usage: $0 [qt|lint|all]" >&2; exit 2 ;;
esac
