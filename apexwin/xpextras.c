/*
 * xpextras.c - ApexOS 2008's XP-era extras:
 *
 *   Apex Update (wuapp.exe)          checks for updates over the Internet, like Windows Update
 *   Security Center (wscui.cpl)      XP SP2's: the firewall, Automatic Updates and virus protection at a glance
 *   Help and Support (helpctr.exe)   XP's blue Help and Support Center: topics, tasks and articles
 *   Tour (tourstart.exe)             "Take a tour of ApexOS 2008", offered in a balloon the first time you log on
 *
 * XpInternetTest() (also used by the OOBE) tells whether the Internet can be reached: an address from DHCP,
 * then a small web request.
 */
#include "shell.h"
#include "http.h"
#include "../kernel/inc/net.h"

SHWINDOW ApexUpdateWindow, SecurityCenterWindow, HelpCenterWindow, TourWindow;
BOOLEAN SecRealTimeOn(VOID);                /* security.c */

#define BLUE_D  RGB(0, 51, 153)
#define LINK    RGB(33, 93, 198)
#define LINKHOT RGB(66, 142, 255)
#define WHITE   RGB(255, 255, 255)
#define BLACK   RGB(0, 0, 0)

/* the banner across the top of XP's windows of this kind: a deep blue band, a title and the logo */
static VOID Banner(PSURFACE s, RECT c, LONG H, PCSTR Title, PCSTR Sub)
{
    RECT b = MakeRect(c.left, c.top, c.right - c.left, H);
    GdiGradientRect(s, b, RGB(40, 90, 200), RGB(10, 40, 130));
    GdiFillRect(s, MakeRect(b.left, b.bottom - 3, b.right - b.left, 3), RGB(255, 170, 40));
    if (Apxw.Logo) GdiDrawImageScaled(s, Apxw.Logo, MakeRect(b.left + 14, b.top + (H - 3 - 40) / 2, 40, 40), 255);
    FontDraw(s, Apxw.FontDisplay, b.left + 64, b.top + H / 2 + (Sub ? 2 : 8), Title, WHITE);
    if (Sub) FontDraw(s, Apxw.FontUi, b.left + 66, b.top + H / 2 + 20, Sub, RGB(200, 216, 255));
}

static VOID Link(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN Hot, LONG MaxW)
{
    LONG tw = MIN(FontMeasure(Apxw.FontUi, Text), MaxW);
    FontDrawFit(s, Apxw.FontUi, x, y, Text, Hot ? LINKHOT : LINK, MaxW);
    if (Hot) GdiFillRect(s, MakeRect(x, y + 2, tw, 1), LINKHOT);
}

/* ------------------------------------------------------------ the Internet test */
BOOLEAN XpInternetTest(VOID)
{
    NET_CONFIG nc;
    NetQueryConfig(&nc);
    if (!nc.Present || !nc.Configured) return FALSE;
    static const PCSTR sites[] = { "http://info.cern.ch/", "http://frogfind.com/", "https://en.wikipedia.org/" };
    for (ULONG i = 0; i < ARRAYSIZE(sites); i++) {
        HTTP_RESPONSE r;
        RtlZeroMemory(&r, sizeof(r));
        NTSTATUS st = HttpRequest(sites[i], "HEAD", NULL, NULL, 0, &r, NULL);
        BOOLEAN ok = NT_SUCCESS(st) && r.Status > 0;
        HttpFree(&r);
        if (ok) return TRUE;
    }
    return FALSE;
}

/* ================================================================ Apex Update */
enum { AU_SCAN = EL_FIRST, AU_AUTO };
static volatile LONG AuState;                /* 0 welcome, 1 looking, 2 up to date, 3 no connection */
static ULONGLONG AuStarted;
static CHAR AuLast[64];
static BOOLEAN AuAuto = TRUE;

static VOID AuThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    BOOLEAN ok = XpInternetTest();
    while (ShTicks() - AuStarted < 2600) KeSleepMs(100);          /* it takes a moment, as it always did */
    TIME_FIELDS tf;
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    RtlTimeToTimeFields(&now, &tf);
    _snprintf(AuLast, sizeof(AuLast), "%u/%u/%u at %u:%02u", tf.Month, tf.Day, tf.Year, tf.Hour, tf.Minute);
    AuState = ok ? 2 : 3;
}

