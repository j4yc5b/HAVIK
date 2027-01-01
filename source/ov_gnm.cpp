// VansOverlay - GPU side, written against OpenGNM's C API (no Sony SDK).
//
// Same idea as Vans FX: hook the game's flip call, build our own small command buffer that draws the ImGui menu
// into the game's display buffer, and splice it in front of the game's own "prepareFlip" packet at the tail of the
// last command buffer. Everything here is UNTESTED on a console - see README.md.
#include "ov.h"
#include <orbis/libkernel.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "../third_party/imgui/imgui.h"
extern "C" {
#include "../third_party/opengnm/include/gnm.h"
#include "../third_party/opengnm/include/gnm_shaderbinary.h"
#include "../third_party/opengnm/include/pm4/pm4_ps4.h"
#include "../third_party/opengnm/include/pm4/sid.h"
}
#include "../shaders/ui_shaders.h"

namespace {

// ---- GPU-visible memory (same recipe as Vans FX) ---------------------------------------------------------
struct DMem {
    uint8_t* base = nullptr; off_t phys = 0; size_t size = 0, used = 0;
    bool init(size_t bytes, int type) {
        if (base) return true;   // retry after a later-stage failure: keep the mapping
        const size_t kA = 2 * 1024 * 1024;
        size = (bytes + kA - 1) & ~(kA - 1);
        int r = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, kA, type, &phys);
        if (r != 0) { OvLog("[GPU] AllocateDirectMemory failed 0x%x (type %d, %zu B)", r, type, size); return false; }
        void* a = nullptr;
        r = sceKernelMapDirectMemory(&a, size, ORBIS_KERNEL_PROT_CPU_READ | ORBIS_KERNEL_PROT_CPU_WRITE | ORBIS_KERNEL_PROT_GPU_ALL, 0, phys, kA);
        if (r != 0) { OvLog("[GPU] MapDirectMemory failed 0x%x", r); sceKernelReleaseDirectMemory(phys, size); return false; }
        base = (uint8_t*)a; return true;
    }
    void* alloc(size_t bytes, size_t align) {
        size_t p = (used + align - 1) & ~(align - 1);
        if (!base || p + bytes > size) return nullptr;
        used = p + bytes; return base + p;
    }
};
DMem g_garlic, g_onion;
// Texture garlic layout (set up in Init()): [fixed shaders/frames][persistent bump up ->  <- cover blocks carved down]
// Persistent (font/logos/PNG pack) and cover textures have separate descriptor pools and grow toward each other,
// so loading a persistent texture can never pin cover slots/memory that happen to be alive at the time (the old
// single bump + g_texMark/g_permTex marks did exactly that whenever a logo/PNG/font loaded after some covers).

const int kFrames = 12;     // ring of per-frame resources, advanced on every drawn flip (not tied to the display buffer index)
const uint32_t kDcbBytes = 128 * 1024, kCombinedBytes = 2 * 1024 * 1024;
const uint32_t kVtxBytes = 512 * 1024, kIdxBytes = 256 * 1024;
const size_t kTexPoolBytes = 24u * 1024 * 1024;

struct Frame {
    GnmCommandBuffer dcb; uint8_t* combined; float* cb; uint8_t* vtx; uint8_t* idx; volatile uint64_t* label; uint64_t tag;
};
Frame g_frame[kFrames];

// ---- shaders -----------------------------------------------------------------------------------------------
struct Vs { GnmVsShader* hdr; const GnmInputUsageSlot* slots; uint32_t nslots; };
struct Ps { GnmPsShader* hdr; const GnmInputUsageSlot* slots; uint32_t nslots; };
Vs g_vs; Ps g_ps;
GnmPixelInputSemantic g_psSem[32]; GnmVertexExportSemantic g_vsExp[32]; uint32_t g_nPsSem = 0, g_nVsExp = 0;

// blob = [0x24 wrapper][ShaderFileHeader "Shdr"][shader struct][usage slots / semantics][ISA code ...]
bool ParseBlob(const uint8_t* blob, size_t len, uint8_t** structOut, uint8_t** codeOut, uint32_t* codeBytes) {
    size_t off = 0;
    for (; off + 16 <= len && off < 64; off += 4)
        if (*(const uint32_t*)(blob + off) == GNM_SHADER_FILE_HEADER_ID) break;
    if (off + 16 > len || off >= 64) return false;
    const GnmShaderFileHeader* h = (const GnmShaderFileHeader*)(blob + off);
    const uint8_t* st = blob + off + sizeof(GnmShaderFileHeader);
    const GnmShaderCommonData* cd = (const GnmShaderCommonData*)st;
    const size_t codeOff = off + sizeof(GnmShaderFileHeader) + (size_t)h->headersizedwords * 4;
    const uint32_t cb = cd->shadersize + cd->embeddedconstantbufferdqwords * 16u;
    if (codeOff + cb > len) return false;
    *structOut = (uint8_t*)st; *codeOut = (uint8_t*)blob + codeOff; *codeBytes = cb;
    return true;
}

