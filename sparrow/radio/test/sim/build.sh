#!/bin/sh
D=$(python3 -c "import unicorn,os;print(os.path.dirname(unicorn.__file__))"); cd "$(dirname "$0")/../.."
gcc -O2 -w -I$D/include -Iinclude -Igen -Idsp/m7/l1c -o ${1:-/tmp/sim} test/sim/sim.c $D/lib/libunicorn.so.2 -Wl,-rpath,$D/lib -lm
gcc -O2 -w -shared -fPIC -o ${2:-/tmp/usbshim.so} test/sim/usbshim.c -ldl
