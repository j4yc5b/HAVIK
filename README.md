# VansOverlay standalone test branch

This branch is isolated for building the supplied **VansOverlay-Plugin-Base** project. It intentionally contains no HAVIK Makefile, source/, imgui/, tests/, or HAVIK PRX workflow.

## Source archive required

Upload the exact archive from the conversation to:

`vendor/VansOverlay-Plugin-Base.7z`

The archive must contain the original `VansOverlay-Plugin-Base/` project, including `build_linux.sh`, `source/`, `third_party/imgui/`, and `third_party/opengnm/`.

Once uploaded, the path-filtered GitHub Actions workflow runs automatically. You can also manually run **Build Standalone VansOverlay PRX** from the Actions tab.

## What the workflow builds

- VansOverlay's `source/main.cpp`, `menu.cpp`, hooks, platform code, and OpenGNM backend.
- VansOverlay's bundled Dear ImGui and OpenGNM sources.
- The output `VansOverlay-Plugin-Base.sprx` using the archive's own `build_linux.sh`.

It does not compile or link HAVIK source. OpenOrbis and GoldHEN SDK are build dependencies only.

## Controls from the archive README

- L3 + R1: open/close
- D-pad: navigate
- Cross (X): select
- Left/Right: adjust
- Circle (O): close

Log path: `/data/VansOverlayBase.log`.

The archive also contains a prebuilt `build/VansOverlay-Plugin-Base.sprx`; the workflow deliberately rebuilds from source rather than merely copying that binary. A successful CI build is not proof of in-game PS4 runtime behavior.