bool LoadShaders() {
    uint8_t *st, *code; uint32_t cbytes;
    if (!ParseBlob(g_ui_vsSb, sizeof(g_ui_vsSb), &st, &code, &cbytes)) { OvLog("[GPU] vs blob not understood"); return false; }
    uint8_t* gpu = (uint8_t*)g_garlic.alloc(cbytes, 256); if (!gpu) return false;
    memcpy(gpu, code, cbytes);
    // the shader struct + tables must outlive init: copy them (tables follow the struct directly)
    const size_t tblBytes = (size_t)(code - st);
    uint8_t* copy = (uint8_t*)malloc(tblBytes); memcpy(copy, st, tblBytes);
    g_vs.hdr = (GnmVsShader*)copy;
    sceGnmVsRegsSetAddress(&g_vs.hdr->registers, gpu);
    g_vs.slots = sceGnmVsShaderInputUsageSlotTable(g_vs.hdr);
    g_vs.nslots = g_vs.hdr->common.numinputusageslots;
    {
        const GnmVertexExportSemantic* e = sceGnmVsShaderExportSemanticTable(g_vs.hdr);
        g_nVsExp = g_vs.hdr->numexportsemantics > 32 ? 32 : g_vs.hdr->numexportsemantics;
        memcpy(g_vsExp, e, g_nVsExp * sizeof(*e));
    }

    if (!ParseBlob(g_ui_psSb, sizeof(g_ui_psSb), &st, &code, &cbytes)) { OvLog("[GPU] ps blob not understood"); return false; }
    gpu = (uint8_t*)g_garlic.alloc(cbytes, 256); if (!gpu) return false;
    memcpy(gpu, code, cbytes);
    const size_t pBytes = (size_t)(code - st);
    copy = (uint8_t*)malloc(pBytes); memcpy(copy, st, pBytes);
    g_ps.hdr = (GnmPsShader*)copy;
    sceGnmPsRegsSetAddress(&g_ps.hdr->registers, gpu);
    g_ps.slots = sceGnmPsShaderInputUsageSlotTable(g_ps.hdr);
    g_ps.nslots = g_ps.hdr->common.numinputusageslots;
    {
        const GnmPixelInputSemantic* p = sceGnmPsShaderInputSemanticTable(g_ps.hdr);
        g_nPsSem = g_ps.hdr->numinputsemantics > 32 ? 32 : g_ps.hdr->numinputsemantics;
        memcpy(g_psSem, p, g_nPsSem * sizeof(*p));
    }
    for (uint32_t i = 0; i < g_vs.nslots; ++i) if (g_vs.slots[i].usagetype > GNM_SHINPUTUSAGE_IMM_VERTEXBUFFER) { OvLog("[GPU] vs slot %u usage 0x%x unsupported", i, g_vs.slots[i].usagetype); return false; }
    for (uint32_t i = 0; i < g_ps.nslots; ++i) if (g_ps.slots[i].usagetype > GNM_SHINPUTUSAGE_IMM_VERTEXBUFFER) { OvLog("[GPU] ps slot %u usage 0x%x unsupported", i, g_ps.slots[i].usagetype); return false; }
    return true;
}

// ---- resources ----------------------------------------------------------------------------------------------
GnmSampler g_sampler;
void InitSampler() {
    memset(&g_sampler, 0, sizeof(g_sampler));
    g_sampler.clampx = g_sampler.clampy = g_sampler.clampz = GNM_TEX_CLAMP_CLAMP_LAST_TEXEL;
    g_sampler.xymagfilter = GNM_FILTER_BILINEAR; g_sampler.xyminfilter = GNM_FILTER_BILINEAR;
    g_sampler.mipfilter = GNM_MIPFILTER_NONE;
    g_sampler.maxlod = 0xFFF;   // unused with no mips; harmless
}

GnmBuffer MakeBuffer(void* addr, uint32_t stride, uint32_t records, bool constant) {
    if (constant) return sceGnmCreateConstBuffer(addr, stride * records);
    GnmBuffer b; memset(&b, 0, sizeof(b));
    sceGnmBufSetBaseAddress(&b, addr);
    b.stride = stride; b.numrecords = records;
    b.dstselx = GNM_CHAN_X; b.dstsely = GNM_CHAN_Y; b.dstselz = GNM_CHAN_Z; b.dstselw = GNM_CHAN_W;
    b.dataformat = GNM_BUF_DATA_FORMAT_INVALID; b.numformat = GNM_BUF_NUM_FORMAT_UNORM;
    sceGnmBufSetMemoryType(&b, GNM_MEMORY_READONLY, false, false);
    return b;
}

GnmTexture g_fontTex; bool g_fontReady = false;
const int kMaxTex = 96;         // live cover textures (menu resets the pool above 72)
const int kMaxPermTex = 160;    // persistent: <=128 PNG-pack/disk entries + logos/QR/Discord/avatar
GnmTexture g_coverTex[kMaxTex]; int g_nCoverTex = 0;
GnmTexture g_permTexArr[kMaxPermTex]; int g_nPermTex = 0;
size_t g_texBase = 0;           // garlic offset where the texture region starts (after the fixed allocations)
size_t g_permUsed = 0;          // persistent bump pointer, grows up from g_texBase, never rewound
size_t g_coverLow = 0;          // lowest garlic offset carved for cover blocks; they grow down from the top
uint64_t g_nextTag = 0;         // EOP label tag of the next submitted overlay frame (monotonic)
uint64_t g_lastSubmittedTag = 0; // tag of the last frame Present() actually submitted: the cover-pool fence

// One cover allocation. FreeTexturePool() retires live blocks with the fence of the last submitted
// frame instead of rewinding garlic under frames still sampling it; a retired block is only reused
// (or handed back to the free middle) once every frame up to its fence has signalled its EOP label.
struct CoverBlock { size_t off; size_t bytes; uint64_t fence; bool live; };
const int kMaxCoverBlocks = 192;   // live (<= kMaxTex) + retired awaiting fence/reuse
CoverBlock g_coverBlocks[kMaxCoverBlocks]; int g_nCoverBlocks = 0;

bool FencePassed(uint64_t fence) {
    if (!fence) return true;
    for (int i = 0; i < kFrames; ++i) {
        const Frame& f = g_frame[i];
        // A slot whose tag moved past the fence was only reused after its old label signalled
        // (Present() waits for it), so only slots still holding a tag <= fence can be in flight.
        if (f.tag && f.tag <= fence && f.label && *f.label < f.tag) return false;
    }
    return true;
}
size_t GarlicUsed() { return g_coverLow ? g_permUsed + (g_garlic.size - g_coverLow) : g_permUsed; }   // fixed + persistent + carved cover blocks

