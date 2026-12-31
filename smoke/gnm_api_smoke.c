#include <stdint.h>
#include <gnm.h>

/*
 * Compile/link-only API probe for the pinned OpenGNM interface.
 *
 * This function is deliberately never called by the PRX or CI. It verifies
 * that the renderer-facing command-buffer, viewport, scissor, shader-stage,
 * and draw APIs have the expected declarations and link symbols. It does not
 * submit GPU work or open a separate VideoOut device.
 */
_Static_assert(sizeof(GnmCommandBuffer) == 0x40, "unexpected GNM command buffer ABI");
_Static_assert(sizeof(GnmVsStageRegisters) == 0x1c, "unexpected VS register ABI");
_Static_assert(sizeof(GnmPsStageRegisters) == 0x30, "unexpected PS register ABI");

void HavikOpenGnmRendererApiLinkProbe(void) {
    static uint32_t commandMemory[4096] __attribute__((aligned(256)));
    GnmCommandBuffer commandBuffer =
        sceGnmCmdInit(commandMemory, sizeof(commandMemory), NULL, NULL);

    GnmSetViewportInfo viewport = {
        0.0f, 1.0f,
        {960.0f, 540.0f, 0.5f},
        {960.0f, 540.0f, 0.5f}
    };

    sceGnmDrawCmdInitDefaultHardwareState(&commandBuffer);
    sceGnmDrawCmdSetScreenScissor(&commandBuffer, 0, 0, 1920, 1080);
    sceGnmDrawCmdSetViewport(&commandBuffer, 0, &viewport);
    sceGnmDrawCmdSetPrimitiveType(&commandBuffer, (GnmPrimitiveType)0);
    sceGnmDrawCmdDrawIndexAuto(&commandBuffer, 3);
}
