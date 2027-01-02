// Solace menu presentation and input layer.
// Renderer/GNM integration remains the known-good VansOverlay baseline.
#include "ov.h"
#include "ov_pad.h"
#include "menu_icons.h"
#include "logo_asset.h"
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include "../third_party/imgui/imgui.h"
#include <orbis/libkernel.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

extern "C" const unsigned char ov_font_noto[], ov_font_noto_end[];
__asm__(".section .rodata\n.balign 16\n.global ov_font_noto\n.hidden ov_font_noto\nov_font_noto:\n"
        ".incbin \"third_party/fonts/NotoSans-Regular.ttf\"\n"
        ".global ov_font_noto_end\n.hidden ov_font_noto_end\nov_font_noto_end:\n");

namespace {
enum { PAGE_HOME, PAGE_SELF, PAGE_ONLINE, PAGE_VEHICLE, PAGE_WEAPON, PAGE_WORLD, PAGE_SETTINGS, PAGE_COUNT };
static const char* kPages[PAGE_COUNT] = { "GENERAL", "SELF", "ONLINE", "VEHICLE", "WEAPON", "WORLD", "SETTINGS" };
static const char* kTabLabels[PAGE_COUNT] = { "GEN", "SELF", "ONLINE", "VEH", "WEAP", "WORLD", "UI" };
static const char* kRailNames[13] = { "Player", "Players", "Network", "Add Ped", "Vehicle", "Weapon", "Money", "Help", "Protection", "World", "Settings", "Console", "Add-ons" };
// Quick rail shortcuts map onto the seven implemented top-level pages.
static const int kRailPage[13] = { 1, 2, 2, 1, 3, 4, 2, 6, 1, 5, 6, 6, 6 };
static const char* kLabels[PAGE_COUNT][12] = {
 { "Welcome panel", "Show player card", "Compact layout", "Show status hints", "Accent animation", "Notification duration", "Reset layout", "UI scale", "Show FPS", "Show controller hints", "Reduce motion", "Save interface" },
 { "Player information", "Show name", "Show rank", "Show session", "Movement section", "Appearance section", "Utility section", "Show coordinates", "Player card", "Highlight active page", "Compact labels", "Reset page" },
 { "Session information", "Show session card", "Player list panel", "Sort players", "Join section", "Report section", "Network section", "Show player count", "Compact player rows", "Highlight friends", "Show session hints", "Refresh display" },
 { "Vehicle information", "Show vehicle card", "Vehicle list panel", "Sort vehicles", "Handling section", "Appearance section", "Garage section", "Show vehicle name", "Compact vehicle rows", "Highlight current", "Show vehicle hints", "Refresh display" },
 { "Weapon information", "Show weapon card", "Weapon list panel", "Sort weapons", "Loadout section", "Effects section", "Utility section", "Show weapon name", "Compact weapon rows", "Highlight current", "Show weapon hints", "Refresh display" },
 { "World information", "Show world card", "Time section", "Weather section", "Environment section", "Map section", "World tools", "Show location", "Compact world rows", "Highlight current", "Show world hints", "Refresh display" },
 { "Interface theme", "Monochrome palette", "Animated transitions", "Custom notifications", "Controller navigation", "Show sidebar", "Show top tabs", "Scale", "Show FPS counter", "Show status bar", "Reduce motion", "Save configuration" }
};
static bool g_values[PAGE_COUNT][12] = {};
static float g_toggleAnim[PAGE_COUNT][12] = {};
static float g_sliders[PAGE_COUNT][12] = {};
static int g_selectors[PAGE_COUNT][12] = {};
static void* g_solaceLogoTexture = nullptr;
static bool g_solaceLogoAttempted = false;
static bool DecodeLogoBase64(uint8_t* output, size_t capacity, size_t& written) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int value = 0, bits = -8;
    written = 0;
    for (const char* p = kSolaceLogoPngBase64; *p; ++p) {
        if (*p == '=') break;
        const char* found = strchr(alphabet, *p);
        if (!found) continue;
        value = (value << 6) | (int)(found - alphabet);
        bits += 6;
        if (bits >= 0) {
            if (written >= capacity) return false;
            output[written++] = (uint8_t)((value >> bits) & 0xFF);
            bits -= 8;
        }
    }
    return written > 8;
}
static bool EnsureSolaceFolders() {
    static const char* const dirs[] = {
        "/data/Solace", "/data/Solace/Configs", "/data/Solace/Outfits",
        "/data/Solace/Vehicles", "/data/Solace/Locations", "/data/Solace/Favorites",
        "/data/Solace/Themes", "/data/Solace/Images", "/data/Solace/Scripts",
        "/data/Solace/Logs"
    };
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); ++i)
        sceKernelMkdir(dirs[i], 0777);
    OvLog("[SOLACE] storage folders checked");
    return true;
}
static bool WriteSolaceLogoFile(const char* path) {
    static uint8_t pngData[(sizeof(kSolaceLogoPngBase64) * 3) / 4 + 4];
    size_t pngSize = 0;
    if (!DecodeLogoBase64(pngData, sizeof(pngData), pngSize)) {
        OvLog("[SOLACE] notification icon decode failed");
        return false;
    }
    int fd = sceKernelOpen(path, 0x601, 0777);
    if (fd < 0) {
        OvLog("[SOLACE] notification icon open failed: %d", fd);
        return false;
    }
    size_t written = 0;
    while (written < pngSize) {
        const int n = (int)sceKernelWrite(fd, pngData + written, (int)(pngSize - written));
        if (n <= 0) break;
        written += (size_t)n;
    }
    sceKernelClose(fd);
    const bool ready = written == pngSize;
    OvLog("[SOLACE] logo file %s: %s (%u bytes)", ready ? "ready" : "write incomplete", path, (unsigned)written);
    return ready;
}
static bool VerifyNotificationPngFile(const char* path) {
    uint8_t header[24] = {};
    const int fd = sceKernelOpen(path, 0, 0);
    if (fd < 0) {
        OvLog("[SOLACE] notification icon readback open failed: %d (%s)", fd, path);
        return false;
    }
    const int count = (int)sceKernelRead(fd, header, sizeof(header));
    sceKernelClose(fd);
    static const uint8_t pngSignature[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    bool signatureOk = count == (int)sizeof(header);
    for (int i = 0; signatureOk && i < 8; ++i)
        signatureOk = header[i] == pngSignature[i];
    if (!signatureOk) {
        OvLog("[SOLACE] notification icon readback invalid: %s (read %d bytes)", path, count);
        return false;
    }
    const unsigned width = ((unsigned)header[16] << 24) | ((unsigned)header[17] << 16) |
                           ((unsigned)header[18] << 8) | (unsigned)header[19];
    const unsigned height = ((unsigned)header[20] << 24) | ((unsigned)header[21] << 16) |
                            ((unsigned)header[22] << 8) | (unsigned)header[23];
    OvLog("[SOLACE] notification PNG verified: %s (%ux%u)", path, width, height);
    return width > 0 && height > 0;
}
static bool EnsureNotificationIconFile() {
    static bool attempted = false;
    static bool notificationIconReady = false;
    if (attempted) return notificationIconReady;
    attempted = true;

    // Use the Solace image path that verified successfully on-console.
    // The alternate /user/data location fails to open on this PS4 environment.
    const char* const notificationPath = "/data/Solace/Images/Solace_icon.png";
    const bool written = WriteSolaceLogoFile(notificationPath);
    notificationIconReady = written && VerifyNotificationPngFile(notificationPath);

    OvLog("[SOLACE] notification icon status: /data/Solace=%s",
          notificationIconReady ? "verified" : "failed");
    return notificationIconReady;
}
static void EnsureSolaceLogoTexture() {
    if (g_solaceLogoAttempted) return;
    g_solaceLogoAttempted = true;
    static uint8_t pngData[(sizeof(kSolaceLogoPngBase64) * 3) / 4 + 4];
    size_t pngSize = 0;
    if (!DecodeLogoBase64(pngData, sizeof(pngData), pngSize)) {
        OvLog("[SOLACE] logo base64 decode failed");
        return;
    }
    int width = 0, height = 0, channels = 0;
    unsigned char* rgba = stbi_load_from_memory(pngData, (int)pngSize, &width, &height, &channels, 4);
    if (!rgba || width <= 0 || height <= 0) {
        OvLog("[SOLACE] logo PNG decode failed");
        if (rgba) stbi_image_free(rgba);
        return;
    }
    g_solaceLogoTexture = OvGnm::MakeTexturePersistent(rgba, width, height);
    stbi_image_free(rgba);
    if (!g_solaceLogoTexture) OvLog("[SOLACE] logo GPU texture upload failed");
    else OvLog("[SOLACE] logo texture ready %dx%d", width, height);
}
static void DrawSolaceLogo(ImDrawList* dl, ImVec2 min, ImVec2 max, int alpha) {
    if (!g_solaceLogoTexture) return;
    dl->AddImage((ImTextureID)(intptr_t)g_solaceLogoTexture, min, max,
        ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32(255,255,255,alpha));
}
static bool g_open = false;
static int g_page = PAGE_HOME;
static int g_sel = 0;
static int g_submenu = -1;
static int g_submenuDraw = -1;
static int g_subSel = 0;
static const int kSubItemCount = 6; // Legacy animation storage; the new menu tree uses dynamic page counts.
static const char* kSubLabels[kSubItemCount] = { "Example toggle", "Display indicator", "Show notification", "Effect intensity", "Advanced option", "Overlay opacity" };
static bool g_subValues[12][kSubItemCount] = {};
static float g_subToggleAnim[12][kSubItemCount] = {};
static float g_subSliders[12][kSubItemCount] = { {0,0,0,0.50f,0,0.75f} };
static float g_subSliderAnim[12][kSubItemCount] = { {0,0,0,0.50f,0,0.75f} };
static int g_menuDepth = 0;
static int g_levelSel[3] = {};
static float g_levelScroll[3] = {};
static float g_levelSelectionVisual[3] = {};
static bool g_levelValues[3][64] = {};
static float g_levelSliders[3][64] = {};
static int g_railSel = 0;
static bool g_railFocus = false;
static bool g_dragMode = false;
static bool g_dragTouching = false;
static bool g_touchClickPending = false;
static uint64_t g_touchClickAt = 0;
static uint16_t g_lastTouchX = 0, g_lastTouchY = 0;
static float g_menuX = 0.0f, g_menuY = 0.0f;
static bool g_menuPositioned = false;
static uint32_t g_screenW = 1920, g_screenH = 1080;
static int g_lastSel[PAGE_COUNT] = {};
static uint32_t g_navHeldButton = 0;
static uint64_t g_navNextAt = 0;
static uint64_t g_navHeldAt = 0;
static float g_fps = 0.0f;
static uint32_t g_prevButtons = 0;
static uint64_t g_circleDownAt = 0;
static bool g_circleTracking = false;
static bool g_circleLongFired = false;
static float g_openAnim = 0.0f;
// Smooth selection highlight position; kept independent from input and rendering setup.
static float g_selectionVisual = 3.0f;
static int g_selectionTarget = 3;
static char g_toasts[5][160] = {};
static uint64_t g_toastTimes[5] = {};
static uint64_t g_toastForcedFadeAt = 0;
static int g_toastCount = 0;
static float g_toastYVisual[5] = {};
static bool g_toastYInitialized[5] = {};
static volatile int g_toastLock = 0;
static const char* kChoices[] = { "Default", "Compact", "Expanded" };
static ImU32 C(int r,int g,int b,int a=255);
static void FitLabel(char* out,size_t capacity,const char* source,float maxWidth);
static ImU32 Accent(int alpha=255);
static const char* ThemeName();
static const char* ItemHint(int page,int item);
static bool g_favorites[PAGE_COUNT][12] = {};
static int g_recentPage[8] = {}, g_recentItem[8] = {}, g_recentCount = 0;
static int g_viewMode = 0; // 0 normal, 1 favorites, 2 recent, 3 search
static int g_viewPage[PAGE_COUNT*12], g_viewItem[PAGE_COUNT*12], g_viewCount = 0;
static char g_search[32] = {};
static bool g_searchKeyboard = false;
static int g_keyboardSel = 0;
static float g_pageAnim = 1.0f;
static float g_subAnim = 0.0f;
static float g_subRootAnim = 0.0f;
static uint64_t g_subTransitionAt = 0;
static float g_subSelectionVisual = 0.0f;
static float g_viewScroll = 0.0f;
static float g_subScroll = 0.0f;
static int g_configSlot = 0;
static float g_toastDuration = 3.2f;
static uint64_t g_optionsDownAt = 0;
static bool g_optionsTracking = false, g_optionsLongFired = false;
static char g_toastQueue[6][160] = {};
static int g_toastHead = 0, g_toastTail = 0;
struct SolaceConfig {
    char magic[8];
    uint32_t version;
    bool values[PAGE_COUNT][12];
    float sliders[PAGE_COUNT][12];
    int selectors[PAGE_COUNT][12];
    bool favorites[PAGE_COUNT][12];
    int lastSel[PAGE_COUNT];
    int page;
    int profileSlot;
};
static void SaveConfig() {
    SolaceConfig cfg = {};
    memcpy(cfg.magic, "SolaceQ2", 7);
    cfg.version = 2;
    memcpy(cfg.values, g_values, sizeof(g_values));
    memcpy(cfg.sliders, g_sliders, sizeof(g_sliders));
    memcpy(cfg.selectors, g_selectors, sizeof(g_selectors));
    memcpy(cfg.favorites, g_favorites, sizeof(g_favorites));
    memcpy(cfg.lastSel, g_lastSel, sizeof(g_lastSel));
    cfg.page = g_page;
    cfg.profileSlot = g_configSlot;
    char configPath[80]; snprintf(configPath,sizeof(configPath),"/data/Solace/Configs/Solace_%d.cfg",g_configSlot+1);
    int fd = sceKernelOpen(configPath, 0x601, 0777);
    if (fd < 0) { OvNotify("Could not save Solace config"); return; }
    int written=0;
    while(written<(int)sizeof(cfg)) {
        const int n=(int)sceKernelWrite(fd,((const char*)&cfg)+written,(int)sizeof(cfg)-written);
        if(n<=0) break;
        written+=n;
    }
    sceKernelClose(fd);
    OvNotify(written == (int)sizeof(cfg) ? "Solace config saved" : "Config save incomplete");
}
static void LoadConfig(bool quiet=false) {
    SolaceConfig cfg = {};
    char configPath[64]; snprintf(configPath,sizeof(configPath),"/data/Solace/Solace_%d.cfg",g_configSlot+1);
    int fd = sceKernelOpen(configPath, 0, 0);
    if (fd < 0) {
        // Compatibility with the first Solace storage build.
        char previousPath[64]; snprintf(previousPath,sizeof(previousPath),"/data/Solace/Solace_%d.cfg",g_configSlot+1);
        fd = sceKernelOpen(previousPath, 0, 0);
    }
    if (fd < 0) {
        // Compatibility with older Solace profile files.
        char legacyPath[40]; snprintf(legacyPath,sizeof(legacyPath),"/data/Solace_%d.cfg",g_configSlot+1);
        fd = sceKernelOpen(legacyPath, 0, 0);
    }
    if (fd < 0) { if(!quiet) OvNotify("No saved Solace config found"); return; }
    const int n = (int)sceKernelRead(fd, &cfg, sizeof(cfg));
    sceKernelClose(fd);
    if (n != (int)sizeof(cfg) || memcmp(cfg.magic, "SolaceQ2", 7) || cfg.version != 2) {
        OvNotify("Saved config is invalid"); return;
    }
    memcpy(g_values, cfg.values, sizeof(g_values));
    memcpy(g_sliders, cfg.sliders, sizeof(g_sliders));
    memcpy(g_selectors, cfg.selectors, sizeof(g_selectors));
    memcpy(g_favorites, cfg.favorites, sizeof(g_favorites));
    memcpy(g_lastSel, cfg.lastSel, sizeof(g_lastSel));
    for(int p=0;p<PAGE_COUNT;p++) { if(g_lastSel[p]<0||g_lastSel[p]>=12) g_lastSel[p]=0; for(int i=0;i<12;i++) { if(g_sliders[p][i]<0.0f) g_sliders[p][i]=0.0f; if(g_sliders[p][i]>1.0f) g_sliders[p][i]=1.0f; const int maxChoice=(p==PAGE_SETTINGS&&i==1)?1:3; if(g_selectors[p][i]<0||g_selectors[p][i]>=maxChoice) g_selectors[p][i]=0; } }
    if(cfg.profileSlot>=0&&cfg.profileSlot<3) g_configSlot=cfg.profileSlot;
    if (cfg.page >= 0 && cfg.page < PAGE_COUNT) g_page = cfg.page;
    g_sel = g_lastSel[g_page];
    OvNotify("Solace config loaded");
}
static void RecordRecent(int page, int item) {
    for (int i=0;i<g_recentCount;i++) if (g_recentPage[i]==page && g_recentItem[i]==item) {
        for (int j=i;j>0;j--) { g_recentPage[j]=g_recentPage[j-1]; g_recentItem[j]=g_recentItem[j-1]; }
        g_recentPage[0]=page; g_recentItem[0]=item; return;
    }
    const int n=g_recentCount<8?g_recentCount++:7;
    for(int i=n;i>0;i--) { g_recentPage[i]=g_recentPage[i-1]; g_recentItem[i]=g_recentItem[i-1]; }
    g_recentPage[0]=page; g_recentItem[0]=item;
}
static bool ContainsNoCase(const char* text, const char* query) {
    if (!query[0]) return true;
    for (const char* p=text; *p; ++p) {
        const char* a=p; const char* b=query;
        while (*a && *b) {
            char ca=*a, cb=*b;
            if(ca>='A'&&ca<='Z') ca=(char)(ca+32);
            if(cb>='A'&&cb<='Z') cb=(char)(cb+32);
            if(ca!=cb) break;
            ++a; ++b;
        }
        if(!*b) return true;
    }
    return false;
}
static void BuildView() {
    g_viewCount=0;
    if(g_viewMode==1) {
        for(int p=0;p<PAGE_COUNT;p++) for(int i=0;i<12;i++)
            if(g_favorites[p][i]) { g_viewPage[g_viewCount]=p; g_viewItem[g_viewCount++]=i; }
    } else if(g_viewMode==2) {
        for(int i=0;i<g_recentCount;i++) { g_viewPage[g_viewCount]=g_recentPage[i]; g_viewItem[g_viewCount++]=g_recentItem[i]; }
    } else if(g_viewMode==3 && g_search[0]) {
        for(int p=0;p<PAGE_COUNT;p++) for(int i=0;i<12;i++)
            if(ContainsNoCase(kLabels[p][i],g_search)) { g_viewPage[g_viewCount]=p; g_viewItem[g_viewCount++]=i; }
    }
    if(g_sel>=g_viewCount) g_sel=g_viewCount?g_viewCount-1:0;
}
static void DrawViewList(ImDrawList* dl, float x, float y, float w, float h) {
    BuildView();
    dl->PushClipRect(ImVec2(x,y),ImVec2(x+w,y+h),true);
    const char* heading=g_viewMode==1?"FAVORITES":g_viewMode==2?"RECENTLY USED":"SEARCH RESULTS";
    dl->AddText(ImVec2(x+8,y+5),C(224,197,245),heading);
    if(g_viewMode==3) {
        char query[48], queryFit[48]; snprintf(query,sizeof(query),"QUERY: %s",g_search[0]?g_search:"(press SQUARE to search)");
        FitLabel(queryFit,sizeof(queryFit),query,w-150.0f);
        const ImVec2 querySize=ImGui::CalcTextSize(queryFit);
        dl->AddText(ImVec2(x+w-querySize.x-10,y+5),C(169,145,190),queryFit);
    }
    dl->AddLine(ImVec2(x,y+25),ImVec2(x+w,y+25),C(108,61,137,170),1.0f);
    if(!g_viewCount) {
        const char* empty=g_viewMode==1?"No favorites yet. Press L3 on any option to add one.":
            g_viewMode==2?"Recently selected options will appear here.":"No matches. Press SQUARE to enter a search.";
        char emptyFit[96]; FitLabel(emptyFit,sizeof(emptyFit),empty,w-24.0f);
        dl->AddText(ImVec2(x+12,y+48),C(174,158,190),emptyFit);
        dl->PopClipRect();
        return;
    }
    const int visible=(int)((h-42.0f)/31.0f)>1?(int)((h-42.0f)/31.0f):1;
    const float targetStart=(g_sel>=visible)?(float)(g_sel-visible+1):0.0f;
    g_viewScroll+=(targetStart-g_viewScroll)*(1.0f-expf(ImGui::GetIO().DeltaTime*14.0f));
    const int start=(int)(g_viewScroll+0.5f);
    for(int n=0;n<visible && start+n<g_viewCount;n++) {
        const int index=start+n, p=g_viewPage[index], item=g_viewItem[index];
        const float ry=y+32+n*31.0f;
        ImVec2 a(x+5,ry), b(x+w-5,ry+27);
        if(index==g_sel) {
            dl->AddRectFilled(a,b,C(72,75,80,226),4.0f);
            dl->AddRect(a,b,C(165,168,174,170),4.0f,0,1.0f);
        }
        char category[48], labelFit[64];
        snprintf(category,sizeof(category),"%s  /  %s",kPages[p],kRailNames[p==PAGE_SELF?0:p==PAGE_ONLINE?1:p==PAGE_VEHICLE?4:p==PAGE_WEAPON?5:p==PAGE_WORLD?9:10]);
        const ImVec2 ts=ImGui::CalcTextSize(category);
        FitLabel(labelFit,sizeof(labelFit),kLabels[p][item],w-ts.x-42.0f);
        dl->AddText(ImVec2(x+14,ry+6),index==g_sel?C(255,255,255):C(213,204,224),labelFit);
        dl->AddText(ImVec2(x+w-ts.x-14,ry+6),C(158,139,177),category);
    }
    dl->PopClipRect();
}
static void DrawKeyboard(ImDrawList* dl, float x, float y, float w) {
    const char* keys="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_";
    const int keyCount=39, cols=8;
    const float panelW=360.0f, panelH=194.0f, px=x+(w-panelW)*0.5f, py=y+32.0f;
    dl->AddRectFilled(ImVec2(px,py),ImVec2(px+panelW,py+panelH),C(10,11,13,248),8.0f);
    dl->AddRect(ImVec2(px,py),ImVec2(px+panelW,py+panelH),C(83,86,92,240),8.0f,0,1.2f);
    char line[64]; snprintf(line,sizeof(line),"SEARCH: %s",g_search);
    dl->AddText(ImVec2(px+12,py+10),C(245,232,255),line);
    dl->AddLine(ImVec2(px+10,py+31),ImVec2(px+panelW-10,py+31),C(108,61,137,170),1.0f);
    for(int i=0;i<keyCount;i++) {
        const int row=i/cols, col=i%cols;
        const float kx=px+12+col*42.0f, ky=py+40+row*28.0f;
        ImVec2 a(kx,ky), b(kx+36,ky+23);
        if(i==g_keyboardSel) dl->AddRectFilled(a,b,C(95,98,104,245),4.0f);
        char label[8]={};
        if(i<36) label[0]=keys[i];
        else if(i==36) strcpy(label,"SP");
        else if(i==37) strcpy(label,"DEL");
        else strcpy(label,"OK");
        dl->AddText(ImVec2(kx+5,ky+5),i==g_keyboardSel?C(255,255,255):C(205,190,218),label);
    }
    dl->AddText(ImVec2(px+12,py+180),C(166,148,187),"D-PAD MOVE   X TYPE   TRIANGLE DELETE   SQUARE DONE");
}

static uint32_t NavigationRepeat(uint32_t buttons, uint32_t pressed) {
    const uint32_t mask=OV_BTN_UP|OV_BTN_DOWN|OV_BTN_LEFT|OV_BTN_RIGHT;
    const uint32_t raw=buttons&mask;
    const uint32_t held=(raw&OV_BTN_UP)?OV_BTN_UP:(raw&OV_BTN_DOWN)?OV_BTN_DOWN:(raw&OV_BTN_LEFT)?OV_BTN_LEFT:(raw&OV_BTN_RIGHT)?OV_BTN_RIGHT:0;
    const uint32_t edge=(pressed&OV_BTN_UP)?OV_BTN_UP:(pressed&OV_BTN_DOWN)?OV_BTN_DOWN:(pressed&OV_BTN_LEFT)?OV_BTN_LEFT:(pressed&OV_BTN_RIGHT)?OV_BTN_RIGHT:0;
    const uint64_t now=sceKernelGetProcessTime();
    if(!held) { g_navHeldButton=0; g_navHeldAt=0; g_navNextAt=0; return 0; }
    if(edge) { g_navHeldButton=held; g_navHeldAt=now; g_navNextAt=now+300000; return edge; }
    if(held!=g_navHeldButton) { g_navHeldButton=held; g_navHeldAt=now; g_navNextAt=now+300000; return 0; }
    if(now>=g_navNextAt) { const uint64_t interval=(now-g_navHeldAt>=1000000)?65000:110000; g_navNextAt=now+interval; return held; }
    return 0;
}

static void CycleRail(int dir) {
    g_railSel=(g_railSel+dir+13)%13;
    g_railFocus=true;
    g_pageAnim=0.0f;
    OvNotify("Sidebar: %s",kRailNames[g_railSel]);
}
static void FitLabel(char* out,size_t capacity,const char* source,float maxWidth) {
    if(!capacity) return;
    if(maxWidth<4.0f) { out[0]=0; return; }
    strncpy(out,source?source:"",capacity-1);
    out[capacity-1]=0;
    if(ImGui::CalcTextSize(out).x<=maxWidth) return;
    size_t n=strlen(out);
    while(n>3) {
        out[n-1]=0;
        n--;
        if(n>=3) { out[n-1]='.'; out[n-2]='.'; out[n-3]='.'; }
        if(ImGui::CalcTextSize(out).x<=maxWidth) return;
    }
    out[0]=0;
}
static void LockToast() { while (__sync_lock_test_and_set(&g_toastLock, 1)) {} }
static void UnlockToast() { __sync_lock_release(&g_toastLock); }

static ImU32 C(int r,int g,int b,int a) { return IM_COL32(r,g,b,a); }
static void DrawControllerGlyph(ImDrawList* dl,int type,ImVec2 p,float size,float alpha=1.0f) {
    // Use stable font glyphs instead of tiny hand-drawn geometry that rasterizes poorly.
    static const char* labels[]={"[ ]","R3","R1","PAD","^","v","<",">","X","O","A"};
    if(type<0 || type>10) return;
    const char* label=labels[type];
    const float fontSize=fmaxf(10.0f,size*0.55f);
    const ImVec2 ts=ImGui::GetFont()->CalcTextSizeA(fontSize,FLT_MAX,0.0f,label);
    const ImU32 color=C(245,246,249,(int)(255.0f*alpha));
    dl->AddText(ImGui::GetFont(),fontSize,ImVec2(p.x-ts.x*0.5f,p.y-ts.y*0.5f),color,label);
}
static void DrawRailIcon(ImDrawList* dl,int icon,ImVec2 center,float size,ImU32 color) {
    if(icon<0 || icon>=13) return;
    const float cell=size/16.0f, left=center.x-size*0.5f, top=center.y-size*0.5f;
    for(int y=0;y<16;y++) {
        const uint32_t bits=kSolaceIconMasks[icon][y]; int x=0;
        while(x<16) {
            while(x<16 && !(bits&(1u<<x))) ++x;
            const int start=x;
            while(x<16 && (bits&(1u<<x))) ++x;
            if(x>start) dl->AddRectFilled(ImVec2(left+start*cell,top+y*cell),ImVec2(left+x*cell,top+(y+1)*cell),color);
        }
    }
}
static void DrawCard(ImDrawList* dl, ImVec2 p, ImVec2 sz, const char* title, int first, int count, int page) {
    dl->PushClipRect(p,ImVec2(p.x+sz.x,p.y+sz.y),true);
    dl->AddRectFilled(ImVec2(p.x+2,p.y+3),ImVec2(p.x+sz.x+2,p.y+sz.y+3),C(4,5,6,125),7.0f);
    dl->AddRectFilledMultiColor(p,ImVec2(p.x+sz.x,p.y+sz.y),C(16,17,19,238),C(16,17,19,238),C(25,26,29,242),C(25,26,29,242));
    dl->AddRect(p,ImVec2(p.x+sz.x,p.y+sz.y),C(83,86,92,175),7.0f,0,1.0f);
    dl->AddRectFilled(p,ImVec2(p.x+sz.x,p.y+29),C(12,13,15,245),7.0f);
    dl->AddRectFilled(ImVec2(p.x,p.y+22),ImVec2(p.x+sz.x,p.y+29),C(12,13,15,245));
    const ImVec2 titleSize=ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(p.x+(sz.x-titleSize.x)*0.5f,p.y+8),C(239,240,242),title);
    dl->AddLine(ImVec2(p.x+8,p.y+30),ImVec2(p.x+sz.x-8,p.y+30),C(70,73,78,145),1.0f);
    const float rowH=fminf(36.0f,fmaxf(29.0f,(sz.y-39.0f)/(float)(count>0?count:1)));
    for(int i=0;i<count;i++) {
        const int idx=first+i;
        const float y=p.y+35.0f+i*rowH;
        const bool selected=(idx==g_sel);
        const ImVec2 rowA(p.x+7,y), rowB(p.x+sz.x-7,y+26.0f);
        if(selected) {
            dl->AddRectFilled(rowA,rowB,Accent(226),4.0f);
            dl->AddRect(rowA,rowB,Accent(170),4.0f,0,1.0f);
            dl->AddRectFilled(ImVec2(rowA.x,rowA.y+5),ImVec2(rowA.x+2.5f,rowB.y-5),C(198,201,206),2.0f);
        } else if((i&1)==0) {
            dl->AddRectFilled(rowA,rowB,C(30,31,34,95),4.0f);
        }
        const char* label=kLabels[page][idx];
        const float right=p.x+sz.x-13.0f;
        float controlW=34.0f;
        if(idx==3||idx==9) controlW=ImGui::CalcTextSize(kChoices[g_selectors[page][idx]%3]).x+24.0f;
        else if(page==PAGE_SETTINGS&&(idx==1||idx==5)) controlW=ImGui::CalcTextSize(idx==1?ThemeName():(g_selectors[page][idx]==0?"2.0s":g_selectors[page][idx]==1?"3.2s":"5.0s")).x+24.0f;
        else if(idx==6||idx==11) controlW=42.0f;
        else if(idx==7) controlW=66.0f;
        const float starW=g_favorites[page][idx]?15.0f:0.0f;
        const float labelMax=right-p.x-14.0f-controlW-starW-12.0f;
        char compact[64];
        FitLabel(compact,sizeof(compact),label,labelMax);
        const ImU32 textColor=selected?C(255,255,255):C(213,204,224);
        dl->AddText(ImVec2(p.x+14,y+7),textColor,compact);
        if(g_favorites[page][idx]) dl->AddText(ImVec2(p.x+sz.x-42,y+7),Accent(),"*");
        if(idx==7) {
            char value[12];
            snprintf(value,sizeof(value),"%d%%",(int)(g_sliders[page][idx]*100.0f));
            const ImVec2 ts=ImGui::CalcTextSize(value);
            dl->AddText(ImVec2(right-ts.x,y+4),C(220,180,255),value);
            const float barW=(sz.x<210.0f)?37.0f:62.0f;
            const float bx=right-barW, by=y+21.0f;
            dl->AddRectFilled(ImVec2(bx,by),ImVec2(right,by+2),C(74,76,81),1.0f);
            dl->AddRectFilled(ImVec2(bx,by),ImVec2(bx+barW*g_sliders[page][idx],by+2),C(190,193,199),1.0f);
        } else if(page==PAGE_SETTINGS && (idx==1||idx==5)) {
            const char* val=idx==1?ThemeName():(g_selectors[page][idx]==0?"2.0s":g_selectors[page][idx]==1?"3.2s":"5.0s"); const ImVec2 ts=ImGui::CalcTextSize(val);
            dl->AddRectFilled(ImVec2(right-ts.x-14,y+5),ImVec2(right+3,y+21),Accent(190),4.0f);
            dl->AddText(ImVec2(right-ts.x-7,y+7),C(255,245,255),val);
        } else if(idx==6 || idx==11) {
            const char* action=(idx==6)?"OPEN":"EDIT";
            const ImVec2 ts=ImGui::CalcTextSize(action);
            dl->AddRectFilled(ImVec2(right-ts.x-12,y+5),ImVec2(right+3,y+21),C(55,57,62,220),4.0f);
            dl->AddText(ImVec2(right-ts.x-5,y+7),C(235,237,240),action);
        } else if(idx==3 || idx==9) {
            const char* val=kChoices[g_selectors[page][idx]%3];
            const ImVec2 ts=ImGui::CalcTextSize(val);
            dl->AddRectFilled(ImVec2(right-ts.x-14,y+5),ImVec2(right+3,y+21),C(50,52,57,220),4.0f);
            dl->AddText(ImVec2(right-ts.x-7,y+7),C(215,217,221),val);
            dl->AddText(ImVec2(right-7,y+7),C(215,217,221), "v");
        } else {
            const float t=g_toggleAnim[page][idx];
            const ImVec2 a(right-25,y+6), b(right,y+21);
            dl->AddRectFilled(a,b,C((int)(49+102*t),(int)(35+14*t),(int)(64+145*t)),7.0f);
            dl->AddCircleFilled(ImVec2(a.x+7.5f+(b.x-a.x-15.0f)*t,y+13.5f),5.0f,C(248,243,255));
        }
    }
    dl->PopClipRect();
}
enum MenuItemType { MENU_BRANCH, MENU_TOGGLE, MENU_SLIDER, MENU_ACTION };
struct MenuItem { const char* label; int type; const MenuItem* children; int childCount; };
#define SOLACE_T(label) { label, MENU_TOGGLE, nullptr, 0 }
#define SOLACE_S(label) { label, MENU_SLIDER, nullptr, 0 }
#define SOLACE_A(label) { label, MENU_ACTION, nullptr, 0 }
#define SOLACE_B(label, list) { label, MENU_BRANCH, list, (int)(sizeof(list)/sizeof((list)[0])) }