// Hand bottom-most retired blocks whose fence passed back to the free middle, so a persistent
// load (or a cover too big for any single retired block) can use that space again.
void ReleaseCoverLow() {
    for (;;) {
        int hit = -1;
        for (int i = 0; i < g_nCoverBlocks; ++i)
            if (!g_coverBlocks[i].live && g_coverBlocks[i].off == g_coverLow && FencePassed(g_coverBlocks[i].fence)) { hit = i; break; }
        if (hit < 0) return;
        g_coverLow += g_coverBlocks[hit].bytes;
        g_coverBlocks[hit] = g_coverBlocks[--g_nCoverBlocks];
    }
}
uint8_t* AllocPersistent(size_t bytes, size_t align) {
    if (align < 256) align = 256;
    bytes = (bytes + 255) & ~(size_t)255;
    ReleaseCoverLow();
    const size_t p = (g_permUsed + align - 1) & ~(align - 1);
    if (!g_garlic.base || p > g_coverLow || bytes > g_coverLow - p) return nullptr;
    g_permUsed = p + bytes;
    return g_garlic.base + p;
}
// Returns the block index, or -1. Reuses the best-fitting retired block whose fence passed;
// otherwise carves a fresh block down from the top. Never overwrites in-flight cover memory:
// if neither is possible the caller gets nullptr and retries later (existing cooldown paths).
int AllocCover(size_t bytes, size_t align) {
    if (align < 256) align = 256;
    bytes = (bytes + 255) & ~(size_t)255;
    int best = -1;
    for (int i = 0; i < g_nCoverBlocks; ++i) {
        const CoverBlock& b = g_coverBlocks[i];
        if (!b.live && b.bytes >= bytes && (b.off & (align - 1)) == 0 && FencePassed(b.fence) && (best < 0 || b.bytes < g_coverBlocks[best].bytes)) best = i;
    }
    if (best >= 0) {
        CoverBlock& b = g_coverBlocks[best];
        if (b.bytes - bytes >= 16 * 1024 && g_nCoverBlocks < kMaxCoverBlocks)   // split the tail off for reuse
            g_coverBlocks[g_nCoverBlocks++] = { b.off + bytes, b.bytes - bytes, b.fence, false };
        else bytes = b.bytes;   // tail too small (or no block slot to split into): keep it with the block
        b.bytes = bytes; b.live = true; b.fence = 0;
        return best;
    }
    ReleaseCoverLow();
    if (!g_garlic.base || g_nCoverBlocks >= kMaxCoverBlocks || g_coverLow < g_permUsed || bytes > g_coverLow - g_permUsed) return -1;
    const size_t off = (g_coverLow - bytes) & ~(align - 1);   // padding, if any, stays inside the block
    if (off < g_permUsed) return -1;
    g_coverBlocks[g_nCoverBlocks] = { off, g_coverLow - off, 0, true };
    g_coverLow = off;
    return g_nCoverBlocks++;
}

// Create the T# and work out pitch/size/alignment without allocating, so each pool can place it itself.
bool TextureLayout(GnmTexture* t, int w, int h, uint32_t& pitchOut, size_t& bytesOut, size_t& alignOut) {
    GnmTextureCreateInfo ci; memset(&ci, 0, sizeof(ci));
    ci.format = GNM_FMT_R8G8B8A8_UNORM; ci.texturetype = GNM_TEXTURE_2D;
    // HW linear pitch granularity is 8 texels (PITCH_TILE_MAX unit); cropped PNG widths are arbitrary
    // NPOT, so pitch == width skews every row (garbled speedo icons, aligned gauge fine). Pad pitch to
    // 64 texels. OpenGNM's linear surface path IGNORES ci.pitch (expPitch = linearwidth), so the T#
    // pitch must be forced after CreateTexture; ci.pitch alone does nothing (build102 lesson).
    const uint32_t pw = (uint32_t)((w + 63) & ~63);
    ci.width = w; ci.height = h; ci.depth = 1; ci.pitch = pw;
    ci.nummiplevels = 1; ci.numslices = 1; ci.numfragments = 1;
    // LINEAR_GENERAL = plain row-major. LINEAR_ALIGNED gave gray/striped PNG textures on console.
    ci.tilemodehint = GNM_TM_DISPLAY_LINEAR_GENERAL; ci.mingpumode = GNM_GPU_BASE;
    if (sceGnmCreateTexture(t, &ci) != GNM_ERROR_OK) { OvLog("[GPU] CreateTexture %dx%d failed", w, h); return false; }
    sceGnmTexSetPitch(t, pw);     // width stays w (UV/clamp), pitch is the row stride
    uint64_t sz = 0; uint32_t al = 0;
    if (sceGnmTexCalcByteSize(&sz, &al, t) != GNM_ERROR_OK || !sz) { OvLog("[GPU] CalcByteSize failed"); return false; }
    const uint64_t need = (uint64_t)pw * (uint32_t)h * 4;   // CalcByteSize sizes for pitch==width
    if (sz < need) sz = need;
    const uint32_t pitch = sceGnmTexGetPitch(t);
    pitchOut = pitch; bytesOut = (size_t)sz;
    // LINEAR_GENERAL reports alignment 4, but sceGnmTexSetBaseAddress silently
    // REJECTS a base that is not 256-byte aligned, leaving baseaddress = 0.
    // Sampling that faults the GPU on first draw (menu-draw crash). Force 256.
    alignOut = al > 256 ? al : 256;
    return true;
}

bool UploadTexture(GnmTexture* t, const uint8_t* rgba, int w, int h, uint32_t pitch, uint8_t* mem, size_t bytes) {
    memset(mem, 0, bytes);   // pitch padding must not sample as garbage at the edges
    for (int y = 0; y < h; ++y) memcpy(mem + (size_t)y * pitch * 4, rgba + (size_t)y * w * 4, (size_t)w * 4);
    sceGnmFlushGarlic();          // WC garlic: CPU writes must be flushed before the GPU samples them,
                                  // otherwise textures uploaded mid-gameplay read stale/gray
    sceGnmTexSetBaseAddress(t, mem);
    sceGnmTexSetMemoryType(t, GNM_MEMORY_READONLY, false);
    if (sceGnmTexGetBaseAddress(t) != mem) {
        OvLog("[GPU] ERROR texture %dx%d base %p rejected, T# points at %p - not using it", w, h, mem, sceGnmTexGetBaseAddress(t));
        return false;
    }
    return true;
}