VOID XpStartUpdateScan(VOID)
{
    if (AuState == 1) return;
    AuState = 1;
    AuStarted = ShTicks();
    PsCreateSystemThread(NULL, AuThread, NULL, 10, "WebApexUpdate");
}
LONG XpUpdateState(VOID) { return AuState; }

static RECT AuScanRect(RECT c) { return MakeRect(c.left + 40, c.top + 190, 220, 30); }
static RECT AuAutoRect(RECT c) { return MakeRect(c.left + 40, c.bottom - 34, 300, 18); }

static VOID AuPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, WHITE);
    Banner(s, c, 70, "Apex Update", "Keep ApexOS 2008 up to date");
    LONG x = c.left + 40, y = c.top + 110;
    switch (AuState) {
    case 0:
        FontDraw(s, Apxw.FontUiBold, x, y, "Welcome to Apex Update", BLUE_D);
        ShDrawWrapped(s, Apxw.FontUi, x, y + 24, c.right - c.left - 80, "Get the latest updates for your computer's operating system, "
                      "software, and hardware. Apex Update scans your computer and tells you which updates apply to you.", BLACK, 3);
        break;
    case 1: {
        FontDraw(s, Apxw.FontUiBold, x, y, "Looking for the latest updates for your software...", BLUE_D);
        RECT bar = MakeRect(x, y + 30, c.right - c.left - 80, 16);
        GdiFillRect(s, bar, RGB(240, 240, 240));
        GdiRoundFrame(s, bar, 2, RGB(150, 160, 180));
        LONG t = (LONG)((ShTicks() / 60) % 30);
        for (LONG k = 0; k < 4; k++) {
            LONG bx = bar.left + 2 + ((t + k) % 30) * (bar.right - bar.left - 14) / 30;
            GdiRoundRect(s, MakeRect(bx, bar.top + 3, 10, 10), 2, RGB(110, 200, 90), RGB(40, 140, 30));
        }
        break;
    }
    case 2:
        FontDraw(s, Apxw.FontUiBold, x, y, "Your computer is up to date", RGB(30, 120, 30));
        ShDrawWrapped(s, Apxw.FontUi, x, y + 24, c.right - c.left - 80,
                      "There are no high-priority updates for ApexOS 2008 at this time. Apex Update checks again automatically.", BLACK, 3);
        break;
    case 3:
        FontDraw(s, Apxw.FontUiBold, x, y, "Apex Update can't connect to the Internet", RGB(170, 40, 20));
        ShDrawWrapped(s, Apxw.FontUi, x, y + 24, c.right - c.left - 80,
                      "Check that your computer is connected to the Internet (Network Connections in Control Panel), then try again.", BLACK, 3);
        break;
    }
    if (AuState != 1) {
        RECT b = AuScanRect(c);
        BOOLEAN hot = w->Hot == AU_SCAN;
        GdiRoundRect(s, b, 6, hot ? RGB(150, 230, 120) : RGB(130, 214, 106), RGB(36, 140, 30));
        GdiRoundFrame(s, b, 6, RGB(26, 110, 22));
        PCSTR t = AuState == 0 ? "Scan for updates" : "Scan again";
        LONG tw = FontMeasure(Apxw.FontUiBold, t);
        FontDraw(s, Apxw.FontUiBold, (b.left + b.right) / 2 - tw / 2, b.top + 20, t, WHITE);
    }
    if (AuLast[0]) {
        CHAR l[96];
        _snprintf(l, sizeof(l), "Last checked: %s", AuLast);
        FontDraw(s, Apxw.FontSmall, x, c.bottom - 50, l, RGB(110, 110, 110));
    }
    RECT a = AuAutoRect(c);
    ShDrawCheckbox(s, a.left, a.top + 1, AuAuto, w->Hot == AU_AUTO);
    FontDraw(s, Apxw.FontUi, a.left + 22, a.top + 13, "Keep my computer up to date automatically", BLACK);
}

