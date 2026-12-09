/*
 * vistacp.c - ApexOS 2008's new Control Panel pages, in Vista's manner: a pale blue task pane down the left
 * with its links, and the page on white with a big blue heading.
 *
 *   Network and Sharing Center   the map (this computer - the network - the Internet), the network's
 *                                details, and Sharing and Discovery (each setting On or Off)
 *   Ease of Access Center        quick access to Magnifier, Narrator, the On-Screen Keyboard and high
 *                                contrast, and every setting by what you need
 *   Mobility Center              tiles: brightness, volume, battery, wireless, external display, sync,
 *                                presentation settings
 *   Sync Center                  a partnership between your Documents and a copy kept in C:\Backup\Sync
 *   Performance Information      the ApexOS Experience Index: processor, memory, graphics, gaming
 *                                graphics and the hard disk, each scored 1.0 to 5.9; the base score is
 *                                the lowest
 *   Reliability Monitor          the stability index over the last four weeks, from C:\ApexOS\reliab.log
 *                                (each start, each clean shut down, and a start after one that wasn't)
 *   Backup and Restore Center    back up your files to C:\Backup, restore them, and System Restore; the
 *                                copies are also each file's Previous Versions
 *   Parental Controls            an administrator turns Family Controls on for a standard account and sets
 *                                its time limits, the games and films it may see and installing (family.c
 *                                holds the account to them)
 */
#include "shell.h"

SHWINDOW VistaCpWindows[VC_COUNT];

enum { VE_TASK = EL_FIRST, VE_ITEM = VE_TASK + 10, VE_BTN = VE_ITEM + 200 };

#define PANE_W 196
#define BLUE   RGB(0, 51, 153)
#define INK    RGB(30, 30, 30)
#define SOFT   RGB(90, 100, 120)
#define GREEN  RGB(40, 140, 60)

static int Pg(PSHWINDOW w) { return (int)(w - VistaCpWindows); }
static RECT Main(RECT c) { return (RECT){ c.left + PANE_W, c.top, c.right, c.bottom }; }
static RECT TaskRect(RECT c, int i) { return MakeRect(c.left + 14, c.top + 46 + i * 22, PANE_W - 24, 20); }

static const PCSTR Tasks[VC_COUNT][6] = {
    { "View computers and devices", "Connect to a network", "Manage network connections", "Diagnose and repair" },
    { "Change sign-in settings", "Personalize", "Sounds" },
    { "Power options", "Display settings", "Sound" },
    { "Sync now", "Open the Sync folder", "View sync results" },
    { "Adjust visual effects", "Adjust power settings", "Advanced tools" },
    { "Event Viewer", "System Information" },
    { "Create a restore point or change settings", "Open the Backup folder" },
    { "Game ratings help", "View activity reports" },
};

/* ------------------------------------------------------------ drawing */
static LONG Link(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN Hot)
{
    LONG w = FontDraw(s, Apxw.FontUi, x, y, Text, Hot ? RGB(51, 153, 255) : RGB(0, 102, 204));
    if (Hot) GdiFillRect(s, MakeRect(x, y + 2, w, 1), RGB(51, 153, 255));
    return w;
}

static VOID Frame(PSHWINDOW w, PSURFACE s, RECT c, PCSTR Heading, PCSTR Sub)
{
    GdiFillRect(s, c, RGB(255, 255, 255));
    GdiGradientRect(s, MakeRect(c.left, c.top, PANE_W, c.bottom - c.top), RGB(225, 237, 252), RGB(196, 216, 242));
    FontDraw(s, Apxw.FontUiBold, c.left + 14, c.top + 30, "Tasks", RGB(30, 57, 91));
    for (int i = 0; i < 6 && Tasks[Pg(w)][i]; i++) {
        RECT r = TaskRect(c, i);
        FontDrawFit(s, Apxw.FontUi, r.left, r.top + 15, Tasks[Pg(w)][i], w->Hot == VE_TASK + i ? RGB(51, 153, 255) : RGB(0, 102, 204), r.right - r.left);
    }
    RECT m = Main(c);
    FontDrawFit(s, Apxw.FontDisplay, m.left + 24, m.top + 38, Heading, BLUE, m.right - m.left - 40);
    if (Sub) FontDrawFit(s, Apxw.FontUi, m.left + 24, m.top + 60, Sub, SOFT, m.right - m.left - 48);
}

static VOID Box(PSURFACE s, RECT r, PCSTR Title)
{
    GdiRoundRect(s, r, 4, RGB(250, 252, 255), RGB(240, 246, 253));
    GdiRoundFrame(s, r, 4, RGB(184, 205, 230));
    if (Title) FontDraw(s, Apxw.FontUiBold, r.left + 12, r.top + 20, Title, RGB(30, 57, 91));
}

/* an On/Off light, like Vista's sharing settings */
static VOID Light(PSURFACE s, LONG x, LONG y, BOOLEAN On)
{
    GdiRoundRect(s, MakeRect(x, y, 10, 10), 5, On ? RGB(120, 230, 120) : RGB(210, 214, 220), On ? RGB(30, 150, 40) : RGB(150, 156, 166));
    FontDraw(s, Apxw.FontUi, x + 16, y + 10, On ? "On" : "Off", INK);
}

static VOID Wrap(PSURFACE s, LONG x, LONG y, LONG W, PCSTR Text, ULONG Color) { ShDrawWrapped(s, Apxw.FontUi, x, y, W, Text, Color, 6); }