// Shared MakeTexture/MakeTexturePersistent/FontTexture body: slot is the caller's descriptor.
// On failure nothing is pinned: a persistent bump is rewound (the texture was never drawn, so no
// frame can sample it) and a cover block is retired with fence 0 (immediately reusable).
bool BuildTexture(GnmTexture* slot, const uint8_t* rgba, int w, int h, bool persistent) {
    uint32_t pitch = 0; size_t bytes = 0, align = 256;
    if (!TextureLayout(slot, w, h, pitch, bytes, align)) return false;
    if (persistent) {
        const size_t permBefore = g_permUsed;
        uint8_t* mem = AllocPersistent(bytes, align);
        if (!mem) { OvLog("[GPU] no GPU memory for a %dx%d persistent texture (perm %zu KB, cover carved %zu KB)", w, h, (g_permUsed - g_texBase)/1024, (g_garlic.size - g_coverLow)/1024); return false; }
        if (!UploadTexture(slot, rgba, w, h, pitch, mem, bytes)) { g_permUsed = permBefore; return false; }
        return true;
    }
    const int blk = AllocCover(bytes, align);
    if (blk < 0) { OvLog("[GPU] no GPU memory for a %dx%d cover texture (perm %zu KB, cover carved %zu KB, blocks %d)", w, h, (g_permUsed - g_texBase)/1024, (g_garlic.size - g_coverLow)/1024, g_nCoverBlocks); return false; }
    if (!UploadTexture(slot, rgba, w, h, pitch, g_garlic.base + g_coverBlocks[blk].off, bytes)) {
        g_coverBlocks[blk].live = false; g_coverBlocks[blk].fence = 0;
        return false;
    }
    return true;
}

// ---- display / render-target discovery (same as Vans FX) ----------------------------------------------------
void* g_disp[16] = {}; uint32_t g_vfmt = 0, g_vtiling = 0, g_w = 0, g_h = 0;
bool g_rtCached = false; uint32_t g_rtRegs[6];
bool g_ready = false, g_initTried = false, g_off = false;

bool FindRtRegs(const uint32_t* dcb, uint32_t dwords, uint32_t base256, uint32_t regs[6]) {
    // look for SET_CONTEXT_REG writes of CB_COLOR0_BASE.. (0x28C60 ..) whose base equals a display buffer
    for (uint32_t i = 0; i + 1 < dwords;) {
        const uint32_t hdr = dcb[i];
        if ((hdr >> 30) != 3u) { ++i; continue; }
        const uint32_t cnt = ((hdr >> 16) & 0x3FFFu) + 1u, op = (hdr >> 8) & 0xFFu;
        if (i + 1 + cnt > dwords) return false;
        if (op == 0x69 && cnt >= 2) {                       // SET_CONTEXT_REG
            const uint32_t reg = 0x28000u + dcb[i + 1] * 4u;
            if (reg == 0x28C60u && cnt >= 7 && dcb[i + 2] == base256) {   // CB_COLOR0_BASE, PITCH, SLICE, VIEW, INFO, ATTRIB
                for (int k = 0; k < 6; ++k) regs[k] = dcb[i + 2 + k];
                return true;
            }
        }
        i += 1u + cnt;
    }
    return false;
}
void LookForRegs(uint32_t count, void* const* dcb, const uint32_t* sizes) {
    if (g_rtCached || !dcb || !sizes) return;
    for (int d = (int)count - 1; d >= 0; --d)
        for (int b = 0; b < 16; ++b) {
            uint32_t regs[6];
            if (g_disp[b] && dcb[d] && sizes[d] && FindRtRegs((const uint32_t*)dcb[d], sizes[d] / 4, (uint32_t)((uintptr_t)g_disp[b] >> 8), regs)) {
                memcpy(g_rtRegs, regs, sizeof(regs)); g_rtCached = true;
                OvLog("[GPU] display RT regs: pitch 0x%x slice 0x%x info 0x%x attrib 0x%x (tile %u)", regs[1], regs[2], regs[4], regs[5], (regs[5] >> 4) & 0x1Fu);
                return;
            }
        }
}


