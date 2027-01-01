// VansOverlay - hooks: GPU flip / submit, display buffer registration and controller reads.
// Pointers in the game's import tables are swapped for ours (no inline patching of system code).
#include "ov.h"
#include "ov_pad.h"
#include <orbis/libkernel.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include "../third_party/imgui/imgui.h"

// ScePadData / OrbisPadData: buttons first, then left stick x,y, right stick x,y, analog l2, r2.
struct PadTouch { uint16_t x, y; uint8_t finger; uint8_t pad[3]; };
struct PadTouchData { uint8_t fingers; uint8_t pad1[3]; uint32_t pad2; PadTouch touch[2]; };
struct PadData { uint32_t buttons; uint8_t lx, ly, rx, ry; uint8_t l2, r2; uint8_t padding[2]; float orientation[4]; float acceleration[3]; float angularVelocity[3]; PadTouchData touch; uint8_t connected; uint8_t alignPad[3]; uint64_t timestamp; uint8_t ext[16]; uint8_t connectedCount; uint8_t reserved[2]; uint8_t deviceUniqueDataLen; uint8_t deviceUniqueData[12]; };
static_assert(sizeof(PadData) == 120, "Unexpected PS4 pad data size");
static_assert(offsetof(PadData, touch) == 52, "Unexpected PS4 touch data offset");

