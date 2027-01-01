# VansOverlay renderer study and HAVIK port notes

## Console validation

The user confirmed that the standalone PRX built from
\`vendor/VansOverlay-Plugin-Base.7z\` displayed its menu in GTA V on a PS4 Pro
and accepted controller navigation. This is the first in-game runtime
validation in this project. The HAVIK port must preserve the working engine
unchanged until the HAVIK replacement menu has been tested on-console.

## Frame path

1. \`OvHookThread\` resolves GNM, VideoOut, and Pad exports and patches import
   slots in the game module.
2. \`sceVideoOutRegisterBuffers\` is intercepted to capture display-buffer
   addresses and display dimensions.
3. GNM submit hooks inspect command buffers for the render-target registers.
4. The \`sceGnmSubmitAndFlipCommandBuffers\` hook calls \`OvGnm::Prepare\`,
   builds ImGui draw data, and calls \`OvGnm::Present\`.
5. \`Present\` records a separate GNM draw command buffer using the bundled
   vertex/pixel shaders and OpenGNM API. It copies the game's final command
   buffer, inserts the overlay commands immediately before the recognized
   prepareFlip packet, then calls the original flip once with the combined
   command buffer.
6. A 12-slot frame ring holds per-frame DCB, combined DCB, constants,
   vertices, indices, and EOP labels. Garlic memory is used for GPU resources;
   Onion memory is used for command buffers and combined submissions.
7. The font atlas is uploaded as a persistent GNM texture. The demo menu is
   replaceable independently of the renderer.

## Hook and input path

- Hooks cover GNM flip/submit variants, VideoOut buffer registration, and pad
  read entry points.
- The import patcher first searches exact resolved function pointers, then
  has a fallback GOT-cluster strategy with fixed relative slot offsets.
- The pad hooks publish controller state to the menu and mask game input while
  the overlay is open.
- HAVIK replaces only the demo menu adapter. Its input callback uses atomics
  so the pad hook does not call ImGui from a game input thread; the flip thread
  consumes input and builds the frame.

## Deliberately unchanged in the first port

The following implementation details are kept byte-for-byte from the tested
archive until the HAVIK menu itself is verified:

- display-buffer registration and fallback discovery;
- render-target register scanning;
- OpenGNM shader loading and GPU memory setup;
- frame ring and EOP synchronization;
- prepareFlip packet search and DCB splice;
- import-slot resolution and hook chaining;
- original OpenOrbis / GoldHEN build script and link flags.

The archive contains fixed assumptions that need a later audit, including a
prepareFlip packet marker, a bounded command-buffer scan, fixed frame-ring and
buffer limits, a fallback 1920x1080 display size, and a GOT-cluster layout.
They are not being "cleaned up" before the proven path has a HAVIK test result.

## Known HAVIK integration gaps

- Square is reserved for PS4 on-screen keyboard support; the platform IME call
  is not integrated yet.
- The first menu bridge has no touchpad mouse backend yet.
- The current HAVIK page structure is retained as the initial UI and will be
  refined after renderer integration is tested.
- Plugin unload does not yet restore patched import slots. Avoid unloading the
  PRX in a live game until hook restoration is implemented.
