// HAVIK menu presentation and input layer.
// Renderer/GNM integration remains the known-good VansOverlay baseline.
#include "ov.h"
#include "ov_pad.h"
#include "menu_icons.h"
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
 { "Welcome panel", "Show player card", "Compact layout", "Show status hints", "Accent animation", "Notification sounds", "Reset layout", "UI scale", "Show FPS", "Show controller hints", "Reduce motion", "Save interface" },
 { "Player information", "Show name", "Show rank", "Show session", "Movement section", "Appearance section", "Utility section", "Show coordinates", "Player card", "Highlight active page", "Compact labels", "Reset page" },
 { "Session information", "Show session card", "Player list panel", "Sort players", "Join section", "Report section", "Network section", "Show player count", "Compact player rows", "Highlight friends", "Show session hints", "Refresh display" },
 { "Vehicle information", "Show vehicle card", "Vehicle list panel", "Sort vehicles", "Handling section", "Appearance section", "Garage section", "Show vehicle name", "Compact vehicle rows", "Highlight current", "Show vehicle hints", "Refresh display" },
 { "Weapon information", "Show weapon card", "Weapon list panel", "Sort weapons", "Loadout section", "Effects section", "Utility section", "Show weapon name", "Compact weapon rows", "Highlight current", "Show weapon hints", "Refresh display" },
 { "World information", "Show world card", "Time section", "Weather section", "Environment section", "Map section", "World tools", "Show location", "Compact world rows", "Highlight current", "Show world hints", "Refresh display" },
 { "Interface theme", "Purple accent", "Animated transitions", "Custom notifications", "Controller navigation", "Show sidebar", "Show top tabs", "Scale", "Show FPS counter", "Show status bar", "Reduce motion", "Restore defaults" }
};
static bool g_values[PAGE_COUNT][12] = {};
static float g_toggleAnim[PAGE_COUNT][12] = {};
static float g_sliders[PAGE_COUNT][12] = {};
static int g_selectors[PAGE_COUNT][12] = {};
static bool g_open = false;
static int g_page = PAGE_HOME;
static int g_sel = 0;
static int g_submenu = -1;
static int g_subSel = 0;
static int g_railSel = 0;
static bool g_railFocus = false;
static int g_lastSel[PAGE_COUNT] = {};
static uint32_t g_navHeldButton = 0;
static uint64_t g_navNextAt = 0;
static float g_fps = 0.0f;
static uint32_t g_prevButtons = 0;
static uint64_t g_circleDownAt = 0;
static bool g_circleTracking = false;
static bool g_circleLongFired = false;
static float g_openAnim = 0.0f;
static char g_toast[160] = {};
static uint64_t g_toastAt = 0;
static volatile int g_toastLock = 0;
static const char* kChoices[] = { "Default", "Compact", "Expanded" };
static uint32_t NavigationRepeat(uint32_t buttons, uint32_t pressed) {
    const uint32_t mask=OV_BTN_UP|OV_BTN_DOWN|OV_BTN_LEFT|OV_BTN_RIGHT;
    const uint32_t raw=buttons&mask;
    const uint32_t held=(raw&OV_BTN_UP)?OV_BTN_UP:(raw&OV_BTN_DOWN)?OV_BTN_DOWN:(raw&OV_BTN_LEFT)?OV_BTN_LEFT:(raw&OV_BTN_RIGHT)?OV_BTN_RIGHT:0;
    const uint32_t edge=(pressed&OV_BTN_UP)?OV_BTN_UP:(pressed&OV_BTN_DOWN)?OV_BTN_DOWN:(pressed&OV_BTN_LEFT)?OV_BTN_LEFT:(pressed&OV_BTN_RIGHT)?OV_BTN_RIGHT:0;
    const uint64_t now=sceKernelGetProcessTime();
    if(!held) { g_navHeldButton=0; g_navNextAt=0; return 0; }
    if(edge) { g_navHeldButton=held; g_navNextAt=now+300000; return edge; }
    if(held!=g_navHeldButton) { g_navHeldButton=held; g_navNextAt=now+300000; return 0; }
    if(now>=g_navNextAt) { g_navNextAt=now+110000; return held; }
    return 0;
}

