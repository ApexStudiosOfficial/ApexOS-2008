/*
 * ApexOS 2008 - the OOBE ("out-of-box experience"), Vista's "Set Up ApexOS"
 *
 * The first time an installed ApexOS 2008 starts, before anyone has an account, a window titled "Set Up ApexOS"
 * sits over the aurora and asks, a page at a time:
 *
 *   Choose a user name and picture     the name, a password (typed twice) and a picture
 *   Type a computer name and choose    the computer's name (made from yours: SAM-PC) and one of the
 *     a desktop background             Aero themes' pictures
 *   Help protect ApexOS automatically  Use recommended settings / Install important updates only / Ask me later
 *   Review your time and date settings the time zone (click it to choose), and the date and time now
 *   Select your computer's location    Home, Work or a public place
 *   Thank you                          Start
 *
 * Start shows "Checking your computer's performance" (the Aero check: ApexOS Basic stays
 * on either way; Personalization offers Aero when the computer can run it), then the Welcome screen.
 */
#include "shell.h"

enum { P_USER, P_COMPUTER, P_UPDATES, P_TIME, P_NETWORK, P_THANKS, P_COUNT };
enum { O_BACK = EL_FIRST, O_NEXT, O_NAME, O_PW, O_PW2, O_PC, O_ZONE, O_OPT = EL_FIRST + 20, O_PIC = EL_FIRST + 40, O_WALL = EL_FIRST + 80 };
enum { F_NAME, F_PW, F_PW2, F_PC };

SHWINDOW OobeWindow;
static int Page, Focus, PicSel = 1, WallSel = 1, UpdSel, LocSel, ZoneSel;
static SH_EDIT NameEdit, PwEdit, Pw2Edit, PcEdit;
static BOOLEAN PcTouched;
static CHAR Msg[160], Migrated[64];
static BOOLEAN CaretOn = TRUE, Finishing, Upgrading;     /* Upgrading: only the pages an upgrade asks (OobeBeginUpgrade) */
static ULONGLONG LastBlink, LastFrame, FinishAt;
static PAPXIMAGE WallThumb[6];
#define PICS 12

/* ------------------------------------------------------------ layout: a window in the middle of the screen */
static RECT Win(RECT c) { LONG w = MIN(640L, c.right - c.left - 40), h = MIN(470L, c.bottom - c.top - 40); return MakeRect((c.left + c.right - w) / 2, (c.top + c.bottom - h) / 2, w, h); }
static RECT Body(RECT c) { RECT w = Win(c); return (RECT){ w.left + 28, w.top + 84, w.right - 28, w.bottom - 52 }; }
static RECT NextRect(RECT c) { RECT w = Win(c); return MakeRect(w.right - 100, w.bottom - 38, 84, 26); }
static RECT BackRect(RECT c) { RECT w = Win(c); return MakeRect(w.left + 10, w.top + 34, 28, 28); }
static RECT Field(RECT c, int i) { RECT b = Body(c); return MakeRect(b.left, b.top + 22 + i * 50, 250, 24); }
static RECT PicRect(RECT c, int i) { RECT b = Body(c); return MakeRect(b.left + 290 + (i % 4) * 66, b.top + 22 + (i / 4) * 66, 58, 58); }
static RECT WallRect(RECT c, int i) { RECT b = Body(c); return MakeRect(b.left + (i % 3) * 190, b.top + 90 + (i / 3) * 112, 180, 104); }
static RECT OptRect(RECT c, int i) { RECT b = Body(c); return MakeRect(b.left, b.top + 10 + i * 78, b.right - b.left, 70); }
static RECT ZoneRect(RECT c) { RECT b = Body(c); return MakeRect(b.left + 90, b.top + 10, 360, 24); }

static PCSTR const Titles[P_COUNT] = { "Choose a user name and picture", "Choose a computer name and background",
    "Help protect ApexOS automatically", "Review your time and date settings", "Select your computer's current location", "Thank you" };

/* "Sam Smith" -> "SAMSMITH-PC" */
static VOID ComputerName(PCHAR Out, ULONG Size)
{
    ULONG n = 0;
    for (PCSTR p = NameEdit.Text; *p && n < 11 && n + 4 < Size; p++) {
        CHAR ch = *p;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) Out[n++] = ch;
    }
    if (!n) { strncpy(Out, "APEX2008", Size - 4); n = (ULONG)strlen(Out); }
    strcpy(Out + n, "-PC");
}

/* ------------------------------------------------------------ painting */