// Display-buffer discovery for the missed-registration case (build79 fallback):
// assuming 1920x1080 alone is not enough - Present() also needs the actual buffer
// address (g_disp) and its RT regs, which only RegisterBuffers normally provides.
// The flip submission's own command buffers write CB_COLOR0 for the buffer being
// flipped, so scan them for the last 1080p-class 32bpp colour target. Require the
// same base on 2 flips of the same display index, and reject a base that also
// shows up for a different index (that would be a fixed intermediate target, not
// a rotating display buffer) - drawing into the wrong surface helps nobody.
bool ScanLastDisplayCandidate(uint32_t count, void* const* dcb, const uint32_t* sizes, uint32_t regsOut[6]) {
    bool found = false;
    if (!dcb || !sizes) return false;
    for (uint32_t d = 0; d < count; ++d) {
        if (!dcb[d] || !sizes[d]) continue;
        const uint32_t* buf = (const uint32_t*)dcb[d];
        const uint32_t dwords = sizes[d] / 4;
        for (uint32_t i = 0; i + 1 < dwords;) {
            const uint32_t hdr = buf[i];
            if ((hdr >> 30) != 3u) { ++i; continue; }
            const uint32_t cnt = ((hdr >> 16) & 0x3FFFu) + 1u, op = (hdr >> 8) & 0xFFu;
            if (i + 1 + cnt > dwords) break;
            if (op == 0x69 && cnt >= 7 && 0x28000u + buf[i + 1] * 4u == 0x28C60u) {
                const uint32_t* r = &buf[i + 2];   // BASE, PITCH, SLICE, VIEW, INFO, ATTRIB
                const uint32_t pitchTiles = (r[1] & 0x7FFu) + 1u;
                const uint32_t sliceTiles = (r[2] & 0x3FFFFFu) + 1u;
                const uint32_t fmt = (r[4] >> 2) & 0x1Fu;
                if (r[0] && pitchTiles * 8u >= 1920u && pitchTiles * 8u <= 2048u &&
                    sliceTiles % pitchTiles == 0 && sliceTiles / pitchTiles * 8u >= 1080u &&
                    sliceTiles / pitchTiles * 8u <= 1152u &&
                    (fmt == 0xA || fmt == 0x9 || fmt == 0x8) && (r[4] >> 31) == 0 && (r[3] & 0x7FFu) == 0) {
                    for (int k = 0; k < 6; ++k) regsOut[k] = r[k];
                    found = true;   // keep scanning: the last match is the final composite
                }
            }
            i += 1u + cnt;
        }
    }
    return found;
}
bool DiscoverDisplayBuffer(uint32_t idx, uint32_t count, void* const* dcb, const uint32_t* sizes) {
    static uint32_t s_cand[16] = {}; static uint32_t s_hits[16] = {}; static bool s_ambigLogged = false;
    uint32_t regs[6];
    if (!ScanLastDisplayCandidate(count, dcb, sizes, regs)) {
        static bool once = false;
        if (!once) { once = true; OvLog("[GPU] no 1080p colour target in flip submits - cannot discover display buffer"); }
        return false;
    }
    for (uint32_t b = 0; b < 16; ++b)
        if (b != idx && s_cand[b] == regs[0]) {
            if (!s_ambigLogged) { s_ambigLogged = true; OvLog("[GPU] flip colour target 0x%llx is same for idx %u and %u - intermediate, not display; not drawing into it", (unsigned long long)regs[0] << 8, b, idx); }
            return false;
        }
    if (s_cand[idx] != regs[0]) {
        s_cand[idx] = regs[0]; s_hits[idx] = 1;
        return false;
    }
    if (++s_hits[idx] < 2) return false;
    g_disp[idx] = (void*)(uintptr_t)((uint64_t)regs[0] << 8);
    memcpy(g_rtRegs, regs, sizeof(regs)); g_rtCached = true;
    return true;
}

bool Init() {
    if (g_ready) return true;
    // Retry with backoff: on a fresh sprx the first attempt can land while the game is still
    // loading (direct-memory alloc / shader setup fails) - that must not kill the overlay
    // for the whole session (native menu until restart). Prepare() calls us every flip.
    static uint32_t s_calls = 0, s_nextTry = 0, s_fails = 0;
    if (++s_calls < s_nextTry) return false;
    s_nextTry = s_calls + 300;   // ~5 s between attempts
    g_initTried = true;
    g_garlic.used = 0; g_onion.used = 0;   // arenas keep their mapping, restart allocation
    // No texture can exist before g_ready, so a retry starts both pools empty.
    g_nCoverTex = 0; g_nPermTex = 0; g_nCoverBlocks = 0; g_fontReady = false;
    g_texBase = 0; g_permUsed = 0; g_coverLow = 0; g_lastSubmittedTag = 0;
    if (!g_garlic.init(4u * 1024 * 1024 + kFrames * (kVtxBytes + kIdxBytes) + kTexPoolBytes, ORBIS_KERNEL_WC_GARLIC)) { ++s_fails; OvLog("[GPU] init attempt %u failed, retrying", s_fails); return false; }
    if (!g_onion.init(kFrames * (kDcbBytes + kCombinedBytes) + 256 * 1024, ORBIS_KERNEL_WB_ONION)) { ++s_fails; OvLog("[GPU] init attempt %u failed, retrying", s_fails); return false; }
    if (!LoadShaders()) { ++s_fails; OvLog("[GPU] init attempt %u failed, retrying", s_fails); return false; }
    InitSampler();
    for (int i = 0; i < kFrames; ++i) {
        Frame& f = g_frame[i];
        void* mem = g_onion.alloc(kDcbBytes, 256);
        f.combined = (uint8_t*)g_onion.alloc(kCombinedBytes, 256);
        f.label = (volatile uint64_t*)g_onion.alloc(8, 8);
        f.cb = (float*)g_garlic.alloc(256, 256);
        f.vtx = (uint8_t*)g_garlic.alloc(kVtxBytes, 256);
        f.idx = (uint8_t*)g_garlic.alloc(kIdxBytes, 256);
        if (!mem || !f.combined || !f.label || !f.cb || !f.vtx || !f.idx) { ++s_fails; OvLog("[GPU] init attempt %u failed, retrying", s_fails); return false; }
        f.dcb = sceGnmCmdInit(mem, kDcbBytes, nullptr, nullptr);
        *f.label = 0; f.tag = 0;
    }
    g_texBase = g_garlic.used;   // texture region: persistent grows up from here, covers carve down from the top
    g_permUsed = g_texBase;
    g_coverLow = g_garlic.size;
    g_ready = true;
    if (s_fails) OvLog("[GPU] init succeeded after %u failed attempt(s)", s_fails);
    return true;
}

void Bind(GnmCommandBuffer* d, GnmShaderStage st, const GnmInputUsageSlot* u, uint32_t n,
          const GnmTexture* tex, const GnmBuffer* buf, const GnmBuffer* cb, const GnmSampler* smp) {
    for (uint32_t i = 0; i < n; ++i) {
        if (u[i].usagetype == GNM_SHINPUTUSAGE_IMM_CONSTBUFFER) { if (cb) sceGnmDrawCmdSetVsharpUserData(d, st, u[i].startregister, cb); }
        else if (u[i].usagetype == GNM_SHINPUTUSAGE_IMM_SAMPLER) { if (smp) sceGnmDrawCmdSetSsharpUserData(d, st, u[i].startregister, smp); }
        else if (u[i].resourcetype) { if (tex) sceGnmDrawCmdSetTsharpUserData(d, st, u[i].startregister, tex); }
        else if (buf) sceGnmDrawCmdSetVsharpUserData(d, st, u[i].startregister, buf);
    }
}

