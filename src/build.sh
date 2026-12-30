#!/bin/sh
# Usage: ZIG=path/to/zig.exe ./build.sh   -> build/ffx_fsr2_api_x64.dll
set -e
cd "$(dirname "$0")"; mkdir -p build
"$ZIG" cc -target x86_64-windows-gnu -O2 -Wall -Wextra -c shim.c -o build/shim.o
"$ZIG" c++ -target x86_64-windows-gnu -O2 -Wall -Wextra -Wno-pragma-pack -Wno-unused-parameter -Wno-missing-field-initializers -fno-exceptions -fno-rtti -DWIDL_EXPLICIT_AGGREGATE_RETURNS -c bridge.cpp -o build/bridge.o
"$ZIG" c++ -target x86_64-windows-gnu -O2 -Wall -Wextra -Wno-pragma-pack -Wno-unused-parameter -Wno-missing-field-initializers -fno-exceptions -fno-rtti -DWIDL_EXPLICIT_AGGREGATE_RETURNS -c present.cpp -o build/present.o
"$ZIG" c++ -target x86_64-windows-gnu -O2 -Wall -Wextra -Wno-pragma-pack -Wno-unused-parameter -Wno-missing-field-initializers -fno-exceptions -fno-rtti -DWIDL_EXPLICIT_AGGREGATE_RETURNS -c menu.cpp -o build/menu.o
"$ZIG" c++ -target x86_64-windows-gnu -O2 -Wall -Wextra -Wno-pragma-pack -Wno-unused-parameter -Wno-missing-field-initializers -fno-exceptions -fno-rtti -DWIDL_EXPLICIT_AGGREGATE_RETURNS -Wno-unknown-pragmas -c fg.cpp -o build/fg.o
"$ZIG" c++ -target x86_64-windows-gnu -s -shared -o build/ffx_fsr2_api_x64.dll build/shim.o build/bridge.o build/present.o build/fg.o build/menu.o -ldxguid -luser32 -lgdi32 -lgdiplus
