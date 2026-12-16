#!/bin/sh
# Stand-in for pactl in tests. State lives in $FAKE_PACTL_DIR:
#   up      exists once the "audio server" answers `pactl info`
#   sinks   the output of `pactl list short sinks`
#   log     every invocation, one per line
echo "$*" >> "$FAKE_PACTL_DIR/log"
case "$1" in
    info)
        [ -f "$FAKE_PACTL_DIR/up" ] || exit 1
        ;;
    list)
        cat "$FAKE_PACTL_DIR/sinks" 2>/dev/null
        ;;
    subscribe)
        sleep 30
        ;;
esac
exit 0