static int AuHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = AuScanRect(c);
    if (AuState != 1 && PtInRect(&r, x, y)) return AU_SCAN;
    r = AuAutoRect(c);
    if (PtInRect(&r, x, y)) return AU_AUTO;
    return 0;
}
static VOID AuClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == AU_SCAN) XpStartUpdateScan();
    else if (id == AU_AUTO) XpSetAutoUpdates(!AuAuto);
    ShInvalidateWindow(w);
}
static VOID AuTick(PSHWINDOW w)
{
    static LONG shown = -1;
    if (AuState == 1 || shown != AuState) { shown = AuState; ShInvalidateWindow(w); }
}
BOOLEAN XpAutoUpdatesOn(VOID) { return AuAuto; }
/* Automatic Updates on or off (the OOBE asks): kept in C:\ApexOS\AUTOUPD.INI */
VOID XpSetAutoUpdates(BOOLEAN On)
{
    AuAuto = On;
    CHAR t[80];
    int n = _snprintf(t, sizeof(t), "; Apex Update\r\n[AutomaticUpdates]\r\nOn=%u\r\n", On ? 1 : 0);
    IoWriteWholeFile(L"C:\\ApexOS\\AUTOUPD.INI", t, (ULONG)n);
}

/* ================================================================ Security Center */
enum { SC_ROW = EL_FIRST, SC_MANAGE = EL_FIRST + 10, SC_RES = EL_FIRST + 20 };
#define SC_PANE 200
static RECT ScRow(RECT c, int i) { return MakeRect(c.left + SC_PANE + 20, c.top + 84 + i * 58, c.right - c.left - SC_PANE - 40, 50); }
static RECT ScManage(RECT c, int i) { return MakeRect(c.left + 36, c.top + 20 + i * 24, SC_PANE - 44, 18); }
static RECT ScRes(RECT c, int i) { return MakeRect(c.left + 14, c.top + 192 + i * 22, SC_PANE - 20, 18); }
static PCSTR const ScManageNames[4] = { "Apex Firewall", "Automatic Updates", "Apex Defender", "Internet Options" };
static PCSTR const ScResNames[3] = { "Get the latest security information", "Check for updates", "Get help about Security Center" };