namespace {

typedef int (*FlipFn)(uint32_t, void**, uint32_t*, void**, uint32_t*, uint32_t, uint32_t, uint32_t, int64_t);
typedef int (*FlipWLFn)(uint64_t, uint32_t, void**, uint32_t*, void**, uint32_t*, uint32_t, uint32_t, uint32_t, int64_t);
typedef int (*SubmitFn)(uint32_t, void**, uint32_t*, void**, uint32_t*);
typedef int (*SubmitWLFn)(uint64_t, uint32_t, void**, uint32_t*, void**, uint32_t*);
typedef int (*RegBufFn)(int, int, void* const*, int, const void*);
typedef int (*VoFlipFn)(int, int, uint32_t, int64_t);
typedef int (*PadStateFn)(int, PadData*);
typedef int (*PadReadFn)(int, PadData*, int);

enum { H_FLIP, H_FLIPWL, H_SUBMIT, H_SUBMITWL, H_REGBUF, H_VOFLIP, H_PADSTATE, H_PADREAD, H_PADREADEXT, H_COUNT };
void* g_orig[H_COUNT];   // chain target each hook calls next (real fn, or previous slot hook)
void* g_real[H_COUNT];   // resolved system function
void* SafeOrig(int f);   // defined after g_hook below

int g_activePad = -1; uint64_t g_activeSeen = 0;

uint32_t OnSample(int handle, const PadData& s) {
    const uint64_t now = sceKernelGetProcessTime();
    if (s.buttons) {
        if (g_activePad < 0 || (handle != g_activePad && now - g_activeSeen > 2000000)) g_activePad = handle;
        if (handle == g_activePad) g_activeSeen = now;
    }
    if (handle != g_activePad) return OvMenu::IsOpen() ? 0xFFFFFFFFu : 0;
    static bool first = false; if (!first) { first = true; OvLog("[PAD] first controller read (handle %d)", handle); }
    return OvMenu::OnPad(s.buttons, s.rx, s.ry, s.touch.fingers > 0, s.touch.touch[0].x, s.touch.touch[0].y);
}
void Blank(PadData& d, uint32_t mask) {
    if (mask == 0xFFFFFFFFu) { d.buttons = 0; d.lx = d.ly = d.rx = d.ry = 128; d.l2 = d.r2 = 0; }
    else { d.buttons &= ~(mask & 0x3FFFFFFFu);   // radio strip: its buttons only, driving stick/triggers stay live
           if (mask & 0x40000000u) { d.rx = 128; d.ry = 128; } }   // right stick browses strip, camera held
}

int hkPadReadState(int h, PadData* d) {
    int r = ((PadStateFn)SafeOrig(H_PADSTATE))(h, d);
    if (r == 0 && d) { const uint32_t m = OnSample(h, *d); if (m) Blank(*d, m); }
    return r;
}
int PadReadCommon(int h, PadData* d, int r) {
    if (r > 0 && d) { const uint32_t m = OnSample(h, d[r - 1]); if (m) for (int i = 0; i < r; ++i) Blank(d[i], m); }
    return r;
}
int hkPadRead(int h, PadData* d, int n)    { return PadReadCommon(h, d, ((PadReadFn)SafeOrig(H_PADREAD))(h, d, n)); }
int hkPadReadExt(int h, PadData* d, int n) { return PadReadCommon(h, d, ((PadReadFn)SafeOrig(H_PADREADEXT))(h, d, n)); }

int hkVoFlip(int h, int idx, uint32_t mode, int64_t arg) {
    (void)idx;
    return ((VoFlipFn)SafeOrig(H_VOFLIP))(h, idx, mode, arg);
}
int hkRegBuf(int h, int start, void* const* addrs, int num, const void* attr) {
    int r = ((RegBufFn)SafeOrig(H_REGBUF))(h, start, addrs, num, attr);
    if (r >= 0 && addrs) OvGnm::RegisterBuffers(start, addrs, num, (const uint32_t*)attr);
    return r;
}
int hkSubmit(uint32_t c, void** d, uint32_t* ds, void** cc, uint32_t* cs) {
    OvGnm::ObserveSubmit(c, d, ds);
    return ((SubmitFn)SafeOrig(H_SUBMIT))(c, d, ds, cc, cs);
}
int hkSubmitWL(uint64_t wl, uint32_t c, void** d, uint32_t* ds, void** cc, uint32_t* cs) {
    OvGnm::ObserveSubmit(c, d, ds);
    return ((SubmitWLFn)SafeOrig(H_SUBMITWL))(wl, c, d, ds, cc, cs);
}

static __thread int g_flipDepth = 0;   // per-thread: concurrent flips must not force real-only
int DoFlip(void* wlFn, uint64_t wl, uint32_t c, void** d, uint32_t* ds, void** cc, uint32_t* cs, uint32_t vo, uint32_t idx, uint32_t mode, int64_t arg) {
    // Reentrancy: a chained foreign flip hook calling back through the slot must
    // not draw twice / recurse; pass straight to the chain target.
    if (g_flipDepth > 0)
        return wlFn ? ((FlipWLFn)wlFn)(wl, c, d, ds, cc, cs, vo, idx, mode, arg) : ((FlipFn)SafeOrig(H_FLIP))(c, d, ds, cc, cs, vo, idx, mode, arg);
    struct DepthGuard { DepthGuard() { ++g_flipDepth; } ~DepthGuard() { --g_flipDepth; } } depthGuard;
    {
        static uint64_t t0 = 0; static int n = 0;
        const uint64_t now = sceKernelGetProcessTime();
        if (!t0) t0 = now;
        ++n;
        if (now - t0 >= 500000) { OvMenu::SetFps(n * 1000000.0f / (float)(now - t0)); t0 = now; n = 0; }
    }
    { static int s_flips = 0; if (++s_flips < 90)   // let the game finish its first frames
        return wlFn ? ((FlipWLFn)wlFn)(wl, c, d, ds, cc, cs, vo, idx, mode, arg) : ((FlipFn)SafeOrig(H_FLIP))(c, d, ds, cc, cs, vo, idx, mode, arg); }
    OvGnm::Prepare();
    uint32_t w = 0, h = 0; OvGnm::DisplaySize(w, h);
    ImDrawData* ui = (w && h) ? OvMenu::Frame(w, h) : nullptr;
    if (ui) {
        OvFlipArgs fa = { c, d, ds, cc, cs, vo, idx, mode, arg, SafeOrig(H_FLIP), wlFn, wl };
        if (OvGnm::Present(fa, ui) == 0) return 0;
    }
    return wlFn ? ((FlipWLFn)wlFn)(wl, c, d, ds, cc, cs, vo, idx, mode, arg) : ((FlipFn)SafeOrig(H_FLIP))(c, d, ds, cc, cs, vo, idx, mode, arg);
}
int hkFlip(uint32_t c, void** d, uint32_t* ds, void** cc, uint32_t* cs, uint32_t vo, uint32_t idx, uint32_t mode, int64_t arg) { return DoFlip(nullptr, 0, c, d, ds, cc, cs, vo, idx, mode, arg); }
int hkFlipWL(uint64_t wl, uint32_t c, void** d, uint32_t* ds, void** cc, uint32_t* cs, uint32_t vo, uint32_t idx, uint32_t mode, int64_t arg) { return DoFlip(SafeOrig(H_FLIPWL), wl, c, d, ds, cc, cs, vo, idx, mode, arg); }

void* const g_hook[H_COUNT] = { (void*)hkFlip, (void*)hkFlipWL, (void*)hkSubmit, (void*)hkSubmitWL, (void*)hkRegBuf, (void*)hkVoFlip, (void*)hkPadReadState, (void*)hkPadRead, (void*)hkPadReadExt };

// build133 reentrancy/self-chain guard: never call our own hook or a thunk
// entry as the chain target; fall back to the real function.
void* SafeOrig(int f) {
    void* o = __atomic_load_n(&g_orig[f], __ATOMIC_ACQUIRE);
    if (!o || o == g_hook[f]) return g_real[f];
    const uint64_t r = (uint64_t)g_real[f], v = (uint64_t)o;
    if (r && v > r && v - r <= 0x100) return g_real[f];   // thunk, never call
    for (int g = 0; g < H_COUNT; ++g) if (o == g_hook[g]) return g_real[f];
    return o;
}

}  // namespace

