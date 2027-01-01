#!/usr/bin/env bash
# HAVIK / VansOverlay renderer baseline build.
# Requires OO_PS4_TOOLCHAIN and GOLDHEN_SDK.
set -euo pipefail

cd "$(dirname "$0")"
export PATH="/usr/bin:/usr/local/bin:$PATH"

: "${OO_PS4_TOOLCHAIN:?set OO_PS4_TOOLCHAIN}"
: "${GOLDHEN_SDK:?set GOLDHEN_SDK}"
TC="$OO_PS4_TOOLCHAIN"
GH="$GOLDHEN_SDK"
OUT="build"
mkdir -p "$OUT"

# Never link stale objects from an earlier build.
rm -f "$OUT"/*.o "$OUT"/*.elf "$OUT"/*.oelf "$OUT"/*.prx "$OUT"/*.sprx

COMMON=(
  -D__FINAL__=1 -D__USE_KLOG__ -D__PRX_BUILD__
  --target=x86_64-pc-freebsd12-elf
  -fPIC -fvisibility=hidden -fvisibility-inlines-hidden -funwind-tables
  -c -isysroot "$TC" -isystem "$TC/include"
  "-I$GH/include"
  -Ithird_party/opengnm/include
  -Ithird_party/opengnm/src
  -Ithird_party/opengnm/src/gpuaddr
  -Ithird_party/imgui
)
CXXFLAGS=("${COMMON[@]}" -DNDEBUG -O2 -std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics -Wno-unused-function)
CFLAGS=("${COMMON[@]}" -O2)

pids=()
for f in source/*.cpp; do
  obj="$OUT/$(basename "${f%.cpp}").o"
  clang++ "${CXXFLAGS[@]}" -isystem "$TC/include/c++/v1" -o "$obj" "$f" &
  pids+=("$!")
done

for f in third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp; do
  obj="$OUT/imgui_$(basename "${f%.cpp}").o"
  clang++ "${CXXFLAGS[@]}" -isystem "$TC/include/c++/v1" -o "$obj" "$f" &
  pids+=("$!")
done

for f in third_party/opengnm/src/*.c third_party/opengnm/src/gpuaddr/*.c; do
  obj="$OUT/ognm_$(echo "${f%.c}" | tr '/' '_').o"
  clang "${CFLAGS[@]}" -o "$obj" "$f" &
  pids+=("$!")
done

compile_failed=0
for pid in "${pids[@]}"; do
  if ! wait "$pid"; then
    compile_failed=1
  fi
done
if (( compile_failed != 0 )); then
  echo "::error::One or more C/C++ compilation jobs failed."
  exit 1
fi

LLD="$(command -v ld.lld)"
"$LLD" "$GH/build/crtprx.o" "$OUT"/*.o \
  -o "$OUT/VansOverlay-Plugin-Base.elf" -m elf_x86_64 -pie \
  --script "$TC/link.x" -e _init --eh-frame-hdr --exclude-libs=GoldHEN_Hook \
  --version-script=exports.map --build-id=none \
  -L"$TC/lib" -L"$GH" -lGoldHEN_Hook -lkernel -lSceLibcInternal -lSceSysmodule -lScePad \
  -lSceUserService -lSceGnmDriver -lSceVideoOut

"$TC/bin/linux/create-fself" \
  -in="$OUT/VansOverlay-Plugin-Base.elf" \
  -out="$OUT/VansOverlay-Plugin-Base.oelf" \
  --lib="$OUT/VansOverlay-Plugin-Base.prx" \
  --paid 0x3800000000000011

test -s "$OUT/VansOverlay-Plugin-Base.prx"
cp "$OUT/VansOverlay-Plugin-Base.prx" "$OUT/VansOverlay-Plugin-Base.sprx"
test -s "$OUT/VansOverlay-Plugin-Base.sprx"
echo "Built SPRX:"
ls -lh "$OUT/VansOverlay-Plugin-Base.sprx"
sha256sum "$OUT/VansOverlay-Plugin-Base.sprx"