static VOID ScPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    /* ApexOS 2008: Vista's Security Center - the pale task pane, and a bar for each essential, its state in colour */
    GdiFillRect(s, c, WHITE);
    RECT pane = MakeRect(c.left, c.top, SC_PANE, c.bottom - c.top);
    GdiGradientRect(s, pane, RGB(225, 237, 252), RGB(196, 216, 242));
    for (int i = 0; i < 4; i++) {
        RECT r = ScManage(c, i);
        BOOLEAN hot = w->Hot == SC_MANAGE + i;
        GdiDrawImageScaled(s, i == 2 ? ShIcons.Security16 : i == 3 ? ShIcons.Browser16 : ShIcons.Shield16, MakeRect(r.left - 22, r.top + 1, 16, 16), 255);
        FontDrawFit(s, Apxw.FontUi, r.left, r.top + 13, ScManageNames[i], hot ? RGB(51, 153, 255) : RGB(0, 102, 204), r.right - r.left);
    }
    FontDraw(s, Apxw.FontUiBold, pane.left + 14, c.top + 180, "See also", RGB(30, 57, 91));
    for (int i = 0; i < 3; i++) {
        RECT r = ScRes(c, i);
        FontDrawFit(s, Apxw.FontUi, r.left, r.top + 13, ScResNames[i], w->Hot == SC_RES + i ? RGB(51, 153, 255) : RGB(0, 102, 204), r.right - r.left);
    }
    LONG x = c.left + SC_PANE + 20;
    if (ShIcons.Shield) GdiDrawImageScaled(s, ShIcons.Shield, MakeRect(x, c.top + 16, 40, 40), 255);
    FontDraw(s, Apxw.FontDisplay, x + 50, c.top + 40, "Security essentials", RGB(0, 51, 153));
    FontDrawFit(s, Apxw.FontUi, x + 50, c.top + 60, "To help protect your computer, make sure the four security essentials below are marked On or OK.",
                RGB(90, 100, 120), c.right - x - 70);
    BOOLEAN on[4] = { NetFwEnabled, AuAuto, SecRealTimeOn(), TRUE };
    static PCSTR const names[4] = { "Firewall", "Automatic updating", "Malware protection", "Other security settings" };
    static PCSTR const okText[4] = { "Apex Firewall is actively protecting your computer.", "Apex Update installs the latest updates as they come out.",
                                     "Apex Defender is protecting your computer from viruses and spyware.", "Internet security settings and User Account Control are set to the recommended levels." };
    static PCSTR const offText[4] = { "Apex Firewall is off: other computers can reach this one freely.", "Automatic updating is off: updates aren't installed.",
                                      "Apex Defender's real-time protection is off.", "" };
    for (int i = 0; i < 4; i++) {
        RECT r = ScRow(c, i);
        GdiGradientRect(s, MakeRect(r.left, r.top, r.right - r.left, 22), on[i] ? RGB(236, 248, 232) : RGB(254, 236, 230), on[i] ? RGB(214, 238, 206) : RGB(248, 208, 196));
        GdiFillRect(s, MakeRect(r.left, r.top + 21, r.right - r.left, 1), on[i] ? RGB(150, 200, 130) : RGB(220, 130, 110));
        FontDraw(s, Apxw.FontUiBold, r.left + 8, r.top + 16, names[i], BLACK);
        PCSTR t = i == 3 ? "OK" : on[i] ? "On" : "Off";
        ULONG col = on[i] ? RGB(30, 130, 40) : RGB(200, 40, 20);
        GdiRoundRect(s, MakeRect(r.right - 70, r.top + 6, 10, 10), 5, on[i] ? RGB(120, 220, 110) : RGB(250, 110, 90), col);
        FontDraw(s, Apxw.FontUiBold, r.right - 54, r.top + 16, t, col);
        FontDrawFit(s, Apxw.FontUi, r.left + 8, r.top + 38, on[i] ? okText[i] : offText[i], RGB(40, 40, 40), r.right - r.left - 16);
    }
}
static int ScHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < 4; i++) { RECT r = ScManage(c, i); if (PtInRect(&r, x, y)) return SC_MANAGE + i; }
    for (int i = 0; i < 3; i++) { RECT r = ScRes(c, i); if (PtInRect(&r, x, y)) return SC_RES + i; }
    return 0;
}
static VOID ScClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    switch (id) {
    case SC_MANAGE: ShOpenWindow(&FirewallWindow); break;
    case SC_MANAGE + 1: case SC_RES + 1: ShOpenWindow(&ApexUpdateWindow); break;
    case SC_MANAGE + 2: ShOpenWindow(&SecurityWindow); break;
    case SC_MANAGE + 3: ShLaunch("iexplore.exe"); break;
    case SC_RES: ShLaunch("iexplore.exe"); break;
    case SC_RES + 2: ShOpenWindow(&HelpCenterWindow); break;
    }
    ShInvalidateWindow(w);
}
static VOID ScTick(PSHWINDOW w)
{
    static BOOLEAN f, a, r;
    if (f != NetFwEnabled || a != AuAuto || r != SecRealTimeOn()) { f = NetFwEnabled; a = AuAuto; r = SecRealTimeOn(); ShInvalidateWindow(w); }
}