static VOID Option(PSURFACE s, RECT r, PAPXIMAGE Icon, PCSTR Head, PCSTR Text, BOOLEAN On, BOOLEAN Hot)
{
    if (On || Hot) { GdiRoundRect(s, r, 4, On ? RGB(232, 244, 255) : RGB(246, 250, 255), On ? RGB(206, 230, 252) : RGB(234, 243, 252)); GdiRoundFrame(s, r, 4, On ? RGB(120, 170, 230) : RGB(184, 214, 251)); }
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(r.left + 12, r.top + 14, 40, 40), 255);
    FontDraw(s, Apxw.FontUiBold, r.left + 66, r.top + 26, Head, RGB(0, 51, 153));
    ShDrawWrapped(s, Apxw.FontUi, r.left + 66, r.top + 46, r.right - r.left - 80, Text, RGB(50, 56, 70), 2);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (Apxw.Wallpaper) GdiStretchSurface(s, c, Apxw.Wallpaper, MakeRect(0, 0, Apxw.Wallpaper->Width, Apxw.Wallpaper->Height), 0);
    else GdiGradientRect(s, c, RGB(10, 40, 70), RGB(20, 110, 80));
    RECT win = Win(c);
    /* the window: ApexOS Basic's frame, white inside */
    for (LONG i = 10; i >= 1; i--) GdiRoundRect(s, MakeRect(win.left - i, win.top - i + 4, win.right - win.left + 2 * i, win.bottom - win.top + 2 * i), 8 + i, ARGB(8, 0, 0, 0), ARGB(10, 0, 0, 0));
    GdiRoundRect(s, win, 6, RGB(204, 222, 246), RGB(170, 196, 230));
    GdiRoundFrame(s, win, 6, RGB(90, 110, 140));
    FontDraw(s, Apxw.FontUi, win.left + 12, win.top + 20, "Set Up ApexOS", RGB(20, 30, 45));
    RECT in = MakeRect(win.left + 6, win.top + 28, win.right - win.left - 12, win.bottom - win.top - 34);
    GdiFillRect(s, in, RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(in.left, in.bottom - 50, in.right - in.left, 50), RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(in.left, in.bottom - 50, in.right - in.left, 1), RGB(223, 223, 223));
    if (Page > (Upgrading ? P_UPDATES : P_USER) && !Finishing) {                    /* Vista's round back arrow */
        RECT b = BackRect(c);
        BOOLEAN hot = w->Hot == O_BACK;
        GdiRoundRect(s, b, 14, hot ? RGB(120, 190, 250) : RGB(80, 150, 230), hot ? RGB(20, 100, 200) : RGB(16, 70, 160));
        GdiRoundRect(s, MakeRect(b.left + 3, b.top + 2, 22, 12), 8, ARGB(140, 255, 255, 255), ARGB(10, 255, 255, 255));
        for (LONG k = 0; k < 6; k++) GdiFillRect(s, MakeRect(b.left + 8 + k, b.top + 14 - k, 1, 2 * k + 1), RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(b.left + 13, b.top + 12, 8, 5), RGB(255, 255, 255));
    }
    RECT bd = Body(c);
    if (Finishing) {
        FontDrawFit(s, Apxw.FontDisplay, win.left + 48, win.top + 74, "Checking your computer's performance", RGB(0, 51, 153), win.right - win.left - 70);
        ShDrawWrapped(s, Apxw.FontUi, bd.left + 20, bd.top + 30, bd.right - bd.left - 40,
                      "This may take several minutes. ApexOS starts in ApexOS Basic; if your computer can run Aero, you can turn it on in Personalization.", RGB(50, 56, 70), 3);
        ULONG k = (ULONG)(ShTicks() / 90) % 24;
        RECT bar = MakeRect(bd.left + 20, bd.top + 110, bd.right - bd.left - 40, 12);
        GdiRoundRect(s, bar, 3, RGB(236, 236, 236), RGB(218, 218, 218));
        LONG x = bar.left + (LONG)k * (bar.right - bar.left) / 24 - 40;
        RECT seg = MakeRect(MAX(x, bar.left), bar.top + 1, 80, 10);
        if (seg.right > bar.right) seg.right = bar.right;
        if (seg.right > seg.left) GdiRoundRect(s, seg, 3, RGB(140, 230, 120), RGB(30, 160, 40));
        return;
    }
    FontDrawFit(s, Apxw.FontDisplay, win.left + 48, win.top + 74, Titles[Page], RGB(0, 51, 153), win.right - win.left - 70);
    PSH_EDIT eds[4] = { &NameEdit, &PwEdit, &Pw2Edit, &PcEdit };
    switch (Page) {
    case P_USER: {
        static PCSTR const labels[3] = { "Type a user name (for example, John):", "Type a password (recommended):", "Retype your password:" };
        for (int i = 0; i < 3; i++) {
            RECT f = Field(c, i);
            FontDraw(s, Apxw.FontUi, f.left, f.top - 6, labels[i], RGB(30, 30, 30));
            ShEditPaint(s, f, eds[i], ShIsActive(w) && Focus == i, CaretOn);
        }
        FontDraw(s, Apxw.FontUi, PicRect(c, 0).left, bd.top + 16, "Choose a picture for your user account:", RGB(30, 30, 30));
        for (int i = 0; i < PICS; i++) {
            RECT r = PicRect(c, i);
            r.top += 6; r.bottom += 6;
            if (i + 1 == PicSel) GdiRoundRect(s, InflateRectR(r, 3), 4, RGB(150, 200, 250), RGB(90, 150, 230));
            else if (w->Hot == O_PIC + i) GdiRoundRect(s, InflateRectR(r, 3), 4, RGB(220, 236, 252), RGB(200, 224, 250));
            PAPXIMAGE p = ShUserPicture((ULONG)i + 1);
            if (p) GdiDrawImageScaled(s, p, r, 255);
        }
        FontDrawFit(s, Apxw.FontSmall, bd.left, Field(c, 2).bottom + 24, "Your user account will be an administrator account.", RGB(110, 120, 140), 260);
        break;
    }
    case P_COMPUTER: {
        RECT f = Field(c, 0);
        FontDraw(s, Apxw.FontUi, f.left, f.top - 6, "Type a computer name (for example, Office-PC):", RGB(30, 30, 30));
        ShEditPaint(s, f, &PcEdit, ShIsActive(w) && Focus == F_PC, CaretOn);
        for (int i = 0; i < 6; i++) {
            RECT r = WallRect(c, i);
            if (r.bottom > bd.bottom) break;
            if (i + 1 == WallSel) GdiRoundRect(s, InflateRectR(r, 3), 4, RGB(150, 200, 250), RGB(90, 150, 230));
            else if (w->Hot == O_WALL + i) GdiRoundRect(s, InflateRectR(r, 3), 4, RGB(220, 236, 252), RGB(200, 224, 250));
            if (!WallThumb[i] && ShThemes[i + 1].Thumbnail) WallThumb[i] = ShLoadImageFile(ShThemes[i + 1].Thumbnail);
            if (WallThumb[i]) GdiDrawImageScaled(s, WallThumb[i], r, 255);
            else GdiFillRect(s, r, RGB(60, 90, 140));
        }
        break;
    }
    case P_UPDATES: {
        static PCSTR const heads[3] = { "Use recommended settings", "Install important updates only", "Ask me later" };
        static PCSTR const texts[3] = {
            "Install important and recommended updates, help make Internet browsing safer, check online for solutions to problems.",
            "Only install security updates and other important updates for ApexOS.",
            "Until you decide, your computer might be vulnerable to security threats." };
        for (int i = 0; i < 3; i++) Option(s, OptRect(c, i), i == 2 ? ShIcons.MbWarn : ShIcons.Shield, heads[i], texts[i], UpdSel == i, w->Hot == O_OPT + i);
        break;
    }
    case P_TIME: {
        FontDraw(s, Apxw.FontUi, bd.left, ZoneRect(c).top + 16, "Time zone:", RGB(30, 30, 30));
        ShDrawCombo(s, ZoneRect(c), DtZoneName(ZoneSel), w->Hot == O_ZONE, TRUE);
        TIME_FIELDS t = { 0 };
        HalQueryRealTimeClock(&t);
        CHAR b[80];
        static PCSTR const months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
        _snprintf(b, sizeof(b), "Date: %s %u, %u", months[(t.Month + 11) % 12], t.Day, t.Year);
        FontDraw(s, Apxw.FontUiBold, bd.left, bd.top + 80, b, RGB(30, 30, 30));
        _snprintf(b, sizeof(b), "Time: %u:%02u:%02u %s", t.Hour % 12 ? t.Hour % 12 : 12, t.Minute, t.Second, t.Hour < 12 ? "AM" : "PM");
        FontDraw(s, Apxw.FontUiBold, bd.left, bd.top + 104, b, RGB(30, 30, 30));
        ShDrawWrapped(s, Apxw.FontUi, bd.left, bd.top + 146, bd.right - bd.left, "ApexOS keeps the computer's clock right over the Internet. You can change the date, the time and the time zone later in Date and Time.", RGB(90, 100, 120), 3);
        /* a little clock face */
        LONG cx = bd.right - 70, cy = bd.top + 100, R = 56;
        GdiRoundRect(s, MakeRect(cx - R, cy - R, 2 * R, 2 * R), R, RGB(250, 252, 255), RGB(214, 226, 242));
        GdiRoundFrame(s, MakeRect(cx - R, cy - R, 2 * R, 2 * R), R, RGB(120, 140, 170));
        LONG am = (LONG)((t.Hour % 12) * 60 + t.Minute) * 1024 / 720, mm = (LONG)t.Minute * 1024 / 60;
        GdiLine(s, cx, cy, cx + R * 5 / 10 * GdiSin(am) / 4096, cy - R * 5 / 10 * GdiSin(am + 256) / 4096, RGB(30, 40, 60));
        GdiLine(s, cx, cy, cx + R * 8 / 10 * GdiSin(mm) / 4096, cy - R * 8 / 10 * GdiSin(mm + 256) / 4096, RGB(30, 40, 60));
        break;
    }
    case P_NETWORK: {
        static PCSTR const heads[3] = { "Home", "Work", "Public location" };
        static PCSTR const texts[3] = { "Choose this for a home network or when you know and trust the people and devices on the network.",
            "Choose this for a workplace network or when you know and trust the people and devices on the network.",
            "Choose this for airports, coffee shops and other public places, or if you're connected directly to the Internet." };
        for (int i = 0; i < 3; i++) Option(s, OptRect(c, i), i == 2 ? ShIcons.Browser : ShIcons.Network, heads[i], texts[i], LocSel == i, w->Hot == O_OPT + i);
        break;
    }
    case P_THANKS: {
        ShDrawWrapped(s, Apxw.FontUi, bd.left, bd.top + 20, bd.right - bd.left, "Your computer is ready to use. Click Start to begin using ApexOS 2008.", RGB(30, 30, 30), 3);
        PAPXIMAGE orb = Apxw.OrbBig ? Apxw.OrbBig : Apxw.Logo;
        if (orb) GdiDrawImageScaled(s, orb, MakeRect((bd.left + bd.right) / 2 - 56, bd.top + 70, 112, 112), 255);
        break;
    }
    }
    if (Msg[0]) FontDrawFit(s, Apxw.FontUi, win.left + 28, win.bottom - 18, Msg, RGB(190, 40, 30), win.right - win.left - 160);
    ShDrawButton(s, NextRect(c), Page == P_THANKS ? "Start" : "Next", w->Hot == O_NEXT, w->Pressed == O_NEXT);
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    if (Finishing) return 0;
    RECT r;
    r = NextRect(c); if (PtInRect(&r, x, y)) return O_NEXT;
    if (Page > (Upgrading ? P_UPDATES : P_USER)) { r = BackRect(c); if (PtInRect(&r, x, y)) return O_BACK; }
    switch (Page) {
    case P_USER:
        for (int i = 0; i < 3; i++) { r = Field(c, i); if (PtInRect(&r, x, y)) return O_NAME + i; }
        for (int i = 0; i < PICS; i++) { r = PicRect(c, i); r.top += 6; r.bottom += 6; if (PtInRect(&r, x, y)) return O_PIC + i; }
        break;
    case P_COMPUTER:
        r = Field(c, 0); if (PtInRect(&r, x, y)) return O_PC;
        for (int i = 0; i < 6; i++) { r = WallRect(c, i); if (PtInRect(&r, x, y)) return O_WALL + i; }
        break;
    case P_UPDATES: case P_NETWORK:
        for (int i = 0; i < 3; i++) { r = OptRect(c, i); if (PtInRect(&r, x, y)) return O_OPT + i; }
        break;
    case P_TIME: r = ZoneRect(c); if (PtInRect(&r, x, y)) return O_ZONE; break;
    }
    return 0;
}