static VOID MkDir(PCWSTR Path)
{
    HANDLE h;
    if (NT_SUCCESS(ZwCreateFile(&h, Path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
}

typedef VOID (*ENUM_FN)(PVOID Ctx, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir, ULONGLONG Size);
static VOID EnumFolder(PCWSTR Folder, ENUM_FN Fn, PVOID Ctx)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Folder, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'pcVA');
    ULONG got;
    BOOLEAN first = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, TRUE, first, &got))) {
        first = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        WCHAR name[128];
        ULONG n = MIN(d->FileNameLength / 2, 127u);
        memcpy(name, d->FileName, n * 2);
        name[n] = 0;
        if (!wcscmp(name, L".") || !wcscmp(name, L"..")) continue;
        Fn(Ctx, Folder, name, (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, (ULONGLONG)d->EndOfFile.QuadPart);
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

static ULONG Stamp(VOID)               /* yyyymmdd */
{
    TIME_FIELDS t = { 0 };
    HalQueryRealTimeClock(&t);
    return t.Year * 10000u + t.Month * 100u + t.Day;
}

/* ================================================================== Network and Sharing Center */
static const PCSTR ShareNames[6] = { "Network discovery", "File sharing", "Public folder sharing", "Printer sharing",
                                     "Password protected sharing", "Media sharing" };
static BOOLEAN Share[6] = { TRUE, TRUE, FALSE, FALSE, TRUE, FALSE };
static BOOLEAN ShareLoaded;
static CHAR NetResult[160];
static volatile BOOLEAN NetBusy;

static VOID LoadSharing(VOID)
{
    PCHAR d; ULONG n;
    ShareLoaded = TRUE;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\sharing.ini", (PVOID *)&d, &n))) return;
    for (ULONG i = 0; i + 3 <= n; i++)
        if (d[i] == 'S' && d[i + 1] >= '0' && d[i + 1] <= '5' && d[i + 2] == '=' && i + 3 < n) Share[d[i + 1] - '0'] = d[i + 3] == '1';
    ExFreePool(d);
}

static VOID SaveSharing(VOID)
{
    CHAR t[96];
    int n = _snprintf(t, sizeof(t), "[Sharing]\r\nS0=%u\r\nS1=%u\r\nS2=%u\r\nS3=%u\r\nS4=%u\r\nS5=%u\r\n",
                      Share[0], Share[1], Share[2], Share[3], Share[4], Share[5]);
    IoWriteWholeFile(L"C:\\ApexOS\\sharing.ini", t, (ULONG)n);
}

static VOID WebDiagnose(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    NET_CONFIG c;
    NetQueryConfig(&c);
    ULONG a = 0;
    if (!c.Present) strcpy(NetResult, "No network adapter was found. In VirtualBox, turn on Adapter 1 in the machine's Network settings.");
    else if (!c.LinkUp) strcpy(NetResult, "The network cable is unplugged. Plug it in (in VirtualBox: Cable Connected).");
    else if (!c.Configured) {
        strcpy(NetResult, "Asking for a new address...");
        ShInvalidateWindow(&VistaCpWindows[VC_NET]);
        NetRenew();
        NetQueryConfig(&c);
        strcpy(NetResult, c.Configured ? "Fixed: this computer has an address again." : "No DHCP server answered. Check the router (in VirtualBox: NAT).");
    } else if (!NT_SUCCESS(NetResolve("www.example.com", &a, 5000))) strcpy(NetResult, "The DNS server isn't answering, so names can't be looked up.");
    else strcpy(NetResult, "ApexOS didn't find any problems with this connection.");
    NetBusy = FALSE;
    ShInvalidateWindow(&VistaCpWindows[VC_NET]);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static RECT ShareRow(RECT c, int i) { RECT m = Main(c); return MakeRect(m.left + 36, m.top + 300 + i * 24, m.right - m.left - 72, 22); }

static VOID MapNode(PSURFACE s, LONG cx, LONG y, PAPXIMAGE Icon, PCSTR Name, PCSTR Sub)
{
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(cx - 24, y, 48, 48), 255);
    FontDraw(s, Apxw.FontUiBold, cx - FontMeasure(Apxw.FontUiBold, Name) / 2, y + 66, Name, INK);
    if (Sub) FontDraw(s, Apxw.FontSmall, cx - FontMeasure(Apxw.FontSmall, Sub) / 2, y + 82, Sub, SOFT);
}

static VOID MapLine(PSURFACE s, LONG x0, LONG x1, LONG y, int State)    /* 0 fine, 1 limited, 2 broken */
{
    ULONG col = State == 0 ? RGB(60, 170, 80) : State == 1 ? RGB(230, 170, 30) : RGB(200, 60, 50);
    for (LONG d = 0; d < 3; d++) GdiLine(s, x0, y + d, x1, y + d, col);
    if (State) {
        LONG mx = (x0 + x1) / 2;
        GdiRoundRect(s, MakeRect(mx - 9, y - 8, 18, 18), 9, State == 1 ? RGB(255, 210, 80) : RGB(240, 90, 70), State == 1 ? RGB(220, 160, 20) : RGB(190, 40, 30));
        if (State == 1) { GdiFillRect(s, MakeRect(mx - 1, y - 4, 2, 7), RGB(60, 40, 0)); GdiFillRect(s, MakeRect(mx - 1, y + 5, 2, 2), RGB(60, 40, 0)); }
        else for (LONG k = -3; k <= 3; k++) { GdiFillRect(s, MakeRect(mx + k, y + k, 2, 2), RGB(255, 255, 255)); GdiFillRect(s, MakeRect(mx + k, y - k, 2, 2), RGB(255, 255, 255)); }
    }
}

static VOID PaintNet(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!ShareLoaded) LoadSharing();
    Frame(w, s, c, "Network and Sharing Center", NULL);
    RECT m = Main(c);
    NET_CONFIG nc;
    NetQueryConfig(&nc);
    LONG y = m.top + 64, x0 = m.left + 80, x2 = m.right - 90, x1 = (x0 + x2) / 2;
    MapNode(s, x0, y, ShIcons.Pc, ShComputerName[0] ? ShComputerName : "APEXOS-PC", "(This computer)");
    MapNode(s, x1, y, ShIcons.Network, nc.Wireless ? "Wireless network" : "Network", NULL);
    MapNode(s, x2, y, ShIcons.Browser, "Internet", NULL);
    int a = !nc.Present || !nc.LinkUp ? 2 : 0, b = a ? 2 : !nc.Configured ? 1 : 0;
    MapLine(s, x0 + 36, x1 - 36, y + 24, a);
    MapLine(s, x1 + 36, x2 - 36, y + 24, b);
    RECT box = MakeRect(m.left + 24, m.top + 172, m.right - m.left - 48, 92);
    Box(s, box, nc.Present && nc.LinkUp ? "Network (Private network)" : "Not connected");
    CHAR t[96], ip[16] = "-";
    if (nc.Configured) NetFormatAddress(nc.Address, ip);
    static PCSTR const labels[3] = { "Access", "Connection", "Address" };
    PCSTR vals[3] = { !nc.LinkUp ? "None" : nc.Configured ? "Local and Internet" : "Local only",
                      nc.Wireless ? "Wireless Network Connection" : "Local Area Connection", ip };
    for (int i = 0; i < 3; i++) {
        FontDraw(s, Apxw.FontUi, box.left + 24, box.top + 42 + i * 18, labels[i], SOFT);
        FontDraw(s, Apxw.FontUi, box.left + 140, box.top + 42 + i * 18, vals[i], INK);
    }
    _snprintf(t, sizeof(t), "%s", nc.AdapterName[0] ? nc.AdapterName : "");
    FontDrawFit(s, Apxw.FontSmall, box.left + 300, box.top + 78, t, SOFT, box.right - box.left - 320);
    FontDraw(s, Apxw.FontUiBold, m.left + 24, m.top + 290, "Sharing and Discovery", RGB(30, 57, 91));
    for (int i = 0; i < 6; i++) {
        RECT r = ShareRow(c, i);
        if (w->Hot == VE_ITEM + i) GdiRoundRect(s, r, 3, RGB(240, 247, 255), RGB(226, 239, 253));
        FontDraw(s, Apxw.FontUi, r.left + 8, r.top + 16, ShareNames[i], INK);
        Light(s, r.left + 260, r.top + 6, Share[i]);
    }
    if (NetResult[0]) Wrap(s, m.left + 24, m.bottom - 34, m.right - m.left - 48, NetResult, NetBusy ? SOFT : BLUE);
}

static int HitNet(RECT c, LONG x, LONG y)
{
    for (int i = 0; i < 6; i++) { RECT r = ShareRow(c, i); if (PtInRect(&r, x, y)) return VE_ITEM + i; }
    return 0;
}

static VOID ClickNet(PSHWINDOW w, int id)
{
    if (id >= VE_ITEM && id < VE_ITEM + 6) { Share[id - VE_ITEM] = !Share[id - VE_ITEM]; SaveSharing(); }
    else if (id == VE_TASK) ShLaunch("explorer.exe");
    else if (id == VE_TASK + 1 || id == VE_TASK + 2) ShLaunch("ncpa.cpl");
    else if (id == VE_TASK + 3 && !NetBusy) {
        NetBusy = TRUE;
        strcpy(NetResult, "Looking for problems...");
        if (!NT_SUCCESS(PsCreateSystemThread(NULL, WebDiagnose, NULL, 9, "WebNetDiagnose"))) NetBusy = FALSE;   /* "Web": the large stack */
    }
    ShInvalidateWindow(w);
}

/* ================================================================== Ease of Access Center */
static const PCSTR QuickNames[4] = { "Start Magnifier", "Start Narrator", "Start On-Screen Keyboard", "Set up High Contrast" };
static const struct { PCSTR Text, Run; } EaseLinks[7] = {
    { "Use the computer without a display", "sapi.cpl" },
    { "Make the computer easier to see", "desk.cpl" },
    { "Use the computer without a mouse or keyboard", "osk" },
    { "Make the mouse easier to use", "main.cpl" },
    { "Make the keyboard easier to use", "control.exe" },
    { "Use text or visual alternatives for sounds", "mmsys.cpl" },
    { "Make it easier to focus on tasks", "desk.cpl" },
};
static RECT QuickRect(RECT c, int i) { RECT m = Main(c); LONG w = (m.right - m.left - 72) / 2; return MakeRect(m.left + 36 + (i % 2) * w, m.top + 124 + (i / 2) * 44, w - 8, 40); }
static RECT EaseLink(RECT c, int i) { RECT m = Main(c); return MakeRect(m.left + 36, m.top + 266 + i * 24, m.right - m.left - 72, 20); }

static VOID PaintEase(PSHWINDOW w, PSURFACE s, RECT c)
{
    Frame(w, s, c, "Make your computer easier to use", NULL);
    RECT m = Main(c);
    RECT box = MakeRect(m.left + 24, m.top + 64, m.right - m.left - 48, 160);
    Box(s, box, "Quick access to common tools");
    FontDrawFit(s, Apxw.FontUi, box.left + 12, box.top + 40, "Start any of these tools from here, or press Win+U in the Start menu's search.", SOFT, box.right - box.left - 24);
    for (int i = 0; i < 4; i++) {
        RECT r = QuickRect(c, i);
        BOOLEAN hot = w->Hot == VE_ITEM + i;
        if (hot) GdiRoundRect(s, r, 4, RGB(232, 243, 255), RGB(214, 232, 252));
        GdiDrawImageScaled(s, ShIcons.Ease, MakeRect(r.left + 6, r.top + 4, 32, 32), 255);
        Link(s, r.left + 46, r.top + 25, QuickNames[i], hot);
    }
    FontDraw(s, Apxw.FontUiBold, m.left + 24, m.top + 254, "Explore all settings", RGB(30, 57, 91));
    for (int i = 0; i < 7; i++) { RECT r = EaseLink(c, i); Link(s, r.left, r.top + 15, EaseLinks[i].Text, w->Hot == VE_ITEM + 10 + i); }
}

static int HitEase(RECT c, LONG x, LONG y)
{
    RECT r;
    for (int i = 0; i < 4; i++) { r = QuickRect(c, i); if (PtInRect(&r, x, y)) return VE_ITEM + i; }
    for (int i = 0; i < 7; i++) { r = EaseLink(c, i); r.right = r.left + 320; if (PtInRect(&r, x, y)) return VE_ITEM + 10 + i; }
    return 0;
}

static VOID ClickEase(PSHWINDOW w, int id)
{
    if (id == VE_ITEM) ShSetMagnifier(200);
    else if (id == VE_ITEM + 1) ShSetNarrator(!ShNarratorOn);
    else if (id == VE_ITEM + 2 || id == VE_ITEM + 12) ShOpenWindow(&OskWindow);
    else if (id == VE_ITEM + 3) ShToggleHighContrast();
    else if (id >= VE_ITEM + 10 && id < VE_ITEM + 17) ShLaunch(EaseLinks[id - VE_ITEM - 10].Run);
    else if (id == VE_TASK) ShLaunch("nusrmgr.cpl");
    else if (id == VE_TASK + 1) ShLaunch("personalization.cpl");
    else if (id == VE_TASK + 2) ShLaunch("mmsys.cpl");
    ShInvalidateWindow(w);
}

/* ================================================================== Mobility Center */
static BOOLEAN Presenting;
static const PCSTR MobTitles[8] = { "Brightness", "Volume", "Battery Status", "Wireless Network", "External Display", "Sync Center", "Presentation Settings", "" };
static RECT MobTile(RECT c, int i) { LONG w = (c.right - c.left - 32) / 4; return MakeRect(c.left + 16 + (i % 4) * w, c.top + 16 + (i / 4) * 150, w - 8, 142); }
static RECT MobButton(RECT c, int i) { RECT t = MobTile(c, i); return MakeRect(t.left + 10, t.bottom - 34, t.right - t.left - 20, 24); }
static RECT MobSlider(RECT c, int i) { RECT t = MobTile(c, i); return MakeRect(t.left + 50, t.top + 30, t.right - t.left - 60, 22); }

static VOID PaintMobility(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiGradientRect(s, c, RGB(46, 62, 84), RGB(18, 26, 38));
    NET_CONFIG nc;
    NetQueryConfig(&nc);
    for (int i = 0; i < 7; i++) {
        RECT t = MobTile(c, i);
        GdiRoundRect(s, t, 6, ARGB(60, 255, 255, 255), ARGB(20, 255, 255, 255));
        GdiRoundFrame(s, t, 6, ARGB(90, 200, 220, 255));
        PAPXIMAGE ic = i == 0 ? ShIcons.Display : i == 1 ? ShIcons.Speaker : i == 2 ? ShIcons.System : i == 3 ? ShIcons.Network
                     : i == 4 ? ShIcons.Pc : i == 5 ? ShIcons.Copy : ShIcons.ScrSave;
        if (ic) GdiDrawImageScaled(s, ic, MakeRect(t.left + 10, t.top + 26, 32, 32), 255);
        PCSTR state = "", btn = NULL;
        BOOLEAN en = TRUE;
        CHAR b[48];
        switch (i) {
        case 0: state = "Not available on this display"; btn = NULL; break;
        case 1:
            Cl99Slider(s, MobSlider(c, 1), ShGetVolume(), 100);
            state = ShGetMute() ? "Muted" : "Volume on"; btn = ShGetMute() ? "Unmute" : "Mute"; break;
        case 2:
            state = PwTrayVisible() ? "On battery" : "No battery is detected";
            btn = "Power options"; break;
        case 3: state = nc.Wireless ? "Connected" : "Not connected"; btn = nc.Wireless ? "Turn wireless off" : "Connect"; en = TRUE; break;
        case 4: state = "No display connected"; btn = "Connect display"; en = FALSE; break;
        case 5: _snprintf(b, sizeof(b), "Documents partnership"); state = b; btn = "Sync"; break;
        case 6: state = Presenting ? "Presenting" : "Not presenting"; btn = Presenting ? "Turn off" : "Turn on"; break;
        }
        FontDrawFit(s, Apxw.FontUi, t.left + 10, t.top + 84, state, RGB(230, 238, 248), t.right - t.left - 20);
        FontDraw(s, Apxw.FontUiBold, t.left + 10, t.top + 18, MobTitles[i], RGB(255, 255, 255));
        if (btn) {
            RECT r = MobButton(c, i);
            BOOLEAN hot = en && w->Hot == VE_BTN + i;
            GdiRoundRect(s, r, 3, hot ? RGB(120, 190, 250) : RGB(90, 110, 140), hot ? RGB(40, 110, 190) : RGB(50, 66, 90));
            GdiRoundFrame(s, r, 3, ARGB(140, 220, 235, 255));
            FontDraw(s, Apxw.FontUi, (r.left + r.right) / 2 - FontMeasure(Apxw.FontUi, btn) / 2, r.top + 17, btn, en ? RGB(255, 255, 255) : RGB(150, 160, 175));
        }
    }
}

static int HitMobility(RECT c, LONG x, LONG y)
{
    RECT r = MobSlider(c, 1);
    if (PtInRect(&r, x, y)) return VE_ITEM + 1;
    for (int i = 1; i < 7; i++) { if (i == 4) continue; r = MobButton(c, i); if (PtInRect(&r, x, y)) return VE_BTN + i; }
    return 0;
}

static VOID OpenPage(int Page);
static VOID ClickMobility(PSHWINDOW w, int id, LONG x)
{
    RECT c = ShClientRect(w);
    if (id == VE_ITEM + 1) { ShSetVolume(Cl99SliderPos(MobSlider(c, 1), x, 100)); ShVolumeChanged(); }
    else if (id == VE_BTN + 1) { ShSetMute(!ShGetMute()); ShVolumeChanged(); }
    else if (id == VE_BTN + 2) ShLaunch("desk.cpl");
    else if (id == VE_BTN + 3) ShLaunch("ncpa.cpl");
    else if (id == VE_BTN + 5) OpenPage(VC_SYNC);
    else if (id == VE_BTN + 6) { Presenting = !Presenting; ShNotify("Presentation settings", Presenting ? "You're presenting: the screen saver and notifications wait until you turn it off." : "You're no longer presenting."); }
    ShInvalidateWindow(w);
}

static VOID DragMobility(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Phase);
    if (id == VE_ITEM + 1) ClickMobility(w, id, x);
}

