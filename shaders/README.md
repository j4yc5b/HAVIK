# HAVIK ImGui shader prototype

These shaders are the first renderer-side assets for the Dear ImGui draw data
adapter.

- `imgui.vert`: consumes position, UV, and normalized RGBA vertex color.
- `imgui.frag`: samples the ImGui font atlas and multiplies by vertex color.
- The renderer is expected to transform display coordinates to clip space on
  the CPU, so the vertex shader does not depend on a uniform buffer.
- The fragment shader uses one combined texture/sampler descriptor at set 0,
  binding 0.

The PS4 Pro build target is GFX8/NEO and must be compiled with
`opengnm-psbc -n`. These source files are not yet connected to the PRX. The
manual workflow builds the compiler, generates the shader binaries, and checks
their GNM headers before they are considered integration-ready.

Do not copy these binaries into a release PRX until the runtime renderer has
been implemented and validated.
