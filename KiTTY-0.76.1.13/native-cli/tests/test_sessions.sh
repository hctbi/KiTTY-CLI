#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
"$base/build.sh" > "$base/build.log" 2>&1
cd "$base/build/putty-0.76"
cc -c "$base/tests/backend_stub.c" -o backend_stub.o
cc -DHAVE_CONFIG_H -I. -Iunix -Icharset -Dmain=kitty_backend_real_main -c unix/uxplink.c -o backend_support.o
objects=$(make -s -f kitty-link.mk kitty-object-list)
cc -o "$base/build/kitty-test" kitty_ui.o kitty_popup.o kitty_platform.o backend_stub.o backend_support.o kitty_syntax.o $objects libversion.a -lncursesw -lvterm -lutil -lm
python3 "$base/tests/test_sessions.py" "$base/build/kitty-test"
