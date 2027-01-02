// Solace shared declarations. GPU renderer remains the VansOverlay baseline.
#pragma once
#include <stdint.h>
#include <stddef.h>
#define OV_LOG "/data/Solace/Logs/Solace.log"
struct ImDrawData;
void OvInitStorage();
void OvLog(const char* fmt, ...);
void OvInstallCrashLog();
void OvNotify(const char* fmt, ...);
void* OvResolve(const char* mod, const char* sym);
int OvPatchImports(void** chain, void* const* real, void* const* hook, int n, int* perFn);
struct OvFlipArgs {
    uint32_t count; void** dcb; uint32_t* dcbSizes; void** ccb; uint32_t* ccbSizes;
    uint32_t voHandle, dispIdx, flipMode; int64_t flipArg; void* flipFn; void* wlFn; uint64_t workload;
};
namespace OvGnm {
void RegisterBuffers(int start, void* const* addrs, int num, const uint32_t* attr);
void ObserveSubmit(uint32_t count, void* const* dcb, const uint32_t* sizes);
int Present(const OvFlipArgs& fa, ImDrawData* ui);
void DisplaySize(uint32_t& w, uint32_t& h);
bool Ready();
void Prepare();
const char* Status();
void* MakeTexture(const uint8_t* rgba, int w, int h);
void* MakeTexturePersistent(const uint8_t* rgba, int w, int h);
void FreeTexturePool();
int CoverTextureCount();
void* FontTexture();
}
namespace OvMenu {
void Init();
uint32_t OnPad(uint32_t buttons, uint8_t rx = 128, uint8_t ry = 128, bool touchActive = false, uint16_t touchX = 0, uint16_t touchY = 0);
bool IsOpen();
ImDrawData* Frame(uint32_t w, uint32_t h);
void SetFps(float fps);
void Notify(const char* msg);
}