static VOID GoTo(int P)
{
    Page = P;
    Msg[0] = 0;
    if (P == P_USER) Focus = F_NAME;
    if (P == P_COMPUTER) {
        Focus = F_PC;
        if (!PcTouched) { CHAR pc[24]; ComputerName(pc, sizeof(pc)); ShEditSet(&PcEdit, pc, FALSE); }
    }
    ShInvalidateWindow(&OobeWindow);
}

static BOOLEAN AccountOk(VOID)
{
    CHAR why[160];
    Msg[0] = 0;
    while (NameEdit.Len && NameEdit.Text[NameEdit.Len - 1] == ' ') NameEdit.Text[--NameEdit.Len] = 0;
    ULONG lead = 0;
    while (NameEdit.Text[lead] == ' ') lead++;
    if (lead) { CHAR t[260]; strcpy(t, NameEdit.Text + lead); ShEditSet(&NameEdit, t, FALSE); }
    if (!NameEdit.Len) { strcpy(Msg, "Type a user name."); Focus = F_NAME; return FALSE; }
    if (!ShValidAccountName(NameEdit.Text, why, sizeof(why))) { strncpy(Msg, why, sizeof(Msg) - 1); Focus = F_NAME; return FALSE; }
    if (strcmp(PwEdit.Text, Pw2Edit.Text)) { strcpy(Msg, "The passwords don't match. Type the same password in both boxes."); Focus = F_PW2; return FALSE; }
    return TRUE;
}