// Third-level pages. These are UI entries; game-effect handlers are separate work.
static const MenuItem kCharacterItems[] = { SOLACE_A("Michael"), SOLACE_A("Franklin"), SOLACE_A("Trevor"), SOLACE_A("Freemode Male"), SOLACE_A("Freemode Female"), SOLACE_A("Input Model") };
static const MenuItem kModelItems[] = { SOLACE_A("Player Models"), SOLACE_A("Animal Models"), SOLACE_A("Cutscene Models"), SOLACE_A("Story Models"), SOLACE_A("Multiplayer Models"), SOLACE_A("Ambient Female"), SOLACE_A("Ambient Male") };
static const MenuItem kAnimalItems[] = { SOLACE_A("Australian Shepherd"), SOLACE_A("Boar"), SOLACE_A("Cat"), SOLACE_A("Chimp"), SOLACE_A("Chop"), SOLACE_A("Cow"), SOLACE_A("Coyote"), SOLACE_A("Crow"), SOLACE_A("Deer"), SOLACE_A("Dolphin"), SOLACE_A("Fish") };
static const MenuItem kMovementItems[] = { SOLACE_T("No Land Animation"), SOLACE_S("Climb Ladder Speed"), SOLACE_S("Super Jump Strength"), SOLACE_S("Super Run Multiplier"), SOLACE_T("Noclip"), SOLACE_S("Run Multiplier"), SOLACE_S("Swim Multiplier"), SOLACE_T("Disable Speed Cap") };
static const MenuItem kHealthItems[] = { SOLACE_A("Clear Visible Damage"), SOLACE_A("Clear Visible Wetness"), SOLACE_A("Refill Health"), SOLACE_A("Refill Armor"), SOLACE_A("Refill Stamina"), SOLACE_A("Refill Oxygen"), SOLACE_T("Auto Refill Health"), SOLACE_T("Auto Refill Armor"), SOLACE_T("Auto Refill Stamina"), SOLACE_T("Auto Refill Oxygen") };
static const MenuItem kAppearanceItems[] = { SOLACE_T("Show Player Name"), SOLACE_T("Show Rank"), SOLACE_T("Show Session"), SOLACE_T("Show Coordinates"), SOLACE_A("Player Card"), SOLACE_S("Alpha"), SOLACE_T("No Ragdoll"), SOLACE_T("No Sinking"), SOLACE_T("Reduced Collision") };
static const MenuItem kAnimationItems[] = { SOLACE_A("Stop Animations"), SOLACE_T("Controllable"), SOLACE_S("Animation Speed"), SOLACE_A("Dance"), SOLACE_A("Actions"), SOLACE_A("Animals"), SOLACE_A("Miscellaneous") };
static const MenuItem kScenarioItems[] = { SOLACE_A("Stop Scenarios"), SOLACE_A("Ambient"), SOLACE_A("Activities"), SOLACE_A("Animals"), SOLACE_A("Fitness"), SOLACE_A("Industrial") };
static const MenuItem kActivityItems[] = { SOLACE_A("Binoculars"), SOLACE_A("Human Statue"), SOLACE_A("Musician"), SOLACE_A("Fishing"), SOLACE_A("BBQ"), SOLACE_A("Yoga") };
static const MenuItem kPlayerOptions[] = { SOLACE_T("Never Wanted"), SOLACE_A("Respawn"), SOLACE_A("Skydive"), SOLACE_S("Wanted Level Display"), SOLACE_T("Don't Drag Out of Car"), SOLACE_T("Swim Anywhere"), SOLACE_T("Superman Movement"), SOLACE_T("Forcefield Visual"), SOLACE_T("Shrink Visual") };
static const MenuItem kPlayerItems[] = {
    SOLACE_B("Character", kCharacterItems), SOLACE_B("Model Changer", kModelItems), SOLACE_B("Animals", kAnimalItems),
    SOLACE_B("Movement", kMovementItems), SOLACE_A("Search"), SOLACE_B("Health", kHealthItems),
    SOLACE_B("Appearance", kAppearanceItems), SOLACE_B("Animations", kAnimationItems),
    SOLACE_B("Scenarios", kScenarioItems), SOLACE_B("Activities", kActivityItems), SOLACE_B("Player Options", kPlayerOptions)
};