// raw PM4: SET_CONTEXT_REG with a single value (used for the few registers OpenGNM has no wrapper for)
void SetCtx(GnmCommandBuffer* d, uint32_t reg, uint32_t val) {
    d->cmdptr[0] = PKT3(PKT3_SET_CONTEXT_REG, 1, 0);
    d->cmdptr[1] = (reg - SI_CONTEXT_REG_OFFSET) >> 2;
    d->cmdptr[2] = val;
    d->cmdptr += 3;
}

void RecordUi(Frame& f, GnmCommandBuffer* d, ImDrawData* dd) {
    const float cw = dd->DisplaySize.x > 0 ? dd->DisplaySize.x : (float)g_w, ch = dd->DisplaySize.y > 0 ? dd->DisplaySize.y : (float)g_h;
    const float sx = (float)g_w / cw, sy = (float)g_h / ch;
    float* xf = f.cb;
    xf[0] = 2.0f / cw; xf[1] = 2.0f / ch; xf[2] = 0; xf[3] = 0;
    GnmBuffer cb = MakeBuffer(xf, 16, 1, true);

    GnmBlendControl bc; memset(&bc, 0, sizeof(bc));
    bc.blendenabled = true; bc.colorfunc = GNM_COMB_DST_PLUS_SRC; bc.colorsrcmult = GNM_BLEND_SRC_ALPHA; bc.colordstmult = GNM_BLEND_ONE_MINUS_SRC_ALPHA;
    bc.separatealphaenable = true; bc.alphafunc = GNM_COMB_DST_PLUS_SRC; bc.alphasrcmult = GNM_BLEND_ONE; bc.alphadstmult = GNM_BLEND_ONE_MINUS_SRC_ALPHA;
    sceGnmDrawCmdSetBlendControl(d, 0, &bc);
    sceGnmDrawCmdSetVsShader(d, &g_vs.hdr->registers, 0);
    sceGnmDrawCmdSetPsShader(d, &g_ps.hdr->registers);
    if (g_nPsSem) sceGnmDrawCmdSetPsInputUsage(d, g_vsExp, g_nVsExp, g_psSem, g_nPsSem);
    sceGnmDrawCmdSetIndexSize(d, sizeof(ImDrawIdx) == 2 ? GNM_INDEX_16 : GNM_INDEX_32, GNM_POLICY_LRU);
    SetCtx(d, R_028408_VGT_INDX_OFFSET, 0);

    uint8_t* vw = f.vtx; uint8_t* iw = f.idx;
    for (int n = 0; n < dd->CmdListsCount; ++n) {
        const ImDrawList* cl = dd->CmdLists[n];
        const size_t vb = (size_t)cl->VtxBuffer.Size * sizeof(ImDrawVert), ib = (size_t)cl->IdxBuffer.Size * sizeof(ImDrawIdx);
        if (vw + vb > f.vtx + kVtxBytes || iw + ib > f.idx + kIdxBytes) break;
        memcpy(vw, cl->VtxBuffer.Data, vb); memcpy(iw, cl->IdxBuffer.Data, ib);
        GnmBuffer verts = MakeBuffer(vw, sizeof(ImDrawVert), (uint32_t)cl->VtxBuffer.Size, false);
        Bind(d, GNM_STAGE_VS, g_vs.slots, g_vs.nslots, nullptr, &verts, &cb, nullptr);
        for (int c = 0; c < cl->CmdBuffer.Size; ++c) {
            const ImDrawCmd& dc = cl->CmdBuffer[c];
            if (dc.UserCallback) continue;
            int x0 = (int)(dc.ClipRect.x * sx), y0 = (int)(dc.ClipRect.y * sy);
            int x1 = (int)(dc.ClipRect.z * sx + 0.999f), y1 = (int)(dc.ClipRect.w * sy + 0.999f);
            if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
            if (x1 > (int)g_w) x1 = (int)g_w; if (y1 > (int)g_h) y1 = (int)g_h;
            if (x1 <= x0 || y1 <= y0) continue;
            const GnmTexture* t = (const GnmTexture*)(uintptr_t)dc.GetTexID();
            Bind(d, GNM_STAGE_PS, g_ps.slots, g_ps.nslots, t ? t : &g_fontTex, nullptr, nullptr, &g_sampler);
            sceGnmDrawCmdSetScreenScissor(d, x0, y0, x1, y1);
            sceGnmDrawCmdDrawIndex(d, dc.ElemCount, iw + dc.IdxOffset * sizeof(ImDrawIdx));
        }
        vw += (vb + 255) & ~(size_t)255;
        iw += (ib + 255) & ~(size_t)255;
    }
}

uint32_t g_oddFlips = 0, g_okFlips = 0;

}  // namespace

