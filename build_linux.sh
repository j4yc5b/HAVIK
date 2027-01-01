#!/bin/bash
# VansOverlay-Plugin-Base build. Output: build/VansOverlay-Plugin-Base.sprx
# Needs: source ~/workspace/ps4dev/env.sh  (OpenOrbis + GoldHEN Plugins SDK)
set -e
cd "$(dirname "$0")"
export PATH=/usr/bin:/usr/local/bin:$PATH
TC=${OO_PS4_TOOLCHAIN:?set OO_PS4_TOOLCHAIN}; GH=${GOLDHEN_SDK:?set GOLDHEN_SDK}
OUT=build; mkdir -p $OUT
BASE="-D__FINAL__=1 -D__USE_KLOG__ -D__PRX_BUILD__ --target=x86_64-pc-freebsd12-elf -fPIC -fvisibility=hidden -fvisibility-inlines-hidden -funwind-tables -c -isysroot $TC -isystem $TC/include -I$GH/include -Ithird_party/opengnm/include -Ithird_party/opengnm/src -Ithird_party/opengnm/src/gpuaddr -Ithird_party/imgui"
OVF="$BASE -DNDEBUG -O2 -w -std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics"
pids=()
for f in source/*.cpp; do
  clang++ $OVF -Wall -Wno-unused-function -isystem $TC/include/c++/v1 -o $OUT/$(basename $f .cpp).o $f & pids+=($!)
done
for f in third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp; do
  clang++ $OVF -isystem $TC/include/c++/v1 -o $OUT/imgui_$(basename $f .cpp).o $f & pids+=($!)
done
for f in third_party/opengnm/src/*.c third_party/opengnm/src/gpuaddr/*.c; do
  clang $BASE -O2 -w -o $OUT/ognm_$(echo ${f%.c} | tr '/' '_').o $f & pids+=($!)
done
fail=0; for p in "${pids[@]}"; do wait $p || fail=1; done
[ $fail = 0 ] || { echo "COMPILE FAILED"; exit 1; }
LLD=$(ls /usr/bin/ld.lld-* 2>/dev/null | sort -V | tail -1); [ -n "$LLD" ] || LLD=$(command -v ld.lld)
$LLD $GH/build/crtprx.o $OUT/*.o -o $OUT/VansOverlay-Plugin-Base.elf -m elf_x86_64 -pie \
  --script $TC/link.x -e _init --eh-frame-hdr --exclude-libs=GoldHEN_Hook \
  --version-script=exports.map --build-id=none \
  -L$TC/lib -L$GH -lGoldHEN_Hook -lkernel -lSceLibcInternal -lSceSysmodule -lScePad \
  -lSceUserService -lSceGnmDriver -lSceVideoOut
$TC/bin/linux/create-fself -in=$OUT/VansOverlay-Plugin-Base.elf \
  -out=$OUT/VansOverlay-Plugin-Base.oelf --lib=$OUT/VansOverlay-Plugin-Base.prx \
  --paid 0x3800000000000011
cp $OUT/VansOverlay-Plugin-Base.prx $OUT/VansOverlay-Plugin-Base.sprx
ls -la $OUT/VansOverlay-Plugin-Base.sprx