static const MenuItem kNetworkPlayers[] = { SOLACE_A("Player List"), SOLACE_A("Sort Players"), SOLACE_T("Compact Player Rows"), SOLACE_T("Highlight Friends"), SOLACE_T("Show Player Count"), SOLACE_A("Refresh Display") };
static const MenuItem kNetworkSession[] = { SOLACE_T("Show Session Card"), SOLACE_T("Show Session Name"), SOLACE_T("Show Host Indicator"), SOLACE_T("Show Session Hints"), SOLACE_A("Refresh Session Info") };
static const MenuItem kNetworkDisplay[] = { SOLACE_T("Show Player Tags"), SOLACE_T("Show Player Names"), SOLACE_T("Show Player Ranks"), SOLACE_T("Show Distance"), SOLACE_T("Show Host Badge"), SOLACE_T("Compact Player List") };
static const MenuItem kNetworkItems[] = { SOLACE_B("Players", kNetworkPlayers), SOLACE_B("Session", kNetworkSession), SOLACE_B("Display", kNetworkDisplay), SOLACE_A("Connection Information") };

// Vehicle spawner categories and controls. These are menu entries only until
// a matching, verified GTA V 1.57 handler is connected.
static const MenuItem kSpawnerVehicle[] = {
    SOLACE_A("Sports"), SOLACE_A("Super"), SOLACE_A("Sedans"), SOLACE_A("Coupes"),
    SOLACE_A("Muscle"), SOLACE_A("Classics"), SOLACE_A("Sports Classics"),
    SOLACE_A("SUVs"), SOLACE_A("Off-Road"), SOLACE_A("Compacts"),
    SOLACE_A("Motorcycles"), SOLACE_A("Bicycles"), SOLACE_A("Vans"),
    SOLACE_A("Commercial"), SOLACE_A("Industrial"), SOLACE_A("Utility"),
    SOLACE_A("Emergency"), SOLACE_A("Military"), SOLACE_A("Service"),
    SOLACE_A("Aircraft"), SOLACE_A("Boats"), SOLACE_A("Trains"),
    SOLACE_A("Spawn by Model Name"), SOLACE_A("Spawn Random Vehicle"),
    SOLACE_A("Spawn Maxed Vehicle"), SOLACE_A("Spawn in Front"),
    SOLACE_A("Replace Current Vehicle"), SOLACE_A("Delete Last Spawned"),
    SOLACE_T("Spawn Inside Vehicle"), SOLACE_T("Spawn With Engine On")
};
static const MenuItem kSpawnerPed[] = { SOLACE_A("Animals"), SOLACE_A("Story Characters"), SOLACE_A("Ambient Characters") };
static const MenuItem kSpawnerObject[] = { SOLACE_A("Props"), SOLACE_A("Furniture"), SOLACE_A("Sports Equipment"), SOLACE_A("Utility Objects") };
static const MenuItem kSpawnerItems[] = { SOLACE_B("Vehicles", kSpawnerVehicle), SOLACE_B("Peds", kSpawnerPed), SOLACE_B("Objects", kSpawnerObject) };