void* OvHookThread(void*) {
    static const char* const kGnm[] = { "libSceGnmDriver", "libSceGnmDriverForNeoMode", nullptr };
    static const char* const kVideo[] = { "libSceVideoOut", nullptr };
    static const char* const kPad[] = { "libScePad", nullptr };
    static const struct { const char* const* mods; const char* sym; } kSyms[H_COUNT] = {
        { kGnm, "sceGnmSubmitAndFlipCommandBuffers" }, { kGnm, "sceGnmSubmitAndFlipCommandBuffersForWorkload" },
        { kGnm, "sceGnmSubmitCommandBuffers" }, { kGnm, "sceGnmSubmitCommandBuffersForWorkload" },
        { kVideo, "sceVideoOutRegisterBuffers" }, { kVideo, "sceVideoOutSubmitFlip" },
        { kPad, "scePadReadState" }, { kPad, "scePadRead" }, { kPad, "scePadReadExt" },
    };
    OvInitStorage();
    OvInstallCrashLog();
    OvMenu::Init();
    int total = 0;
    int perFn[H_COUNT] = {};
    bool announced = false;
    const int schedule[] = { 0, 1000, 2000, 4000, 8000, 15000, 30000, 60000, 120000, 180000 };
    int prev = 0;
    for (unsigned si = 0; si < sizeof(schedule) / sizeof(schedule[0]); ++si) {
        const int elapsed = schedule[si];
        if (elapsed > prev) sceKernelUsleep((unsigned)(elapsed - prev) * 1000);
        prev = elapsed;
        for (int i = 0; i < H_COUNT; ++i)
            for (const char* const* m = kSyms[i].mods; *m && !g_real[i]; ++m) {
                g_real[i] = OvResolve(*m, kSyms[i].sym);
                if (g_real[i]) g_orig[i] = g_real[i];
            }
        const int n = OvPatchImports(g_orig, g_real, g_hook, H_COUNT, perFn);
        total += n;
        unsigned mask = 0, want = 0;
        for (int i = 0; i < H_COUNT; ++i) { if (perFn[i]) mask |= 1u << i; if (g_real[i]) want |= 1u << i; }
        OvLog("[HOOK] +%d slot(s) at %d ms mask %x/%x counts %d %d %d %d %d %d %d %d %d",
              n, elapsed, mask, want, perFn[0], perFn[1], perFn[2], perFn[3], perFn[4], perFn[5], perFn[6], perFn[7], perFn[8]);
        const bool flipHooked = perFn[H_FLIP] > 0 || perFn[H_FLIPWL] > 0;
        const bool padHooked = perFn[H_PADSTATE] > 0 || perFn[H_PADREAD] > 0 || perFn[H_PADREADEXT] > 0;
        if (!announced && flipHooked && padHooked) {
            announced = true;
            OvNotify("HAVIK hooks ready  |  D-pad Down + X opens menu");
            OvLog("[HAVIK] ready: display flip and controller hooks are active");
        }
        if (mask == want && want) {
            OvLog("[Hooks] finished hooking game functions: %d hooked mask %x/%x", total, mask, want);
            break;
        }
        if (elapsed == 180000)
            OvLog("[Hooks] finished hooking game functions: %d hooked mask %x/%x  <-- INCOMPLETE", total, mask, want);
    }
    scePthreadExit(NULL);
    return NULL;
}