static VOID Finish(VOID)
{
    if (Upgrading) {                                  /* an upgrade: the accounts are there already */
        DtSetZone(ZoneSel);
        XpSetAutoUpdates(UpdSel < 2);
        UpFinishDone();
        ShSetFullScreen(&OobeWindow, FALSE);
        ShCloseWindow(&OobeWindow);
        DbgPrint("OOBE: the upgrade's questions answered (updates %d, location %d)\n", UpdSel, LocSel);
        ShFirstBootDone(TRUE);
        return;
    }
    CHAR pc[24];
    if (PcEdit.Len) strncpy(pc, PcEdit.Text, sizeof(pc) - 1), pc[sizeof(pc) - 1] = 0; else ComputerName(pc, sizeof(pc));
    DtSetZone(ZoneSel);
    NTSTATUS st = SetupCreateFirstAccountEx(NameEdit.Text, PwEdit.Text, pc, PicSel, WallSel, LocSel);
    if (!NT_SUCCESS(st)) {
        _snprintf(Msg, sizeof(Msg), "Your account couldn't be saved on drive C: (status %08X).", st);
        Finishing = FALSE;
        Page = P_USER;
        ShDing();
        ShInvalidateWindow(&OobeWindow);
        return;
    }
    XpSetAutoUpdates(UpdSel < 2);
    ShSetFullScreen(&OobeWindow, FALSE);
    ShCloseWindow(&OobeWindow);
    DbgPrint("OOBE: finished for \"%s\" on %s (updates %d, location %d, Aero %s)\n", NameEdit.Text, pc, UpdSel, LocSel,
             ShAeroCapable(NULL, 0) ? "available" : "not available");
    ShFirstBootDone(PwEdit.Len > 0);
}