static const MenuItem kVehicleMovement[] = {
    SOLACE_S("Boost Strength"), SOLACE_T("Parachute"), SOLACE_T("Drift"),
    SOLACE_T("Wheelie"), SOLACE_T("Bypass Max Speed"), SOLACE_T("Flying"),
    SOLACE_S("Velocity Flying"), SOLACE_T("Disable Jump Timer"),
    SOLACE_T("Disable Jump Limitation"), SOLACE_T("Instant Brake")
};
static const MenuItem kVehicleHandling[] = {
    SOLACE_S("Mass"), SOLACE_S("Traction"), SOLACE_S("Acceleration"),
    SOLACE_S("Brake Force"), SOLACE_S("Suspension"), SOLACE_S("Steering"),
    SOLACE_S("Downforce"), SOLACE_S("Top Speed"), SOLACE_A("Reset Handling")
};
static const MenuItem kVehiclePerformance[] = {
    SOLACE_A("Upgrade Engine"), SOLACE_A("Upgrade Brakes"),
    SOLACE_A("Upgrade Transmission"), SOLACE_A("Install Turbo"),
    SOLACE_A("Upgrade Armor"), SOLACE_A("Max Performance"),
    SOLACE_A("Restore Stock Performance"), SOLACE_T("Auto Upgrade")
};
static const MenuItem kVehicleAppearance[] = {
    SOLACE_A("Front Bumper"), SOLACE_A("Rear Bumper"), SOLACE_A("Spoiler"),
    SOLACE_A("Side Skirts"), SOLACE_A("Exhaust"), SOLACE_A("Grille"),
    SOLACE_A("Hood"), SOLACE_A("Roof"), SOLACE_A("Fenders"),
    SOLACE_A("Engine Cover"), SOLACE_A("Interior"), SOLACE_A("Dashboard"),
    SOLACE_A("Trim"), SOLACE_A("Restore Stock Appearance")
};
static const MenuItem kVehicleWheels[] = {
    SOLACE_A("Wheel Type"), SOLACE_A("Front Wheel"), SOLACE_A("Rear Wheel"),
    SOLACE_A("Wheel Size"), SOLACE_A("Wheel Width"), SOLACE_A("Tire Smoke Color"),
    SOLACE_T("Custom Tires"), SOLACE_T("Bulletproof Tires"),
    SOLACE_A("Random Wheels"), SOLACE_A("Restore Stock Wheels")
};
static const MenuItem kVehiclePaint[] = {
    SOLACE_A("Primary Color"), SOLACE_A("Secondary Color"),
    SOLACE_A("Pearlescent Color"), SOLACE_A("Wheel Color"),
    SOLACE_A("Custom Primary RGB"), SOLACE_A("Custom Secondary RGB"),
    SOLACE_A("Crew Color"), SOLACE_A("Random Paint"),
    SOLACE_A("Save Paint Preset"), SOLACE_A("Load Paint Preset"),
    SOLACE_A("Reset Paint")
};
static const MenuItem kVehicleLights[] = {
    SOLACE_T("Xenon Headlights"), SOLACE_A("Headlight Color"),
    SOLACE_T("Neon Lights"), SOLACE_A("Neon Layout"),
    SOLACE_A("Neon Color"), SOLACE_T("High Beams"),
    SOLACE_A("Restore Default Lights")
};
static const MenuItem kVehiclePlate[] = {
    SOLACE_A("Plate Text"), SOLACE_A("Plate Style"),
    SOLACE_A("Window Tint"), SOLACE_A("Livery"),
    SOLACE_A("Secondary Livery"), SOLACE_A("Reset Plate and Windows")
};
static const MenuItem kVehicleDoors[] = {
    SOLACE_A("Open All Doors"), SOLACE_A("Close All Doors"),
    SOLACE_A("Open Hood"), SOLACE_A("Close Hood"),
    SOLACE_A("Open Trunk"), SOLACE_A("Close Trunk"),
    SOLACE_T("Keep Doors Open"), SOLACE_T("Lock Doors"),
    SOLACE_T("Keep Vehicle Unlocked")
};
static const MenuItem kVehicleMaintenance[] = {
    SOLACE_A("Repair Vehicle"), SOLACE_A("Fix Engine"),
    SOLACE_A("Fix Body"), SOLACE_A("Clean Vehicle"),
    SOLACE_A("Wash Vehicle"), SOLACE_T("Auto Repair"),
    SOLACE_T("Keep Engine Running"), SOLACE_T("Prevent Deformation"),
    SOLACE_A("Restore Vehicle Condition")
};
static const MenuItem kVehicleGarage[] = {
    SOLACE_A("Save Current Vehicle"), SOLACE_A("Load Saved Vehicle"),
    SOLACE_A("Manage Saved Vehicles"), SOLACE_A("Rename Saved Vehicle"),
    SOLACE_A("Delete Saved Vehicle"), SOLACE_A("Vehicle Favorites"),
    SOLACE_A("Save Vehicle Preset"), SOLACE_A("Load Vehicle Preset")
};
static const MenuItem kVehicleDamage[] = {
    SOLACE_T("Invincible Vehicle"), SOLACE_T("No Collision"),
    SOLACE_T("Disable Visible Damage"), SOLACE_T("Disable Tire Damage"),
    SOLACE_T("Disable Engine Damage"), SOLACE_T("Disable Vehicle Deformation"),
    SOLACE_A("Restore Damage Settings")
};
static const MenuItem kVehicleSpawner[] = {
    SOLACE_B("Browse Vehicle Classes", kSpawnerVehicle),
    SOLACE_A("Search by Model Name"), SOLACE_A("Spawn Random Vehicle"),
    SOLACE_A("Spawn Favorite Vehicle"), SOLACE_A("Spawn Last Vehicle"),
    SOLACE_T("Spawn Inside Vehicle"), SOLACE_T("Spawn With Engine Running"),
    SOLACE_T("Replace Current Vehicle"), SOLACE_A("Delete Last Spawned Vehicle")
};
static const MenuItem kVehicleItems[] = {
    SOLACE_B("Vehicle Spawner", kVehicleSpawner),
    SOLACE_B("Performance Upgrades", kVehiclePerformance),
    SOLACE_B("Handling Editor", kVehicleHandling),
    SOLACE_B("Body Customization", kVehicleAppearance),
    SOLACE_B("Wheels and Tires", kVehicleWheels),
    SOLACE_B("Paint and Colors", kVehiclePaint),
    SOLACE_B("Lights and Neon", kVehicleLights),
    SOLACE_B("Plates and Windows", kVehiclePlate),
    SOLACE_B("Doors and Windows", kVehicleDoors),
    SOLACE_B("Maintenance", kVehicleMaintenance),
    SOLACE_B("Garage and Presets", kVehicleGarage),
    SOLACE_B("Movement", kVehicleMovement),
    SOLACE_B("Damage and Protection", kVehicleDamage)
};