/* ================================================================ Help and Support Center */
enum { HC_TOPIC = EL_FIRST, HC_TASK = EL_FIRST + 30, HC_HOME = EL_FIRST + 40, HC_BACK };
static int HcArticle = -1;
static const struct { PCSTR Title; PAPXIMAGE *Icon; PCSTR Text; } Topics[] = {
    { "What's new in ApexOS 2008", &ShIcons.Pc,
      "ApexOS 2008 brings Aero: glass windows, live thumbnails on the taskbar and Flip 3D (Win+Tab). On computers that can't run "
      "Aero, ApexOS Basic gives the same look without the glass.\n\nThe Start menu searches as you type, Explorer has a breadcrumb "
      "address bar and a search box, the Sidebar holds gadgets, and the Welcome Center helps you get started." },
    { "Music, video, games, and photos", &ShIcons.Media,
      "Play music and videos with Media Player, look at your pictures in the picture viewer, and play Solitaire, FreeCell, "
      "Minesweeper, Mahjong, War and 3D Pinball from All Programs > Games." },
    { "Networking and the Web", &ShIcons.Network,
      "Apex Thundershock 7 takes you to the Web, with tabs. The Network and Sharing Center shows how this computer reaches the "
      "Internet, and fixes the connection when it doesn't (Diagnose and repair)." },
    { "Working remotely", &ShIcons.Rdp,
      "Remote Desktop lets you use another computer from this one. Ask the other computer's owner to allow it first." },
    { "Customizing your computer", &ShIcons.Display,
      "Right-click the desktop and choose Personalize to change the colour of your windows, the desktop background, the "
      "screen saver, the sounds and the theme. ApexOS Classic gives the look of Apex99." },
    { "Accessibility", &ShIcons.Ease,
      "The Ease of Access Center starts Magnifier, Narrator, the On-Screen Keyboard and high contrast, and has every setting that "
      "makes the computer easier to see, hear and use." },
    { "Printing and faxing", &ShIcons.Printer,
      "Printers and Faxes, on the Start menu, shows your printers. ApexOS 2008 can print to a PDF file as well." },
    { "Performance and maintenance", &ShIcons.Admin,
      "Performance Information and Tools rates your computer (the ApexOS Experience Index). Reliability Monitor shows how stable it "
      "has been, and the Backup and Restore Center keeps copies of your files." },
    { "Security and privacy", &ShIcons.Shield,
      "Security Center shows whether your firewall, automatic updating and Apex Defender are on. User Account Control asks "
      "before anything changes the computer, and Parental Controls set limits for the children's accounts." },
    { "Fixing a problem", &ShIcons.MbQuestion,
      "If a program stops responding, press Ctrl+Alt+Delete to open Task Manager and end it. If your computer won't start "
      "properly, start it from the ApexOS 2008 disc and choose Repair." },
};
#define TOPICS ((int)ARRAYSIZE(Topics))
static PCSTR const Tasks[4] = { "Keep your computer up-to-date with Apex Update", "Find compatible hardware and software",
                                "Undo changes to your computer with System Restore", "Use Tools to view your computer information" };
#define HC_BAR 32
static RECT HcTopicRect(RECT c, int i) { return MakeRect(c.left + 20, c.top + HC_BAR + 100 + i * 26, (c.right - c.left) / 2 - 30, 24); }
static RECT HcTaskRect(RECT c, int i) { return MakeRect(c.left + (c.right - c.left) / 2 + 16, c.top + HC_BAR + 100 + i * 26, (c.right - c.left) / 2 - 36, 24); }
static RECT HcNavRect(RECT c, int i) { return MakeRect(c.left + 6 + i * 78, c.top + 4, 74, HC_BAR - 8); }