static VOID Next(VOID)
{
    switch (Page) {
    case P_USER: if (AccountOk()) GoTo(P_COMPUTER); else { ShDing(); ShInvalidateWindow(&OobeWindow); } break;
    case P_COMPUTER:
        if (!PcEdit.Len) { strcpy(Msg, "Type a computer name."); ShDing(); ShInvalidateWindow(&OobeWindow); break; }
        GoTo(P_UPDATES); break;
    case P_UPDATES: GoTo(P_TIME); break;
    case P_TIME: GoTo(P_NETWORK); break;
    case P_NETWORK: GoTo(P_THANKS); break;
    case P_THANKS:
        Finishing = TRUE;                            /* the performance check */
        FinishAt = ShTicks();
        ShInvalidateWindow(&OobeWindow);
        break;
    }
}

static VOID Back_(VOID) { if (Page > (Upgrading ? P_UPDATES : P_USER) && !Finishing) GoTo(Page - 1); }

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    PSH_EDIT eds[4] = { &NameEdit, &PwEdit, &Pw2Edit, &PcEdit };
    if (id == O_BACK) Back_();
    else if (id == O_NEXT) Next();
    else if (id >= O_NAME && id <= O_PW2) { Focus = id - O_NAME; ShEditClick(eds[Focus], Field(c, Focus), x); }
    else if (id == O_PC) { Focus = F_PC; ShEditClick(&PcEdit, Field(c, 0), x); }
    else if (id >= O_PIC && id < O_PIC + PICS) PicSel = id - O_PIC + 1;
    else if (id >= O_WALL && id < O_WALL + 6) { WallSel = id - O_WALL + 1; if (Dbl) Next(); }
    else if (id >= O_OPT && id < O_OPT + 3) { if (Page == P_UPDATES) UpdSel = id - O_OPT; else LocSel = id - O_OPT; if (Dbl) Next(); }
    else if (id == O_ZONE) ZoneSel = (ZoneSel + 1) % MAX(DtZoneCount(), 1);
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (Finishing) return;
    if (k->Code == 0x1C) { Next(); return; }                               /* Enter */
    if (k->Code == 0x01 && !k->E0) { Back_(); return; }                    /* Esc: back a page */
    PSH_EDIT eds[4] = { &NameEdit, &PwEdit, &Pw2Edit, &PcEdit };
    if (Page == P_USER || Page == P_COMPUTER) {
        if (Page == P_USER && k->Code == 0x0F) { Focus = (Focus + (k->Shift ? 2 : 1)) % 3; ShInvalidateWindow(w); return; }
        if (Page == P_USER && k->E0 && (k->Code == 0x4B || k->Code == 0x4D) && Focus < 0) return;
        int f = Page == P_COMPUTER ? F_PC : Focus;
        if (Page == P_COMPUTER && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) { WallSel = CLAMP(WallSel + (k->Code == 0x48 ? -3 : 3), 1, 6); ShInvalidateWindow(w); return; }
        if (ShEditKey(eds[f], k)) { if (f == F_PC) PcTouched = TRUE; CaretOn = TRUE; LastBlink = ShTicks(); Msg[0] = 0; ShInvalidateWindow(w); }
        return;
    }
    if ((Page == P_UPDATES || Page == P_NETWORK) && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {
        int *sel = Page == P_UPDATES ? &UpdSel : &LocSel;
        *sel = CLAMP(*sel + (k->Code == 0x48 ? -1 : 1), 0, 2);
        ShInvalidateWindow(w);
    }
    if (Page == P_TIME && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) { ZoneSel = (ZoneSel + (k->Code == 0x48 ? DtZoneCount() - 1 : 1)) % MAX(DtZoneCount(), 1); ShInvalidateWindow(w); }
}