static const MenuItem kTeleportSaved[] = { SOLACE_A("Save Current Location"), SOLACE_A("Load Location"), SOLACE_A("Rename Location"), SOLACE_A("Delete Location") };
static const MenuItem kTeleportItems[] = { SOLACE_A("Waypoint"), SOLACE_B("Saved Locations", kTeleportSaved), SOLACE_A("Last Location"), SOLACE_A("Map Marker"), SOLACE_A("Interiors") };
static const MenuItem kWorldTime[] = { SOLACE_S("Hour"), SOLACE_S("Minute"), SOLACE_T("Freeze Time"), SOLACE_A("Reset Time") };
static const MenuItem kWorldWeather[] = { SOLACE_A("Clear"), SOLACE_A("Cloudy"), SOLACE_A("Overcast"), SOLACE_A("Rain"), SOLACE_A("Thunder"), SOLACE_A("Snow") };
static const MenuItem kWorldItems[] = { SOLACE_B("Time", kWorldTime), SOLACE_B("Weather", kWorldWeather), SOLACE_T("Environment Effects"), SOLACE_A("Map Information") };
static const MenuItem kMiscItems[] = { SOLACE_T("Show FPS"), SOLACE_T("Show Coordinates"), SOLACE_T("Custom Notifications"), SOLACE_T("Compact HUD"), SOLACE_T("Camera Hints") };
static const MenuItem kScriptItems[] = { SOLACE_A("Installed Scripts"), SOLACE_A("Script Settings"), SOLACE_A("Reload Script List"), SOLACE_T("Enable Scripts") };
static const MenuItem kSettingsInterface[] = { SOLACE_T("Compact Menu"), SOLACE_T("Show Background Particles"), SOLACE_T("Show Selection Highlight"), SOLACE_T("Show Tooltips"), SOLACE_A("Reset Interface Layout") };
static const MenuItem kSettingsController[] = { SOLACE_T("Controller Navigation"), SOLACE_T("Vibration"), SOLACE_T("Hold Circle to Close"), SOLACE_A("Reset Controller Settings") };
static const MenuItem kSettingsNotifications[] = { SOLACE_T("Enable Notifications"), SOLACE_T("Stack Notifications"), SOLACE_T("Show Startup Notification"), SOLACE_T("Show Controller Hint"), SOLACE_S("Notification Duration"), SOLACE_A("Clear Notifications") };
static const MenuItem kSettingsItems[] = { SOLACE_B("Interface", kSettingsInterface), SOLACE_B("Controller", kSettingsController), SOLACE_B("Notifications", kSettingsNotifications), SOLACE_A("Save Configuration"), SOLACE_A("Load Configuration"), SOLACE_A("Reset All Settings") };
static const MenuItem kSearchItems[] = { SOLACE_A("Search Menu Options"), SOLACE_A("Clear Search") };
static const MenuItem kFavoritesItems[] = { SOLACE_A("Favorite Options") };
static const MenuItem kRecentItems[] = { SOLACE_A("Recently Used Options") };