static VOID HcPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, WHITE);
    RECT nav = MakeRect(c.left, c.top, c.right - c.left, HC_BAR);              /* the dark navigation bar */
    GdiGradientRect(s, nav, RGB(20, 60, 160), RGB(0, 30, 110));
    static PCSTR const navn[2] = { "Back", "Home" };
    for (int i = 0; i < 2; i++) {
        RECT r = HcNavRect(c, i);
        if (w->Hot == HC_BACK - i || (i == 1 && w->Hot == HC_HOME)) GdiRoundRect(s, r, 3, ARGB(70, 255, 255, 255), ARGB(40, 255, 255, 255));
        GdiRoundRect(s, MakeRect(r.left + 3, r.top + 2, 20, 20), 10, RGB(130, 214, 106), RGB(36, 140, 30));
        FontDraw(s, Apxw.FontUi, r.left + 28, r.top + 16, navn[i], WHITE);
    }
    RECT hd = MakeRect(c.left, c.top + HC_BAR, c.right - c.left, 60);
    GdiGradientRect(s, hd, RGB(60, 120, 220), RGB(30, 80, 190));
    if (Apxw.Logo) GdiDrawImageScaled(s, Apxw.Logo, MakeRect(hd.left + 14, hd.top + 10, 40, 40), 255);
    FontDraw(s, Apxw.FontDisplay, hd.left + 64, hd.top + 38, "Help and Support Center", WHITE);
    FontDraw(s, Apxw.FontUi, hd.right - 160, hd.top + 36, "ApexOS 2008", RGB(210, 224, 255));
    if (HcArticle >= 0 && HcArticle < TOPICS) {
        LONG x = c.left + 30, y = hd.bottom + 40;
        if (*Topics[HcArticle].Icon) GdiDrawImageScaled(s, *Topics[HcArticle].Icon, MakeRect(x, y - 28, 32, 32), 255);
        FontDraw(s, Apxw.FontDisplay, x + 42, y, Topics[HcArticle].Title, BLUE_D);
        GdiFillRect(s, MakeRect(x, y + 12, c.right - c.left - 60, 1), RGB(200, 210, 230));
        ShDrawWrapped(s, Apxw.FontUi, x, y + 40, c.right - c.left - 60, Topics[HcArticle].Text, BLACK, 14);
        return;
    }
    FontDraw(s, Apxw.FontUiBold, c.left + 20, hd.bottom + 30, "Pick a Help topic", BLUE_D);
    for (int i = 0; i < TOPICS; i++) {
        RECT r = HcTopicRect(c, i);
        if (*Topics[i].Icon) GdiDrawImageScaled(s, *Topics[i].Icon, MakeRect(r.left, r.top + 2, 20, 20), 255);
        Link(s, r.left + 28, r.top + 16, Topics[i].Title, w->Hot == HC_TOPIC + i, r.right - r.left - 30);
    }
    LONG rx = c.left + (c.right - c.left) / 2 + 16;
    FontDraw(s, Apxw.FontUiBold, rx, hd.bottom + 30, "Pick a task", BLUE_D);
    for (int i = 0; i < 4; i++) {
        RECT r = HcTaskRect(c, i);
        GdiRoundRect(s, MakeRect(r.left, r.top + 6, 10, 10), 5, RGB(130, 214, 106), RGB(36, 140, 30));
        Link(s, r.left + 18, r.top + 16, Tasks[i], w->Hot == HC_TASK + i, r.right - r.left - 20);
    }
    RECT dk = MakeRect(rx, c.top + HC_BAR + 220, c.right - rx - 20, 100);
    GdiRoundRect(s, dk, 4, RGB(255, 251, 230), RGB(255, 244, 200));
    GdiRoundFrame(s, dk, 4, RGB(230, 200, 120));
    FontDraw(s, Apxw.FontUiBold, dk.left + 10, dk.top + 20, "Did you know?", RGB(150, 90, 0));
    ShDrawWrapped(s, Apxw.FontUi, dk.left + 10, dk.top + 42, dk.right - dk.left - 20,
                  "You can switch to another user without closing your programs: Start > Log Off > Switch User.", BLACK, 3);
}
static int HcHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = HcNavRect(c, 0); if (PtInRect(&r, x, y)) return HC_BACK;
    r = HcNavRect(c, 1); if (PtInRect(&r, x, y)) return HC_HOME;
    if (HcArticle >= 0) return 0;
    for (int i = 0; i < TOPICS; i++) { r = HcTopicRect(c, i); if (PtInRect(&r, x, y)) return HC_TOPIC + i; }
    for (int i = 0; i < 4; i++) { r = HcTaskRect(c, i); if (PtInRect(&r, x, y)) return HC_TASK + i; }
    return 0;
}
static VOID HcClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= HC_TOPIC && id < HC_TOPIC + TOPICS) HcArticle = id - HC_TOPIC;
    else if (id == HC_HOME || id == HC_BACK) HcArticle = -1;
    else if (id == HC_TASK) ShOpenWindow(&ApexUpdateWindow);
    else if (id == HC_TASK + 1) ShLaunch("devmgmt.msc");
    else if (id == HC_TASK + 2) ShOpenWindow(&SystemRestoreWindow);
    else if (id == HC_TASK + 3) ShLaunch("msinfo32.exe");
    ShInvalidateWindow(w);
}
static VOID HcKey(PSHWINDOW w, PKEY_EVENT k)
{
    if ((k->Code == 0x0E || (k->Code == 0x01 && !k->E0)) && HcArticle >= 0) { HcArticle = -1; ShInvalidateWindow(w); }
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
}
static VOID HcOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); HcArticle = -1; }