namespace OvGnm {

void RegisterBuffers(int start, void* const* addrs, int num, const uint32_t* attr) {
    for (int i = 0; i < num && start + i < 16; ++i) g_disp[start + i] = addrs[i];
    if (attr) { g_vfmt = attr[0]; g_vtiling = attr[1]; g_w = attr[3]; g_h = attr[4]; }
}
void ObserveSubmit(uint32_t count, void* const* dcb, const uint32_t* sizes) {
    if (g_rtCached) return;
    LookForRegs(count, dcb, sizes);   // no attempt cap: loading screens can burn thousands of submits
}
void DisplaySize(uint32_t& w, uint32_t& h) { w = g_w; h = g_h; }
bool Ready() { return g_ready; }
void Prepare() {          // called on every flip: sets everything up once the display is known (needed before the first menu frame)
    if (!g_w || !g_h) {
        // Plugin can load after the game already registered its display buffers,
        // so RegisterBuffers never fires and g_w/g_h stay 0 forever (native menu,
        // no status pill). After ~2 s of flips assume 1080p; Present() then
        // discovers the real buffer address + RT regs from the flip submits.
        static uint32_t s_flipsNoDisplay = 0;
        if (++s_flipsNoDisplay == 120) {
            g_w = 1920; g_h = 1080;
            OvLog("[GPU] display buffers never seen - assuming 1920x1080");
        }
    }
    if (!g_ready && g_w && g_h && !g_off) Init();   // retries internally with backoff, never gives up
}
const char* Status() {
    if (g_off) return "drawing is off in this game";
    if (!g_w || !g_h) return "display not detected yet";
    if (!g_ready) return "still starting up";
    return nullptr;
}

void* FontTexture() {
    if (g_fontReady) return &g_fontTex;
    if (!g_ready) return nullptr;
    unsigned char* px = nullptr; int w = 0, h = 0;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&px, &w, &h);
    if (!px || w <= 0 || h <= 0) return nullptr;
    // Persistent pool: building the atlas after covers exist no longer pins their memory.
    if (!BuildTexture(&g_fontTex, px, w, h, true)) return nullptr;
    g_fontReady = true;
    return &g_fontTex;
}

int CoverTextureCount() { return g_nCoverTex; }   // live covers only; retired blocks are not counted
void* MakeTexture(const uint8_t* rgba, int w, int h) {
    if (!g_ready || g_nCoverTex >= kMaxTex || !rgba || w <= 0 || h <= 0) {
        static int lastWhy = -1;
        const int why = !g_ready ? 0 : (g_nCoverTex >= kMaxTex ? 1 : 2);
        if (why != lastWhy) { lastWhy = why; OvLog("[GPU] MakeTexture refused why %d ready %d cover %d/%d perm %d garlic %zu/%zu KB", why, (int)g_ready, g_nCoverTex, kMaxTex, g_nPermTex, GarlicUsed() / 1024, g_garlic.size / 1024); }
        return nullptr;
    }
    if (!BuildTexture(&g_coverTex[g_nCoverTex], rgba, w, h, false)) return nullptr;
    return &g_coverTex[g_nCoverTex++];
}
void* MakeTexturePersistent(const uint8_t* rgba, int w, int h) {
    // Own descriptor pool + bump region: never touches cover slots, count or memory,
    // whatever order persistent and cover textures load in.
    if (!g_ready || g_nPermTex >= kMaxPermTex || !rgba || w <= 0 || h <= 0) {
        OvLog("[GPU] MakeTexturePersistent refused ready %d perm %d/%d cover %d garlic %zu/%zu KB", (int)g_ready, g_nPermTex, kMaxPermTex, g_nCoverTex, GarlicUsed() / 1024, g_garlic.size / 1024);
        return nullptr;
    }
    if (!BuildTexture(&g_permTexArr[g_nPermTex], rgba, w, h, true)) return nullptr;
    return &g_permTexArr[g_nPermTex++];
}
void FreeTexturePool() {
    // Retire, don't rewind: frames already submitted may still be sampling this garlic.
    // Blocks become reusable only after the fence (last submitted frame) signals; until
    // then AllocCover() carves fresh space or fails and the caller retries. Descriptor
    // slots are safe to reuse at once - RecordUi() copies the T# into the command buffer.
    // Safe to call with the menu/player still open (high-water reset), not just when hidden.
    if (!g_nCoverTex) return;
    size_t retired = 0;
    for (int i = 0; i < g_nCoverBlocks; ++i)
        if (g_coverBlocks[i].live) { g_coverBlocks[i].live = false; g_coverBlocks[i].fence = g_lastSubmittedTag; retired += g_coverBlocks[i].bytes; }
    g_nCoverTex = 0;
}

