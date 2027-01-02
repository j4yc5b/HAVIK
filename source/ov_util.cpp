// VansOverlay-Plugin-Base - log, toast, crash log, import-slot patcher.
#include "ov.h"
#include <orbis/libkernel.h>
#include <Common.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

static int g_logFd = -2;
static bool IsDirectory(const char* path) {
    OrbisKernelStat st = {};
    if (sceKernelStat(path, &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}
static bool EnsureDirectory(const char* path) {
    // Preserve existing user data: accept an existing directory without
    // clearing, recreating, or changing anything inside it.
    if (IsDirectory(path)) return true;
    if (sceKernelMkdir(path, 0777) == 0) return true;
    // Another startup path may have created it between stat() and mkdir().
    return IsDirectory(path);
}
void OvInitStorage() {
    static const char* const dirs[] = {
        "/data/Solace",
        "/data/Solace/Configs",
        "/data/Solace/Outfits",
        "/data/Solace/Vehicles",
        "/data/Solace/Locations",
        "/data/Solace/Favorites",
        "/data/Solace/Themes",
        "/data/Solace/Images",
        "/data/Solace/Scripts",
        "/data/Solace/Logs"
    };
    bool ok = true;
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); ++i) {
        if (!EnsureDirectory(dirs[i])) {
            ok = false;
            sceKernelDebugOutText(0, "[Solace] directory creation failed: %s\\n", dirs[i]);
        }
    }
    if (ok) OvLog("[STORAGE] Solace folder structure ready");
    else OvLog("[STORAGE] one or more Solace directories could not be verified");
}

static volatile int g_logLock = 0;
static void LogLock() { while (__sync_lock_test_and_set(&g_logLock, 1)) sceKernelUsleep(100); }
static void LogUnlock() { __sync_lock_release(&g_logLock); }
static int LogFd() {
    if (g_logFd == -2) g_logFd = sceKernelOpen(OV_LOG, 0x209, 0777);  // O_WRONLY|O_CREAT|O_APPEND
    return g_logFd;
}
void OvLog(const char* fmt, ...) {
    char body[400]; va_list ap; va_start(ap, fmt); vsnprintf(body, sizeof(body), fmt, ap); va_end(ap);
    const uint64_t us = sceKernelGetProcessTime();
    char buf[512];
    const int n = snprintf(buf, sizeof(buf), "[%02llu:%02llu.%03llu] %s\n",
        (unsigned long long)(us / 60000000), (unsigned long long)((us / 1000000) % 60),
        (unsigned long long)((us / 1000) % 1000), body);
    LogLock();
    const int fd = LogFd();
    if (fd >= 0 && n > 0) { int off = 0; const int len = n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1;
        while (off < len) { int w = (int)sceKernelWrite(fd, buf + off, len - off); if (w <= 0) break; off += w; } }
    LogUnlock();
}
void OvNotify(const char* fmt, ...) {
    char msg[160];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof(msg), fmt, ap); va_end(ap);
    OvMenu::Notify(msg);
}
static void CrashHandler(int sig) {
    char buf[160]; const uint64_t us = sceKernelGetProcessTime();
    const int n = snprintf(buf, sizeof(buf), "[%02llu:%02llu.%03llu] [CRASH] signal %d\n",
        (unsigned long long)(us / 60000000), (unsigned long long)((us / 1000000) % 60),
        (unsigned long long)((us / 1000) % 1000), sig);
    if (g_logFd >= 0 && n > 0) sceKernelWrite(g_logFd, buf, n);
    typedef int (*SigFn)(int, void*); SigFn s = (SigFn)OvResolve("libkernel", "signal");
    if (s) s(sig, nullptr);
    typedef int (*RaiseFn)(int); RaiseFn r = (RaiseFn)OvResolve("libkernel", "raise");
    if (r) r(sig);
    for (;;) sceKernelUsleep(1000000);
}
void OvInstallCrashLog() {
    static bool done = false; if (done) return; done = true;
    LogFd();
    OvLog("[VansOverlay-Plugin-Base] log started");
    typedef void* (*SigFn)(int, void*);
    SigFn sigfn = (SigFn)OvResolve("libkernel", "signal");
    if (!sigfn) { OvLog("[CRASH] signal() not resolved, crash log off"); return; }
    const int sigs[] = { 11, 10, 6, 4, 8 };
    for (int i = 0; i < 5; ++i) sigfn(sigs[i], (void*)&CrashHandler);
}