/* ================================================================== Sync Center */
static CHAR SyncResult[160];
static volatile BOOLEAN SyncBusy;
static ULONG SyncCopied, SyncChecked;

typedef struct { WCHAR From[260], To[260]; } SYNC_CTX;
static VOID SyncOne(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir, ULONGLONG Size)
{
    SYNC_CTX *x = C;
    SYNC_CTX *sub = ExAllocatePoolWithTag(NonPagedPool, sizeof(SYNC_CTX), 'cnyS');
    if (!sub) return;
    UNREFERENCED_PARAMETER(Folder);
    ShJoinPath(sub->From, 260, x->From, Name);
    ShJoinPath(sub->To, 260, x->To, Name);
    if (IsDir) { MkDir(sub->To); EnumFolder(sub->From, SyncOne, sub); }
    else {
        SyncChecked++;
        FILE_STANDARD_INFORMATION fi;
        HANDLE h;
        BOOLEAN same = FALSE;
        if (NT_SUCCESS(ZwOpenFile(&h, sub->To, 0))) {
            if (NT_SUCCESS(ZwQueryInformationFile(h, &fi, sizeof(fi), FileStandardInformation)) && (ULONGLONG)fi.EndOfFile.QuadPart == Size) same = TRUE;
            ZwClose(h);
        }
        PVOID d; ULONG n;
        if (!same && Size < 64u * 1024 * 1024 && NT_SUCCESS(IoReadWholeFile(sub->From, &d, &n))) {
            if (NT_SUCCESS(IoWriteWholeFile(sub->To, d, n))) SyncCopied++;
            ExFreePool(d);
        }
    }
    ExFreePool(sub);
}

static ULONG LastSync;
static VOID WebSync(PVOID Ctx)              /* "Web": the large stack, for the folders inside folders */
{
    UNREFERENCED_PARAMETER(Ctx);
    SYNC_CTX *x = ExAllocatePoolWithTag(NonPagedPool, sizeof(SYNC_CTX), 'cnyS');
    SyncCopied = SyncChecked = 0;
    if (x && ShGetUserFolder(L"Documents", x->From, 260, TRUE)) {
        MkDir(L"C:\\Backup");
        MkDir(L"C:\\Backup\\Sync");
        _snwprintf(x->To, 260, L"C:\\Backup\\Sync\\%S", ShCurrentAccount >= 0 ? ShAccounts[ShCurrentAccount].Folder : "Default");
        MkDir(x->To);
        EnumFolder(x->From, SyncOne, x);
        LastSync = Stamp();
        _snprintf(SyncResult, sizeof(SyncResult), "Sync completed: %u files checked, %u copied.", SyncChecked, SyncCopied);
    } else strcpy(SyncResult, "Sync couldn't start: there's no Documents folder (on the ApexOS disc, nothing is kept).");
    if (x) ExFreePool(x);
    SyncBusy = FALSE;
    ShInvalidateWindow(&VistaCpWindows[VC_SYNC]);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID SyncNow(VOID)
{
    if (SyncBusy) return;
    SyncBusy = TRUE;
    strcpy(SyncResult, "Syncing...");
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, WebSync, NULL, 9, "WebSync"))) SyncBusy = FALSE;
}

static RECT SyncRow(RECT c) { RECT m = Main(c); return MakeRect(m.left + 24, m.top + 110, m.right - m.left - 48, 60); }
static RECT SyncBtn(RECT c) { RECT r = SyncRow(c); return MakeRect(r.right - 100, r.top + 18, 88, 26); }

