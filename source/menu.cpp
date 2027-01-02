// HAVIK menu presentation and input layer.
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
 { "Interface theme", "Purple accent", "Animated transitions", "Custom notifications", "Controller navigation", "Show sidebar", "Show top tabs", "Scale", "Show FPS counter", "Show status bar", "Reduce motion", "Save configuration" }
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
static const int kSubItemCount = 6;
static const char* kSubLabels[kSubItemCount] = { "Example toggle", "Display indicator", "Show notification", "Effect intensity", "Advanced option", "Overlay opacity" };
static bool g_subValues[12][kSubItemCount] = {};
static float g_subToggleAnim[12][kSubItemCount] = {};
static float g_subSliders[12][kSubItemCount] = { {0,0,0,0.50f,0,0.75f} };
static float g_subSliderAnim[12][kSubItemCount] = { {0,0,0,0.50f,0,0.75f} };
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
static char g_toast[160] = {};
static uint64_t g_toastAt = 0;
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
static float g_subSelectionVisual = 0.0f;
static float g_viewScroll = 0.0f;
static int g_configSlot = 0;
static float g_toastDuration = 3.2f;
static uint64_t g_optionsDownAt = 0;
static bool g_optionsTracking = false, g_optionsLongFired = false;
static char g_toastQueue[5][160] = {};
static int g_toastHead = 0, g_toastTail = 0;
struct HavikConfig {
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
    HavikConfig cfg = {};
    memcpy(cfg.magic, "HAVIKQ2", 7);
    cfg.version = 2;
    memcpy(cfg.values, g_values, sizeof(g_values));
    memcpy(cfg.sliders, g_sliders, sizeof(g_sliders));
    memcpy(cfg.selectors, g_selectors, sizeof(g_selectors));
    memcpy(cfg.favorites, g_favorites, sizeof(g_favorites));
    memcpy(cfg.lastSel, g_lastSel, sizeof(g_lastSel));
    cfg.page = g_page;
    cfg.profileSlot = g_configSlot;
    char configPath[40]; snprintf(configPath,sizeof(configPath),"/data/HAVIK_%d.cfg",g_configSlot+1);
    int fd = sceKernelOpen(configPath, 0x601, 0777);
    if (fd < 0) { OvNotify("Could not save HAVIK config"); return; }
    int written=0;
    while(written<(int)sizeof(cfg)) {
        const int n=(int)sceKernelWrite(fd,((const char*)&cfg)+written,(int)sizeof(cfg)-written);
        if(n<=0) break;
        written+=n;
    }
    sceKernelClose(fd);
    OvNotify(written == (int)sizeof(cfg) ? "HAVIK config saved" : "Config save incomplete");
}
static void LoadConfig(bool quiet=false) {
    HavikConfig cfg = {};
    char configPath[40]; snprintf(configPath,sizeof(configPath),"/data/HAVIK_%d.cfg",g_configSlot+1);
    int fd = sceKernelOpen(configPath, 0, 0);
    if (fd < 0) { if(!quiet) OvNotify("No saved HAVIK config found"); return; }
    const int n = (int)sceKernelRead(fd, &cfg, sizeof(cfg));
    sceKernelClose(fd);
    if (n != (int)sizeof(cfg) || memcmp(cfg.magic, "HAVIKQ2", 7) || cfg.version != 2) {
        OvNotify("Saved config is invalid"); return;
    }
    memcpy(g_values, cfg.values, sizeof(g_values));
    memcpy(g_sliders, cfg.sliders, sizeof(g_sliders));
    memcpy(g_selectors, cfg.selectors, sizeof(g_selectors));
    memcpy(g_favorites, cfg.favorites, sizeof(g_favorites));
    memcpy(g_lastSel, cfg.lastSel, sizeof(g_lastSel));
    for(int p=0;p<PAGE_COUNT;p++) { if(g_lastSel[p]<0||g_lastSel[p]>=12) g_lastSel[p]=0; for(int i=0;i<12;i++) { if(g_sliders[p][i]<0.0f) g_sliders[p][i]=0.0f; if(g_sliders[p][i]>1.0f) g_sliders[p][i]=1.0f; const int maxChoice=(p==PAGE_SETTINGS&&i==1)?4:3; if(g_selectors[p][i]<0||g_selectors[p][i]>=maxChoice) g_selectors[p][i]=0; } }
    if(cfg.profileSlot>=0&&cfg.profileSlot<3) g_configSlot=cfg.profileSlot;
    if (cfg.page >= 0 && cfg.page < PAGE_COUNT) g_page = cfg.page;
    g_sel = g_lastSel[g_page];
    OvNotify("HAVIK config loaded");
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
            dl->AddRectFilled(a,b,C(102,37,155,226),4.0f);
            dl->AddRect(a,b,C(190,118,239,170),4.0f,0,1.0f);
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
    dl->AddRectFilled(ImVec2(px,py),ImVec2(px+panelW,py+panelH),C(13,9,21,248),8.0f);
    dl->AddRect(ImVec2(px,py),ImVec2(px+panelW,py+panelH),C(164,79,211,240),8.0f,0,1.2f);
    char line[64]; snprintf(line,sizeof(line),"SEARCH: %s",g_search);
    dl->AddText(ImVec2(px+12,py+10),C(245,232,255),line);
    dl->AddLine(ImVec2(px+10,py+31),ImVec2(px+panelW-10,py+31),C(108,61,137,170),1.0f);
    for(int i=0;i<keyCount;i++) {
        const int row=i/cols, col=i%cols;
        const float kx=px+12+col*42.0f, ky=py+40+row*28.0f;
        ImVec2 a(kx,ky), b(kx+36,ky+23);
        if(i==g_keyboardSel) dl->AddRectFilled(a,b,C(126,52,174,245),4.0f);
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
        const uint32_t bits=kHavikIconMasks[icon][y]; int x=0;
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
    dl->AddRectFilled(ImVec2(p.x+2,p.y+3),ImVec2(p.x+sz.x+2,p.y+sz.y+3),C(4,2,9,125),7.0f);
    dl->AddRectFilledMultiColor(p,ImVec2(p.x+sz.x,p.y+sz.y),C(20,14,31,238),C(20,14,31,238),C(45,13,75,242),C(45,13,75,242));
    dl->AddRect(p,ImVec2(p.x+sz.x,p.y+sz.y),C(112,48,164,175),7.0f,0,1.0f);
    dl->AddRectFilled(p,ImVec2(p.x+sz.x,p.y+29),C(12,9,19,245),7.0f);
    dl->AddRectFilled(ImVec2(p.x,p.y+22),ImVec2(p.x+sz.x,p.y+29),C(12,9,19,245));
    const ImVec2 titleSize=ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(p.x+(sz.x-titleSize.x)*0.5f,p.y+8),C(235,220,249),title);
    dl->AddLine(ImVec2(p.x+8,p.y+30),ImVec2(p.x+sz.x-8,p.y+30),C(121,60,165,145),1.0f);
    const float rowH=fminf(36.0f,fmaxf(29.0f,(sz.y-39.0f)/(float)(count>0?count:1)));
    for(int i=0;i<count;i++) {
        const int idx=first+i;
        const float y=p.y+35.0f+i*rowH;
        const bool selected=(idx==g_sel);
        const ImVec2 rowA(p.x+7,y), rowB(p.x+sz.x-7,y+26.0f);
        if(selected) {
            dl->AddRectFilled(rowA,rowB,Accent(226),4.0f);
            dl->AddRect(rowA,rowB,Accent(170),4.0f,0,1.0f);
            dl->AddRectFilled(ImVec2(rowA.x,rowA.y+5),ImVec2(rowA.x+2.5f,rowB.y-5),C(221,171,255),2.0f);
        } else if((i&1)==0) {
            dl->AddRectFilled(rowA,rowB,C(31,19,45,95),4.0f);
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
            dl->AddRectFilled(ImVec2(bx,by),ImVec2(right,by+2),C(74,56,88),1.0f);
            dl->AddRectFilled(ImVec2(bx,by),ImVec2(bx+barW*g_sliders[page][idx],by+2),C(190,93,255),1.0f);
        } else if(page==PAGE_SETTINGS && (idx==1||idx==5)) {
            const char* val=idx==1?ThemeName():(g_selectors[page][idx]==0?"2.0s":g_selectors[page][idx]==1?"3.2s":"5.0s"); const ImVec2 ts=ImGui::CalcTextSize(val);
            dl->AddRectFilled(ImVec2(right-ts.x-14,y+5),ImVec2(right+3,y+21),Accent(190),4.0f);
            dl->AddText(ImVec2(right-ts.x-7,y+7),C(255,245,255),val);
        } else if(idx==6 || idx==11) {
            const char* action=(idx==6)?"OPEN":"EDIT";
            const ImVec2 ts=ImGui::CalcTextSize(action);
            dl->AddRectFilled(ImVec2(right-ts.x-12,y+5),ImVec2(right+3,y+21),C(91,40,135,220),4.0f);
            dl->AddText(ImVec2(right-ts.x-5,y+7),C(238,211,255),action);
        } else if(idx==3 || idx==9) {
            const char* val=kChoices[g_selectors[page][idx]%3];
            const ImVec2 ts=ImGui::CalcTextSize(val);
            dl->AddRectFilled(ImVec2(right-ts.x-14,y+5),ImVec2(right+3,y+21),C(72,34,106,220),4.0f);
            dl->AddText(ImVec2(right-ts.x-7,y+7),C(220,185,250),val);
            dl->AddText(ImVec2(right-7,y+7),C(228,202,255), "v");
        } else {
            const float t=g_toggleAnim[page][idx];
            const ImVec2 a(right-25,y+6), b(right,y+21);
            dl->AddRectFilled(a,b,C((int)(49+102*t),(int)(35+14*t),(int)(64+145*t)),7.0f);
            dl->AddCircleFilled(ImVec2(a.x+7.5f+(b.x-a.x-15.0f)*t,y+13.5f),5.0f,C(248,243,255));
        }
    }
    dl->PopClipRect();
}
static const char* kVisualCategories[12] = {
    "Player", "Playerlist", "Session", "Spawner", "Vehicle", "World",
    "Recovery", "Miscellaneous", "Protections", "SCAPI", "Lua", "Settings"
};
static const char* kVisualDescriptions[12] = {
    "Player information and options.",
    "Player list and session overview.",
    "Session information and status.",
    "Spawn vehicles and other stuff.",
    "Vehicle information and options.",
    "World information and environment.",
    "Recovery section overview.",
    "Miscellaneous menu section.",
    "Protection section overview.",
    "SCAPI section overview.",
    "Lua section overview.",
    "SOLACE interface settings."
};
static void DrawSubmenu(ImDrawList* dl, const ImVec2& menuPos, float menuW,
                        float menuH, float scale) {
    if(g_submenuDraw<0 || g_submenuDraw>=12 || g_subAnim<=0.005f) return;
    const int page=g_submenuDraw;
    const float a=g_subAnim;
    const int alpha=(int)(255.0f*a);
    const float x=menuPos.x, y=menuPos.y;
    const float headerH=58.0f*scale, footerH=42.0f*scale;
    const float mainRowH=(menuH-(58.0f+34.0f+14.0f+42.0f)*scale)/12.0f;
    const float buttonH=mainRowH-2.0f*scale;
    const float listTop=y+headerH+8.0f*scale;
    const float listBottom=y+menuH-footerH-8.0f*scale;
    // Keep submenu rows anchored at the top; unused vertical room stays below them.
    const float firstY=listTop;

    dl->AddRectFilled(ImVec2(x,y),ImVec2(x+menuW,y+menuH),C(7,8,10,(int)(246*a)),8.0f*scale);
    dl->AddRect(ImVec2(x,y),ImVec2(x+menuW,y+menuH),C(76,78,84,(int)(175*a)),8.0f*scale,0,1.0f*scale);
    dl->AddRectFilled(ImVec2(x+1.0f*scale,y+1.0f*scale),
        ImVec2(x+menuW-1.0f*scale,y+headerH),C(13,14,17,(int)(252*a)),8.0f*scale);
    dl->AddRectFilled(ImVec2(x+1.0f*scale,y+headerH-8.0f*scale),
        ImVec2(x+menuW-1.0f*scale,y+headerH),C(13,14,17,(int)(252*a)));

    DrawSolaceLogo(dl,ImVec2(x+10.0f*scale,y+10.0f*scale),
        ImVec2(x+38.0f*scale,y+45.0f*scale),alpha);
    dl->AddText(ImGui::GetFont(),19.0f*scale,ImVec2(x+46.0f*scale,y+18.0f*scale),
        C(245,245,247,alpha),kVisualCategories[page]);
    dl->AddLine(ImVec2(x+10.0f*scale,y+headerH),ImVec2(x+menuW-10.0f*scale,y+headerH),
        C(72,74,80,(int)(145*a)),1.0f*scale);

    // Match the main menu's smoothly interpolated selection highlight.
    dl->PushClipRect(ImVec2(x+6.0f*scale,listTop),ImVec2(x+menuW-6.0f*scale,listBottom),true);
    const float highlightY=firstY+g_subSelectionVisual*mainRowH+scale;
    dl->AddRectFilled(ImVec2(x+8.0f*scale,highlightY),
        ImVec2(x+menuW-8.0f*scale,highlightY+buttonH),C(245,245,247,alpha),4.0f*scale);
    for(int i=0;i<kSubItemCount;i++) {
        const float ry=firstY+i*mainRowH;
        const float by=ry+scale;
        const bool selected=(i==g_subSel);
        const ImVec2 rowA(x+8.0f*scale,by), rowB(x+menuW-8.0f*scale,by+buttonH);
        if(!selected && (i&1)==0) dl->AddRectFilled(rowA,rowB,C(31,32,36,(int)(105*a)),4.0f*scale);

        const ImU32 text=selected?C(17,18,20,alpha):C(203,205,210,(int)(225*a));
        DrawRailIcon(dl,(page+i)%13,ImVec2(x+25.0f*scale,ry+mainRowH*0.5f),15.0f*scale,
            selected?C(28,29,32,alpha):C(157,160,167,(int)(210*a)));
        dl->AddText(ImVec2(x+43.0f*scale,ry+(mainRowH-14.0f*scale)*0.5f),text,kSubLabels[i]);
        if(i==3 || i==5) {
            char value[12]; snprintf(value,sizeof(value),"%d%%",(int)(g_subSliderAnim[page][i]*100.0f));
            const ImVec2 ts=ImGui::CalcTextSize(value);
            dl->AddText(ImVec2(x+menuW-ts.x-18.0f*scale,ry+(mainRowH-13.0f*scale)*0.5f),
                selected?C(35,36,39,alpha):C(181,184,191,(int)(220*a)),value);
            const float barW=54.0f*scale, bx=x+menuW-barW-18.0f*scale, sliderY=by+buttonH-5.0f*scale;
            dl->AddRectFilled(ImVec2(bx,sliderY),ImVec2(bx+barW,sliderY+2.0f*scale),C(100,102,108,(int)(190*a)),1.0f*scale);
            dl->AddRectFilled(ImVec2(bx,sliderY),ImVec2(bx+barW*g_subSliderAnim[page][i],sliderY+2.0f*scale),
                C(35,36,39,alpha),1.0f*scale);
        } else {
            const float box=13.0f*scale, bx=x+menuW-29.0f*scale, boxY=ry+(mainRowH-box)*0.5f;
            dl->AddRect(ImVec2(bx,boxY),ImVec2(bx+box,boxY+box),
                selected?C(50,51,54,alpha):C(130,133,140,(int)(210*a)),2.0f*scale,0,1.0f*scale);
            if(g_subToggleAnim[page][i]>0.5f)
                dl->AddRectFilled(ImVec2(bx+3.0f*scale,boxY+3.0f*scale),
                    ImVec2(bx+box-3.0f*scale,boxY+box-3.0f*scale),selected?C(30,31,34,alpha):C(205,207,212,(int)(230*a)),1.0f*scale);
        }
    }
    dl->PopClipRect();
    dl->AddRectFilled(ImVec2(x,y+menuH-footerH),ImVec2(x+menuW,y+menuH),C(9,10,12,(int)(245*a)));
    dl->AddLine(ImVec2(x+9.0f*scale,y+menuH-footerH),ImVec2(x+menuW-9.0f*scale,y+menuH-footerH),
        C(72,74,80,(int)(150*a)),1.0f*scale);
    const float hintTop=y+menuH-footerH;
    DrawControllerGlyph(dl,4,ImVec2(x+24.0f*scale,hintTop+7.0f*scale),8.0f*scale,a);
    DrawControllerGlyph(dl,5,ImVec2(x+24.0f*scale,hintTop+18.0f*scale),8.0f*scale,a);
    DrawControllerGlyph(dl,6,ImVec2(x+18.0f*scale,hintTop+12.5f*scale),8.0f*scale,a);
    DrawControllerGlyph(dl,7,ImVec2(x+30.0f*scale,hintTop+12.5f*scale),8.0f*scale,a);
    dl->AddText(ImVec2(x+37.0f*scale,hintTop+6.0f*scale),C(235,236,239,alpha),"NAVIGATE");
    DrawControllerGlyph(dl,3,ImVec2(x+143.0f*scale,hintTop+12.0f*scale),19.0f*scale,a);
    dl->AddText(ImVec2(x+158.0f*scale,hintTop+6.0f*scale),C(235,236,239,alpha),"MOVE MENU");
    DrawControllerGlyph(dl,8,ImVec2(x+271.0f*scale,hintTop+12.0f*scale),12.0f*scale,a);
    dl->AddText(ImVec2(x+281.0f*scale,hintTop+6.0f*scale),C(235,236,239,alpha),"SELECT");
    DrawControllerGlyph(dl,9,ImVec2(x+354.0f*scale,hintTop+12.0f*scale),12.0f*scale,a);
    dl->AddText(ImVec2(x+364.0f*scale,hintTop+6.0f*scale),C(235,236,239,alpha),"BACK");
}
static void DrawMenu(uint32_t w,uint32_t h) {
    const float baseW=440.0f, baseH=520.0f;
    const float fitW=(float)w*0.90f/baseW, fitH=(float)h*0.90f/baseH;
    float scale=fminf(1.0f,fminf(fitW,fitH));
    if(scale<0.55f) scale=0.55f;
    ImGui::GetIO().FontGlobalScale=scale;

    const float mw=baseW*scale, mh=baseH*scale;
    const float eased=g_openAnim*g_openAnim*(3.0f-2.0f*g_openAnim);
    const float actualW=mw, actualH=mh;
    const float centeredX=((float)w-actualW)*0.5f, centeredY=((float)h-actualH)*0.5f;
    if(!g_menuPositioned) { g_menuX=centeredX; g_menuY=centeredY; }
    const float maxX=fmaxf(4.0f,(float)w-actualW-4.0f), maxY=fmaxf(4.0f,(float)h-actualH-4.0f);
    if(g_menuX<4.0f) g_menuX=4.0f; if(g_menuX>maxX) g_menuX=maxX;
    if(g_menuY<4.0f) g_menuY=4.0f; if(g_menuY>maxY) g_menuY=maxY;
    const float x=g_menuPositioned?g_menuX:centeredX, y=g_menuPositioned?g_menuY:centeredY;

    ImGui::SetNextWindowPos(ImVec2(x,y),ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(actualW,actualH),ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,eased);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,8.0f*scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,1.0f*scale);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(0.025f,0.027f,0.032f,0.96f));
    ImGui::Begin("##HAVIK_MENU",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|
        ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollWithMouse);

    ImDrawList* dl=ImGui::GetWindowDrawList();
    const ImVec2 p=ImGui::GetWindowPos();
    const float headerH=58.0f*scale, searchH=34.0f*scale, footerH=42.0f*scale;
    const float listTop=p.y+headerH+searchH+7.0f*scale;
    const float listBottom=p.y+actualH-footerH-7.0f*scale;
    const float rowH=(listBottom-listTop)/12.0f;
    const int rootAlpha=(int)(255.0f*(1.0f-g_subAnim));

    dl->AddRectFilled(p,ImVec2(p.x+actualW,p.y+actualH),C(7,8,10,247),8.0f*scale);
    dl->AddRect(ImVec2(p.x,p.y),ImVec2(p.x+actualW,p.y+actualH),C(74,76,82,180),8.0f*scale,0,1.0f*scale);
    dl->AddRectFilled(ImVec2(p.x+1.0f*scale,p.y+1.0f*scale),
        ImVec2(p.x+actualW-1.0f*scale,p.y+headerH),C(13,14,17,252),8.0f*scale);
    dl->AddRectFilled(ImVec2(p.x+1.0f*scale,p.y+headerH-8.0f*scale),
        ImVec2(p.x+actualW-1.0f*scale,p.y+headerH),C(13,14,17,252));
    DrawSolaceLogo(dl,ImVec2(p.x+12.0f*scale,p.y+9.0f*scale),
        ImVec2(p.x+42.0f*scale,p.y+46.0f*scale),rootAlpha);
    dl->AddText(ImGui::GetFont(),21.0f*scale,ImVec2(p.x+50.0f*scale,p.y+17.0f*scale),
        C(245,245,248,rootAlpha),"SOLACE");

    // Search field is visible but deliberately not part of D-pad selection.
    const float searchY=p.y+headerH+3.0f*scale;
    dl->AddRectFilled(ImVec2(p.x+9.0f*scale,searchY),ImVec2(p.x+actualW-9.0f*scale,searchY+searchH-3.0f*scale),
        C(22,23,27,(int)(235*(1.0f-g_subAnim))),4.0f*scale);
    DrawControllerGlyph(dl,0,ImVec2(p.x+22.0f*scale,searchY+(searchH-3.0f*scale)*0.5f),22.0f*scale,1.0f-g_subAnim);
    dl->AddText(ImVec2(p.x+39.0f*scale,searchY+7.0f*scale),C(139,142,149,rootAlpha),"Search...");

    const float selectedY=listTop+g_selectionVisual*rowH;
    dl->AddRectFilled(ImVec2(p.x+8.0f*scale,selectedY+1.0f*scale),
        ImVec2(p.x+actualW-8.0f*scale,selectedY+rowH-1.0f*scale),C(246,246,248,rootAlpha),4.0f*scale);
    for(int i=0;i<12;i++) {
        const float ry=listTop+i*rowH;
        const bool selected=(i==g_sel);
        const ImU32 text=selected?C(18,19,21,rootAlpha):C(190,192,198,rootAlpha);
        DrawRailIcon(dl,i,ImVec2(p.x+25.0f*scale,ry+rowH*0.5f),15.0f*scale,
            selected?C(28,29,32,rootAlpha):C(125,128,135,rootAlpha));
        dl->AddText(ImVec2(p.x+43.0f*scale,ry+(rowH-14.0f*scale)*0.5f),text,kVisualCategories[i]);
        dl->AddText(ImVec2(p.x+actualW-25.0f*scale,ry+(rowH-14.0f*scale)*0.5f),
            selected?C(50,51,54,rootAlpha):C(91,94,101,rootAlpha),"...");
    }
    dl->AddRectFilled(ImVec2(p.x,p.y+actualH-footerH),ImVec2(p.x+actualW,p.y+actualH),C(9,10,12,245));
    dl->AddLine(ImVec2(p.x+9.0f*scale,p.y+actualH-footerH),ImVec2(p.x+actualW-9.0f*scale,p.y+actualH-footerH),
        C(65,67,73,150),1.0f*scale);
    const float hintTop=p.y+actualH-footerH;
    DrawControllerGlyph(dl,1,ImVec2(p.x+19.0f*scale,hintTop+12.0f*scale),15.0f*scale,1.0f);
    DrawControllerGlyph(dl,2,ImVec2(p.x+37.0f*scale,hintTop+12.0f*scale),17.0f*scale,1.0f);
    dl->AddText(ImVec2(p.x+51.0f*scale,hintTop+6.0f*scale),C(235,236,239,rootAlpha),"OPEN");
    DrawControllerGlyph(dl,3,ImVec2(p.x+111.0f*scale,hintTop+12.0f*scale),19.0f*scale,1.0f);
    dl->AddText(ImVec2(p.x+126.0f*scale,hintTop+6.0f*scale),C(235,236,239,rootAlpha),"MOVE MENU");
    DrawControllerGlyph(dl,4,ImVec2(p.x+254.0f*scale,hintTop+7.0f*scale),8.0f*scale,1.0f);
    DrawControllerGlyph(dl,5,ImVec2(p.x+254.0f*scale,hintTop+18.0f*scale),8.0f*scale,1.0f);
    DrawControllerGlyph(dl,6,ImVec2(p.x+248.0f*scale,hintTop+12.5f*scale),8.0f*scale,1.0f);
    DrawControllerGlyph(dl,7,ImVec2(p.x+260.0f*scale,hintTop+12.5f*scale),8.0f*scale,1.0f);
    dl->AddText(ImVec2(p.x+269.0f*scale,hintTop+6.0f*scale),C(235,236,239,rootAlpha),"NAVIGATE");
    DrawControllerGlyph(dl,8,ImVec2(p.x+142.0f*scale,hintTop+31.0f*scale),11.0f*scale,1.0f);
    dl->AddText(ImVec2(p.x+151.0f*scale,hintTop+25.0f*scale),C(235,236,239,rootAlpha),"SELECT");
    DrawControllerGlyph(dl,9,ImVec2(p.x+222.0f*scale,hintTop+31.0f*scale),11.0f*scale,1.0f);
    dl->AddText(ImVec2(p.x+231.0f*scale,hintTop+25.0f*scale),C(235,236,239,rootAlpha),"BACK / CLOSE");

    if(g_submenuDraw>=0) DrawSubmenu(dl,p,actualW,actualH,scale);
    if(g_dragMode) dl->AddText(ImVec2(p.x+actualW-49.0f*scale,p.y+19.0f*scale),C(215,216,221,235),"MOVE");

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
}
static void DrawToast(uint32_t w) {
    LockToast();
    char msg[160]; strncpy(msg,g_toast,sizeof(msg)-1); msg[sizeof(msg)-1]=0;
    uint64_t at=g_toastAt;
    const uint64_t now=sceKernelGetProcessTime();
    if(msg[0] && !at) { g_toastAt=now; at=now; }
    UnlockToast();
    if(!msg[0] || !at) return;
    const float duration=g_toastDuration;
    const float age=(float)(now-at)/1000000.0f;
    if(age>duration) {
        LockToast();
        if(g_toastHead!=g_toastTail) {
            strncpy(g_toast,g_toastQueue[g_toastHead],sizeof(g_toast)-1);
            g_toastHead=(g_toastHead+1)%5;
            g_toastAt=now;
        } else { g_toast[0]=0; g_toastAt=0; }
        UnlockToast();
        return;
    }
    float a=1.0f;
    if(age<0.18f) a=age/0.18f;
    else if(age>duration-0.55f) a=(duration-age)/0.55f;
    if(a<0) a=0; if(a>1) a=1;
    const float width=300.0f, height=62.0f;
    const float x=28.0f-(1.0f-a)*18.0f, y=28.0f;
    ImDrawList* dl=ImGui::GetForegroundDrawList();
    const int alpha=(int)(244*a);
    // Match SOLACE's restrained charcoal, white and muted-violet menu palette.
    dl->AddRectFilled(ImVec2(x,y),ImVec2(x+width,y+height),C(10,11,13,alpha),7.0f);
    dl->AddRect(ImVec2(x,y),ImVec2(x+width,y+height),C(83,86,92,(int)(185*a)),7.0f,0,1.0f);
    dl->AddRectFilled(ImVec2(x,y+8.0f),ImVec2(x+2.0f,y+height-8.0f),Accent((int)(210*a)),1.0f);
    dl->AddText(ImVec2(x+14,y+8),C(245,246,248,alpha),"SOLACE");
    char toastFit[128]; FitLabel(toastFit,sizeof(toastFit),msg,width-28.0f);
    dl->AddText(ImVec2(x+14,y+31),C(202,205,211,alpha),toastFit);
    dl->AddRectFilled(ImVec2(x+10,y+height-4),ImVec2(x+width-10,y+height-2),C(57,60,66,(int)(190*a)),1.0f);
    dl->AddRectFilled(ImVec2(x+10,y+height-4),ImVec2(x+10+(width-20)*(1.0f-age/duration),y+height-2),Accent((int)(220*a)),1.0f);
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
    OvNotify("HAVIK preferences reset");
}
static ImU32 Accent(int alpha) {
    const int theme=g_selectors[PAGE_SETTINGS][1]%4;
    if(theme==1) return C(92,153,255,alpha);
    if(theme==2) return C(245,83,111,alpha);
    if(theme==3) return C(74,211,180,alpha);
    return C(202,112,255,alpha);
}
static const char* ThemeName() {
    static const char* names[4]={"Violet","Blue","Crimson","Teal"};
    return names[g_selectors[PAGE_SETTINGS][1]%4];
}
static const char* ItemHint(int page,int item) {
    if(page==PAGE_SETTINGS&&item==1) return "D-PAD LEFT/RIGHT  /  CHOOSE ACCENT";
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
    if(p==PAGE_SETTINGS && (i==1||i==5)) { const int maxChoice=i==1?4:3; g_selectors[p][i]=(g_selectors[p][i]+dir+maxChoice)%maxChoice; if(i==1) OvNotify("Accent: %s",ThemeName()); else OvNotify("Notification duration: %s",g_selectors[p][i]==0?"2 seconds":g_selectors[p][i]==1?"3.2 seconds":"5 seconds"); return; }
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
    ImGui::CreateContext();
    ImGuiIO& io=ImGui::GetIO(); io.IniFilename=nullptr;
    ImFontConfig cfg; cfg.FontDataOwnedByAtlas=false;
    io.Fonts->AddFontFromMemoryTTF((void*)ov_font_noto,(int)(ov_font_noto_end-ov_font_noto),20.0f,&cfg);
    ImGuiStyle& s=ImGui::GetStyle();
    s.WindowRounding=11.0f; s.FrameRounding=5.0f; s.GrabRounding=5.0f;
    s.WindowPadding=ImVec2(0,0); s.Colors[ImGuiCol_WindowBg]=ImVec4(0.035f,0.025f,0.055f,0.96f);
    for(int p=0;p<PAGE_COUNT;p++) { g_sliders[p][7]=0.50f; g_values[p][1]=true; g_values[p][4]=true; for(int i=0;i<12;i++) g_toggleAnim[p][i]=g_values[p][i]?1.0f:0.0f; }
    LoadConfig(true);
    g_toastDuration=g_selectors[PAGE_SETTINGS][5]==0?2.0f:g_selectors[PAGE_SETTINGS][5]==1?3.2f:5.0f;
    OvLog("[HAVIK] UI context ready");
}
bool IsOpen(){return g_open;}
void SetFps(float fps){g_fps=fps;}
void Notify(const char* msg) {
    if(!msg) return;
    LockToast();
    if(!g_toast[0]) {
        strncpy(g_toast,msg,sizeof(g_toast)-1); g_toast[sizeof(g_toast)-1]=0; g_toastAt=0;
    } else {
        const int next=(g_toastTail+1)%5;
        if(next!=g_toastHead) { strncpy(g_toastQueue[g_toastTail],msg,sizeof(g_toastQueue[0])-1); g_toastQueue[g_toastTail][sizeof(g_toastQueue[0])-1]=0; g_toastTail=next; }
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
            g_open=true; g_submenu=-1; g_submenuDraw=-1; g_subAnim=0.0f;
            g_sel=0; g_selectionVisual=0.0f; g_selectionTarget=0;
            g_subSel=0; g_subSelectionVisual=0.0f;
            g_circleTracking=false; g_circleLongFired=false; g_dragTouching=false;
            OvLog("[HAVIK] menu opened (R3 + R1)");
            return combo;
        }
        return 0;
    }

    // Only consume controls HAVIK owns. Unused game controls remain untouched.
    const uint32_t menuUsed=OV_BTN_UP|OV_BTN_DOWN|OV_BTN_CROSS|OV_BTN_CIRCLE|OV_BTN_TOUCHPAD|
        (g_submenu>=0 ? (OV_BTN_LEFT|OV_BTN_RIGHT) : 0u);

    if(buttons&OV_BTN_CIRCLE) {
        if(!g_circleTracking) {
            g_circleTracking=true; g_circleDownAt=sceKernelGetProcessTime(); g_circleLongFired=false;
        }
        if(!g_circleLongFired && sceKernelGetProcessTime()-g_circleDownAt>=550000) {
            g_open=false; g_circleLongFired=true; g_dragTouching=false;
            OvLog("[HAVIK] menu closed (Circle hold)");
        }
        return OV_BTN_CIRCLE;
    }
    if(g_circleTracking) {
        if(!g_circleLongFired) {
            if(g_submenu>=0) {
                g_submenu=-1;
                OvLog("[HAVIK] submenu back (Circle tap)");
            } else {
                g_open=false;
                OvLog("[HAVIK] menu closed (Circle tap)");
            }
        }
        g_circleTracking=false; g_circleDownAt=0; g_circleLongFired=false;
        return OV_BTN_CIRCLE;
    }
    if(!g_open) return 0;
    if((g_submenu>=0 && g_subAnim<0.96f) || (g_submenu<0 && g_subAnim>0.04f))
        return menuUsed;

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
        if(nav&OV_BTN_DOWN) g_subSel=(g_subSel+1)%kSubItemCount;
        else if(nav&OV_BTN_UP) g_subSel=(g_subSel+kSubItemCount-1)%kSubItemCount;
        if(nav&OV_BTN_LEFT) {
            if(g_subSel==3 || g_subSel==5) g_subSliders[g_submenu][g_subSel]=fmaxf(0.0f,g_subSliders[g_submenu][g_subSel]-0.05f);
            else g_subValues[g_submenu][g_subSel]=false;
        } else if(nav&OV_BTN_RIGHT) {
            if(g_subSel==3 || g_subSel==5) g_subSliders[g_submenu][g_subSel]=fminf(1.0f,g_subSliders[g_submenu][g_subSel]+0.05f);
            else g_subValues[g_submenu][g_subSel]=true;
        }
        if(pressed&OV_BTN_CROSS) if(g_subSel!=3 && g_subSel!=5) g_subValues[g_submenu][g_subSel]=!g_subValues[g_submenu][g_subSel];
    } else {
        if(nav&OV_BTN_DOWN) g_sel=(g_sel+1)%12;
        else if(nav&OV_BTN_UP) g_sel=(g_sel+11)%12;
        if(pressed&OV_BTN_CROSS) {
            g_submenu=g_sel; g_submenuDraw=g_sel; g_subSel=0;
            g_subSelectionVisual=0.0f; g_subAnim=0.0f;
        }
    }
    return menuUsed;
}
ImDrawData* Frame(uint32_t w,uint32_t h) {
    if(!OvGnm::FontTexture()) return nullptr;
    EnsureSolaceLogoTexture();
    LockToast();
    const bool hasToast=g_toast[0]!=0;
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
    const float selectionStep=1.0f-expf(-io.DeltaTime*18.0f);
    g_selectionVisual+=(selectionGoal-g_selectionVisual)*selectionStep;
    if(g_selectionVisual<0.0f) g_selectionVisual=0.0f;
    if(g_selectionVisual>11.0f) g_selectionVisual=11.0f;
    if(fabsf(selectionGoal-g_selectionVisual)<0.002f) g_selectionVisual=selectionGoal;
    const float speed=io.DeltaTime*9.0f;
    const float toggleStep=1.0f-expf(-io.DeltaTime*15.0f);
    const float subTarget=g_submenu>=0?1.0f:0.0f;
    g_subAnim+=(subTarget-g_subAnim)*(1.0f-expf(-io.DeltaTime*12.0f));
    const float subSelStep=1.0f-expf(-io.DeltaTime*18.0f);
    if(g_subSel<0) g_subSel=0; if(g_subSel>=kSubItemCount) g_subSel=kSubItemCount-1;
    g_subSelectionVisual+=(float(g_subSel)-g_subSelectionVisual)*subSelStep;
    if(g_subSelectionVisual<0.0f) g_subSelectionVisual=0.0f;
    if(g_subSelectionVisual>(float)(kSubItemCount-1)) g_subSelectionVisual=(float)(kSubItemCount-1);
    if(fabsf(float(g_subSel)-g_subSelectionVisual)<0.002f) g_subSelectionVisual=float(g_subSel);
    if(g_submenu<0 && g_subAnim<0.006f) g_submenuDraw=-1;
    for(int p=0;p<12;p++) for(int i=0;i<kSubItemCount;i++) {
        const float toggleGoal=g_subValues[p][i]?1.0f:0.0f;
        g_subToggleAnim[p][i]+=(toggleGoal-g_subToggleAnim[p][i])*toggleStep;
        if(fabsf(toggleGoal-g_subToggleAnim[p][i])<0.002f) g_subToggleAnim[p][i]=toggleGoal;
        g_subSliderAnim[p][i]+=(g_subSliders[p][i]-g_subSliderAnim[p][i])*toggleStep;
        if(fabsf(g_subSliders[p][i]-g_subSliderAnim[p][i])<0.002f) g_subSliderAnim[p][i]=g_subSliders[p][i];
    }
    g_toastDuration=g_selectors[PAGE_SETTINGS][5]==0?2.0f:g_selectors[PAGE_SETTINGS][5]==1?3.2f:5.0f;
    g_pageAnim+=(1.0f-g_pageAnim)*(g_values[PAGE_SETTINGS][10]?1.0f:(1.0f-expf(-io.DeltaTime*13.0f)));
    for(int p=0;p<PAGE_COUNT;p++) for(int i=0;i<12;i++) { const float goal=g_values[p][i]?1.0f:0.0f; g_toggleAnim[p][i]+=(goal-g_toggleAnim[p][i])*toggleStep; if(fabsf(goal-g_toggleAnim[p][i])<0.002f) g_toggleAnim[p][i]=goal; }
    g_openAnim+=(target-g_openAnim)*(g_values[PAGE_SETTINGS][10]?1.0f:((speed>1.0f)?1.0f:speed));
    ImGui::NewFrame();
    if(g_openAnim>0.01f) DrawMenu(w,h);
    DrawToast(w);
    ImGui::Render();
    return ImGui::GetDrawData();
}
} // namespace OvMenu