static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = ShTicks();
    if (Finishing) {
        if (now - LastFrame >= 90) { LastFrame = now; ShInvalidateWindow(w); }
        if (now - FinishAt > 3500) { Finishing = FALSE; Finish(); }
        return;
    }
    if (Page == P_TIME && now - LastFrame >= 1000) { LastFrame = now; ShInvalidateWindow(w); }
    if ((Page == P_USER || Page == P_COMPUTER) && now - LastBlink >= ShCaretBlink) { LastBlink = now; CaretOn = !CaretOn; ShInvalidateWindow(w); }
}

static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return FALSE; }   /* it closes itself */

VOID OobeBeginUpgrade(VOID)
{
    OobeBegin();
    Upgrading = TRUE;
    Page = P_UPDATES;
    DbgPrint("OOBE: Set Up ApexOS, for the upgrade\n");
    ShInvalidateWindow(&OobeWindow);
}

VOID OobeBegin(VOID)
{
    SHWINDOW *t = &OobeWindow;
    t->Title = "Set Up ApexOS";
    t->Rect = MakeRect(0, 0, Apxw.Width, Apxw.Height);
    t->Frameless = TRUE;
    t->FixedSize = TRUE;
    t->Dialog = TRUE;
    t->Quiet = TRUE;
    t->Paint = Paint;
    t->HitTest = HitTest;
    t->Click = Click;
    t->Key = Key;
    t->Tick = Tick;
    t->QueryClose = QueryClose;
    ShRegisterWindow(t);
    ShEditSet(&NameEdit, "", FALSE);
    ShEditSet(&PwEdit, "", FALSE);
    ShEditSet(&Pw2Edit, "", FALSE);
    ShEditSet(&PcEdit, "", FALSE);
    PwEdit.Password = Pw2Edit.Password = TRUE;
    if (SetupMigratedUser(Migrated, sizeof(Migrated)) && Migrated[0]) ShEditSet(&NameEdit, Migrated, FALSE);
    Page = P_USER;
    Focus = F_NAME;
    ZoneSel = DtCurrentZone();
    Finishing = FALSE;
    ShOpenWindow(t);
    ShSetFullScreen(t, TRUE);
    ShBringToFront(t);
    DbgPrint("OOBE: Set Up ApexOS\n");
}
