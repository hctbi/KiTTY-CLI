#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build="$base/native-cli/build/putty-0.76"
if [ ! -f "$build/Makefile" ]; then
    mkdir -p "$base/native-cli/build"
    tar -xzf "$base/../putty-0.76.tar.gz" -C "$base/native-cli/build"
    cp "$base"/0.76_My_PuTTY/*.[ch] "$build/"
    cp "$base"/kitty_syntax.[ch] "$build/"
    (cd "$build" && ./configure --without-gtk)
fi
cd "$build"
if grep -q 'terminal/terminal.h' noterm.c; then sed -i 's|terminal/terminal.h|terminal.h|' noterm.c; fi
if grep -q '#include <winerror.h>' sshshare.c; then sed -i '/#include <winerror.h>/d' sshshare.c; fi
if grep -q 'X(INT, NONE, rxvt_homeend)' putty.h; then sed -i 's/X(INT, NONE, rxvt_homeend)/X(BOOL, NONE, rxvt_homeend)/' putty.h; fi
if ! grep -Fq 'Y/n, Enter to accept' unix/uxcons.c; then
    patch -p1 < "$base/native-cli/weak-crypto-enter.patch"
fi
if ! grep -Fq 'Enter/n connects once' unix/uxcons.c; then
    patch -p1 < "$base/native-cli/unknown-host-enter.patch"
fi
make -j2 plink
# Link the native UI and the existing Unix back end into one executable.
cc -DHAVE_CONFIG_H -I. -Iunix -Icharset -Dmain=kitty_backend_main -c unix/uxplink.c -o kitty_backend.o
cc -DHAVE_CONFIG_H -I. -Iunix -Icharset -I"$base/native-cli" -c "$base/native-cli/main.c" -o kitty_ui.o -Wall -Wextra
cc -I"$base/native-cli" -c "$base/native-cli/popup.c" -o kitty_popup.o -Wall -Wextra
cc -I"$base/native-cli" -c "$base/native-cli/platform_unix.c" -o kitty_platform.o -Wall -Wextra
cc -DHAVE_CONFIG_H -I. -Iunix -Icharset -c "$base/kitty_syntax.c" -o kitty_syntax.o
# Ask the generated makefile for its exact backend object list.
cat > kitty-link.mk <<'EOF'
include Makefile
kitty-object-list:
	@echo $(filter-out unix/uxplink.o,$(plink_OBJECTS))
EOF
objects=$(make -s -f kitty-link.mk kitty-object-list)
cc -o "$base/native-cli/kitty-cli" kitty_ui.o kitty_popup.o kitty_platform.o kitty_backend.o kitty_syntax.o $objects libversion.a -lncursesw -lvterm -lutil -lm