static VOID PaintSync(PSHWINDOW w, PSURFACE s, RECT c)
{
    Frame(w, s, c, "Keep your information in sync", "View recent sync activity, sync now, or change your sync settings.");
    RECT m = Main(c);
    GdiFillRect(s, MakeRect(m.left + 24, m.top + 84, m.right - m.left - 48, 22), RGB(238, 243, 250));
    FontDraw(s, Apxw.FontUiBold, m.left + 32, m.top + 100, "Name", SOFT);
    FontDraw(s, Apxw.FontUiBold, m.left + 260, m.top + 100, "Status", SOFT);
    RECT r = SyncRow(c);
    GdiDrawImageScaled(s, ShIcons.FDocuments ? ShIcons.FDocuments : ShIcons.Folder, MakeRect(r.left + 8, r.top + 12, 36, 36), 255);
    FontDraw(s, Apxw.FontUiBold, r.left + 52, r.top + 26, "Documents", INK);
    FontDraw(s, Apxw.FontSmall, r.left + 52, r.top + 44, "With C:\\Backup\\Sync", SOFT);
    CHAR t[64];
    if (SyncBusy) strcpy(t, "Syncing...");
    else if (LastSync) _snprintf(t, sizeof(t), "Last synced %u/%u/%u", LastSync / 100 % 100, LastSync % 100, LastSync / 10000);
    else strcpy(t, "Not synced yet");
    FontDraw(s, Apxw.FontUi, m.left + 260, r.top + 34, t, INK);
    ShDrawButton(s, SyncBtn(c), "Sync", w->Hot == VE_BTN, FALSE);
    if (SyncResult[0]) Wrap(s, m.left + 24, r.bottom + 30, m.right - m.left - 48, SyncResult, SyncBusy ? SOFT : GREEN);
}

static int HitSync(RECT c, LONG x, LONG y) { RECT r = SyncBtn(c); return PtInRect(&r, x, y) ? VE_BTN : 0; }

static VOID ClickSync(PSHWINDOW w, int id)
{
    if (id == VE_BTN || id == VE_TASK) SyncNow();
    else if (id == VE_TASK + 1) ShLaunch("C:\\Backup\\Sync");
    else if (id == VE_TASK + 2 && !SyncResult[0]) strcpy(SyncResult, "There are no sync results yet.");
    ShInvalidateWindow(w);
}

/* ================================================================== Performance Information and Tools */
static ULONG Score[5];                       /* tenths: 10 = 1.0 */
static volatile BOOLEAN Rating;
static ULONG RateStarted;
static ULONG DiskMBps;

static ULONG Clamp59(LONG v) { return (ULONG)CLAMP(v, 10, 59); }

static VOID ComputeScores(VOID)
{
    ULONG mhz = (ULONG)(KeProcessorInfo.TscPerMs / 1000), cores = MAX(KeProcessorInfo.ProcessorsOnline, 1u);
    ULONG eff = mhz * (cores >= 4 ? 22 : cores >= 2 ? 16 : 10) / 10;
    Score[0] = Clamp59(10 + (LONG)eff / 120);
    ULONG mb = MmStatistics.InstalledMegabytes;
    Score[1] = mb < 512 ? 20 : mb < 1000 ? 30 : mb < 2000 ? 45 : mb < 4000 ? 55 : 59;
    VIDEO_MODE_LIST v;
    RtlZeroMemory(&v, sizeof(v));
    ApxwQueryModes(&v);
    ULONG vm = v.VideoMemory >> 20;
    BOOLEAN accel = Vid3dDesktopActive();
    Score[2] = accel ? 50 : vm >= 256 ? 45 : vm >= 128 ? 40 : vm >= 64 ? 33 : 19;
    Score[3] = accel ? 45 : 10;
    Score[4] = DiskMBps ? Clamp59(20 + (LONG)DiskMBps / 4) : 0;
}

static VOID WebRate(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    PVOID d; ULONG n;
    ULONGLONG t0 = KeQueryTickCount();
    ULONG total = 0;
    static const PCWSTR files[3] = { L"\\SystemRoot\\SYSTEM32\\APEXKRNL.EXE", L"\\SystemRoot\\WEB\\AURORA.BMP", L"\\SystemRoot\\MEDIA\\STARTUP.WAV" };
    for (int i = 0; i < 3; i++) if (NT_SUCCESS(IoReadWholeFile(files[i], &d, &n))) { total += n; ExFreePool(d); }
    ULONG ms = (ULONG)MAX(KeQueryTickCount() - t0, 1ull);
    DiskMBps = MAX(total / 1024 * 1000 / ms / 1024, 1u);
    while (ShTicks() - RateStarted < 2500) KeSleepMs(100);     /* long enough to see it working */
    ComputeScores();
    CHAR t[96];
    int k = _snprintf(t, sizeof(t), "[WinSAT]\r\nDisk=%u\r\n", DiskMBps);
    IoWriteWholeFile(L"C:\\ApexOS\\winsat.ini", t, (ULONG)k);
    Rating = FALSE;
    ShInvalidateWindow(&VistaCpWindows[VC_PERF]);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID RateNow(VOID)
{
    if (Rating) return;
    Rating = TRUE;
    RateStarted = (ULONG)ShTicks();
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, WebRate, NULL, 9, "WebRate"))) Rating = FALSE;
}

static RECT RateBtn(RECT c) { RECT m = Main(c); return MakeRect(m.left + 24, m.top + 340, 160, 28); }

static VOID PaintPerf(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!DiskMBps) {
        PCHAR d; ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\winsat.ini", (PVOID *)&d, &n))) {
            for (ULONG i = 0; i + 5 < n; i++) if (!strncmp(d + i, "Disk=", 5)) { ULONG v = 0; for (ULONG j = i + 5; j < n && d[j] >= '0' && d[j] <= '9'; j++) v = v * 10 + (ULONG)(d[j] - '0'); DiskMBps = v; }
            ExFreePool(d);
        }
    }
    ComputeScores();
    Frame(w, s, c, "Rate and improve your computer", "The ApexOS Experience Index rates your hardware: the higher, the faster everything runs.");
    RECT m = Main(c);
    LONG x = m.left + 24, y = m.top + 84, cw = m.right - m.left - 200;
    GdiFillRect(s, MakeRect(x, y, cw, 22), RGB(238, 243, 250));
    FontDraw(s, Apxw.FontUiBold, x + 8, y + 16, "Component", SOFT);
    FontDraw(s, Apxw.FontUiBold, x + 130, y + 16, "What is rated", SOFT);
    FontDraw(s, Apxw.FontUiBold, x + cw - 70, y + 16, "Subscore", SOFT);
    static PCSTR const comp[5] = { "Processor:", "Memory (RAM):", "Graphics:", "Gaming graphics:", "Primary hard disk:" };
    static PCSTR const what[5] = { "Calculations per second", "Memory operations per second", "Desktop performance for Aero",
                                   "3D business and gaming graphics", "Disk data transfer rate" };
    ULONG base = 59;
    BOOLEAN all = TRUE;
    for (int i = 0; i < 5; i++) {
        LONG ry = y + 30 + i * 30;
        if (i % 2) GdiFillRect(s, MakeRect(x, ry - 4, cw, 30), RGB(248, 250, 253));
        FontDraw(s, Apxw.FontUi, x + 8, ry + 14, comp[i], INK);
        FontDrawFit(s, Apxw.FontUi, x + 130, ry + 14, what[i], INK, cw - 220);
        CHAR t[8];
        if (Score[i]) { _snprintf(t, sizeof(t), "%u.%u", Score[i] / 10, Score[i] % 10); base = MIN(base, Score[i]); }
        else { strcpy(t, "-"); all = FALSE; }
        GdiRoundRect(s, MakeRect(x + cw - 64, ry - 1, 44, 22), 3, RGB(236, 244, 255), RGB(208, 226, 250));
        FontDraw(s, Apxw.FontUiBold, x + cw - 42 - FontMeasure(Apxw.FontUiBold, t) / 2, ry + 15, t, BLUE);
    }
    /* the base score: the big badge */
    RECT badge = MakeRect(m.right - 160, y + 20, 130, 130);
    GdiRoundRect(s, badge, 12, RGB(90, 170, 240), RGB(20, 90, 180));
    GdiRoundRect(s, MakeRect(badge.left + 4, badge.top + 3, 122, 58), 10, ARGB(110, 255, 255, 255), ARGB(10, 255, 255, 255));
    CHAR b[8];
    if (all && !Rating) _snprintf(b, sizeof(b), "%u.%u", base / 10, base % 10); else strcpy(b, Rating ? "..." : "-");
    FontDrawGlow(s, Apxw.FontDisplay, (badge.left + badge.right) / 2 - FontMeasure(Apxw.FontDisplay, b) / 2, badge.top + 76, b, RGB(255, 255, 255), ARGB(90, 0, 30, 80));
    FontDraw(s, Apxw.FontSmall, badge.left + 65 - FontMeasure(Apxw.FontSmall, "Base score") / 2, badge.bottom - 16, "Base score", RGB(230, 242, 255));
    LONG ty = y + 200;
    if (Rating) {
        ULONG k = (ULONG)(ShTicks() - RateStarted) / 120 % 20;
        FontDraw(s, Apxw.FontUi, x, ty, "Rating your computer. This takes a moment...", INK);
        RECT bar = MakeRect(x, ty + 10, 300, 12);
        GdiRoundRect(s, bar, 3, RGB(230, 232, 236), RGB(214, 218, 224));
        GdiRoundRect(s, MakeRect(bar.left + (LONG)k * 12, bar.top + 1, 60, 10), 3, RGB(120, 220, 120), RGB(40, 160, 50));
        ShInvalidateWindow(w);
    } else if (all) {
        CHAR t[160];
        _snprintf(t, sizeof(t), "Your computer has an ApexOS Experience Index base score of %u.%u. The base score is the lowest subscore: what holds it back is the %s.",
                  base / 10, base % 10, Score[2] == base ? "graphics" : Score[3] == base ? "gaming graphics" : Score[0] == base ? "processor" : Score[1] == base ? "memory" : "hard disk");
        Wrap(s, x, ty, m.right - m.left - 48, t, INK);
    } else Wrap(s, x, ty, m.right - m.left - 48, "Your computer hasn't been rated yet. Rate it to see its base score.", INK);
    ShDrawButton(s, RateBtn(c), all ? "Update my score" : "Rate this computer", w->Hot == VE_BTN, FALSE);
}

