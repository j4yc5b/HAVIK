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
    const ImU32 panel=C(17,12,27,232);
    dl->AddRectFilled(ImVec2(p.x+2,p.y+3),ImVec2(p.x+sz.x+2,p.y+sz.y+3),C(4,2,9,125),7.0f);
    dl->AddRectFilledMultiColor(p,ImVec2(p.x+sz.x,p.y+sz.y),C(20,14,31,238),C(20,14,31,238),C(45,13,75,242),C(45,13,75,242));
    dl->AddRect(p,ImVec2(p.x+sz.x,p.y+sz.y),C(112,48,164,175),7.0f,0,1.0f);
    dl->AddRectFilled(p,ImVec2(p.x+sz.x,p.y+29),C(12,9,19,245),7.0f);
    dl->AddRectFilled(ImVec2(p.x,p.y+22),ImVec2(p.x+sz.x,p.y+29),C(12,9,19,245));
    const ImVec2 titleSize=ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(p.x+(sz.x-titleSize.x)*0.5f,p.y+8),C(235,220,249),title);
    dl->AddLine(ImVec2(p.x+8,p.y+30),ImVec2(p.x+sz.x-8,p.y+30),C(121,60,165,145),1.0f);
    const float rowH=31.0f;
    for(int i=0;i<count;i++) {
        const int idx=first+i;
        const float y=p.y+35.0f+i*rowH;
        const bool selected=(idx==g_sel);
        const ImVec2 rowA(p.x+7,y), rowB(p.x+sz.x-7,y+26.0f);
        if(selected) {
            dl->AddRectFilled(rowA,rowB,C(102,37,155,226),4.0f);
            dl->AddRect(rowA,rowB,C(190,118,239,170),4.0f,0,1.0f);
            dl->AddRectFilled(ImVec2(rowA.x,rowA.y+5),ImVec2(rowA.x+2.5f,rowB.y-5),C(221,171,255),2.0f);
        } else if((i&1)==0) {
            dl->AddRectFilled(rowA,rowB,C(31,19,45,95),4.0f);
        }
        const char* label=kLabels[page][idx];
        char compact[40];
        strncpy(compact,label,sizeof(compact)-1);
        compact[sizeof(compact)-1]=0;
        const int maxChars=(sz.x<210.0f)?15:24;
        if((int)strlen(compact)>maxChars) compact[maxChars-1]=0;
        const ImU32 textColor=selected?C(255,255,255):C(213,204,224);
        dl->AddText(ImVec2(p.x+14,y+7),textColor,compact);
        const float right=p.x+sz.x-13.0f;
        if(idx==7) {
            char value[12];
            snprintf(value,sizeof(value),"%d%%",(int)(g_sliders[page][idx]*100.0f));
            const ImVec2 ts=ImGui::CalcTextSize(value);
            dl->AddText(ImVec2(right-ts.x,y+4),C(220,180,255),value);
            const float barW=(sz.x<210.0f)?37.0f:62.0f;
            const float bx=right-barW, by=y+21.0f;
            dl->AddRectFilled(ImVec2(bx,by),ImVec2(right,by+2),C(74,56,88),1.0f);
            dl->AddRectFilled(ImVec2(bx,by),ImVec2(bx+barW*g_sliders[page][idx],by+2),C(190,93,255),1.0f);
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
    dl->AddLine(ImVec2(p.x+8,p.y+sz.y-17),ImVec2(p.x+sz.x-8,p.y+sz.y-17),C(104,55,133,100),1.0f);
    char countText[20];
    snprintf(countText,sizeof(countText),"%02d ITEMS",count);
    dl->AddText(ImVec2(p.x+10,p.y+sz.y-13),C(150,130,169),countText);
}
static void DrawMenu(uint32_t w,uint32_t h) {
    const float scale=(w>=1600)?1.0f:0.84f;
    const float mw=660.0f*scale, mh=480.0f*scale;
    const float eased=g_openAnim*g_openAnim*(3.0f-2.0f*g_openAnim);
    const float actualW=mw*(0.975f+0.025f*eased);
    const float actualH=mh*(0.975f+0.025f*eased);
    const float x=((float)w-actualW)*0.5f+(1.0f-eased)*18.0f;
    const float y=((float)h-actualH)*0.5f;
    ImGui::SetNextWindowPos(ImVec2(x,y),ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(actualW,actualH),ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,eased);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,7.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(0.025f,0.018f,0.04f,0.98f));
    ImGui::Begin("##HAVIK_MENU",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|
        ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl=ImGui::GetWindowDrawList();
    const ImVec2 p=ImGui::GetWindowPos();
    const float railW=47.0f;
    dl->AddRectFilledMultiColor(p,ImVec2(p.x+actualW,p.y+actualH),
        C(8,7,13,250),C(8,7,13,250),C(72,18,119,250),C(72,18,119,250));
    dl->AddRect(p,ImVec2(p.x+actualW,p.y+actualH),C(154,65,205,230),7.0f,0,1.2f);
    dl->AddRectFilled(ImVec2(p.x+1,p.y+1),ImVec2(p.x+actualW-1,p.y+39),C(8,7,13,250),6.0f);
    dl->AddLine(ImVec2(p.x+1,p.y+39),ImVec2(p.x+actualW-1,p.y+39),C(130,57,177,190),1.0f);
    const ImVec2 logoSize=ImGui::CalcTextSize("HAVIK");
    dl->AddText(ImVec2(p.x+(actualW-logoSize.x)*0.5f,p.y+11),C(255,255,255),"HAVIK");
    dl->AddText(ImVec2(p.x+12,p.y+13),C(153,133,170),"MENU");
    const float searchX=p.x+actualW-54.0f;
    dl->AddCircle(ImVec2(searchX,p.y+18),5.0f,C(220,207,232),1.4f);
    dl->AddLine(ImVec2(searchX+4,p.y+22),ImVec2(searchX+8,p.y+26),C(220,207,232),1.4f);
    dl->AddText(ImVec2(p.x+actualW-31,p.y+8),C(221,191,255),"*");
    dl->AddRectFilledMultiColor(ImVec2(p.x+1,p.y+40),ImVec2(p.x+railW,p.y+actualH-1),
        C(22,13,34,245),C(22,13,34,245),C(122,34,174,248),C(122,34,174,248));
    const float railX=p.x+8.0f, railY=p.y+48.0f;
    const float railStep=(actualH-65.0f)/13.0f;
    for(int i=0;i<13;i++) {
        const float iy=railY+i*railStep;
        const bool active=(i==g_railSel);
        const ImVec2 a(railX,iy), b(railX+30.0f,iy+railStep-3.0f);
        dl->AddRectFilled(a,b,active?C(142,62,203,245):C(35,27,46,160),5.0f);
        if(active) {
            dl->AddRect(a,b,C(226,181,255,210),5.0f,0,1.0f);
            dl->AddRectFilled(ImVec2(a.x,a.y+4),ImVec2(a.x+2.5f,b.y-4),C(245,213,255),2.0f);
        }
        DrawRailIcon(dl,i,ImVec2(railX+15.0f,(a.y+b.y)*0.5f),17.0f,active?C(255,255,255):C(194,179,210));
    }
    dl->AddLine(ImVec2(p.x+railW,p.y+42),ImVec2(p.x+railW,p.y+actualH-10),C(139,72,177,180),1.0f);
    const float contentX=p.x+railW+9.0f;
    const float contentW=actualW-railW-19.0f;
    const float tabY=p.y+45.0f;
    const float tabW=contentW/(float)PAGE_COUNT;
    for(int i=0;i<PAGE_COUNT;i++) {
        const float bx=contentX+i*tabW;
        const ImVec2 ts=ImGui::CalcTextSize(kTabLabels[i]);
        if(i==g_page) {
            dl->AddRectFilled(ImVec2(bx+2,tabY+1),ImVec2(bx+tabW-2,tabY+23),C(91,37,133,225),4.0f);
            dl->AddRectFilled(ImVec2(bx+7,tabY+23),ImVec2(bx+tabW-7,tabY+25),C(206,119,255),1.0f);
        }
        dl->AddText(ImVec2(bx+(tabW-ts.x)*0.5f,tabY+7),i==g_page?C(255,255,255):C(164,151,181),kTabLabels[i]);
    }
    const float subY=p.y+74.0f;
    dl->AddText(ImVec2(contentX+3,subY+2),C(219,194,241),"OVERVIEW");
    dl->AddText(ImVec2(contentX+92,subY+2),C(154,137,174),"OPTIONS");
    dl->AddText(ImVec2(contentX+166,subY+2),C(154,137,174),"TOOLS");
    dl->AddLine(ImVec2(contentX,subY+20),ImVec2(p.x+actualW-12,subY+20),C(108,61,137,170),1.0f);
    const float contentY=p.y+101.0f;
    const int columns=(g_page==PAGE_ONLINE||g_page==PAGE_WEAPON||g_page==PAGE_WORLD)?2:3;
    const int rows=12/columns;
    const float gap=7.0f;
    const float cardW=(contentW-gap*(columns-1)-7.0f)/(float)columns;
    const float cardsAreaH=actualH-137.0f;
    const int cardsPerColumn=rows/2;
    const float cardGap=6.0f;
    const float cardH=(cardsAreaH-cardGap*(cardsPerColumn-1))/(float)cardsPerColumn;
    const char* sectionTitles[6]={"PLAYER","QUICK OPTIONS","MISC / TOOLS","APPEARANCE","MOVEMENT","UTILITY"};
    for(int c=0;c<columns;c++) {
        for(int section=0;section<cardsPerColumn;section++) {
            const int first=c*rows+section*2;
            const int titleIndex=c*cardsPerColumn+section;
            const float cy=contentY+section*(cardH+cardGap);
            DrawCard(dl,ImVec2(contentX+c*(cardW+gap),cy),ImVec2(cardW,cardH),
                sectionTitles[titleIndex%6],first,2,g_page);
        }
    }
    const float scrollX=p.x+actualW-7.0f;
    dl->AddRectFilled(ImVec2(scrollX,contentY+4),ImVec2(scrollX+2.5f,contentY+cardH-4),C(61,43,74,205),2.0f);
    dl->AddRectFilled(ImVec2(scrollX,contentY+4),ImVec2(scrollX+2.5f,contentY+cardsAreaH*0.52f),C(202,112,255,235),2.0f);
    const float footerY=p.y+actualH-28.0f;
    dl->AddRectFilled(ImVec2(p.x+1,footerY),ImVec2(p.x+actualW-1,p.y+actualH-1),C(10,7,16,238),5.0f);
    dl->AddLine(ImVec2(contentX,footerY),ImVec2(p.x+actualW-11,footerY),C(128,62,163,165),1.0f);
    char status[48]; snprintf(status,sizeof(status),"%.0f FPS",g_fps);
    dl->AddText(ImVec2(p.x+actualW-57,footerY+9),C(168,151,185),status);
    const char* hint=g_submenu>=0?"UP/DOWN MOVE  |  X SELECT  |  CIRCLE BACK":
        (g_railFocus?"SIDEBAR  |  UP/DOWN MOVE  |  X OPEN  |  TRIANGLE BACK":
        "D-PAD MOVE  |  L1/R1 CATEGORY  |  X SELECT  |  CIRCLE BACK");
    dl->AddText(ImVec2(contentX,footerY+9),C(168,151,185),hint);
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
        const uint32_t combo=OV_BTN_DOWN|OV_BTN_CROSS;
        if((buttons&combo)==combo && (prev&combo)!=combo) {
            g_open=true; g_sel=g_lastSel[g_page]; g_submenu=-1; g_subSel=0; SyncRailToPage(); g_railFocus=false; g_circleDownAt=0; g_circleTracking=false; g_circleLongFired=false;
            OvNotify("Menu opened");
            OvLog("[HAVIK] menu opened (D-PAD DOWN + X)");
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
    else if(nav&(OV_BTN_UP|OV_BTN_DOWN|OV_BTN_LEFT|OV_BTN_RIGHT)) {
        const int columns=(g_page==PAGE_ONLINE||g_page==PAGE_WEAPON||g_page==PAGE_WORLD)?2:3;
        const int rows=12/columns;
        int column=g_sel/rows, row=g_sel%rows;
        if(nav&OV_BTN_DOWN) row=(row+1)%rows;
        else if(nav&OV_BTN_UP) row=(row+rows-1)%rows;
        else if(nav&OV_BTN_LEFT) column=(column+columns-1)%columns;
        else if(nav&OV_BTN_RIGHT) column=(column+1)%columns;
        g_sel=column*rows+row;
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