int Present(const OvFlipArgs& fa, ImDrawData* ui) {
    if (g_off || !ui || ui->CmdListsCount == 0) return -1;
    if (fa.count < 1 || fa.count > 16 || fa.dispIdx >= 16 || !g_w || !g_h) return -1;
    if (!g_disp[fa.dispIdx] && !DiscoverDisplayBuffer(fa.dispIdx, fa.count, fa.dcb, fa.dcbSizes)) return -1;
    if (!Init()) return -1;   // still starting up / retrying - native menu shows meanwhile
    if (!FontTexture()) return -1;
    void* target = g_disp[fa.dispIdx];
    static uint32_t s_ring = 0;
    Frame& f = g_frame[s_ring % kFrames];
    static uint32_t s_skipBusy = 0, s_skipOther = 0, s_drawn = 0, s_cnt = 0;
    if (f.tag && *f.label != f.tag) {                 // our previous frame in this slot may still be running on the GPU: wait a little
        for (int i = 0; i < 3000 && *f.label != f.tag; ++i) sceKernelUsleep(10);   // up to ~30 ms; with a 12-deep ring this should never trigger
        if (*f.label != f.tag) { ++s_skipBusy; return -1; }
    }

    LookForRegs(fa.count, fa.dcb, fa.dcbSizes);
    if (!g_rtCached) { static bool once = false; if (!once) { once = true; OvLog("[GPU] no display RT regs seen yet - menu waits"); } return -1; }
    uint32_t regs[6]; memcpy(regs, g_rtRegs, sizeof(regs));
    regs[0] = (uint32_t)((uintptr_t)target >> 8);
    regs[4] &= ~(7u << 8);
    const uint32_t fmt = (regs[4] >> 2) & 0x1Fu;
    if (fmt != 0xA && fmt != 0x9 && fmt != 0x8) { g_off = true; OvLog("[GPU] display format %u is not 32bpp - overlay off", fmt); return -1; }
    if ((regs[4] >> 31) != 0) { g_off = true; OvLog("[GPU] Pro-mode display layout - overlay off"); return -1; }

    GnmRenderTarget rt; memset(&rt, 0, sizeof(rt));
    rt.base_base256b = regs[0]; rt.pitch.asuint = regs[1]; rt.slice.asuint = regs[2]; rt.view.asuint = regs[3];
    rt.info.asuint = regs[4]; rt.attrib.asuint = regs[5];
    rt.size.width = (uint16_t)g_w; rt.size.height = (uint16_t)g_h;

    GnmCommandBuffer* d = &f.dcb;
    sceGnmCmdReset(d);
    sceGnmDrawCmdInitDefaultHardwareState(d);
    sceGnmDrawCmdSetRenderTarget(d, 0, &rt);
    sceGnmDrawCmdSetRenderTargetMask(d, 0xF);
    { GnmDepthStencilControl ds; memset(&ds, 0, sizeof(ds)); sceGnmDrawCmdSetDepthStencilControl(d, &ds); }
    { GnmPrimitiveSetup ps; memset(&ps, 0, sizeof(ps)); ps.cullmode = GNM_CULL_NONE; ps.frontface = GNM_FACE_CCW; ps.frontmode = GNM_FILL_SOLID; ps.backmode = GNM_FILL_SOLID; sceGnmDrawCmdSetPrimitiveSetup(d, &ps); }
    { GnmSetViewportInfo vp; vp.dmin = 0; vp.dmax = 1; vp.scale[0] = g_w * 0.5f; vp.scale[1] = -(float)g_h * 0.5f; vp.scale[2] = 0.5f;
      vp.offset[0] = g_w * 0.5f; vp.offset[1] = g_h * 0.5f; vp.offset[2] = 0.5f; sceGnmDrawCmdSetViewport(d, 0, &vp); }
    sceGnmDrawCmdSetScreenScissor(d, 0, 0, (int32_t)g_w, (int32_t)g_h);
    SetCtx(d, R_028B54_VGT_SHADER_STAGES_EN, 0);     // VS + PS only (Sony: setActiveShaderStages(kActiveShaderStagesVsPs))
    sceGnmDrawCmdSetPrimitiveType(d, GNM_PT_TRILIST);
    sceGnmDrawCmdSetNumInstances(d, 1);
    RecordUi(f, d, ui);

    const uint64_t tag = ++g_nextTag;   // EOP fence tag; FreeTexturePool() retires covers against the last submitted one
    sceGnmDrawCmdEventWriteEop(d, GNM_FLUSH_AND_INV_CB_DATA_TS, (uint64_t)(uintptr_t)f.label, GNM_DATA_SEL_SEND_DATA64, tag);
    const uint32_t ourSz = (uint32_t)((uint8_t*)d->cmdptr - (uint8_t*)d->beginptr);

    // splice: find the game's prepareFlip packet (NOP, header 0xC03E1000 = 256 B) in the tail of the last command buffer
    const uint8_t* last = (const uint8_t*)fa.dcb[fa.count - 1];
    const uint32_t lastSz = fa.dcbSizes[fa.count - 1];
    uint32_t fin = 0; bool found = false;
    const uint32_t kFlipHdr = 0xC03E1000u, kFlipBytes = 256;
    const uint32_t lowest = lastSz > 16384u ? lastSz - 16384u : 0u;
    if (lastSz >= kFlipBytes && (lastSz & 3u) == 0)
        for (uint32_t pos = lastSz - kFlipBytes; ; pos -= 4u) {
            if (*(const uint32_t*)(last + pos) == kFlipHdr) { fin = pos; found = true; break; }
            if (pos < lowest + 4u || pos < 4u) break;
        }
    if (!found) {
        ++g_oddFlips;
        static int logged = 0;
        if (logged < 4) { ++logged; OvLog("[FLIP] odd flip: no prepareFlip packet in the last %u B of %u B (count %u)", 16384u, lastSz, fa.count);
            char hex[300]; int n = 0; for (uint32_t o = lastSz > 48 ? lastSz - 48 : 0; o + 4 <= lastSz && n < 280; o += 4) n += snprintf(hex + n, sizeof(hex) - n, "%08x ", *(const uint32_t*)(last + o));
            OvLog("[FLIP]   last dwords: %s", hex); }
        return -1;
    }
    const uint32_t tailLen = lastSz - fin, total = fin + ourSz + tailLen;
    if (total > kCombinedBytes) return -1;
    memcpy(f.combined, last, fin);
    memcpy(f.combined + fin, d->beginptr, ourSz);
    memcpy(f.combined + fin + ourSz, last + fin, tailLen);

    void* dcbs[16]; uint32_t dsz[16]; void* ccbs[16] = {}; uint32_t csz[16] = {};
    memcpy(dcbs, fa.dcb, fa.count * sizeof(void*)); memcpy(dsz, fa.dcbSizes, fa.count * sizeof(uint32_t));
    if (fa.ccb) memcpy(ccbs, fa.ccb, fa.count * sizeof(void*));
    if (fa.ccbSizes) memcpy(csz, fa.ccbSizes, fa.count * sizeof(uint32_t));
    dcbs[fa.count - 1] = f.combined; dsz[fa.count - 1] = total;

    typedef int (*FlipFn)(uint32_t, void**, uint32_t*, void**, uint32_t*, uint32_t, uint32_t, uint32_t, int64_t);
    typedef int (*FlipWLFn)(uint64_t, uint32_t, void**, uint32_t*, void**, uint32_t*, uint32_t, uint32_t, uint32_t, int64_t);
    const int r = fa.wlFn ? ((FlipWLFn)fa.wlFn)(fa.workload, fa.count, dcbs, dsz, ccbs, csz, fa.voHandle, fa.dispIdx, fa.flipMode, fa.flipArg)
                          : ((FlipFn)fa.flipFn)(fa.count, dcbs, dsz, ccbs, csz, fa.voHandle, fa.dispIdx, fa.flipMode, fa.flipArg);
    if (r != 0) return -1;
    ++g_okFlips; ++s_drawn; f.tag = tag; g_lastSubmittedTag = tag; ++s_ring;
    return 0;
}

}  // namespace OvGnm