static int HitPerf(RECT c, LONG x, LONG y) { RECT r = RateBtn(c); return PtInRect(&r, x, y) ? VE_BTN : 0; }

static VOID ClickPerf(PSHWINDOW w, int id)
{
    if (id == VE_BTN) RateNow();
    else if (id == VE_TASK) ShLaunch("desk.cpl");
    else if (id == VE_TASK + 1) ShLaunch("desk.cpl");
    else if (id == VE_TASK + 2) ShLaunch("taskmgr.exe");
    ShInvalidateWindow(w);
}

/* ================================================================== Reliability Monitor */
#define RELIAB_LOG L"C:\\ApexOS\\reliab.log"
#define RELIAB_FLAG L"C:\\ApexOS\\running.flg"
enum { RK_INSTALL, RK_APP, RK_HW, RK_OS, RK_MISC, RK_INFO, RK_KINDS };
static const PCSTR RkNames[RK_KINDS - 1] = { "Software (Un)Installs", "Application Failures", "Hardware Failures", "ApexOS Failures", "Miscellaneous Failures" };
typedef struct { ULONG Day; UCHAR Kind; CHAR Text[60]; } REVENT;
#define MAX_REVENTS 200
static REVENT Rev[MAX_REVENTS];
static ULONG RevCount;
static int RelSel = 27;                      /* the day picked, 0..27 (27 = today) */

static VOID ReliabilityLog(int Kind, PCSTR Text)
{
    PCHAR old = NULL; ULONG n = 0;
    if (!NT_SUCCESS(IoReadWholeFile(RELIAB_LOG, (PVOID *)&old, &n))) { old = NULL; n = 0; }
    ULONG keep = n > 12000 ? n - 12000 : 0;               /* the newest lines only */
    while (keep && keep < n && old[keep - 1] != '\n') keep++;
    ULONG len = n - keep;
    PCHAR buf = ExAllocatePoolWithTag(NonPagedPool, len + 96, 'leRV');
    if (buf) {
        if (len) memcpy(buf, old + keep, len);
        len += (ULONG)_snprintf(buf + len, 96, "%u %u %s\r\n", Stamp(), Kind, Text);
        IoWriteWholeFile(RELIAB_LOG, buf, len);
        ExFreePool(buf);
    }
    if (old) ExFreePool(old);
}

/* shell.c: at each start, and at a clean shut down or restart */
VOID ShReliabilityStart(VOID)
{
    static BOOLEAN Done;
    if (Done || KeHasBootOption("/BOOTMEDIA=CD")) return;
    Done = TRUE;
    HANDLE h;
    if (NT_SUCCESS(ZwOpenFile(&h, RELIAB_FLAG, 0))) { ZwClose(h); ReliabilityLog(RK_OS, "ApexOS was not properly shut down"); }
    CRASH_RECORD cr;
    if (NT_SUCCESS(IoReadCrashRecord(&cr))) ReliabilityLog(RK_OS, "ApexOS stopped (a stop error)");
    ReliabilityLog(RK_INFO, "ApexOS started");
    IoWriteWholeFile(RELIAB_FLAG, "1", 1);
}

VOID ShReliabilityCleanExit(VOID)
{
    if (KeHasBootOption("/BOOTMEDIA=CD")) return;
    ZwDeleteFile(RELIAB_FLAG);
}

VOID ShReliabilityInstall(PCSTR Program, BOOLEAN Removed)
{
    CHAR t[60];
    _snprintf(t, sizeof(t), "%s %s", Program, Removed ? "removed" : "installed");
    ReliabilityLog(RK_INSTALL, t);
}

static ULONG DayIndex(ULONG Stamp8)            /* days since 2000 */
{
    static const USHORT before[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    ULONG y = Stamp8 / 10000, mo = Stamp8 / 100 % 100, d = Stamp8 % 100;
    ULONG yy = y >= 2000 ? y - 2000 : 0;
    ULONG n = yy * 365 + (yy + 3) / 4 + before[(mo + 11) % 12] + d;
    if (mo > 2 && y % 4 == 0) n++;
    return n;
}

static VOID LoadReliab(VOID)
{
    RevCount = 0;
    PCHAR d; ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(RELIAB_LOG, (PVOID *)&d, &n))) return;
    ULONG i = 0;
    while (i < n && RevCount < MAX_REVENTS) {
        ULONG day = 0, kind = 0;
        while (i < n && d[i] >= '0' && d[i] <= '9') day = day * 10 + (ULONG)(d[i++] - '0');
        if (i < n && d[i] == ' ') i++;
        while (i < n && d[i] >= '0' && d[i] <= '9') kind = kind * 10 + (ULONG)(d[i++] - '0');
        if (i < n && d[i] == ' ') i++;
        REVENT *e = &Rev[RevCount];
        ULONG k = 0;
        while (i < n && d[i] != '\r' && d[i] != '\n') { if (k < sizeof(e->Text) - 1) e->Text[k++] = d[i]; i++; }
        e->Text[k] = 0;
        while (i < n && (d[i] == '\r' || d[i] == '\n')) i++;
        if (day && kind < RK_KINDS) { e->Day = DayIndex(day); e->Kind = (UCHAR)kind; RevCount++; }
    }
    ExFreePool(d);
}

static RECT Chart(RECT c) { RECT m = Main(c); return MakeRect(m.left + 24, m.top + 76, m.right - m.left - 48, 140); }
static RECT RowsRect(RECT c) { RECT ch = Chart(c); return MakeRect(ch.left, ch.bottom + 4, ch.right - ch.left, 5 * 18); }