/* ================================================================ the Tour */
enum { TR_BACK = EL_FIRST, TR_NEXT, TR_CLOSE };
static int Slide;
static const struct { PCSTR Title; PCSTR Text; PAPXIMAGE *Icon; } Slides[] = {
    { "Welcome to ApexOS 2008", "Take a few minutes to see what's new. Click Next to begin, or Close to start using your computer.", NULL },
    { "The Start menu", "Click the orb at the bottom left to open the Start menu, and just start typing: Start Search finds programs, "
      "files and settings as you type. All Programs opens right inside the menu.", &ShIcons.Taskbar },
    { "Aero and Flip 3D", "Point at a taskbar button to see a live thumbnail of its window. Press Win+Tab for Flip 3D: your windows in "
      "a stack you can flip through. Aero needs a good graphics card; ApexOS Basic looks the same without the glass.", &ShIcons.Display },
    { "Your files", "Explorer shows where you are as a breadcrumb: click any part to go back to it. The search box at the top right "
      "finds things in the folder you're in, and the details pane at the bottom tells you about what you've picked.", &ShIcons.FDocuments },
    { "The Sidebar", "Gadgets live in the Sidebar at the right of the screen: a clock, a slide show, the CPU meter, the weather and "
      "notes. Right-click the desktop and choose Gadgets to add more.", &ShIcons.Pc },
    { "Staying safe", "User Account Control asks before anything changes your computer. Security Center shows whether your firewall, "
      "automatic updating and Apex Defender are on: keep them all on.", &ShIcons.Shield },
    { "Have fun!", "That's the tour. Enjoy ApexOS 2008! You can take it again any time from All Programs > Accessories.", NULL },
};
#define SLIDES ((int)ARRAYSIZE(Slides))
static RECT TrBtn(RECT c, int id) { return MakeRect(c.right - 20 - (TR_CLOSE - id + 1) * 96, c.bottom - 46, 88, 28); }
static VOID TrPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiGradientRect(s, c, RGB(40, 100, 210), RGB(8, 36, 120));
    GdiFillRect(s, MakeRect(c.left, c.bottom - 64, c.right - c.left, 64), RGB(6, 30, 100));
    GdiFillRect(s, MakeRect(c.left, c.bottom - 64, c.right - c.left, 3), RGB(255, 170, 40));
    if (Apxw.Logo) GdiDrawImageScaled(s, Apxw.Logo, MakeRect(c.right - 120, c.top + 24, 96, 96), Slide == 0 || Slide == SLIDES - 1 ? 255 : 90);
    LONG x = c.left + 48, y = c.top + 120;
    if (Slides[Slide].Icon && *Slides[Slide].Icon) GdiDrawImageScaled(s, *Slides[Slide].Icon, MakeRect(x, y - 70, 48, 48), 255);
    FontDraw(s, Apxw.FontDisplay, x, y, Slides[Slide].Title, WHITE);
    ShDrawWrapped(s, Apxw.FontUi, x, y + 40, c.right - c.left - 200, Slides[Slide].Text, RGB(220, 232, 255), 8);
    for (int i = 0; i < SLIDES; i++)
        GdiRoundRect(s, MakeRect(c.left + 48 + i * 18, c.bottom - 38, 10, 10), 5, i == Slide ? RGB(255, 200, 60) : RGB(90, 130, 210), i == Slide ? RGB(240, 150, 20) : RGB(60, 100, 180));
    static PCSTR const bn[3] = { "< Back", "Next >", "Close" };
    for (int id = TR_BACK; id <= TR_CLOSE; id++) {
        if (id == TR_BACK && Slide == 0) continue;
        if (id == TR_NEXT && Slide == SLIDES - 1) continue;
        RECT r = TrBtn(c, id);
        BOOLEAN hot = w->Hot == id;
        GdiRoundRect(s, r, 6, hot ? RGB(255, 255, 255) : RGB(236, 242, 255), RGB(180, 200, 240));
        GdiRoundFrame(s, r, 6, RGB(20, 60, 160));
        LONG tw = FontMeasure(Apxw.FontUiBold, bn[id - TR_BACK]);
        FontDraw(s, Apxw.FontUiBold, (r.left + r.right) / 2 - tw / 2, r.top + 19, bn[id - TR_BACK], RGB(20, 40, 110));
    }
}
static int TrHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int id = TR_BACK; id <= TR_CLOSE; id++) { RECT r = TrBtn(c, id); if (PtInRect(&r, x, y)) return id; }
    return 0;
}
static VOID TrClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == TR_BACK && Slide > 0) Slide--;
    else if (id == TR_NEXT && Slide < SLIDES - 1) Slide++;
    else if (id == TR_CLOSE) { ShCloseWindow(w); return; }
    ShInvalidateWindow(w);
}
static VOID TrKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && k->Code == 0x4D) TrClick(w, TR_NEXT, 0, 0, FALSE);
    else if (k->E0 && k->Code == 0x4B) TrClick(w, TR_BACK, 0, 0, FALSE);
    else if (k->Code == 0x1C) TrClick(w, Slide == SLIDES - 1 ? TR_CLOSE : TR_NEXT, 0, 0, FALSE);
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
}
static VOID TrOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); Slide = 0; }