static void SyncRailToPage() {
    for(int i=0;i<13;i++) if(kRailPage[i]==g_page) { g_railSel=i; return; }
}
static void LockToast() { while (__sync_lock_test_and_set(&g_toastLock, 1)) {} }
static void UnlockToast() { __sync_lock_release(&g_toastLock); }

static ImU32 C(int r,int g,int b,int a=255) { return IM_COL32(r,g,b,a); }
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
    const ImU32 panel = C(21, 16, 34, 232);
    dl->AddRectFilled(ImVec2(p.x+2,p.y+3),ImVec2(p.x+sz.x+2,p.y+sz.y+3),C(5,3,10,125),8.0f);
    dl->AddRectFilled(p, ImVec2(p.x+sz.x,p.y+sz.y), panel, 8.0f);
    dl->AddRect(p, ImVec2(p.x+sz.x,p.y+sz.y), C(115,48,190,150), 8.0f, 0, 1.0f);
    dl->AddRectFilled(ImVec2(p.x,p.y),ImVec2(p.x+3,p.y+sz.y),C(139,65,202,210),3.0f);
    dl->AddRectFilled(p, ImVec2(p.x+sz.x,p.y+31), C(55,24,82,210), 8.0f);
    dl->AddRectFilled(ImVec2(p.x,p.y+24), ImVec2(p.x+sz.x,p.y+31), C(55,24,82,210));
    dl->AddText(ImVec2(p.x+11,p.y+8), C(220,194,255), title);
    const float rowH = 27.0f;
    for (int i=0;i<count;i++) {
        const int idx=first+i;
        const float y=p.y+31.0f+i*rowH;
        const bool selected=(idx==g_sel);
        if (selected) {
            dl->AddRectFilled(ImVec2(p.x+4,y),ImVec2(p.x+sz.x-4,y+24),C(104,43,163,235),4.0f);
            dl->AddRect(ImVec2(p.x+4,y),ImVec2(p.x+sz.x-4,y+24),C(205,151,255,190),4.0f);
            dl->AddRectFilled(ImVec2(p.x+4,y+4),ImVec2(p.x+7,y+20),C(222,177,255),2.0f);
        }
        const char* label=kLabels[page][idx];
        char compact[40]; strncpy(compact,label,sizeof(compact)-1); compact[sizeof(compact)-1]=0;
        if(strlen(compact)>19) compact[18]='\0';
        dl->AddText(ImVec2(p.x+10,y+6), selected?C(255,255,255):C(211,205,221),compact);
        const float vx=p.x+sz.x-43;
        if (idx==7) {
            char b[16]; snprintf(b,sizeof(b),"%d%%",(int)(g_sliders[page][idx]*100.0f));
            dl->AddText(ImVec2(p.x+sz.x-31,y+6),C(211,171,255),b);
            dl->AddRectFilled(ImVec2(vx,y+21),ImVec2(p.x+sz.x-8,y+23),C(75,57,91),1.0f);
            dl->AddRectFilled(ImVec2(vx,y+21),ImVec2(vx+(p.x+sz.x-8-vx)*g_sliders[page][idx],y+23),C(181,90,255),1.0f);
        } else if (idx==6 || idx==11) {
            dl->AddText(ImVec2(p.x+sz.x-17,y+5),C(211,171,255),">");
        } else if (idx==3 || idx==9) {
            const char* val=kChoices[g_selectors[page][idx]%3];
            const ImVec2 ts=ImGui::CalcTextSize(val);
            dl->AddText(ImVec2(p.x+sz.x-7-ts.x,y+6),C(211,171,255),val);
        } else {
            const float t=g_toggleAnim[page][idx];
            const ImVec2 a(p.x+sz.x-31,y+5), b(p.x+sz.x-8,y+19);
            dl->AddRectFilled(a,b,C((int)(65+86*t),(int)(60+7*t),(int)(74+146*t)),7.0f);
            dl->AddCircleFilled(ImVec2((a.x+7.0f)+(b.x-a.x-14.0f)*t,y+12),4.5f,C(248,242,255));
        }
    }
}
static void DrawMenu(uint32_t w,uint32_t h) {
    const float scale=(w>=1600)?1.0f:0.90f;
    const float mw=595.0f*scale, mh=550.0f*scale;
    const float x=((float)w-mw)*0.5f;
    const float y=((float)h-mh)*0.5f;
    const float eased=g_openAnim*g_openAnim*(3.0f-2.0f*g_openAnim);
    const float slide=(1.0f-eased)*26.0f;
    ImGui::SetNextWindowPos(ImVec2(x+slide,y),ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(mw,mh),ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,11.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(0.035f,0.025f,0.055f,0.96f));
    ImGui::Begin("##HAVIK_MENU",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|
        ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl=ImGui::GetWindowDrawList();
    ImVec2 p=ImGui::GetWindowPos();
    // Header: black/plum glass with a restrained violet gradient.
    dl->AddRectFilledMultiColor(p,ImVec2(p.x+mw,p.y+58.0f),C(31,15,47,248),C(31,15,47,248),C(76,27,111,248),C(76,27,111,248));
    dl->AddText(ImVec2(p.x+mw*0.5f-34,p.y+10),C(255,255,255),"HAVIK");
    dl->AddText(ImVec2(p.x+mw-79,p.y+17),C(186,157,211),"v1.1");
    dl->AddText(ImVec2(p.x+15,p.y+19),C(172,145,198),"CLICK GUI");
    dl->AddRectFilled(ImVec2(p.x+mw-151,p.y+16),ImVec2(p.x+mw-91,p.y+36),C(35,69,51,220),5.0f);
    dl->AddCircleFilled(ImVec2(p.x+mw-140,p.y+26),3.0f,C(104,224,145));
    dl->AddText(ImVec2(p.x+mw-132,p.y+20),C(174,232,190),"ACTIVE");
    dl->AddLine(ImVec2(p.x+1,p.y+57),ImVec2(p.x+mw-1,p.y+57),C(160,70,224,190),1.0f);
    // Left navigation rail.
    const float railX=p.x+9.0f, railY=p.y+70.0f;
    for(int i=0;i<13;i++) {
        const float iy=railY+i*35.0f;
        const bool active=(i==g_railSel);
        dl->AddRectFilled(ImVec2(railX,iy),ImVec2(railX+31,iy+29),active?C(128,48,190,245):C(44,35,55,220),6.0f);
        if(active) dl->AddRect(ImVec2(railX,iy),ImVec2(railX+31,iy+29),g_railFocus?C(255,224,255):C(207,151,255),6.0f);
        DrawRailIcon(dl,i,ImVec2(railX+15.5f,iy+14.5f),18.0f,active?C(255,255,255):C(177,164,194));
    }
    dl->AddLine(ImVec2(p.x+49,p.y+68),ImVec2(p.x+49,p.y+mh-14),C(119,58,160,180),1.0f);
    // Main category tabs plus a compact secondary navigation strip.
    const float tx=p.x+61.0f, ty=p.y+65.0f, tw=(mw-76.0f)/PAGE_COUNT;
    for(int i=0;i<PAGE_COUNT;i++) {
        const float bx=tx+i*tw;
        const ImVec2 ts=ImGui::CalcTextSize(kTabLabels[i]);
        if(i==g_page) dl->AddRectFilled(ImVec2(bx+2,ty+2),ImVec2(bx+tw-2,ty+24),C(75,36,105,225),4.0f);
        dl->AddText(ImVec2(bx+(tw-ts.x)*0.5f,ty+7),i==g_page?C(255,255,255):C(163,151,179),kTabLabels[i]);
        if(i==g_page) dl->AddRectFilled(ImVec2(bx+7,ty+25),ImVec2(bx+tw-7,ty+27),C(195,105,255),2.0f);
    }
    const float subY=p.y+96.0f;
    dl->AddText(ImVec2(tx+2,subY+2),C(203,174,229),"OVERVIEW");
    dl->AddText(ImVec2(tx+91,subY+2),C(145,128,162),"OPTIONS");
    dl->AddText(ImVec2(tx+164,subY+2),C(145,128,162),"TOOLS");
    dl->AddLine(ImVec2(tx,subY+20),ImVec2(p.x+mw-13,subY+20),C(91,57,115,170),1.0f);
    const float contentX=p.x+61.0f, contentY=p.y+125.0f;
    const float gap=7.0f, colW=(mw-76.0f-2.0f*gap)/3.0f, cardH=345.0f;
    if(g_submenu<0) {
        DrawCard(dl,ImVec2(contentX,contentY),ImVec2(colW,cardH),"PLAYER",0,4,g_page);
        DrawCard(dl,ImVec2(contentX+colW+gap,contentY),ImVec2(colW,cardH),"QUICK OPTIONS",4,4,g_page);
        DrawCard(dl,ImVec2(contentX+2.0f*(colW+gap),contentY),ImVec2(colW,cardH),"MISC / TOOLS",8,4,g_page);
        // Narrow scrollbar and page position indicator, matching the reference's dense panel layout.
        dl->AddRectFilled(ImVec2(p.x+mw-8,contentY+5),ImVec2(p.x+mw-5,contentY+cardH-5),C(57,43,70,220),2.0f);
        dl->AddRectFilled(ImVec2(p.x+mw-8,contentY+5),ImVec2(p.x+mw-5,contentY+112),C(177,91,239,230),2.0f);
    } else {
        const ImVec2 a(contentX,contentY), b(p.x+mw-14,p.y+mh-42);
        dl->AddRectFilled(a,b,C(22,16,36,245),10.0f);
        dl->AddRect(a,b,C(154,76,214,210),10.0f);
        dl->AddRectFilled(a,ImVec2(b.x,a.y+42),C(54,27,79,245),10.0f);
        dl->AddRectFilled(ImVec2(a.x,a.y+34),ImVec2(b.x,a.y+42),C(54,27,79,245));
        dl->AddText(ImVec2(a.x+16,a.y+13),C(238,219,255),kLabels[g_page][g_submenu]);
        const char* subRows[6]={"Overview","Enable feature","Configure options","Display settings","Advanced options","Reset section"};
        for(int n=0;n<6;n++) {
            const float yy=a.y+55+n*49.0f;
            if(n==g_subSel) {
                dl->AddRectFilled(ImVec2(a.x+10,yy),ImVec2(b.x-10,yy+39),C(103,42,158,235),7.0f);
                dl->AddRectFilled(ImVec2(a.x+10,yy+5),ImVec2(a.x+13,yy+34),C(220,173,255),2.0f);
            }
            dl->AddText(ImVec2(a.x+24,yy+11),n==g_subSel?C(255,255,255):C(207,197,219),subRows[n]);
            dl->AddText(ImVec2(b.x-32,yy+11),C(183,140,220),">");
        }
        dl->AddText(ImVec2(a.x+14,b.y-25),C(172,153,190),"CIRCLE  BACK     |     X  SELECT");
    }
    // Footer and status.
    dl->AddLine(ImVec2(contentX,p.y+mh-31),ImVec2(p.x+mw-13,p.y+mh-31),C(104,58,132,160));
    char status[80]; snprintf(status,sizeof(status),"%.0f FPS",g_fps);
    dl->AddText(ImVec2(p.x+mw-66,p.y+mh-22),C(161,148,174),status);
    const char* hint=g_submenu>=0?"UP/DOWN MOVE  |  X SELECT  |  CIRCLE BACK":(g_railFocus?"SIDEBAR  |  UP/DOWN MOVE  |  X OPEN  |  TRIANGLE BACK":"UP/DOWN MOVE  |  L1/R1 CATEGORY  |  SQUARE FAVORITE");
    dl->AddText(ImVec2(contentX,p.y+mh-22),C(161,148,174),hint);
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
    const float age=(float)(now-at)/1000000.0f;
    if(age>3.2f) return;
    float a=1.0f;
    if(age<0.18f) a=age/0.18f;
    else if(age>2.65f) a=(3.2f-age)/0.55f;
    if(a<0) a=0; if(a>1) a=1;
    const float width=300.0f, height=66.0f;
    const float x=28.0f-(1.0f-a)*24.0f, y=28.0f;
    ImDrawList* dl=ImGui::GetForegroundDrawList();
    const int alpha=(int)(245*a);
    dl->AddRectFilled(ImVec2(x,y),ImVec2(x+width,y+height),C(20,13,31,alpha),8.0f);
    dl->AddRect(ImVec2(x,y),ImVec2(x+width,y+height),C(166,73,226,alpha),8.0f);
    dl->AddRectFilled(ImVec2(x,y),ImVec2(x+4,y+height),C(194,96,255,alpha),3.0f);
    dl->AddText(ImVec2(x+15,y+9),C(222,178,255,alpha),"HAVIK  /  NOTIFICATION");
    dl->AddText(ImVec2(x+15,y+31),C(245,240,250,alpha),msg);
    dl->AddRectFilled(ImVec2(x+9,y+height-5),ImVec2(x+width-9,y+height-3),C(72,52,88,alpha),1.0f);
    dl->AddRectFilled(ImVec2(x+9,y+height-5),ImVec2(x+9+(width-18)*(1.0f-age/3.2f),y+height-3),C(183,90,247,alpha),1.0f);
}
static void Adjust(int dir) {
    const int i=g_sel, p=g_page;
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
    for(int p=0;p<PAGE_COUNT;p++) { g_sliders[p][7]=0.75f; g_values[p][1]=true; g_values[p][4]=true; for(int i=0;i<12;i++) g_toggleAnim[p][i]=g_values[p][i]?1.0f:0.0f; }
    OvLog("[HAVIK] UI context ready");
}
bool IsOpen(){return g_open;}
void SetFps(float fps){g_fps=fps;}
void Notify(const char* msg) {
    if(!msg) return;
    LockToast();
    strncpy(g_toast,msg,sizeof(g_toast)-1); g_toast[sizeof(g_toast)-1]=0;
    g_toastAt=0;
    UnlockToast();
}
uint32_t OnPad(uint32_t buttons,uint8_t,uint8_t) {
    const uint32_t prev=g_prevButtons;
    const uint32_t pressed=buttons&~prev;
    const uint32_t nav=NavigationRepeat(buttons,pressed);
    g_prevButtons=buttons;
    if(!g_open) {
        const uint32_t combo=OV_BTN_R1|OV_BTN_R3;
        if((buttons&combo)==combo && (prev&combo)!=combo) {
            g_open=true; g_sel=g_lastSel[g_page]; g_submenu=-1; g_subSel=0; SyncRailToPage(); g_railFocus=false; g_circleDownAt=0; g_circleTracking=false; g_circleLongFired=false;
            OvNotify("Menu opened");
            OvLog("[HAVIK] menu opened (R1 + R3)");
            return 0xFFFFFFFFu;
        }
        return 0;
    }
    if(buttons&OV_BTN_CIRCLE) {
        if(!g_circleTracking) { g_circleTracking=true; g_circleDownAt=sceKernelGetProcessTime(); g_circleLongFired=false; }
        if(!g_circleLongFired && sceKernelGetProcessTime()-g_circleDownAt>=550000) {
            g_open=false; g_submenu=-1; g_circleLongFired=true;
            OvNotify("HAVIK closed");
            OvLog("[HAVIK] menu closed (Circle hold)");
        }
        return 0xFFFFFFFFu;
    }
    if(g_circleTracking && !(buttons&OV_BTN_CIRCLE)) {
        if(!g_circleLongFired && g_open) {
            if(g_submenu>=0) { g_submenu=-1; g_subSel=0; OvNotify("Returned to previous menu"); }
            else { g_open=false; OvNotify("HAVIK closed"); }
        }
        g_circleTracking=false; g_circleDownAt=0; g_circleLongFired=false;
        return 0xFFFFFFFFu;
    }
    if(!g_open) return 0xFFFFFFFFu;
    if(g_submenu>=0) {
        if(nav&OV_BTN_DOWN) g_subSel=(g_subSel+1)%6;
        else if(nav&OV_BTN_UP) g_subSel=(g_subSel+5)%6;
        else if(pressed&OV_BTN_CROSS) OvNotify("This submenu entry is not connected yet");
        return 0xFFFFFFFFu;
    }
    // Triangle changes focus between the 13-button rail and the content grid.
    if(pressed&OV_BTN_TRIANGLE) {
        g_railFocus=!g_railFocus;
        if(g_railFocus) {
            SyncRailToPage();
        }
        OvNotify(g_railFocus?"Sidebar navigation":"Content navigation");
    }
    else if(pressed&OV_BTN_L1) { g_lastSel[g_page]=g_sel; g_page=(g_page+PAGE_COUNT-1)%PAGE_COUNT; g_sel=g_lastSel[g_page]; SyncRailToPage(); g_railFocus=false; OvNotify(kPages[g_page]); }
    else if(pressed&OV_BTN_R1) { g_lastSel[g_page]=g_sel; g_page=(g_page+1)%PAGE_COUNT; g_sel=g_lastSel[g_page]; SyncRailToPage(); g_railFocus=false; OvNotify(kPages[g_page]); }
    else if(g_railFocus) {
        if(nav&OV_BTN_DOWN) g_railSel=(g_railSel+1)%13;
        else if(nav&OV_BTN_UP) g_railSel=(g_railSel+12)%13;
        else if(pressed&OV_BTN_CROSS) {
            g_lastSel[g_page]=g_sel; g_page=kRailPage[g_railSel]; g_sel=g_lastSel[g_page]; g_submenu=-1; g_railFocus=false;
            OvNotify(kPages[g_page]);
        }
    }
    else if(nav&OV_BTN_DOWN) {
        const int group=g_sel/3, row=g_sel%3;
        g_sel=group*3+(row+1)%3;
    }
    else if(nav&OV_BTN_UP) {
        const int group=g_sel/3, row=g_sel%3;
        g_sel=group*3+(row+2)%3;
    }
    else if(nav&OV_BTN_LEFT) {
        const int group=g_sel/3, row=g_sel%3;
        g_sel=(group^2)*3+row;
    }
    else if(nav&OV_BTN_RIGHT) {
        const int group=g_sel/3, row=g_sel%3;
        g_sel=(group^2)*3+row;
    }
    else if(pressed&OV_BTN_L2) Adjust(-1);
    else if(pressed&OV_BTN_R2) Adjust(+1);
    else if(pressed&OV_BTN_CROSS) {
        if(g_sel==4 || g_sel==5 || g_sel==6 || g_sel==10 || g_sel==11) {
            g_submenu=g_sel; g_subSel=0; OvNotify("Opened submenu");
        } else Adjust(+1);
    }
    return 0xFFFFFFFFu;
}
ImDrawData* Frame(uint32_t w,uint32_t h) {
    if(!OvGnm::FontTexture()) return nullptr;
    ImGuiIO& io=ImGui::GetIO();
    io.DisplaySize=ImVec2((float)w,(float)h); io.DeltaTime=1.0f/60.0f;
    io.Fonts->SetTexID((ImTextureID)(intptr_t)OvGnm::FontTexture());
    const float target=g_open?1.0f:0.0f;
    const float speed=io.DeltaTime*9.0f;
    const float toggleStep=1.0f-expf(-io.DeltaTime*15.0f);
    for(int p=0;p<PAGE_COUNT;p++) for(int i=0;i<12;i++) { const float goal=g_values[p][i]?1.0f:0.0f; g_toggleAnim[p][i]+=(goal-g_toggleAnim[p][i])*toggleStep; if(fabsf(goal-g_toggleAnim[p][i])<0.002f) g_toggleAnim[p][i]=goal; }
    g_openAnim+=(target-g_openAnim)*((speed>1.0f)?1.0f:speed);
    ImGui::NewFrame();
    if(g_openAnim>0.01f) DrawMenu(w,h);
    DrawToast(w);
    ImGui::Render();
    return ImGui::GetDrawData();
}
} // namespace OvMenu
