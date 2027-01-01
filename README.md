# HAVIK

HAVIK is a PS4 GTA V plugin project built on a proven PS4 OpenGNM overlay foundation.

## Project direction

- Product identity: **HAVIK**.
- Plugin/release filename: `HAVIK.sprx`.
- Renderer foundation: the supplied, runtime-tested VansOverlay source archive is retained as third-party renderer code and is not presented as original HAVIK code.
- UI direction: replace the baseline overlay interface with a new HAVIK Dear ImGui menu while keeping the proven rendering path intact.

## Build

Open **Actions → Build HAVIK SPRX** and run the workflow manually. The workflow extracts and builds the renderer foundation, then publishes the output as `HAVIK.sprx`.

The renderer archive remains in `vendor/` for reproducible builds. Its upstream source/license notices must remain intact; branding changes do not transfer authorship.

## Planned HAVIK controls

- D-pad Down + Cross: open
- D-pad: navigate
- Cross: select
- Circle tap: back
- Circle hold: close
- Triangle: switch tab
- L1/R1: switch categories

These are the target HAVIK controls, not a claim that the new HAVIK menu is already implemented or runtime-tested.

## Validation

The standalone renderer baseline was confirmed by the project owner to display and navigate on a PS4 Pro. A renamed build or new HAVIK interface must be tested separately before being considered runtime-verified.