// ---- finding the functions we hook ----------------------------------------------------------------------
static int FindModule(const char* name)
{
    OrbisKernelModule mods[256]; size_t n = 0;
    if (sceKernelGetModuleList(mods, 256, &n) < 0) return -1;
    for (size_t i = 0; i < n; ++i) {
        OrbisKernelModuleInfo mi; memset(&mi, 0, sizeof(mi)); mi.size = sizeof(mi);
        if (sceKernelGetModuleInfo(mods[i], &mi) < 0) continue;
        if (!strncmp(mi.name, name, strlen(name))) return (int)mods[i];
    }
    return -1;
}

void* OvResolve(const char* mod, const char* sym)
{
    int m = FindModule(mod);
    if (m <= 0) {
        char file[64]; snprintf(file, sizeof(file), "%s.sprx", mod);
        m = (int)sceKernelLoadStartModule(file, 0, NULL, 0, NULL, NULL);
        if (m <= 0) return nullptr;
    }
    void* p = nullptr;
    if (sceKernelDlsym(m, sym, &p) != 0) return nullptr;
    return p;
}

static bool IsSystemModule(const char* n)
{
    return !strncmp(n, "libSce", 6) || !strncmp(n, "libkernel", 9) || !strncmp(n, "libc", 4);
}

// Eboot-only import patcher: exact-address slots first. If a framegen
// plugin loaded first, the flip/submit/regbuf slots already hold its hooks, so
// exact matching finds only pad (build133: mask 40). The eboot GOT cluster layout
// is fixed across boots/versions seen in logs (flip X, submit X-8, regbuf X-0xa70,
// pad X-0xa38, flip thunk slot X+0x58), so anchor on any exact slot found, validate
// the thunk slot, then patch the cluster slots regardless of current foreign value
// and chain that foreign hook. Never chain a thunk entry, our own hook, or a real
// system function. Other plugins' modules are never scanned/patched (build132 crash).
static uint64_t* g_slot[16];
static uintptr_t g_segLo = 0, g_segHi = 0;
static bool ForeignSafe(uint64_t v, void* const* real, void* const* hook, int n, int f)
{
    if ((v >> 32) != 8) return false;                 // plugin/system code range seen in logs
    for (int g = 0; g < n; ++g) {
        if (v == (uint64_t)hook[g] || v == (uint64_t)real[g]) return false;
        const uint64_t r = (uint64_t)real[g];
        if (r && v > r && v - r <= 0x100) return false;   // thunk entry, never call
    }
    (void)f;
    return true;
}
int OvPatchImports(void** chain, void* const* real, void* const* hook, int n, int* perFn)
{
    int patched = 0;
    OrbisKernelModule mods[256]; size_t nm = 0;
    if (sceKernelGetModuleList(mods, 256, &nm) < 0) return 0;
    const uintptr_t self = (uintptr_t)&OvPatchImports;
    const uintptr_t gameBase = 0x400000;
    for (size_t m = 0; m < nm; ++m) {
        OrbisKernelModuleInfo mi; memset(&mi, 0, sizeof(mi)); mi.size = sizeof(mi);
        if (sceKernelGetModuleInfo(mods[m], &mi) < 0 || IsSystemModule(mi.name)) continue;
        bool isGame = false, isSelf = false;
        for (uint32_t s = 0; s < mi.segmentCount && s < 4; ++s) {
            uintptr_t b = (uintptr_t)mi.segmentInfo[s].address;
            if (gameBase >= b && gameBase < b + mi.segmentInfo[s].size) isGame = true;
            if (self >= b && self < b + mi.segmentInfo[s].size) isSelf = true;
        }
        if (!isGame || isSelf) continue;
        for (uint32_t s = 0; s < mi.segmentCount && s < 4; ++s) {
            if (mi.segmentInfo[s].prot & ORBIS_KERNEL_PROT_CPU_EXEC) continue;
            uint64_t* w = (uint64_t*)mi.segmentInfo[s].address;
            size_t words = mi.segmentInfo[s].size / 8;
            for (size_t i = 0; i < words; ++i) {
                for (int f = 0; f < n && f < 16; ++f) {
                    if (!real[f]) continue;
                    if (w[i] == (uint64_t)hook[f]) {   // already ours: remember slot as cluster anchor
                        if (!g_slot[f]) { g_slot[f] = &w[i]; g_segLo = (uintptr_t)w; g_segHi = (uintptr_t)(w + words); }
                        continue;
                    }
                    if (w[i] != (uint64_t)real[f]) continue;
                    if (perFn && perFn[f] > 0) {  // build187: slot restored by another plugin; do not fight/repatch (hook war -> crash)
                        static bool logged[16] = {};
                        if (!logged[f]) { logged[f] = true; OvLog("[HOOK] fn %d slot restored to real after patch, not repatching (other plugin conflict?)", f); }
                        continue;
                    }
                    uint64_t page = (uint64_t)&w[i] & ~0x3FFFULL;
                    sceKernelMprotect((void*)page, 0x4000, ORBIS_KERNEL_PROT_CPU_READ | ORBIS_KERNEL_PROT_CPU_WRITE);
                    if (w[i] != (uint64_t)real[f]) continue;
                    if (perFn && perFn[f] > 0) {  // build187: slot restored by another plugin; do not fight/repatch (hook war -> crash)
                        static bool logged[16] = {};
                        if (!logged[f]) { logged[f] = true; OvLog("[HOOK] fn %d slot restored to real after patch, not repatching (other plugin conflict?)", f); }
                        continue;
                    }
                    __atomic_store_n(&chain[f], real[f], __ATOMIC_RELEASE);
                    __atomic_store_n(&w[i], (uint64_t)hook[f], __ATOMIC_RELEASE);
                    if (!g_slot[f]) { g_slot[f] = &w[i]; g_segLo = (uintptr_t)w; g_segHi = (uintptr_t)(w + words); }
                    if (perFn) ++perFn[f];
                    ++patched;
                    break;
                }
            }
        }
    }
    // GOT cluster patch: fn indices flip=0 submit=2 regbuf=4 pad=6 (ov_hooks enum).
    static const int kClusterFn[4] = { 0, 2, 4, 6 };
    static const int64_t kClusterOff[4] = { 0, -8, -0xa70, -0xa38 };
    if (n > 6 && real[0] && g_segLo) {
        uint64_t* flipSlot = nullptr;
        for (int k = 0; k < 4; ++k)
            if (g_slot[kClusterFn[k]]) { flipSlot = (uint64_t*)((uintptr_t)g_slot[kClusterFn[k]] - kClusterOff[k]); break; }
        if (flipSlot && (uintptr_t)flipSlot >= g_segLo + 0xa70 && (uintptr_t)flipSlot + 0x60 < g_segHi) {
            const uint64_t thunkVal = flipSlot[0x58 / 8];
            const bool clusterOk = thunkVal == (uint64_t)real[0] + 0x90 ||
                                   ForeignSafe(thunkVal, real, hook, n, 0);
            if (clusterOk) {
                for (int k = 0; k < 4; ++k) {
                    const int f = kClusterFn[k];
                    if (!real[f] || (perFn && perFn[f] > 0)) continue;  // build187: never repatch same fn
                    uint64_t* slot = (uint64_t*)((uintptr_t)flipSlot + kClusterOff[k]);
                    const uint64_t cur = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
                    if (cur == (uint64_t)hook[f]) { g_slot[f] = slot; continue; }
                    uint64_t target;
                    if (cur == (uint64_t)real[f]) target = cur;
                    else if (ForeignSafe(cur, real, hook, n, f)) target = cur;
                    else { OvLog("[HOOK] cluster fn %d slot %p value %p not chainable, skipped", f, slot, (void*)cur); continue; }
                    uint64_t page = (uint64_t)slot & ~0x3FFFULL;
                    sceKernelMprotect((void*)page, 0x4000, ORBIS_KERNEL_PROT_CPU_READ | ORBIS_KERNEL_PROT_CPU_WRITE);
                    if (__atomic_load_n(slot, __ATOMIC_ACQUIRE) != cur) continue;
                    __atomic_store_n(&chain[f], (void*)target, __ATOMIC_RELEASE);   // chain before slot swap
                    __atomic_store_n(slot, (uint64_t)hook[f], __ATOMIC_RELEASE);
                    g_slot[f] = slot;
                    if (perFn) ++perFn[f];
                    ++patched;
                }
            } else OvLog("[HOOK] cluster thunk slot %p value %p not recognized, cluster skipped",
                         (void*)((uintptr_t)flipSlot + 0x58), (void*)thunkVal);
        }
    }
    return patched;
}