/* the first log-on: a balloon offers the tour (once per computer: C:\ApexOS\TOUR.INI) */
VOID XpAfterLogon(VOID)
{
    WelcomeAtLogon();                                 /* ApexOS 2008: Vista's Welcome Center, instead of XP's tour balloon */
    return;
    PVOID d;
    ULONG n;
    if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\TOUR.INI", &d, &n))) { ExFreePool(d); return; }
    static CHAR done[] = "[Tour]\r\nOffered=1\r\n";
    if (!NT_SUCCESS(IoWriteWholeFile(L"C:\\ApexOS\\TOUR.INI", done, sizeof(done) - 1))) return;   /* (from the disc: not offered) */
    ShNotifyAction("Take a tour of ApexOS 2008", "To learn about the exciting new features in ApexOS 2008, click here.", "tourstart.exe");
}

/* ------------------------------------------------------------ */
static VOID Setup(PSHWINDOW w, PCSTR Title, PAPXIMAGE Icon, LONG Wd, LONG Ht)
{
    w->Title = Title;
    w->Icon = Icon;
    w->Rect = MakeRect(80, 40, Wd + 2 * FRAME, Ht + TITLE_H + FRAME);
    w->MinW = Wd + 2 * FRAME;
    w->MinH = Ht + TITLE_H + FRAME;
}

VOID XpExtrasInitialize(VOID)
{
    PCHAR au; ULONG aun;
    if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\AUTOUPD.INI", (PVOID *)&au, &aun))) {
        for (ULONG i = 0; i + 4 <= aun; i++) if (!_strnicmp(au + i, "On=0", 4)) AuAuto = FALSE;
        ExFreePool(au);
    }
    SHWINDOW *w = &ApexUpdateWindow;
    Setup(w, "Apex Update", ShIcons.Network16, 560, 380);
    w->Paint = AuPaint; w->HitTest = AuHit; w->Click = AuClick; w->Tick = AuTick;
    ShRegisterWindow(w);
    w = &SecurityCenterWindow;
    Setup(w, "Security Center", ShIcons.Shield16, 700, 400);
    w->Paint = ScPaint; w->HitTest = ScHit; w->Click = ScClick; w->Tick = ScTick;
    ShRegisterWindow(w);
    w = &HelpCenterWindow;
    Setup(w, "Help and Support Center", ShIcons.MbQuestion, 680, 470);
    w->Paint = HcPaint; w->HitTest = HcHit; w->Click = HcClick; w->Key = HcKey; w->Opened = HcOpened;
    ShRegisterWindow(w);
    w = &TourWindow;
    Setup(w, "ApexOS 2008 Tour", ShIcons.Pc16, 640, 420);
    w->FixedSize = TRUE;
    w->Paint = TrPaint; w->HitTest = TrHit; w->Click = TrClick; w->Key = TrKey; w->Opened = TrOpened;
    ShRegisterWindow(w);
}