static VOID PaintReliab(PSHWINDOW w, PSURFACE s, RECT c)
{
    LoadReliab();
    Frame(w, s, c, "Reliability Monitor", "The stability index rates this computer's stability from 1 to 10 over the last four weeks.");
    RECT ch = Chart(c), rows = RowsRect(c);
    LONG label = 150, cw = (ch.right - ch.left - label) / 28;
    LONG gx = ch.left + label;
    GdiFillRect(s, MakeRect(gx, ch.top, cw * 28, ch.bottom - ch.top), RGB(250, 252, 255));
    for (int k = 0; k <= 10; k += 5) {
        LONG yy = ch.bottom - (ch.bottom - ch.top - 10) * k / 10 - 1;
        GdiFillRect(s, MakeRect(gx, yy, cw * 28, 1), RGB(222, 228, 236));
        CHAR t[4]; _snprintf(t, sizeof(t), "%d", k);
        FontDraw(s, Apxw.FontSmall, gx - 16, yy + 4, t, SOFT);
    }
    ULONG today = DayIndex(Stamp());
    /* the index: 10, less for each failure, climbing back slowly after */
    LONG idx = 100, px = -1, py = 0;
    ULONG first = today - 27;
    for (ULONG i = 0; i < RevCount; i++) if (Rev[i].Day < first) idx = MAX(10, idx - (Rev[i].Kind == RK_OS ? 25 : Rev[i].Kind == RK_APP ? 8 : Rev[i].Kind == RK_HW ? 15 : 0));
    for (int dd = 0; dd < 28; dd++) {
        ULONG day = first + (ULONG)dd;
        BOOLEAN fail = FALSE;
        for (ULONG i = 0; i < RevCount; i++) if (Rev[i].Day == day && (Rev[i].Kind == RK_OS || Rev[i].Kind == RK_APP || Rev[i].Kind == RK_HW || Rev[i].Kind == RK_MISC)) {
            idx -= Rev[i].Kind == RK_OS ? 25 : Rev[i].Kind == RK_HW ? 15 : 8;
            fail = TRUE;
        }
        if (!fail) idx = MIN(100, idx + 3);
        idx = MAX(10, idx);
        LONG x = gx + dd * cw + cw / 2, y = ch.bottom - 1 - (ch.bottom - ch.top - 10) * idx / 100;
        if (dd == RelSel) GdiFillRect(s, MakeRect(gx + dd * cw, ch.top, cw, rows.bottom - ch.top), ARGB(50, 51, 153, 255));
        if (px >= 0) for (LONG t = 0; t < 2; t++) GdiLine(s, px, py + t, x, y + t, RGB(30, 100, 200));
        px = x; py = y;
    }
    FontDraw(s, Apxw.FontUiBold, ch.left, ch.top + 20, "System Stability", RGB(30, 57, 91));
    CHAR t[24];
    _snprintf(t, sizeof(t), "Index: %d.%d", (int)(idx / 10), (int)(idx % 10));
    FontDraw(s, Apxw.FontUi, ch.left, ch.top + 40, t, INK);
    for (int r = 0; r < 5; r++) {
        LONG yy = rows.top + r * 18;
        FontDraw(s, Apxw.FontSmall, ch.left, yy + 13, RkNames[r], INK);
        GdiFillRect(s, MakeRect(gx, yy + 17, cw * 28, 1), RGB(230, 234, 240));
        for (int dd = 0; dd < 28; dd++) {
            ULONG day = first + (ULONG)dd;
            for (ULONG i = 0; i < RevCount; i++) if (Rev[i].Day == day && Rev[i].Kind == r) {
                LONG x = gx + dd * cw + cw / 2 - 6;
                if (r == RK_INSTALL) GdiRoundRect(s, MakeRect(x, yy + 3, 12, 12), 6, RGB(120, 180, 250), RGB(30, 100, 200));
                else { GdiRoundRect(s, MakeRect(x, yy + 3, 12, 12), 6, RGB(250, 110, 90), RGB(190, 30, 20)); GdiFillRect(s, MakeRect(x + 3, yy + 8, 6, 2), RGB(255, 255, 255)); }
                break;
            }
        }
    }
    /* the day picked: its events */
    RECT m = Main(c);
    LONG y = rows.bottom + 24;
    ULONG pick = first + (ULONG)RelSel;
    FontDraw(s, Apxw.FontUiBold, m.left + 24, y, RelSel == 27 ? "Today's events" : "Events on the day picked", RGB(30, 57, 91));
    y += 20;
    int shown = 0;
    for (ULONG i = RevCount; i-- > 0 && shown < 7; ) if (Rev[i].Day == pick) {
        PCSTR kind = Rev[i].Kind == RK_INFO ? "Information" : RkNames[Rev[i].Kind];
        FontDraw(s, Apxw.FontUi, m.left + 24, y, kind, SOFT);
        FontDrawFit(s, Apxw.FontUi, m.left + 200, y, Rev[i].Text, INK, m.right - m.left - 220);
        y += 18; shown++;
    }
    if (!shown) FontDraw(s, Apxw.FontUi, m.left + 24, y, "Nothing was recorded on this day.", SOFT);
}

static int HitReliab(RECT c, LONG x, LONG y)
{
    RECT ch = Chart(c), rows = RowsRect(c);
    LONG gx = ch.left + 150, cw = (ch.right - ch.left - 150) / 28;
    if (x >= gx && x < gx + cw * 28 && y >= ch.top && y < rows.bottom) return VE_ITEM + (int)((x - gx) / MAX(cw, 1));
    return 0;
}

static VOID ClickReliab(PSHWINDOW w, int id)
{
    if (id >= VE_ITEM && id < VE_ITEM + 28) RelSel = id - VE_ITEM;
    else if (id == VE_TASK) ShLaunch("eventvwr.exe");
    else if (id == VE_TASK + 1) ShLaunch("msinfo32.exe");
    ShInvalidateWindow(w);
}

/* ================================================================== Backup and Restore Center */
static CHAR BackupResult[200];
static volatile BOOLEAN BackupBusy;
static ULONG BackupFiles;
static BOOLEAN BackupRestoring;
static const PCWSTR BackupFolders[5] = { L"Documents", L"Pictures", L"Music", L"Videos", L"Desktop" };

static VOID CopyTree(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir, ULONGLONG Size)
{
    SYNC_CTX *x = C;
    UNREFERENCED_PARAMETER(Folder);
    SYNC_CTX *sub = ExAllocatePoolWithTag(NonPagedPool, sizeof(SYNC_CTX), 'kcaB');
    if (!sub) return;
    ShJoinPath(sub->From, 260, x->From, Name);
    ShJoinPath(sub->To, 260, x->To, Name);
    if (IsDir) { MkDir(sub->To); EnumFolder(sub->From, CopyTree, sub); }
    else if (Size < 64u * 1024 * 1024) {
        PVOID d; ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(sub->From, &d, &n))) { if (NT_SUCCESS(IoWriteWholeFile(sub->To, d, n))) BackupFiles++; ExFreePool(d); }
    }
    ExFreePool(sub);
}

static VOID BackupRoot(PWCHAR Out)
{
    _snwprintf(Out, 260, L"C:\\Backup\\%S", ShCurrentAccount >= 0 ? ShAccounts[ShCurrentAccount].Folder : "Default");
}

/* the newest "Backup yyyymmdd-hhmm" folder */
static VOID FindNewest(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir, ULONGLONG Size)
{
    UNREFERENCED_PARAMETER(Folder); UNREFERENCED_PARAMETER(Size);
    PWCHAR best = C;
    if (IsDir && !_wcsnicmp(Name, L"Backup ", 7) && _wcsicmp(Name, best) > 0) wcsncpy(best, Name, 63);
}

static VOID WebBackup(PVOID Ctx)              /* "Web": the large stack */
{
    UNREFERENCED_PARAMETER(Ctx);
    SYNC_CTX *x = ExAllocatePoolWithTag(NonPagedPool, sizeof(SYNC_CTX), 'kcaB');
    WCHAR root[260], set[64] = L"";
    BackupFiles = 0;
    BackupRoot(root);
    if (!x || ShCurrentAccount < 0 || KeHasBootOption("/BOOTMEDIA=CD")) {
        strcpy(BackupResult, "There's nothing to back up when ApexOS runs from its disc.");
    } else if (!BackupRestoring) {
        TIME_FIELDS t = { 0 };
        HalQueryRealTimeClock(&t);
        MkDir(L"C:\\Backup");
        MkDir(root);
        _snwprintf(set, 64, L"Backup %04u%02u%02u-%02u%02u", t.Year, t.Month, t.Day, t.Hour, t.Minute);
        WCHAR dest[260];
        ShJoinPath(dest, 260, root, set);
        MkDir(dest);
        for (int i = 0; i < 5; i++) {
            if (!ShGetUserFolder(BackupFolders[i], x->From, 260, FALSE)) continue;
            ShJoinPath(x->To, 260, dest, BackupFolders[i]);
            MkDir(x->To);
            EnumFolder(x->From, CopyTree, x);
        }
        _snprintf(BackupResult, sizeof(BackupResult), "The backup finished: %u files were copied to C:\\Backup. They're also your files' Previous Versions.", BackupFiles);
    } else {
        EnumFolder(root, FindNewest, set);
        if (!set[0]) strcpy(BackupResult, "There's no backup to restore from yet. Back up your files first.");
        else {
            for (int i = 0; i < 5; i++) {
                if (!ShGetUserFolder(BackupFolders[i], x->To, 260, TRUE)) continue;
                _snwprintf(x->From, 260, L"%s\\%s\\%s", root, set, BackupFolders[i]);
                EnumFolder(x->From, CopyTree, x);
            }
            _snprintf(BackupResult, sizeof(BackupResult), "Your files were restored from %S: %u files.", set, BackupFiles);
        }
    }
    if (x) ExFreePool(x);
    BackupBusy = FALSE;
    ShInvalidateWindow(&VistaCpWindows[VC_BACKUP]);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID StartBackup(BOOLEAN Restore)
{
    if (BackupBusy) return;
    BackupBusy = TRUE;
    BackupRestoring = Restore;
    strcpy(BackupResult, Restore ? "Restoring your files..." : "Backing up your files...");
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, WebBackup, NULL, 9, "WebBackup"))) BackupBusy = FALSE;
    ShInvalidateWindow(&VistaCpWindows[VC_BACKUP]);
}

static VOID RestoreAnswer(PVOID Ctx, int Button) { UNREFERENCED_PARAMETER(Ctx); if (Button == 0) StartBackup(TRUE); }

static RECT BkRow(RECT c, int i) { RECT m = Main(c); return MakeRect(m.left + 24, m.top + 76 + i * 120, m.right - m.left - 48, 110); }
static RECT BkBtn(RECT c, int i) { RECT r = BkRow(c, i); return MakeRect(r.right - 180, r.top + 64, 164, 28); }

