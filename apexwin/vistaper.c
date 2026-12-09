/*
 * vistaper.c - ApexOS 2008's Personalization, like Vista's: "Personalize appearance and sounds", a list of
 * what can be changed - Window Color and Appearance, Desktop Background, Screen Saver, Sounds, Mouse
 * Pointers, Theme, Display Settings - each with what it does. Window Color is a page of its own: with Aero,
 * the glass colours, transparency and the colour intensity; otherwise the colour schemes (ApexOS Aero,
 * ApexOS Basic, ApexOS Classic), Aero greyed out with the reason when the computer can't show it.
 */
#include "shell.h"

SHWINDOW VistaPerWindow;

enum { VP_ITEM = EL_FIRST, VP_BACK = VP_ITEM + 8, VP_SWATCH = VP_BACK + 1, VP_TRANSP = VP_SWATCH + 10, VP_SLIDER, VP_SCHEME,
       VP_OK = VP_SCHEME + 4, VP_CANCEL, VP_CLASSICLINK, VP_TASK };

static int Page;                          /* 0 the list, 1 Window Color */
static ULONG Chosen, SavedTheme;           /* Window Color: the theme picked, and the one before */
static ULONG SavedIntensity;
static BOOLEAN SavedTransp, Dirty;

static const struct { PCSTR Title, Text; PAPXIMAGE *Icon; } Items[7] = {
    { "Window Color and Appearance", "Fine tune the color and style of your windows.", &ShIcons.Display },
    { "Desktop Background", "Choose from available backgrounds or colors or use one of your own pictures to decorate the desktop.", &ShIcons.Picture },
    { "Screen Saver", "Change your screen saver or adjust when it displays. A screen saver is a picture or animation that covers your screen.", &ShIcons.Pc },
    { "Sounds", "Change which sounds are heard when you do everything from getting e-mail to emptying your Garbage Bin.", &ShIcons.Speaker },
    { "Mouse Pointers", "Pick a different mouse pointer. You can also change how the mouse pointer looks during such activities as clicking and selecting.", &ShIcons.Pc },
    { "Theme", "Change the theme. Themes can change a wide range of visual and auditory elements at one time.", &ShIcons.Display },
    { "Display Settings", "Adjust your monitor resolution, which changes the view so more or fewer items fit on the screen.", &ShIcons.Pc },
};

/* ------------------------------------------------------------ layout */
#define PANE_W 190
static RECT Main(RECT c) { return (RECT){ c.left + PANE_W, c.top, c.right, c.bottom }; }
static RECT ItemRect(RECT c, int i) { RECT m = Main(c); return MakeRect(m.left + 24, m.top + 60 + i * 64, m.right - m.left - 48, 60); }
static RECT SwatchRect(RECT c, int i) { RECT m = Main(c); return MakeRect(m.left + 24 + i * 52, m.top + 84, 44, 44); }
static RECT TranspRect(RECT c) { RECT m = Main(c); return MakeRect(m.left + 24, m.top + 144, 200, 20); }
static RECT SliderRect(RECT c) { RECT m = Main(c); return MakeRect(m.left + 130, m.top + 174, 220, 22); }
static RECT SchemeRect(RECT c, int i) { RECT m = Main(c); return MakeRect(m.left + 24, m.top + 92 + i * 24, 320, 22); }
static RECT OkRect(RECT c) { return MakeRect(c.right - 172, c.bottom - 36, 75, 23); }
static RECT CancelRect(RECT c) { return MakeRect(c.right - 88, c.bottom - 36, 75, 23); }
static RECT ClassicLinkRect(RECT c) { RECT m = Main(c); return MakeRect(m.left + 24, m.top + 216, 330, 20); }
static RECT TaskRect(RECT c, int i) { return MakeRect(c.left + 14, c.top + 50 + i * 22, PANE_W - 24, 20); }

