/*
 * welcome.c - ApexOS 2008's Welcome Center, like Vista's: it opens when you sign in (until you untick
 * "Run at startup"). At the top, this computer: the edition, the processor, the memory and the graphics,
 * and its name. Under it, "Get started with ApexOS": tiles for the first things people do - see the
 * computer's details, bring files across, add users, connect to the Internet, personalize, and what's
 * new. Click a tile to read about it at the top; double-click (or Enter) to do it.
 */
#include "shell.h"

SHWINDOW WelcomeWindow;

enum { WC_TILE = EL_FIRST, WC_STARTUP = WC_TILE + 8, WC_DETAILS };
static int Sel = -1;
static BOOLEAN AtStartup = TRUE;

static const struct { PCSTR Title, Text, Run; PAPXIMAGE *Icon; } Tiles[6] = {
    { "View computer details", "See your computer's processor, memory and graphics, and more about ApexOS 2008.", "msinfo32.exe", &ShIcons.Pc },
    { "Transfer files and settings", "Bring your documents, pictures and settings from your old computer with the Files and Settings Transfer Wizard.", "migwiz.exe", &ShIcons.Pc },
    { "Add new users", "Give each person who uses this computer an account of their own, with their own desktop and documents.", "nusrmgr.cpl", &ShIcons.Users },
    { "Connect to the Internet", "Set up your Internet connection and see the computers on your network in the Network and Sharing Center.", "ncpa.cpl", &ShIcons.Network },
    { "Personalize ApexOS", "Choose a desktop background, the colour of your windows, a screen saver and your sounds.", "personalization.cpl", &ShIcons.Display },
    { "What's new in ApexOS 2008", "Find out about the Start menu's search, the Sidebar, Aero and everything else that's new.", "helpctr.exe", &ShIcons.MbQuestion },
};

static RECT TileRect(RECT c, int i) { LONG w = (c.right - c.left - 48) / 3; return MakeRect(c.left + 16 + (i % 3) * (w + 8), c.top + 196 + (i / 3) * 64, w, 56); }
static RECT StartupRect(RECT c) { return MakeRect(c.left + 16, c.bottom - 30, 220, 20); }
static RECT DetailsLink(RECT c) { return MakeRect(c.left + 110, c.top + 128, 140, 18); }

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(255, 255, 255));
    /* the top: this computer, or the tile picked */
    RECT top = MakeRect(c.left, c.top, c.right - c.left, 160);
    GdiGradientRect(s, top, RGB(238, 246, 255), RGB(214, 232, 252));
    GdiFillRect(s, MakeRect(c.left, top.bottom - 1, c.right - c.left, 1), RGB(170, 200, 235));
    ULONG head = RGB(0, 51, 153), ink = RGB(30, 30, 30), soft = RGB(90, 100, 120);
    if (Sel < 0) {
        PAPXIMAGE pic = ShUserPicture(ShUserPictureIndex);
        RECT pr = MakeRect(c.left + 20, c.top + 20, 72, 72);
        if (pic) GdiDrawImageScaled(s, pic, pr, 255);
        GdiRoundFrame(s, InflateRectR(pr, 2), 6, RGB(255, 255, 255));
        FontDraw(s, Apxw.FontDisplay, c.left + 110, c.top + 46, ShEditionName(), head);
        CHAR t[160];
        _snprintf(t, sizeof(t), "%s", KeProcessorInfo.BrandString[0] ? KeProcessorInfo.BrandString : "Processor");
        FontDrawFit(s, Apxw.FontUi, c.left + 110, c.top + 70, t, ink, c.right - c.left - 130);
        VIDEO_MODE_LIST m;
        RtlZeroMemory(&m, sizeof(m));
        ApxwQueryModes(&m);
        _snprintf(t, sizeof(t), "%u MB of memory    %s%s", MmStatistics.InstalledMegabytes, Apxw.Video.AdapterName,
                  ShAeroCapable(NULL, 0) ? "" : "    (ApexOS Basic)");
        FontDrawFit(s, Apxw.FontUi, c.left + 110, c.top + 88, t, ink, c.right - c.left - 130);
        _snprintf(t, sizeof(t), "Computer name: %s", ShComputerName[0] ? ShComputerName : "APEXOS-PC");
        FontDraw(s, Apxw.FontUi, c.left + 110, c.top + 106, t, ink);
        RECT dl = DetailsLink(c);
        LONG lw = FontDraw(s, Apxw.FontUi, dl.left, dl.top + 14, "Show more details", w->Hot == WC_DETAILS ? RGB(51, 153, 255) : RGB(0, 102, 204));
        if (w->Hot == WC_DETAILS) GdiFillRect(s, MakeRect(dl.left, dl.top + 16, lw, 1), RGB(51, 153, 255));
    } else {
        if (*Tiles[Sel].Icon) GdiDrawImageScaled(s, *Tiles[Sel].Icon, MakeRect(c.left + 20, c.top + 24, 64, 64), 255);
        FontDraw(s, Apxw.FontDisplay, c.left + 100, c.top + 50, Tiles[Sel].Title, head);
        FontDrawFit(s, Apxw.FontUi, c.left + 100, c.top + 78, Tiles[Sel].Text, ink, c.right - c.left - 120);
        FontDraw(s, Apxw.FontUi, c.left + 100, c.top + 110, "Double-click the tile, or press Enter, to start.", soft);
    }
    FontDraw(s, Apxw.FontUiBold, c.left + 16, c.top + 186, "Get started with ApexOS", head);
    for (int i = 0; i < 6; i++) {
        RECT r = TileRect(c, i);
        BOOLEAN on = i == Sel, hot = w->Hot == WC_TILE + i;
        if (on || hot) {
            GdiRoundRect(s, r, 4, on ? RGB(222, 238, 255) : RGB(244, 249, 255), on ? RGB(196, 224, 252) : RGB(228, 240, 252));
            GdiRoundFrame(s, r, 4, on ? RGB(120, 170, 230) : RGB(184, 214, 251));
        }
        if (*Tiles[i].Icon) GdiDrawImageScaled(s, *Tiles[i].Icon, MakeRect(r.left + 8, r.top + 12, 32, 32), 255);
        FontDrawFit(s, Apxw.FontUi, r.left + 48, r.top + 32, Tiles[i].Title, ink, r.right - r.left - 52);
    }
    Cl99CheckLabel(s, StartupRect(c).left, StartupRect(c).top + 2, "Run at startup", AtStartup, TRUE);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 6; i++) { r = TileRect(c, i); if (PtInRect(&r, x, y)) return WC_TILE + i; }
    r = StartupRect(c); if (PtInRect(&r, x, y)) return WC_STARTUP;
    if (Sel < 0) { r = DetailsLink(c); if (PtInRect(&r, x, y)) return WC_DETAILS; }
    return 0;
}