static VOID PaintBackup(PSHWINDOW w, PSURFACE s, RECT c)
{
    Frame(w, s, c, "Back up or restore your files", "Protect your documents, pictures, music and videos by keeping copies of them.");
    static PCSTR const heads[3] = { "Back up files or your entire computer", "Restore files or your entire computer", "Previous versions" };
    static PCSTR const texts[3] = {
        "Copy your Documents, Pictures, Music, Videos and Desktop to C:\\Backup, in a folder named for the date and time.",
        "Put back the files from your newest backup. Files you've changed since are replaced by the backed-up copies.",
        "Every backup keeps the files as they were then. In Computer, right-click a file and choose Restore previous versions." };
    static PCSTR const btns[3] = { "Back up files", "Restore files", "Open Backup folder" };
    for (int i = 0; i < 3; i++) {
        RECT r = BkRow(c, i);
        Box(s, r, heads[i]);
        GdiDrawImageScaled(s, i == 2 ? ShIcons.Folder : ShIcons.Hdd, MakeRect(r.left + 12, r.top + 36, 40, 40), 255);
        Wrap(s, r.left + 64, r.top + 48, r.right - r.left - 270, texts[i], INK);
        ShDrawButton(s, BkBtn(c, i), btns[i], w->Hot == VE_BTN + i, FALSE);
    }
    RECT m = Main(c);
    if (BackupResult[0]) Wrap(s, m.left + 24, BkRow(c, 3).top + 10, m.right - m.left - 48, BackupResult, BackupBusy ? SOFT : GREEN);
    if (BackupBusy) ShInvalidateWindow(w);
}

static int HitBackup(RECT c, LONG x, LONG y) { for (int i = 0; i < 3; i++) { RECT r = BkBtn(c, i); if (PtInRect(&r, x, y)) return VE_BTN + i; } return 0; }

static VOID ClickBackup(PSHWINDOW w, int id)
{
    static PCSTR const yn[2] = { "Restore", "Cancel" };
    if (id == VE_BTN) StartBackup(FALSE);
    else if (id == VE_BTN + 1) ShMessageBox(w, "Restore Files", "Restore your files from the newest backup? Files you've changed since then are replaced.",
                                            MB_ICON_QUESTION, yn, 2, 0, 1, RestoreAnswer, NULL);
    else if (id == VE_BTN + 2 || id == VE_TASK + 1) { WCHAR p[260]; CHAR a[260]; BackupRoot(p); _snprintf(a, sizeof(a), "%S", p); ShLaunch(a); }
    else if (id == VE_TASK) ShLaunch("rstrui.exe");
    ShInvalidateWindow(w);
}

/* Previous Versions (explorer.c): the backups that hold this file, newest first. Out gets up to Max paths. */
typedef struct { PWCHAR Names; ULONG Count, Max; } PV_CTX;
static VOID AddSet(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir, ULONGLONG Size)
{
    UNREFERENCED_PARAMETER(Folder); UNREFERENCED_PARAMETER(Size);
    PV_CTX *x = C;
    if (IsDir && !_wcsnicmp(Name, L"Backup ", 7) && x->Count < x->Max) wcsncpy(x->Names + x->Count++ * 32, Name, 31);
}

ULONG ShPreviousVersions(PCWSTR Path, PWCHAR Out, ULONG Max)
{
    WCHAR root[260], user[260], sets[16 * 32];
    PV_CTX x = { sets, 0, 16 };
    RtlZeroMemory(sets, sizeof(sets));
    BackupRoot(root);
    EnumFolder(root, AddSet, &x);
    ULONG n = 0;
    for (ULONG pass = x.Count; pass-- > 0 && n < Max; ) {       /* names sort by date: walk them newest first */
        ULONG best = 0;
        for (ULONG i = 1; i < x.Count; i++) if (_wcsicmp(sets + i * 32, sets + best * 32) > 0) best = i;
        if (!sets[best * 32]) break;
        for (int f = 0; f < 5; f++) {
            if (!ShGetUserFolder(BackupFolders[f], user, 260, FALSE)) continue;
            ULONG ul = (ULONG)wcslen(user);
            if (_wcsnicmp(Path, user, ul) || (Path[ul] && Path[ul] != L'\\')) continue;
            WCHAR cand[260];
            _snwprintf(cand, 260, L"%s\\%s\\%s%s", root, sets + best * 32, BackupFolders[f], Path + ul);
            HANDLE h;
            if (NT_SUCCESS(ZwOpenFile(&h, cand, 0))) { ZwClose(h); wcsncpy(Out + n * 260, cand, 259); n++; }
        }
        sets[best * 32] = 0;
    }
    return n;
}

/* ================================================================== Parental Controls */
static int PcUser = -1;                      /* the account being set, or -1: the list */
static int PcStd[SH_MAX_ACCOUNTS], PcStdCount;

static RECT PcUserRect(RECT c, int i) { RECT m = Main(c); return MakeRect(m.left + 24 + (i % 3) * 200, m.top + 90 + (i / 3) * 90, 190, 80); }
static RECT PcOnRect(RECT c, int k) { RECT m = Main(c); return MakeRect(m.left + 36, m.top + 84 + k * 22, 300, 20); }
static RECT PcHour(RECT c, int d, int h) { RECT m = Main(c); return MakeRect(m.left + 110 + h * 16, m.top + 170 + d * 16, 15, 15); }
static RECT PcOpt(RECT c, int k) { RECT m = Main(c); return MakeRect(m.left + 36, m.top + 316 + k * 24, 420, 22); }

static VOID PcList(VOID)
{
    PcStdCount = 0;
    for (ULONG i = 0; i < ShAccountCount; i++) if (!ShAccounts[i].Admin) PcStd[PcStdCount++] = (int)i;
}

static VOID PaintParental(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT m = Main(c);
    PcList();
    if (PcUser < 0) {
        Frame(w, s, c, "Set up Parental Controls", "Parental Controls are for standard accounts: administrators aren't controlled.");
        for (int i = 0; i < PcStdCount; i++) {
            RECT r = PcUserRect(c, i);
            FAMILY_RULES *f = FamilyRules(PcStd[i]);
            if (w->Hot == VE_ITEM + i) GdiRoundRect(s, r, 4, RGB(232, 243, 255), RGB(214, 232, 252));
            GdiDrawImageScaled(s, ShUserPicture(ShAccounts[PcStd[i]].Picture), MakeRect(r.left + 8, r.top + 8, 56, 56), 255);
            FontDrawFit(s, Apxw.FontUiBold, r.left + 72, r.top + 28, ShAccounts[PcStd[i]].Name, INK, r.right - r.left - 80);
            FontDraw(s, Apxw.FontSmall, r.left + 72, r.top + 46, "Standard user", SOFT);
            FontDraw(s, Apxw.FontSmall, r.left + 72, r.top + 62, f && f->On ? "Parental Controls: On" : "Parental Controls: Off", f && f->On ? GREEN : SOFT);
        }
        if (!PcStdCount) Wrap(s, m.left + 24, m.top + 100, m.right - m.left - 48,
                             "There are no standard user accounts on this computer. Create one in User Accounts, and then set up its Parental Controls here.", INK);
        if (ShCurrentAccount >= 0 && !ShAccounts[ShCurrentAccount].Admin)
            Wrap(s, m.left + 24, m.bottom - 40, m.right - m.left - 48, "Only an administrator can change Parental Controls.", RGB(190, 60, 40));
        return;
    }
    FAMILY_RULES *f = FamilyRules(PcUser);
    CHAR t[96];
    _snprintf(t, sizeof(t), "Set up how %s will use the computer", ShAccounts[PcUser].Name);
    Frame(w, s, c, t, NULL);
    if (!f) return;
    FontDraw(s, Apxw.FontUiBold, m.left + 24, m.top + 76, "Parental Controls:", RGB(30, 57, 91));
    static PCSTR const onoff[2] = { "On, enforce current settings", "Off" };
    for (int k = 0; k < 2; k++) {
        RECT r = PcOnRect(c, k);
        BOOLEAN sel = k == 0 ? f->On : !f->On;
        GdiRoundRect(s, MakeRect(r.left, r.top + 4, 12, 12), 6, RGB(255, 255, 255), RGB(230, 234, 240));
        GdiRoundFrame(s, MakeRect(r.left, r.top + 4, 12, 12), 6, RGB(110, 120, 140));
        if (sel) GdiRoundRect(s, MakeRect(r.left + 3, r.top + 7, 6, 6), 3, RGB(60, 160, 240), RGB(20, 90, 180));
        FontDraw(s, Apxw.FontUi, r.left + 20, r.top + 15, onoff[k], INK);
    }
    FontDraw(s, Apxw.FontUiBold, m.left + 24, m.top + 150, "Time limits: click the hours to block or allow them", RGB(30, 57, 91));
    static PCSTR const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    for (int d = 0; d < 7; d++) {
        FontDraw(s, Apxw.FontSmall, m.left + 36, PcHour(c, d, 0).top + 12, days[d], INK);
        for (int h = 0; h < 24; h++) {
            RECT r = PcHour(c, d, h);
            BOOLEAN allowed = f->Hours[d][h] != '0';
            GdiFillRect(s, r, allowed ? RGB(240, 246, 255) : RGB(40, 90, 190));
            GdiRoundFrame(s, r, 0, RGB(180, 196, 220));
        }
    }
    FontDraw(s, Apxw.FontSmall, PcHour(c, 0, 0).left, PcHour(c, 0, 0).top - 4, "12 AM", SOFT);
    FontDraw(s, Apxw.FontSmall, PcHour(c, 0, 12).left, PcHour(c, 0, 12).top - 4, "12 PM", SOFT);
    FontDraw(s, Apxw.FontSmall, PcHour(c, 6, 0).left, PcHour(c, 6, 0).bottom + 14, "Blue: blocked    White: allowed", SOFT);
    FontDraw(s, Apxw.FontUiBold, m.left + 24, m.top + 306, "Games, films and programs", RGB(30, 57, 91));
    CHAR o[4][96];
    _snprintf(o[0], sizeof(o[0]), "Games up to: %s  (click to change)", FamilyGameRatings[MIN(f->GameRating, (UCHAR)(FAMILY_GAME_LEVELS - 1))]);
    _snprintf(o[1], sizeof(o[1]), "Films up to: %s  (click to change)", FamilyMovieRatings[MIN(f->MovieRating, (UCHAR)(FAMILY_MOVIE_LEVELS - 1))]);
    _snprintf(o[2], sizeof(o[2]), "Allow games that have no rating");
    _snprintf(o[3], sizeof(o[3]), "Ask an administrator before installing programs");
    for (int k = 0; k < 4; k++) {
        RECT r = PcOpt(c, k);
        if (k < 2) {
            if (w->Hot == VE_ITEM + 40 + k) GdiRoundRect(s, r, 3, RGB(240, 247, 255), RGB(226, 239, 253));
            FontDraw(s, Apxw.FontUi, r.left + 4, r.top + 16, o[k], INK);
        } else Cl99CheckLabel(s, r.left + 4, r.top + 3, o[k], k == 2 ? f->GameUnrated : f->InstallAsk, TRUE);
    }
    ShDrawButton(s, MakeRect(c.right - 100, c.bottom - 40, 84, 26), "OK", w->Hot == VE_BTN, FALSE);
}