static BOOLEAN IsGlass(ULONG t) { return t < SH_THEME_COUNT && ShThemes[t].Name && ShThemes[t].Style == STYLE_AERO && !ShThemes[t].Basic && !ShThemes[t].Custom; }
static int GlassCount(VOID) { int n = 0; for (ULONG t = 0; t < SH_THEME_COUNT && n < 10; t++) if (IsGlass(t)) n++; return n; }
static ULONG GlassTheme(int i) { for (ULONG t = 0; t < SH_THEME_COUNT; t++) if (IsGlass(t) && i-- == 0) return t; return SH_AERO_THEME; }

/* ------------------------------------------------------------ painting */
static VOID Link(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN Hot, PAPXFONT F)
{
    LONG w = FontDraw(s, F, x, y, Text, Hot ? RGB(51, 153, 255) : RGB(0, 102, 204));
    if (Hot) GdiFillRect(s, MakeRect(x, y + 2, w, 1), RGB(51, 153, 255));
}

static LONG Wrap(PSURFACE s, LONG x, LONG y, LONG MaxW, PCSTR Text, ULONG Color)
{
    CHAR line[200];
    PCSTR p = Text;
    while (*p) {
        ULONG n = 0, lastSpace = 0;
        PCSTR lastP = NULL;
        while (*p && n < sizeof(line) - 1) {
            line[n++] = *p;
            line[n] = 0;
            if (*p == ' ') { lastSpace = n - 1; lastP = p; }
            if (FontMeasure(Apxw.FontUi, line) > MaxW && lastP) { n = lastSpace; line[n] = 0; p = lastP; break; }
            p++;
        }
        line[n] = 0;
        if (*p == ' ') p++;
        FontDraw(s, Apxw.FontUi, x, y, line, Color);
        y += 17;
    }
    return y;
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    /* the Control Panel look: a blue task pane on the left, white on the right */
    GdiGradientRect(s, MakeRect(c.left, c.top, PANE_W, c.bottom - c.top), RGB(225, 237, 252), RGB(196, 216, 242));
    FontDraw(s, Apxw.FontUiBold, c.left + 14, c.top + 32, "Tasks", RGB(30, 57, 91));
    static PCSTR const tasks[2] = { "Change desktop icons", "Adjust font size (DPI)" };
    for (int i = 0; i < 2; i++) { RECT r = TaskRect(c, i); Link(s, r.left, r.top + 15, tasks[i], w->Hot == VP_TASK + i, Apxw.FontUi); }
    RECT m = Main(c);
    GdiFillRect(s, m, RGB(255, 255, 255));
    ULONG ink = RGB(0, 0, 0), soft = RGB(90, 90, 90), head = RGB(0, 51, 153);
    if (Page == 0) {
        FontDrawFit(s, Apxw.FontDisplay, m.left + 24, m.top + 40, "Personalize appearance and sounds", head, m.right - m.left - 40);
        for (int i = 0; i < 7; i++) {
            RECT r = ItemRect(c, i);
            if (*Items[i].Icon) GdiDrawImageScaled(s, *Items[i].Icon, MakeRect(r.left, r.top + 4, 32, 32), 255);
            Link(s, r.left + 44, r.top + 16, Items[i].Title, w->Hot == VP_ITEM + i, Apxw.FontUiBold);
            Wrap(s, r.left + 44, r.top + 34, r.right - r.left - 50, Items[i].Text, soft);
        }
        return;
    }
    /* Window Color and Appearance */
    Link(s, m.left + 24, m.top + 24, "< Personalization", w->Hot == VP_BACK, Apxw.FontUi);
    BOOLEAN glass = IsGlass(Chosen);
    CHAR why[120];
    BOOLEAN capable = ShAeroCapable(why, sizeof(why));
    if (glass) {
        FontDraw(s, Apxw.FontDisplay, m.left + 24, m.top + 62, "Window Color and Appearance", head);
        FontDraw(s, Apxw.FontUi, m.left + 24, m.top + 78, "You can change the color of your windows, Start menu and taskbar. Pick one of the available colors:", ink);
        for (int i = 0; i < GlassCount(); i++) {
            RECT r = SwatchRect(c, i);
            ULONG t = GlassTheme(i);
            ULONG col = RGB(ShThemes[t].Tint[0], ShThemes[t].Tint[1], ShThemes[t].Tint[2]);
            GdiRoundRect(s, r, 6, ShMix(col, RGB(255, 255, 255), 90), col);
            GdiFillRect(s, MakeRect(r.left + 4, r.top + 4, r.right - r.left - 8, (r.bottom - r.top) / 2 - 4), ARGB(80, 255, 255, 255));
            GdiRoundFrame(s, InflateRectR(r, t == Chosen ? 2 : 0), 7, t == Chosen ? RGB(51, 153, 255) : RGB(160, 160, 160));
        }
        RECT tr = TranspRect(c);
        Cl99CheckLabel(s, tr.left, tr.top + 2, "Enable transparency", ShSettings.Transparency, TRUE);
        FontDraw(s, Apxw.FontUi, m.left + 24, m.top + 190, "Color intensity:", ink);
        Cl99Slider(s, SliderRect(c), ShSettings.Intensity, 100);
        RECT cl = ClassicLinkRect(c);
        Link(s, cl.left, cl.top + 15, "Open classic appearance properties for more color options", w->Hot == VP_CLASSICLINK, Apxw.FontUi);
    } else {
        FontDraw(s, Apxw.FontDisplay, m.left + 24, m.top + 62, "Appearance Settings", head);
        FontDraw(s, Apxw.FontUi, m.left + 24, m.top + 82, "Color scheme:", ink);
        static PCSTR const names[3] = { "ApexOS Aero", "ApexOS Basic", "ApexOS Classic" };
        ULONG themes[3] = { SH_AERO_THEME, 0, SH_CLASSIC_THEME };
        RECT box = MakeRect(m.left + 24, m.top + 90, 320, 3 * 24 + 4);
        Cl99Sunken(s, box, RGB(255, 255, 255));
        for (int i = 0; i < 3; i++) {
            RECT r = SchemeRect(c, i);
            BOOLEAN on = Chosen == themes[i] || (i == 0 && IsGlass(Chosen));
            BOOLEAN en = i != 0 || capable;
            if (on) GdiFillRect(s, MakeRect(r.left + 2, r.top + 2, r.right - r.left - 4, r.bottom - r.top - 2), RGB(51, 153, 255));
            FontDraw(s, Apxw.FontUi, r.left + 8, r.top + 17, names[i], on ? RGB(255, 255, 255) : en ? ink : RGB(160, 160, 160));
        }
        LONG y = box.bottom + 24;
        if (!capable) {
            GdiDrawImageScaled(s, ShIcons.MbInfo ? ShIcons.MbInfo : ShIcons.MbQuestion, MakeRect(m.left + 24, y - 12, 16, 16), 255);
            y = Wrap(s, m.left + 46, y, m.right - m.left - 80, "ApexOS Aero isn't available on this computer.", ink);
            Wrap(s, m.left + 46, y, m.right - m.left - 80, why, soft);
        } else Wrap(s, m.left + 24, y, m.right - m.left - 60,
                    "ApexOS Aero is available: choose it for glass windows, and to pick their colour.", soft);
    }
    ShDrawButton(s, OkRect(c), "OK", w->Hot == VP_OK, w->Pressed == VP_OK);
    ShDrawButton(s, CancelRect(c), "Cancel", w->Hot == VP_CANCEL, w->Pressed == VP_CANCEL);
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 2; i++) { r = TaskRect(c, i); if (PtInRect(&r, x, y)) return VP_TASK + i; }
    if (Page == 0) {
        for (int i = 0; i < 7; i++) { r = ItemRect(c, i); r.bottom = r.top + 22; if (PtInRect(&r, x, y)) return VP_ITEM + i; }
        return 0;
    }
    r = MakeRect(Main(c).left + 24, Main(c).top + 10, 120, 20); if (PtInRect(&r, x, y)) return VP_BACK;
    r = OkRect(c); if (PtInRect(&r, x, y)) return VP_OK;
    r = CancelRect(c); if (PtInRect(&r, x, y)) return VP_CANCEL;
    if (IsGlass(Chosen)) {
        for (int i = 0; i < GlassCount(); i++) { r = SwatchRect(c, i); if (PtInRect(&r, x, y)) return VP_SWATCH + i; }
        r = TranspRect(c); if (PtInRect(&r, x, y)) return VP_TRANSP;
        r = SliderRect(c); if (PtInRect(&r, x, y)) return VP_SLIDER;
        r = ClassicLinkRect(c); if (PtInRect(&r, x, y)) return VP_CLASSICLINK;
    } else for (int i = 0; i < 3; i++) { r = SchemeRect(c, i); if (PtInRect(&r, x, y)) return VP_SCHEME + i; }
    return 0;
}