static VOID SaveStartup(VOID)
{
    CHAR t[64];
    int n = _snprintf(t, sizeof(t), "[WelcomeCenter]\r\nRunAtStartup=%u\r\n", AtStartup ? 1 : 0);
    WCHAR p[260];
    if (ShGetUserFolder(NULL, p, ARRAYSIZE(p), FALSE)) { ShJoinPath(p, ARRAYSIZE(p), p, L"welcome.ini"); IoWriteWholeFile(p, t, (ULONG)n); }
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= WC_TILE && id < WC_TILE + 6) { Sel = id - WC_TILE; if (Dbl) ShLaunch(Tiles[Sel].Run); }
    else if (id == WC_STARTUP) { AtStartup = !AtStartup; SaveStartup(); }
    else if (id == WC_DETAILS) ShLaunch("msinfo32.exe");
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D || k->Code == 0x48 || k->Code == 0x50)) {
        int d = k->Code == 0x4B ? -1 : k->Code == 0x4D ? 1 : k->Code == 0x48 ? -3 : 3;
        Sel = Sel < 0 ? 0 : CLAMP(Sel + d, 0, 5);
    } else if (k->Code == 0x1C && Sel >= 0) ShLaunch(Tiles[Sel].Run);
    else if (k->Code == 0x01 && !k->E0) { if (Sel >= 0) Sel = -1; else ShCloseWindow(w); }
    ShInvalidateWindow(w);
}

/* after signing in: the Welcome Center, unless it was turned off */
VOID WelcomeAtLogon(VOID)
{
    WCHAR p[260];
    PCHAR d; ULONG n;
    AtStartup = TRUE;
    if (ShGetUserFolder(NULL, p, ARRAYSIZE(p), FALSE)) {
        ShJoinPath(p, ARRAYSIZE(p), p, L"welcome.ini");
        if (NT_SUCCESS(IoReadWholeFile(p, (PVOID *)&d, &n))) {
            for (ULONG i = 0; i + 14 <= n; i++) if (!_strnicmp(d + i, "RunAtStartup=0", 14)) AtStartup = FALSE;
            ExFreePool(d);
        }
    } else return;                                  /* (from the disc: no) */
    DbgPrint("Shell: Welcome Center at logon: %s\n", AtStartup ? "yes" : "no (turned off)");
    if (!AtStartup) return;
    Sel = -1;
    ShOpenWindow(&WelcomeWindow);
}

static VOID Opened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); Sel = -1; }

VOID WelcomeInitialize(VOID)
{
    SHWINDOW *w = &WelcomeWindow;
    w->Title = "Welcome Center";
    w->Icon = ShIcons.Pc16;
    w->Rect = MakeRect(120, 60, 640 + 2 * FRAME, 380 + TITLE_H + FRAME);
    w->MinW = 560;
    w->MinH = 380;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Opened = Opened;
    ShRegisterWindow(w);
}
