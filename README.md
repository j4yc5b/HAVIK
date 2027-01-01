# HAVIK

HAVIK is the GTA V PS4 Dear ImGui menu. Its presentation backend is based on the
console-tested VansOverlay-Plugin-Base source archive, while the visible menu
and HAVIK controls remain separate.

## Build

GitHub Actions extracts the pinned archive in \`vendor/\`, replaces only the
VansOverlay demo \`menu.cpp\` with the HAVIK menu adapter, and builds the PRX
using the archive's original \`build_linux.sh\` script.

The build artifact is \`HAVIK.prx\`. A successful CI build is not a substitute
for testing the resulting PRX in GTA V.

## Current controls

- **D-pad Down + Cross:** open HAVIK.
- **D-pad:** navigate.
- **Cross:** select.
- **Circle tap:** Back (returns to Home).
- **Circle hold (~0.5 s):** close HAVIK.
- **Triangle:** Tab / move ImGui keyboard focus.
- **L1 / R1:** previous / next category.
- **Square:** reserved for the PS4 on-screen keyboard integration; not wired yet.

## Renderer provenance

The source archive is pinned by SHA-256 in the workflow. Its renderer, hooks,
OpenGNM implementation, shader blobs, Dear ImGui version, and build script are
used as supplied. The first port deliberately avoids changing the renderer
because that exact source produced the menu the user confirmed visible and
navigable on a PS4 Pro.

See \`docs/VANSOVERLAY-PORT.md\` for the integration notes and known constraints.