static VOID Use(ULONG Theme)
{
    Chosen = Theme;
    Dirty = TRUE;
    ShApplyTheme(Theme, TRUE);                      /* shown at once; OK keeps it, Cancel goes back */
}

static VOID Back(BOOLEAN Keep)
{
    if (Dirty && !Keep) { ShApplyTheme(SavedTheme, TRUE); ShApplyGlass(SavedIntensity, SavedTransp); }
    if (Dirty && Keep) ShApplyThemeEx(Chosen);
    Dirty = FALSE;
    Page = 0;
}

static VOID OpenColor(VOID)
{
    Page = 1;
    Chosen = SavedTheme = ShSettings.Theme;
    SavedIntensity = ShSettings.Intensity;
    SavedTransp = ShSettings.Transparency;
    Dirty = FALSE;
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    if (id == VP_TASK) { DisplayOpenAt(1); return; }
    if (id == VP_TASK + 1) { DisplayOpenAt(4); return; }
    if (id >= VP_ITEM && id < VP_ITEM + 7) {
        switch (id - VP_ITEM) {
        case 0: OpenColor(); break;
        case 1: DisplayOpenAt(1); return;
        case 2: DisplayOpenAt(2); return;
        case 3: ShLaunch("mmsys.cpl"); return;
        case 4: ShLaunch("main.cpl"); return;
        case 5: DisplayOpenAt(0); return;
        case 6: DisplayOpenAt(4); return;
        }
    } else if (id == VP_BACK) Back(FALSE);
    else if (id == VP_OK) Back(TRUE);
    else if (id == VP_CANCEL) Back(FALSE);
    else if (id >= VP_SWATCH && id < VP_SWATCH + 10) Use(GlassTheme(id - VP_SWATCH));
    else if (id == VP_TRANSP) { Dirty = TRUE; ShApplyGlass(ShSettings.Intensity, !ShSettings.Transparency); }
    else if (id == VP_SLIDER) { Dirty = TRUE; ShApplyGlass(Cl99SliderPos(SliderRect(c), x, 100), ShSettings.Transparency); }
    else if (id == VP_CLASSICLINK) { DisplayOpenAt(3); return; }
    else if (id >= VP_SCHEME && id < VP_SCHEME + 3) {
        int i = id - VP_SCHEME;
        if (i == 0 && !ShAeroCapable(NULL, 0)) { ShDing(); return; }
        Use(i == 0 ? SH_AERO_THEME : i == 1 ? 0 : SH_CLASSIC_THEME);
    }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) { if (Page) Back(FALSE); else ShCloseWindow(w); }
    else if (k->Code == 0x1C && Page) Back(TRUE);
    else if (k->Code == 0x1C && !Page) OpenColor();
    else if (Page && !IsGlass(Chosen) && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {   /* up/down the colour schemes */
        int i = Chosen == SH_CLASSIC_THEME ? 2 : 1;
        i += k->Code == 0x48 ? -1 : 1;
        if (i < 0 || i > 2) return;
        if (i == 0 && !ShAeroCapable(NULL, 0)) { ShDing(); return; }
        Use(i == 0 ? SH_AERO_THEME : i == 1 ? 0 : SH_CLASSIC_THEME);
    }
    ShInvalidateWindow(w);
}

static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (Page) Back(FALSE); return TRUE; }
static VOID Opened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); Page = 0; }

VOID VistaPerInitialize(VOID)
{
    SHWINDOW *w = &VistaPerWindow;
    w->Title = "Personalization";
    w->Icon = ShIcons.Display16;
    w->Rect = MakeRect(90, 30, 740 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->MinW = 600;
    w->MinH = 440;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Opened = Opened;
    w->QueryClose = QueryClose;
    ShRegisterWindow(w);
}