static const char* kVisualCategories[12] = {
    "Player", "Network", "Spawner", "Vehicle", "Teleport", "World",
    "Miscellaneous", "Scripts", "Settings", "Search", "Favorites", "Recent"
};
static const char* kVisualDescriptions[12] = {
    "Player options and customization.", "Player list and session overview.", "Spawn menu categories.",
    "Vehicle customization and movement.", "Saved locations and map travel.", "Time, weather and environment.",
    "HUD and quality-of-life options.", "Script management.", "SOLACE interface settings.",
    "Search available menu entries.", "Your favorite menu entries.", "Recently opened menu entries."
};
static const MenuItem* RootMenuItems(int page) {
    switch(page) {
        case 0: return kPlayerItems; case 1: return kNetworkItems; case 2: return kSpawnerItems;
        case 3: return kVehicleItems; case 4: return kTeleportItems; case 5: return kWorldItems;
        case 6: return kMiscItems; case 7: return kScriptItems; case 8: return kSettingsItems;
        case 9: return kSearchItems; case 10: return kFavoritesItems; default: return kRecentItems;
    }
}
static int RootMenuCount(int page) {
    switch(page) {
        case 0: return (int)(sizeof(kPlayerItems)/sizeof(kPlayerItems[0]));
        case 1: return (int)(sizeof(kNetworkItems)/sizeof(kNetworkItems[0]));
        case 2: return (int)(sizeof(kSpawnerItems)/sizeof(kSpawnerItems[0]));
        case 3: return (int)(sizeof(kVehicleItems)/sizeof(kVehicleItems[0]));
        case 4: return (int)(sizeof(kTeleportItems)/sizeof(kTeleportItems[0]));
        case 5: return (int)(sizeof(kWorldItems)/sizeof(kWorldItems[0]));
        case 6: return (int)(sizeof(kMiscItems)/sizeof(kMiscItems[0]));
        case 7: return (int)(sizeof(kScriptItems)/sizeof(kScriptItems[0]));
        case 8: return (int)(sizeof(kSettingsItems)/sizeof(kSettingsItems[0]));
        case 9: return (int)(sizeof(kSearchItems)/sizeof(kSearchItems[0]));
        case 10: return (int)(sizeof(kFavoritesItems)/sizeof(kFavoritesItems[0]));
        default: return (int)(sizeof(kRecentItems)/sizeof(kRecentItems[0]));
    }
}
static int MenuPageForDisplay() { return g_submenu>=0?g_submenu:g_submenuDraw; }
static const MenuItem* CurrentMenuItems() {
    const int page=MenuPageForDisplay();
    if(page<0 || page>=12) return nullptr;
    if(g_menuDepth<=1) return RootMenuItems(page);
    const MenuItem* parent=RootMenuItems(page);
    const int parentIndex=g_levelSel[1];
    if(parentIndex<0 || parentIndex>=RootMenuCount(page)) return nullptr;
    return parent[parentIndex].children;
}
static int CurrentMenuCount() {
    const int page=MenuPageForDisplay();
    if(page<0 || page>=12) return 0;
    int count=0;
    if(g_menuDepth<=1) {
        count=RootMenuCount(page);
    } else {
        const MenuItem* parent=RootMenuItems(page);
        const int parentIndex=g_levelSel[1];
        if(!parent || parentIndex<0 || parentIndex>=RootMenuCount(page)) return 0;
        count=parent[parentIndex].childCount;
    }
    // Per-depth value/slider storage is fixed at 64 entries. Never let a
    // malformed or unexpectedly large menu list index beyond those arrays.
    if(count<0) return 0;
    return count>64?64:count;
}
static const MenuItem* CurrentMenuItem() {
    const MenuItem* items=CurrentMenuItems();
    const int index=g_levelSel[g_menuDepth];
    const int count=CurrentMenuCount();
    return (items && index>=0 && index<count)?&items[index]:nullptr;
}
#undef SOLACE_T
#undef SOLACE_S
#undef SOLACE_A
#undef SOLACE_B
static void DrawReferenceParticles(ImDrawList* dl,float x,float y,float w,float h,int alpha) {
    const float t=(float)sceKernelGetProcessTime()/1000000.0f;
    // This routine is called for the main panel, submenu, and help panel.
    // 40 per surface caps the total at about 120 while avoiding 360 draws.
    for(int i=0;i<40;i++) {
        const float seed=(float)i;
        const float fx=fmodf(seed*0.7548777f+0.13f+sinf(seed*1.71f)*0.11f+t*(0.00378f+(i%4)*0.000525f),1.0f);
        const float fy=fmodf(seed*0.5698403f+0.27f+cosf(seed*1.23f)*0.09f+t*(0.01323f+(i%3)*0.001617f),1.0f);
        const float px=x+fx*w, py=y+fy*h;
        const int a=(int)((i%13==0?92.0f:(i%5==0?62.0f:(i%3==0?43.0f:27.0f)))*(alpha/255.0f));
        const float r=(i%13==0)?2.15f:((i%5==0)?1.75f:((i%3==0)?1.35f:0.95f));
        const int shade=(i%13==0)?255:((i%5==0)?250:((i%3==0)?240:222));
        dl->AddCircleFilled(ImVec2(px,py),r,C(shade,shade,shade+((shade<250)?2:0),a),8);
    }
}
static void DrawReferenceFooter(ImDrawList* dl,float x,float y,float w,float h,int page,int count,int alpha) {
    dl->AddLine(ImVec2(x+12,y),ImVec2(x+w-12,y),C(52,54,58,(int)(150*alpha/255.0f)),1.0f);
    dl->AddText(ImVec2(x+16,y+9),C(139,142,148,alpha),"Solace");
    char counter[24]; snprintf(counter,sizeof(counter),"%d / %d",page+1,count);
    const ImVec2 ts=ImGui::CalcTextSize(counter);
    dl->AddText(ImVec2(x+w-ts.x-16,y+9),C(139,142,148,alpha),counter);
}
static void DrawSubmenu(ImDrawList* dl,const ImVec2& menuPos,float menuW,float menuH,float scale) {
    if(g_submenuDraw<0||g_submenuDraw>=12||g_subAnim<=0.005f) return;
    const int depth=(g_menuDepth<1)?1:(g_menuDepth>2?2:g_menuDepth);
    const MenuItem* items=CurrentMenuItems();
    const int count=CurrentMenuCount();
    if(!items||count<=0) return;
    const float a=g_subAnim;
    const int alpha=(int)(255.0f*a);
    const float x=menuPos.x,y=menuPos.y;
    const float headerH=42.0f*scale,footerH=30.0f*scale;
    // Use the full submenu area; omit the extra controller-instructions card.
    const float panelH=menuH;
    const float footerY=y+panelH-footerH;
    const float listTop=y+headerH+3.0f*scale;
    const float listBottom=footerY-7.0f*scale;
    const float rowH=(listBottom-listTop)/12.0f;
    const float viewportRows=(listBottom-listTop)/rowH;
    const float maxScroll=fmaxf(0.0f,(float)count-viewportRows);
    const float targetScroll=fminf(maxScroll,fmaxf(0.0f,(float)g_levelSel[depth]-(viewportRows-1.0f)));
    g_levelScroll[depth]+=(targetScroll-g_levelScroll[depth])*(1.0f-expf(ImGui::GetIO().DeltaTime*14.0f));
    const int page=MenuPageForDisplay();
    const char* title=depth==1?kVisualCategories[page]:RootMenuItems(page)[g_levelSel[1]].label;

    dl->AddRectFilled(ImVec2(x,y),ImVec2(x+menuW,y+panelH),C(8,8,9,(int)(250*a)),9.0f*scale);
    dl->AddRect(ImVec2(x,y),ImVec2(x+menuW,y+panelH),C(45,47,51,(int)(175*a)),9.0f*scale,0,1.0f*scale);
    dl->AddRectFilled(ImVec2(x+1,y+1),ImVec2(x+menuW-1,y+headerH),C(12,13,15,(int)(250*a)),8.0f*scale);
    DrawReferenceParticles(dl,x+3,y+3,menuW-6,panelH-6,alpha);
    DrawSolaceLogo(dl,ImVec2(x+11.0f*scale,y+7.0f*scale),ImVec2(x+33.0f*scale,y+34.0f*scale),alpha);
    dl->AddText(ImGui::GetFont(),17.0f*scale,ImVec2(x+42.0f*scale,y+11.0f*scale),C(239,240,242,alpha),title);

    dl->PushClipRect(ImVec2(x+5,listTop),ImVec2(x+menuW-5,listBottom),true);
    const float selectedY=listTop+(g_levelSelectionVisual[depth]-g_levelScroll[depth])*rowH;
    dl->AddRectFilled(ImVec2(x+6.0f*scale,selectedY+1.0f*scale),ImVec2(x+menuW-6.0f*scale,selectedY+rowH-2.0f*scale),C(246,247,248,alpha),5.0f*scale);
    const int firstItem=(int)fmaxf(0.0f,fminf((float)(count-1),g_levelScroll[depth]));
    for(int i=firstItem;i<count && i<64;i++) {
        const float ry=listTop+(i-g_levelScroll[depth])*rowH;
        const bool selected=(i==g_levelSel[depth]);
        const ImU32 text=selected?C(22,23,25,alpha):C(194,196,201,(int)(225*a));
        dl->AddText(ImGui::GetFont(),15.5f*scale,ImVec2(x+15.0f*scale,ry+(rowH-15.5f*scale)*0.5f),text,items[i].label);
        const float right=x+menuW-18.0f*scale;
        if(items[i].type==MENU_BRANCH) {
            dl->AddText(ImVec2(right-19.0f*scale,ry+(rowH-16.0f*scale)*0.5f),selected?C(45,46,49,alpha):C(110,112,117,alpha),"..."); 
        } else if(items[i].type==MENU_SLIDER) {
            const float value=g_levelSliders[depth][i];
            const float trackX=right-68.0f*scale,trackY=ry+15.0f*scale,trackW=39.0f*scale;
            dl->AddRectFilled(ImVec2(trackX,trackY),ImVec2(trackX+trackW,trackY+4.0f*scale),C(58,60,64,(int)(220*a)),2.0f*scale);
            dl->AddRectFilled(ImVec2(trackX,trackY),ImVec2(trackX+trackW*value,trackY+4.0f*scale),C(190,193,199,(int)(235*a)),2.0f*scale);
            char valueText[12];snprintf(valueText,sizeof(valueText),"%d",(int)(value*100.0f));
            dl->AddText(ImVec2(right-22.0f*scale,ry+7.0f*scale),selected?C(245,246,248,alpha):C(190,192,197,alpha),valueText);
        } else if(items[i].type==MENU_TOGGLE) {
            const float on=g_levelValues[depth][i]?1.0f:0.0f;
            const float sw=31.0f*scale,sh=16.0f*scale,sx=right-sw,sy=ry+7.0f*scale;
            dl->AddRectFilled(ImVec2(sx,sy),ImVec2(sx+sw,sy+sh),on>0.5f?C(177,180,186,(int)(230*a)):C(58,60,64,(int)(220*a)),8.0f*scale);
            dl->AddCircleFilled(ImVec2(sx+8.0f*scale+(sw-16.0f*scale)*on,sy+sh*0.5f),6.0f*scale,C(245,246,248,(int)(250*a)),12);
        } else {
            dl->AddText(ImVec2(right-35.0f*scale,ry+(rowH-14.0f*scale)*0.5f),C(130,132,137,(int)(225*a)),"OPEN");
        }
    }
    dl->PopClipRect();
    DrawReferenceFooter(dl,x,footerY,menuW,footerH,g_levelSel[depth],count,alpha);
}
static void DrawMenu(uint32_t w,uint32_t h) {
    const float baseW=400.0f,baseH=520.0f;
    const float fitW=(float)w*0.90f/baseW,fitH=(float)h*0.90f/baseH;
    float scale=fminf(1.0f,fminf(fitW,fitH));
    if(scale<0.55f) scale=0.55f;
    ImGui::GetIO().FontGlobalScale=scale;
    const float mw=baseW*scale,mh=baseH*scale;
    const float eased=g_openAnim*g_openAnim*(3.0f-2.0f*g_openAnim);
    if(!g_menuPositioned) { g_menuX=((float)w-mw)*0.5f; g_menuY=((float)h-mh)*0.5f; }
    const float maxX=fmaxf(4.0f,(float)w-mw-4.0f),maxY=fmaxf(4.0f,(float)h-mh-4.0f);
    if(g_menuX<4.0f)g_menuX=4.0f;if(g_menuX>maxX)g_menuX=maxX;
    if(g_menuY<4.0f)g_menuY=4.0f;if(g_menuY>maxY)g_menuY=maxY;
    const float x=g_menuPositioned?g_menuX:((float)w-mw)*0.5f;
    const float y=g_menuPositioned?g_menuY:((float)h-mh)*0.5f;

    ImGui::SetNextWindowPos(ImVec2(x,y),ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(mw,mh),ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,9.0f*scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,1.0f*scale);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(0.03f,0.03f,0.035f,0.98f));
    ImGui::Begin("##SOLACE_MENU",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|
        ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollWithMouse);

    ImDrawList* dl=ImGui::GetWindowDrawList();
    const ImVec2 p=ImGui::GetWindowPos();
    const float headerH=42.0f*scale,footerH=30.0f*scale;
    const float rowH=(mh-headerH-footerH-6.0f*scale)/12.0f;
    const float listTop=p.y+headerH+3.0f*scale;
    const float listBottom=listTop+12.0f*rowH;
    const int rootAlpha=(int)(255.0f*(1.0f-g_subRootAnim));

    dl->AddRectFilled(p,ImVec2(p.x+mw,p.y+mh),C(8,8,9,(int)(250.0f*(1.0f-g_subRootAnim))),9.0f*scale);
    dl->AddRect(p,ImVec2(p.x+mw,p.y+mh),C(45,47,51,(int)(175.0f*(1.0f-g_subRootAnim))),9.0f*scale,0,1.0f*scale);
    dl->AddRectFilled(ImVec2(p.x+1,p.y+1),ImVec2(p.x+mw-1,p.y+headerH),
        C(12,13,15,(int)(250.0f*(1.0f-g_subRootAnim))),8.0f*scale);
    DrawReferenceParticles(dl,p.x+3,p.y+3,mw-6,mh-6,rootAlpha);

    DrawSolaceLogo(dl,ImVec2(p.x+11.0f*scale,p.y+7.0f*scale),
        ImVec2(p.x+33.0f*scale,p.y+34.0f*scale),rootAlpha);
    dl->AddText(ImGui::GetFont(),18.0f*scale,ImVec2(p.x+42.0f*scale,p.y+10.0f*scale),
        C(239,240,242,rootAlpha),"Solace");

    dl->PushClipRect(ImVec2(p.x+4,listTop),ImVec2(p.x+mw-4,listBottom),true);
    const float selectedY=listTop+g_selectionVisual*rowH;
    dl->AddRectFilled(ImVec2(p.x+6.0f*scale,selectedY+1.0f*scale),
        ImVec2(p.x+mw-6.0f*scale,selectedY+rowH-2.0f*scale),C(246,247,248,rootAlpha),5.0f*scale);
    for(int i=0;i<12;i++) {
        const float ry=listTop+i*rowH;
        const bool selected=(i==g_sel);
        const ImU32 text=selected?C(22,23,25,rootAlpha):C(194,196,201,rootAlpha);
        dl->AddText(ImVec2(p.x+17.0f*scale,ry+(rowH-16.0f*scale)*0.5f),text,kVisualCategories[i]);
        const char* dots="...";
        const ImVec2 ds=ImGui::CalcTextSize(dots);
        dl->AddText(ImVec2(p.x+mw-ds.x-17.0f*scale,ry+(rowH-16.0f*scale)*0.5f),
            selected?C(42,43,46,rootAlpha):C(102,104,109,rootAlpha),dots);
    }
    dl->PopClipRect();
    if(g_submenuDraw<0) DrawReferenceFooter(dl,p.x,p.y+mh-footerH,mw,footerH,g_sel,12,rootAlpha);
    if(g_submenuDraw>=0) DrawSubmenu(dl,p,mw,mh,scale);
    if(g_dragMode) dl->AddText(ImVec2(p.x+mw-48.0f*scale,p.y+16.0f*scale),C(210,212,216,235),"MOVE");

    // Apply one uniform opacity to every menu vertex, including custom draw-list
    // graphics and the window background. Toasts are drawn separately afterward.
    const float menuOpacity=(g_openAnim*g_openAnim*(3.0f-2.0f*g_openAnim));
    for(int vertex=0;vertex<dl->VtxBuffer.Size;vertex++) {
        ImDrawVert& v=dl->VtxBuffer[vertex];
        const int vertexAlpha=(int)((float)((v.col>>IM_COL32_A_SHIFT)&0xFF)*menuOpacity);
        v.col=(v.col&~IM_COL32_A_MASK)|((ImU32)vertexAlpha<<IM_COL32_A_SHIFT);
    }

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
}
static void DrawToast(uint32_t w) {
    const uint64_t now=sceKernelGetProcessTime();
    const float duration=g_toastDuration;
    const float gap=5.0f, width=322.0f, height=68.0f;
    char messages[5][160] = {};
    uint64_t times[5] = {};
    uint64_t forcedFadeAt=0;
    int count=0;

    LockToast();
    for(int i=0;i<g_toastCount && i<5;i++) {
        strncpy(messages[i],g_toasts[i],sizeof(messages[i])-1);
        times[i]=g_toastTimes[i];
    }
    count=g_toastCount>5?5:g_toastCount;
    forcedFadeAt=g_toastForcedFadeAt;
    UnlockToast();

    bool removeFirst=false;
    if(count>0) {
        const float oldestAge=(float)(now-times[0])/1000000.0f;
        if(oldestAge>=duration) removeFirst=true;
        if(forcedFadeAt && now>=forcedFadeAt &&
           (float)(now-forcedFadeAt)/1000000.0f>=0.30f) removeFirst=true;
    }

    if(removeFirst) {
        LockToast();
        for(int i=1;i<g_toastCount;i++) {
            strncpy(g_toasts[i-1],g_toasts[i],sizeof(g_toasts[i-1])-1);
            g_toasts[i-1][sizeof(g_toasts[i-1])-1]=0;
            g_toastTimes[i-1]=g_toastTimes[i];
            g_toastYVisual[i-1]=g_toastYVisual[i];
            g_toastYInitialized[i-1]=g_toastYInitialized[i];
        }
        if(g_toastCount>0) {
            g_toastCount--;
            g_toasts[g_toastCount][0]=0;
            g_toastTimes[g_toastCount]=0;
        }
        g_toastForcedFadeAt=0;
        if(g_toastHead!=g_toastTail && g_toastCount<5) {
            strncpy(g_toasts[g_toastCount],g_toastQueue[g_toastHead],sizeof(g_toasts[0])-1);
            g_toasts[g_toastCount][sizeof(g_toasts[0])-1]=0;
            g_toastTimes[g_toastCount]=now;
            g_toastCount++;
            g_toastHead=(g_toastHead+1)%6;
        }
        // Refresh the draw snapshot immediately after removing the oldest
        // toast. Returning here leaves one empty frame and causes the stack
        // to visibly flicker while the remaining notifications shift.
        memset(messages,0,sizeof(messages));
        memset(times,0,sizeof(times));
        for(int i=0;i<g_toastCount && i<5;i++) {
            strncpy(messages[i],g_toasts[i],sizeof(messages[i])-1);
            times[i]=g_toastTimes[i];
        }
        count=g_toastCount>5?5:g_toastCount;
        forcedFadeAt=g_toastForcedFadeAt;
        UnlockToast();
    }

    const float stackHeight=count*height+(count-1)*gap;
    const float stackTop=((float)g_screenH-stackHeight)*0.5f;
    const float menuCenterX=g_menuX+200.0f;
    // Place the toast stack opposite the menu; a centered/default menu uses the left side.
    const bool menuOnRight=(menuCenterX>(float)g_screenW*0.5f+24.0f);
    const float stackX=menuOnRight?26.0f:fmaxf(26.0f,(float)g_screenW-width-26.0f);

    for(int i=0;i<count;i++) {
        if(!messages[i][0] || !times[i]) continue;
        const float age=(float)(now-times[i])/1000000.0f;
        float a=1.0f;
        if(age<0.18f) a=age/0.18f;
        else if(age>duration-0.55f) a=(duration-age)/0.55f;
        if(i==0 && forcedFadeAt && now>=forcedFadeAt) {
            const float forcedAge=(float)(now-forcedFadeAt)/1000000.0f;
            const float forcedAlpha=1.0f-forcedAge/0.30f;
            if(forcedAlpha<a) a=forcedAlpha;
        }
        if(a<0) a=0; if(a>1) a=1;
        const float x=stackX+(menuOnRight?-1.0f:1.0f)*(1.0f-a)*18.0f;
        const float targetY=stackTop+i*(height+gap);
        if(!g_toastYInitialized[i]) {
            g_toastYVisual[i]=targetY;
            g_toastYInitialized[i]=true;
        } else {
            const float stackMoveStep=1.0f-expf(-ImGui::GetIO().DeltaTime*4.0f);
            g_toastYVisual[i]+=(targetY-g_toastYVisual[i])*stackMoveStep;
        }
        const float y=g_toastYVisual[i];
        ImDrawList* dl=ImGui::GetForegroundDrawList();
        const int alpha=(int)(246*a);
        dl->AddRectFilled(ImVec2(x,y),ImVec2(x+width,y+height),C(13,14,16,alpha),8.0f);
        dl->AddRect(ImVec2(x,y),ImVec2(x+width,y+height),C(91,94,100,(int)(205*a)),8.0f,0,1.0f);
        dl->AddRectFilled(ImVec2(x+1,y+1),ImVec2(x+width-1,y+3),C(174,177,183,(int)(230*a)),7.0f);
        dl->AddRectFilled(ImVec2(x+7,y+7),ImVec2(x+37,y+50),C(34,36,40,(int)(245*a)),5.0f);
        dl->AddRect(ImVec2(x+7,y+7),ImVec2(x+37,y+50),C(105,108,114,(int)(210*a)),5.0f,0,1.0f);
        // The source logo is portrait-oriented; give it a wider draw rectangle
        // so it keeps its proportions instead of appearing horizontally squeezed.
        DrawSolaceLogo(dl,ImVec2(x+9,y+12),ImVec2(x+35,y+45),alpha);
        dl->AddText(ImVec2(x+45,y+9),C(245,246,248,alpha),"Solace");
        char toastFit[128]; FitLabel(toastFit,sizeof(toastFit),messages[i],width-57.0f);
        dl->AddText(ImVec2(x+45,y+29),C(205,208,213,alpha),toastFit);
        dl->AddRectFilled(ImVec2(x+10,y+height-4),ImVec2(x+width-10,y+height-2),C(61,64,70,(int)(205*a)),1.0f);
        dl->AddRectFilled(ImVec2(x+10,y+height-4),ImVec2(x+10+(width-20)*(1.0f-age/duration),y+height-2),C(190,193,199,(int)(235*a)),1.0f);
    }
    for(int i=count;i<5;i++) g_toastYInitialized[i]=false;
}
static void ResetSetting(int page,int item) {
    if(page<0||page>=PAGE_COUNT||item<0||item>=12) return;
    g_values[page][item]=(item==1||item==4);
    g_toggleAnim[page][item]=g_values[page][item]?1.0f:0.0f;
    g_sliders[page][item]=0.5f;
    g_selectors[page][item]=0;
    OvNotify("%s reset",kLabels[page][item]);
}
static void ResetPage(int page) {
    if(page<0||page>=PAGE_COUNT) return;
    for(int i=0;i<12;i++) { g_values[page][i]=false; g_toggleAnim[page][i]=0.0f; g_sliders[page][i]=0.5f; g_selectors[page][i]=0; }
    g_values[page][1]=true; g_values[page][4]=true; g_lastSel[page]=0;
    OvNotify("%s settings reset",kPages[page]);
}
static void ResetAll() {
    for(int p=0;p<PAGE_COUNT;p++) {
        for(int i=0;i<12;i++) { g_values[p][i]=false; g_toggleAnim[p][i]=0.0f; g_sliders[p][i]=0.5f; g_selectors[p][i]=0; }
        g_values[p][1]=true; g_values[p][4]=true; g_lastSel[p]=0;
    }
    memset(g_favorites,0,sizeof(g_favorites));
    memset(g_recentPage,0,sizeof(g_recentPage)); memset(g_recentItem,0,sizeof(g_recentItem)); g_recentCount=0;
    g_page=PAGE_HOME; g_sel=0; g_viewMode=0; g_search[0]=0;
    OvNotify("Solace preferences reset");
}
static bool HandleSafeMenuAction(const char* label) {
    if(!label) return false;
    if(strcmp(label,"Save Configuration")==0) {
        SaveConfig();
        return true;
    }
    if(strcmp(label,"Load Configuration")==0) {
        LoadConfig();
        return true;
    }
    if(strcmp(label,"Reset Interface")==0 || strcmp(label,"Reset All Settings")==0) {
        ResetAll();
        return true;
    }
    if(strcmp(label,"Reset Interface Layout")==0) {
        g_menuPositioned=false;
        g_dragMode=false;
        g_menuX=0.0f;
        g_menuY=0.0f;
        memset(g_levelScroll,0,sizeof(g_levelScroll));
        memset(g_levelSelectionVisual,0,sizeof(g_levelSelectionVisual));
        OvNotify("Interface layout reset");
        return true;
    }
    if(strcmp(label,"Reset Controller Settings")==0) {
        memset(g_levelValues[2],0,sizeof(g_levelValues[2]));
        memset(g_levelSliders[2],0,sizeof(g_levelSliders[2]));
        g_navHeldButton=0;
        g_navNextAt=0;
        g_navHeldAt=0;
        g_circleTracking=false;
        g_circleLongFired=false;
        OvNotify("Controller settings reset");
        return true;
    }
    if(strcmp(label,"Clear Notifications")==0) {
        LockToast();
        memset(g_toasts,0,sizeof(g_toasts));
        memset(g_toastYVisual,0,sizeof(g_toastYVisual));
        memset(g_toastYInitialized,0,sizeof(g_toastYInitialized));
        memset(g_toastTimes,0,sizeof(g_toastTimes));
        memset(g_toastQueue,0,sizeof(g_toastQueue));
        g_toastCount=0;
        g_toastHead=0;
        g_toastTail=0;
        g_toastForcedFadeAt=0;
        UnlockToast();
        return true;
    }
    if(strcmp(label,"Clear Search")==0) {
        g_search[0]=0;
        g_viewMode=0;
        OvNotify("Search cleared");
        return true;
    }
    return false;
}
static ImU32 Accent(int alpha) {
    return C(174,177,183,alpha);
}
static const char* ThemeName() {
    return "Monochrome";
}
static const char* ItemHint(int page,int item) {
    if(page==PAGE_SETTINGS&&item==1) return "FIXED BLACK / GREY / WHITE PALETTE";
    if(page==PAGE_SETTINGS&&item==5) return "D-PAD LEFT/RIGHT  /  NOTIFICATION TIME";
    if(page==PAGE_SETTINGS&&item==7) return "D-PAD LEFT/RIGHT  /  MENU SCALE";
    if(item==7) return "D-PAD LEFT/RIGHT  /  ADJUST VALUE";
    if(item==3||item==9) return "D-PAD LEFT/RIGHT  /  CYCLE CHOICES";
    if(item==4||item==5||item==6||item==10||item==11) return "X  /  OPEN SUBMENU";
    return "X  /  TOGGLE OPTION     L3  /  FAVORITE";
}
static void Adjust(int dir) {
    RecordRecent(g_page,g_sel);
    const int i=g_sel, p=g_page;
    if(p==PAGE_SETTINGS && (i==1||i==5)) { const int maxChoice=i==1?1:3; g_selectors[p][i]=(g_selectors[p][i]+dir+maxChoice)%maxChoice; if(i==1) OvNotify("Palette: %s",ThemeName()); else OvNotify("Notification duration: %s",g_selectors[p][i]==0?"2 seconds":g_selectors[p][i]==1?"3.2 seconds":"5 seconds"); return; }
    if(i==7) {
        g_sliders[p][i]+=0.05f*(float)dir;
        if(g_sliders[p][i]<0.0f)g_sliders[p][i]=0.0f;
        if(g_sliders[p][i]>1.0f)g_sliders[p][i]=1.0f;
    } else if(i==3 || i==9) {
        g_selectors[p][i]=(g_selectors[p][i]+dir+3)%3;
    } else if(i==6 || i==11) {
        if(dir>0) OvNotify("Action slot is ready for its feature handler");
    } else {
        g_values[p][i]=!g_values[p][i];
        OvNotify("%s: %s",kLabels[p][i],g_values[p][i]?"ON":"OFF");
    }
}
}
namespace OvMenu {
void Init() {
    EnsureSolaceFolders();
    ImGui::CreateContext();
    ImGuiIO& io=ImGui::GetIO(); io.IniFilename=nullptr;
    ImFontConfig cfg; cfg.FontDataOwnedByAtlas=false;
    io.Fonts->AddFontFromMemoryTTF((void*)ov_font_noto,(int)(ov_font_noto_end-ov_font_noto),20.0f,&cfg);
    ImGuiStyle& s=ImGui::GetStyle();
    s.WindowRounding=11.0f; s.FrameRounding=5.0f; s.GrabRounding=5.0f;
    s.WindowPadding=ImVec2(0,0); s.Colors[ImGuiCol_WindowBg]=ImVec4(0.035f,0.038f,0.042f,0.96f);
    for(int p=0;p<PAGE_COUNT;p++) { g_sliders[p][7]=0.50f; g_values[p][1]=true; g_values[p][4]=true; for(int i=0;i<12;i++) g_toggleAnim[p][i]=g_values[p][i]?1.0f:0.0f; }
    LoadConfig(true);
    g_toastDuration=g_selectors[PAGE_SETTINGS][5]==0?2.0f:g_selectors[PAGE_SETTINGS][5]==1?3.2f:5.0f;
    static bool launchNotificationSent=false;
    if(!launchNotificationSent) {
        const bool localIconCopyReady = EnsureNotificationIconFile();
        // ShellUI cannot read the plugin's /data mount. PS4-Notify documents
        // web image URIs as a supported source, so serve the embedded logo
        // from this public, version-controlled PNG instead.
        const char* iconUri = "https://raw.githubusercontent.com/j4yc5b/SOLACE/main/assets/Solace_icon.png";
        OrbisNotificationRequest request = {};
        request.type = NotificationRequest;
        request.targetId = -1;
        request.useIconImageUri = 1;
        strncpy(request.message,"Solace loaded",sizeof(request.message)-1);
        strncpy(request.iconUri,iconUri,sizeof(request.iconUri)-1);
        const int notifyResult=sceKernelSendNotificationRequest(0,&request,sizeof(request),0);
        OvLog("[SOLACE] PS4 launch notification result: %d (remote icon URI submitted; local copy: %s)",
              notifyResult,localIconCopyReady?"verified":"failed");

        // Send the controller hint as a second notification using the same
        // hosted Solace icon, after the startup notification has been queued.
        sceKernelUsleep(500000);
        OrbisNotificationRequest hintRequest = {};
        hintRequest.type = NotificationRequest;
        hintRequest.targetId = -1;
        hintRequest.useIconImageUri = 1;
        strncpy(hintRequest.message,"R3 + R1 to open",sizeof(hintRequest.message)-1);
        strncpy(hintRequest.iconUri,iconUri,sizeof(hintRequest.iconUri)-1);
        const int hintNotifyResult=sceKernelSendNotificationRequest(0,&hintRequest,sizeof(hintRequest),0);
        OvLog("[SOLACE] controller hint notification result: %d",hintNotifyResult);

        launchNotificationSent=true;
    }
    OvLog("[SOLACE] UI context ready");
}
bool IsOpen(){return g_open;}
void SetFps(float fps){g_fps=fps;}
void Notify(const char* msg) {
    if(!msg || !msg[0]) return;
    const uint64_t now=sceKernelGetProcessTime();
    LockToast();
    if(g_toastCount<5) {
        strncpy(g_toasts[g_toastCount],msg,sizeof(g_toasts[0])-1);
        g_toasts[g_toastCount][sizeof(g_toasts[0])-1]=0;
        g_toastTimes[g_toastCount]=now;
        g_toastCount++;
    } else {
        const int next=(g_toastTail+1)%6;
        if(next!=g_toastHead) {
            strncpy(g_toastQueue[g_toastTail],msg,sizeof(g_toastQueue[0])-1);
            g_toastQueue[g_toastTail][sizeof(g_toastQueue[0])-1]=0;
            g_toastTail=next;
        }
        if(!g_toastForcedFadeAt) g_toastForcedFadeAt=now;
    }
    UnlockToast();
}
uint32_t OnPad(uint32_t buttons,uint8_t,uint8_t,bool touchActive,uint16_t touchX,uint16_t touchY) {
    const uint32_t prev=g_prevButtons;
    const uint32_t pressed=buttons&~prev;
    const uint32_t nav=NavigationRepeat(buttons,pressed);
    g_prevButtons=buttons;

    if(!g_open) {
        const uint32_t combo=OV_BTN_R3|OV_BTN_R1;
        if((buttons&combo)==combo && (prev&combo)!=combo) {
            g_open=true; g_submenu=-1; g_submenuDraw=-1; g_subAnim=0.0f; g_menuDepth=0;
            g_sel=0; g_selectionVisual=0.0f; g_selectionTarget=0;
            g_subSel=0; g_subSelectionVisual=0.0f;
            memset(g_levelSel,0,sizeof(g_levelSel)); memset(g_levelScroll,0,sizeof(g_levelScroll));
            memset(g_levelSelectionVisual,0,sizeof(g_levelSelectionVisual));
            g_circleTracking=false; g_circleLongFired=false; g_dragTouching=false;
            OvLog("[Solace] menu opened (R3 + R1)");
            return combo;
        }
        return 0;
    }

    // Only consume controls Solace owns. Unused game controls remain untouched.
    const uint32_t menuUsed=OV_BTN_UP|OV_BTN_DOWN|OV_BTN_CROSS|OV_BTN_CIRCLE|OV_BTN_TOUCHPAD|
        (g_submenu>=0 ? (OV_BTN_LEFT|OV_BTN_RIGHT) : 0u);

    if(buttons&OV_BTN_CIRCLE) {
        if(!g_circleTracking) {
            g_circleTracking=true; g_circleDownAt=sceKernelGetProcessTime(); g_circleLongFired=false;
        }
        if(!g_circleLongFired && sceKernelGetProcessTime()-g_circleDownAt>=550000) {
            g_open=false; g_circleLongFired=true; g_dragTouching=false;
            OvLog("[Solace] menu closed (Circle hold)");
        }
        return OV_BTN_CIRCLE;
    }
    if(g_circleTracking) {
        if(!g_circleLongFired) {
            if(g_submenu>=0) {
                if(g_menuDepth>1) {
                    g_menuDepth=1;
                    g_subTransitionAt=sceKernelGetProcessTime();
                    OvLog("[Solace] nested submenu back (Circle tap)");
                } else {
                    g_menuDepth=0; g_submenu=-1;
                    g_subTransitionAt=sceKernelGetProcessTime();
                    OvLog("[Solace] submenu back (Circle tap)");
                }
            } else {
                g_open=false;
                OvLog("[Solace] menu closed (Circle tap)");
            }
        }
        g_circleTracking=false; g_circleDownAt=0; g_circleLongFired=false;
        return OV_BTN_CIRCLE;
    }
    if(!g_open) return 0;

    const uint64_t touchNow=sceKernelGetProcessTime();
    if(pressed&OV_BTN_TOUCHPAD) {
        if(g_touchClickPending && touchNow-g_touchClickAt<=350000) {
            g_dragMode=!g_dragMode; g_touchClickPending=false; g_dragTouching=false;
            if(g_dragMode) {
                const float dragW=440.0f, dragH=520.0f;
                float fitW=(float)g_screenW*0.90f/dragW, fitH=(float)g_screenH*0.90f/dragH;
                float scale=fminf(1.0f,fminf(fitW,fitH));
                if(scale<0.55f) scale=0.55f;
                if(!g_menuPositioned) {
                    g_menuX=((float)g_screenW-dragW*scale)*0.5f;
                    g_menuY=((float)g_screenH-dragH*scale)*0.5f;
                }
                g_menuPositioned=true;
            }
        } else {
            g_touchClickPending=true; g_touchClickAt=touchNow;
        }
        return OV_BTN_TOUCHPAD;
    }
    if(g_touchClickPending && touchNow-g_touchClickAt>350000) g_touchClickPending=false;

    if(g_dragMode && touchActive) {
        if(!g_dragTouching) {
            g_lastTouchX=touchX; g_lastTouchY=touchY; g_dragTouching=true;
        } else {
            const int dx=(int)touchX-(int)g_lastTouchX, dy=(int)touchY-(int)g_lastTouchY;
            g_menuX+=(float)dx*(float)g_screenW/1920.0f;
            g_menuY+=(float)dy*(float)g_screenH/942.0f;
            g_menuPositioned=true; g_lastTouchX=touchX; g_lastTouchY=touchY;
        }
    } else if(!touchActive) g_dragTouching=false;

    if(g_submenu>=0) {
        const int depth=(g_menuDepth<1)?1:(g_menuDepth>2?2:g_menuDepth);
        const int count=CurrentMenuCount();
        const MenuItem* items=CurrentMenuItems();
        if(count>0 && items) {
            if(g_levelSel[depth]<0 || g_levelSel[depth]>=count)
                g_levelSel[depth]=0;
            if(nav&OV_BTN_DOWN) g_levelSel[depth]=(g_levelSel[depth]+1)%count;
            else if(nav&OV_BTN_UP) g_levelSel[depth]=(g_levelSel[depth]+count-1)%count;
            const MenuItem* selected=&items[g_levelSel[depth]];
            if(nav&OV_BTN_LEFT) {
                if(selected->type==MENU_SLIDER) g_levelSliders[depth][g_levelSel[depth]]=fmaxf(0.0f,g_levelSliders[depth][g_levelSel[depth]]-0.05f);
                else if(selected->type==MENU_TOGGLE) g_levelValues[depth][g_levelSel[depth]]=false;
            } else if(nav&OV_BTN_RIGHT) {
                if(selected->type==MENU_SLIDER) g_levelSliders[depth][g_levelSel[depth]]=fminf(1.0f,g_levelSliders[depth][g_levelSel[depth]]+0.05f);
                else if(selected->type==MENU_TOGGLE) g_levelValues[depth][g_levelSel[depth]]=true;
            }
            if(pressed&OV_BTN_CROSS) {
                if(selected->type==MENU_BRANCH && selected->children && selected->childCount>0 && depth<2) {
                    g_menuDepth=depth+1; g_levelSel[g_menuDepth]=0; g_levelScroll[g_menuDepth]=0.0f;
                    g_levelSelectionVisual[g_menuDepth]=0.0f;
                    memset(g_levelValues[g_menuDepth],0,sizeof(g_levelValues[g_menuDepth]));
                    memset(g_levelSliders[g_menuDepth],0,sizeof(g_levelSliders[g_menuDepth]));
                    g_subTransitionAt=sceKernelGetProcessTime();
                } else if(selected->type==MENU_TOGGLE) {
                    g_levelValues[depth][g_levelSel[depth]]=!g_levelValues[depth][g_levelSel[depth]];
                } else if(selected->type==MENU_ACTION) {
                    if(!HandleSafeMenuAction(selected->label))
                        OvNotify("%s: not connected yet",selected->label);
                }
            }
        }
    } else {
        if(nav&OV_BTN_DOWN) g_sel=(g_sel+1)%12;
        else if(nav&OV_BTN_UP) g_sel=(g_sel+11)%12;
        if(pressed&OV_BTN_CROSS) {
            g_submenu=g_sel; g_submenuDraw=g_sel; g_menuDepth=1;
            g_levelSel[1]=0; g_levelScroll[1]=0.0f; g_levelSelectionVisual[1]=0.0f;
            memset(g_levelValues[1],0,sizeof(g_levelValues[1]));
            memset(g_levelSliders[1],0,sizeof(g_levelSliders[1]));
            g_subSel=0; g_subSelectionVisual=0.0f; g_subAnim=0.0f; g_subRootAnim=0.0f;
            g_subTransitionAt=sceKernelGetProcessTime();
        }
    }
    return menuUsed;
}
ImDrawData* Frame(uint32_t w,uint32_t h) {
    if(!OvGnm::FontTexture()) return nullptr;
    EnsureSolaceLogoTexture();
    LockToast();
    const bool hasToast=g_toastCount>0;
    UnlockToast();
    if(!g_open && g_openAnim<=0.01f && !hasToast) return nullptr;
    ImGuiIO& io=ImGui::GetIO();
    g_screenW=w; g_screenH=h;
    io.DisplaySize=ImVec2((float)w,(float)h); io.DeltaTime=1.0f/60.0f;
    io.Fonts->SetTexID((ImTextureID)(intptr_t)OvGnm::FontTexture());
    const float target=g_open?1.0f:0.0f;
    if(g_sel<0) g_sel=0; if(g_sel>11) g_sel=11;
    if(g_sel!=g_selectionTarget) g_selectionTarget=g_sel;
    const float selectionGoal=(float)g_selectionTarget;
    const float selectionStep=1.0f-expf(-io.DeltaTime*34.0f);
    g_selectionVisual+=(selectionGoal-g_selectionVisual)*selectionStep;
    if(g_selectionVisual<0.0f) g_selectionVisual=0.0f;
    if(g_selectionVisual>11.0f) g_selectionVisual=11.0f;
    if(fabsf(selectionGoal-g_selectionVisual)<0.002f) g_selectionVisual=selectionGoal;
    const float closeSpeed=6.75f; // Smooth full-opacity fade-out, roughly one second.
    const float speed=io.DeltaTime*(target<g_openAnim?closeSpeed:6.0f);
    const float toggleStep=1.0f-expf(-io.DeltaTime*15.0f);
    const bool enteringSubmenu=g_submenu>=0;
    const float subTarget=enteringSubmenu?1.0f:0.0f;
    const float rootTarget=enteringSubmenu?1.0f:0.0f;
    const float submenuFadeStep=1.0f-expf(-io.DeltaTime*10.0f);
    g_subAnim+=(subTarget-g_subAnim)*submenuFadeStep;
    g_subRootAnim+=(rootTarget-g_subRootAnim)*submenuFadeStep;
    const float subSelStep=1.0f-expf(-io.DeltaTime*26.0f);
    if(g_submenu>=0) {
        const int depth=(g_menuDepth<1)?1:(g_menuDepth>2?2:g_menuDepth);
        const int count=CurrentMenuCount();
        if(count>0) {
            if(g_levelSel[depth]<0) g_levelSel[depth]=0;
            if(g_levelSel[depth]>=count) g_levelSel[depth]=count-1;
            g_levelSelectionVisual[depth]+=(float(g_levelSel[depth])-g_levelSelectionVisual[depth])*subSelStep;
            if(g_levelSelectionVisual[depth]<0.0f) g_levelSelectionVisual[depth]=0.0f;
            if(g_levelSelectionVisual[depth]>(float)(count-1)) g_levelSelectionVisual[depth]=(float)(count-1);
            if(fabsf(float(g_levelSel[depth])-g_levelSelectionVisual[depth])<0.002f) g_levelSelectionVisual[depth]=(float)g_levelSel[depth];
        }
    }
    if(g_submenu<0 && g_subAnim<0.006f) g_submenuDraw=-1;
    for(int p=0;p<12;p++) for(int i=0;i<kSubItemCount;i++) {
        const float toggleGoal=g_subValues[p][i]?1.0f:0.0f;
        g_subToggleAnim[p][i]+=(toggleGoal-g_subToggleAnim[p][i])*toggleStep;
        if(fabsf(toggleGoal-g_subToggleAnim[p][i])<0.002f) g_subToggleAnim[p][i]=toggleGoal;
        g_subSliderAnim[p][i]+=(g_subSliders[p][i]-g_subSliderAnim[p][i])*toggleStep;
        if(fabsf(g_subSliders[p][i]-g_subSliderAnim[p][i])<0.002f) g_subSliderAnim[p][i]=g_subSliders[p][i];
    }
    g_toastDuration=g_selectors[PAGE_SETTINGS][5]==0?2.0f:g_selectors[PAGE_SETTINGS][5]==1?3.2f:5.0f;
    g_pageAnim+=(1.0f-g_pageAnim)*(g_values[PAGE_SETTINGS][10]?1.0f:(1.0f-expf(-io.DeltaTime*8.0f)));
    for(int p=0;p<PAGE_COUNT;p++) for(int i=0;i<12;i++) { const float goal=g_values[p][i]?1.0f:0.0f; g_toggleAnim[p][i]+=(goal-g_toggleAnim[p][i])*toggleStep; if(fabsf(goal-g_toggleAnim[p][i])<0.002f) g_toggleAnim[p][i]=goal; }
    // Closing always fades fully; the reduce-motion setting only affects opening.
    const float openAnimStep=(target<g_openAnim)?((speed>1.0f)?1.0f:speed):
        (g_values[PAGE_SETTINGS][10]?1.0f:((speed>1.0f)?1.0f:speed));
    g_openAnim+=(target-g_openAnim)*openAnimStep;
    ImGui::NewFrame();
    if(g_openAnim>0.01f) DrawMenu(w,h);
    DrawToast(w);
    ImGui::Render();
    return ImGui::GetDrawData();
}
} // namespace OvMenu