static int HitParental(RECT c, LONG x, LONG y)
{
    RECT r;
    if (PcUser < 0) {
        PcList();
        for (int i = 0; i < PcStdCount; i++) { r = PcUserRect(c, i); if (PtInRect(&r, x, y)) return VE_ITEM + i; }
        return 0;
    }
    for (int k = 0; k < 2; k++) { r = PcOnRect(c, k); if (PtInRect(&r, x, y)) return VE_ITEM + 30 + k; }
    for (int d = 0; d < 7; d++) for (int h = 0; h < 24; h++) { r = PcHour(c, d, h); if (PtInRect(&r, x, y)) return VE_ITEM + 50 + d * 24 + h; }
    for (int k = 0; k < 4; k++) { r = PcOpt(c, k); if (PtInRect(&r, x, y)) return VE_ITEM + 40 + k; }
    r = MakeRect(c.right - 100, c.bottom - 40, 84, 26);
    if (PtInRect(&r, x, y)) return VE_BTN;
    return 0;
}

static VOID ClickParental(PSHWINDOW w, int id)
{
    if (ShCurrentAccount >= 0 && !ShAccounts[ShCurrentAccount].Admin && id >= VE_ITEM) { ShDing(); return; }
    if (PcUser < 0) {
        if (id >= VE_ITEM && id < VE_ITEM + PcStdCount) { FamilyLoad(); PcUser = PcStd[id - VE_ITEM]; }
        else if (id == VE_TASK) ShLaunch("helpctr.exe");
        else if (id == VE_TASK + 1) ShLaunch("notepad.exe C:\\ApexOS\\familylog.txt");
        ShInvalidateWindow(w);
        return;
    }
    FAMILY_RULES *f = FamilyRules(PcUser);
    if (!f) return;
    if (id == VE_ITEM + 30) f->On = TRUE;
    else if (id == VE_ITEM + 31) f->On = FALSE;
    else if (id >= VE_ITEM + 50 && id < VE_ITEM + 50 + 7 * 24) {
        int d = (id - VE_ITEM - 50) / 24, h = (id - VE_ITEM - 50) % 24;
        f->Hours[d][h] = f->Hours[d][h] == '0' ? '1' : '0';
    }
    else if (id == VE_ITEM + 40) f->GameRating = (UCHAR)((f->GameRating + 1) % FAMILY_GAME_LEVELS);
    else if (id == VE_ITEM + 41) f->MovieRating = (UCHAR)((f->MovieRating + 1) % FAMILY_MOVIE_LEVELS);
    else if (id == VE_ITEM + 42) f->GameUnrated = !f->GameUnrated;
    else if (id == VE_ITEM + 43) f->InstallAsk = !f->InstallAsk;
    else if (id == VE_BTN) {
        if (!NT_SUCCESS(FamilySave())) ShNotify("Parental Controls", "The settings couldn't be saved.");
        PcUser = -1;
    }
    ShInvalidateWindow(w);
}

/* ================================================================== the windows */
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    switch (Pg(w)) {
    case VC_NET: PaintNet(w, s, c); break;
    case VC_EASE: PaintEase(w, s, c); break;
    case VC_MOBILITY: PaintMobility(w, s, c); break;
    case VC_SYNC: PaintSync(w, s, c); break;
    case VC_PERF: PaintPerf(w, s, c); break;
    case VC_RELIAB: PaintReliab(w, s, c); break;
    case VC_BACKUP: PaintBackup(w, s, c); break;
    case VC_PARENTAL: PaintParental(w, s, c); break;
    }
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    int p = Pg(w);
    if (p != VC_MOBILITY)
        for (int i = 0; i < 6 && Tasks[p][i]; i++) {
            RECT r = TaskRect(c, i);
            r.right = r.left + MIN(r.right - r.left, FontMeasure(Apxw.FontUi, Tasks[p][i]) + 4);
            if (PtInRect(&r, x, y)) return VE_TASK + i;
        }
    switch (p) {
    case VC_NET: return HitNet(c, x, y);
    case VC_EASE: return HitEase(c, x, y);
    case VC_MOBILITY: return HitMobility(c, x, y);
    case VC_SYNC: return HitSync(c, x, y);
    case VC_PERF: return HitPerf(c, x, y);
    case VC_RELIAB: return HitReliab(c, x, y);
    case VC_BACKUP: return HitBackup(c, x, y);
    case VC_PARENTAL: return HitParental(c, x, y);
    }
    return 0;
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    switch (Pg(w)) {
    case VC_NET: ClickNet(w, id); break;
    case VC_EASE: ClickEase(w, id); break;
    case VC_MOBILITY: ClickMobility(w, id, x); break;
    case VC_SYNC: ClickSync(w, id); break;
    case VC_PERF: ClickPerf(w, id); break;
    case VC_RELIAB: ClickReliab(w, id); break;
    case VC_BACKUP: ClickBackup(w, id); break;
    case VC_PARENTAL: ClickParental(w, id); break;
    }
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) {
        if (Pg(w) == VC_PARENTAL && PcUser >= 0) { PcUser = -1; FamilyLoad(); ShInvalidateWindow(w); }
        else ShCloseWindow(w);
    } else if (Pg(w) == VC_RELIAB && k->E0 && (k->Code == 0x4B || k->Code == 0x4D)) {
        RelSel = CLAMP(RelSel + (k->Code == 0x4B ? -1 : 1), 0, 27);
        ShInvalidateWindow(w);
    } else if (k->Code == 0x1C && !k->E0) {
        int p = Pg(w);
        if (p == VC_PERF) RateNow();
        else if (p == VC_SYNC) SyncNow();
        else if (p == VC_BACKUP) StartBackup(FALSE);
        ShInvalidateWindow(w);
    }
}

static VOID Opened(PSHWINDOW w)
{
    if (Pg(w) == VC_PARENTAL) { PcUser = -1; FamilyLoad(); }
    if (Pg(w) == VC_RELIAB) RelSel = 27;
    if (Pg(w) == VC_NET) NetResult[0] = 0;
}

static VOID OpenPage(int Page) { ShOpenWindow(&VistaCpWindows[Page]); }

VOID VistaCpInitialize(VOID)
{
    static const struct { PCSTR Title; LONG W, H; } Def[VC_COUNT] = {
        { "Network and Sharing Center", 760, 520 }, { "Ease of Access Center", 720, 470 }, { "Mobility Center", 700, 330 },
        { "Sync Center", 680, 380 }, { "Performance Information and Tools", 760, 460 }, { "Reliability Monitor", 780, 520 },
        { "Backup and Restore Center", 760, 470 }, { "Parental Controls", 780, 470 },
    };
    for (int i = 0; i < VC_COUNT; i++) {
        SHWINDOW *w = &VistaCpWindows[i];
        w->Title = Def[i].Title;
        w->Icon = i == VC_NET ? ShIcons.Network16 : i == VC_EASE ? ShIcons.Ease16 : i == VC_PARENTAL ? ShIcons.Users16
                : i == VC_BACKUP ? ShIcons.Hdd16 : i == VC_RELIAB || i == VC_PERF ? ShIcons.System16 : ShIcons.CPanel16;
        w->Rect = MakeRect(80 + i * 12, 40 + i * 10, Def[i].W + 2 * FRAME, Def[i].H + TITLE_H + FRAME);
        w->MinW = Def[i].W - 100;
        w->MinH = Def[i].H - 60;
        w->Paint = Paint;
        w->HitTest = HitTest;
        w->Click = Click;
        w->Key = Key;
        w->Opened = Opened;
        if (i == VC_MOBILITY) { w->Drag = DragMobility; w->FixedSize = TRUE; }
        ShRegisterWindow(w);
    }
}
