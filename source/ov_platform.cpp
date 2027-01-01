// Replaces OpenGNM's platform_orbis.c: looks sceKernelIsNeoMode up at run time (like Vans FX) so the plugin
// does not need that symbol in the link stubs. OpenGNM uses the answer to pick PS4 / PS4 Pro behaviour.
#include <orbis/libkernel.h>
extern "C" {
#include "../third_party/opengnm/include/platform.h"

GnmGpuMode PS4_SYSV_ABI sceGnmGpuMode(void)
{
    static int mode = -1;
    if (mode < 0) {
        void* fn = nullptr;
        mode = (sceKernelDlsym(0x2001, "sceKernelIsNeoMode", &fn) == 0 && fn && ((int (*)())fn)()) ? 1 : 0;
    }
    return mode ? GNM_GPU_NEO : GNM_GPU_BASE;
}
void sceGnmPlatInit(GnmPlatParams* params) { (void)params; }
int32_t PS4_SYSV_ABI sceGnmPlatGetBufferLabelAddress(int32_t, uint64_t* outaddr) { if (outaddr) *outaddr = 0; return -1; }
}
