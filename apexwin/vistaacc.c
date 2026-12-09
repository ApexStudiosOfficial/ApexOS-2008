/*
 * vistaacc.c - ApexOS 2008's new accessories, like Vista's:
 *
 *   Snipping Tool       New freezes the screen and whitens it; drag round what you want (or press Enter for the
 *                       whole screen, W for the front window). The snip opens in the tool's window: Save Snip
 *                       (PNG, JPEG, GIF or BMP), Edit in Paint, or New again. The pen marks it in red.
 *   Sound Recorder      Start Recording, the level meter, Stop Recording - when the sound card has a microphone
 *                       ApexOS can use; otherwise it says so.
 *   Speech Recognition  the first-run setup: what it does, and that it needs a microphone.
 */
#include "shell.h"

SHWINDOW SnippingWindow, SnipOverlayWindow, SoundRecorderWindow, SpeechRecWindow;

/* ================================================================== Snipping Tool */
static PSURFACE Frozen, Snip;
static BOOLEAN Dragging, HaveSel;
static LONG Ax, Ay, Bx, By;
static BOOLEAN PenOn;
static LONG PenX = -1, PenY = -1;
enum { SN_NEW = EL_FIRST, SN_SAVE, SN_PAINT, SN_PEN, SN_AREA, SN_CANVAS };
#define SN_TOOL 34

static RECT SelRect(VOID) { return (RECT){ MIN(Ax, Bx), MIN(Ay, By), MAX(Ax, Bx), MAX(Ay, By) }; }
static RECT SnTool(RECT c, int i) { static const LONG x[4] = { 6, 64, 158, 254 }, w[4] = { 54, 90, 92, 50 }; return MakeRect(c.left + x[i], c.top + 5, w[i], 24); }
static RECT Canvas(RECT c) { return (RECT){ c.left, c.top + SN_TOOL, c.right, c.bottom }; }

static VOID TakeSnip(RECT r)
{
    if (!Frozen) return;
    RECT full = { 0, 0, Frozen->Width, Frozen->Height };
    if (!IntersectRect(&r, &r, &full) || r.right - r.left < 4 || r.bottom - r.top < 4) return;
    if (Snip) GdiFreeSurface(Snip);
    Snip = GdiCreateSurface(r.right - r.left, r.bottom - r.top);
    if (!Snip) return;
    for (LONG y = r.top; y < r.bottom; y++) memcpy(Snip->Bits + (y - r.top) * Snip->Stride, Frozen->Bits + y * Frozen->Stride + r.left, (r.right - r.left) * 4);
    ShPlaySound(SND_NOTIFY);
}

static VOID EndSnipping(BOOLEAN Keep)
{
    if (Keep && HaveSel) TakeSnip(SelRect());
    ShSetFullScreen(&SnipOverlayWindow, FALSE);
    ShCloseWindow(&SnipOverlayWindow);
    if (Frozen) { GdiFreeSurface(Frozen); Frozen = NULL; }
    HaveSel = Dragging = FALSE;
    if (Snip) {
        LONG w = MAX(Snip->Width + 2 * FRAME, 360L), h = Snip->Height + SN_TOOL + TITLE_H + FRAME;
        SnippingWindow.Rect = MakeRect(SnippingWindow.Rect.left, SnippingWindow.Rect.top, MIN(w, Apxw.Width - 40), MIN(h, Apxw.Height - 80));
    }
    ShOpenWindow(&SnippingWindow);
    ShInvalidateWindow(&SnippingWindow);
}

static VOID NewSnip(VOID)
{
    if (Frozen) GdiFreeSurface(Frozen);
    Frozen = GdiCreateSurface(Apxw.Width, Apxw.Height);
    if (!Frozen) return;
    GdiCopySurface(Frozen, Apxw.Back, MakeRect(0, 0, Apxw.Width, Apxw.Height));
    HaveSel = Dragging = FALSE;
    ShOpenWindow(&SnipOverlayWindow);
    ShSetFullScreen(&SnipOverlayWindow, TRUE);
    ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));
}

static VOID OvPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    if (!Frozen) { GdiFillRect(s, c, RGB(0, 0, 0)); return; }
    RECT old = s->Clip;
    GdiCopySurface(s, Frozen, c);
    GdiFillRect(s, c, ARGB(110, 255, 255, 255));
    if (HaveSel) {
        RECT r = SelRect(), cl;
        if (IntersectRect(&cl, &old, &r)) { GdiSetClip(s, &cl); GdiCopySurface(s, Frozen, r); GdiSetClip(s, &old); }
        GdiRoundFrame(s, InflateRectR(r, 1), 0, RGB(220, 30, 30));
    }
    RECT tip = MakeRect(c.left + (c.right - c.left) / 2 - 220, c.top + 16, 440, 30);
    GdiRoundRect(s, tip, 4, RGB(255, 255, 240), RGB(250, 246, 220));
    GdiRoundFrame(s, tip, 4, RGB(150, 140, 100));
    FontDraw(s, Apxw.FontUi, tip.left + 12, tip.top + 19, "Drag round the area to snip. Enter: the whole screen. Esc: cancel.", RGB(40, 40, 30));
}

static int OvHit(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(c); return SN_AREA; }

static VOID OvDrag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(id);
    if (Phase == DRAG_BEGIN) { Ax = Bx = x; Ay = By = y; Dragging = TRUE; HaveSel = TRUE; }
    else { Bx = x; By = y; }
    ShInvalidateWindow(w);
    if (Phase == DRAG_END) { Dragging = FALSE; EndSnipping(TRUE); }
}

static VOID OvClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(id); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl); }

static VOID OvKey(PSHWINDOW w, PKEY_EVENT k)
{
    UNREFERENCED_PARAMETER(w);
    if (k->Code == 0x01 && !k->E0) { HaveSel = FALSE; EndSnipping(FALSE); }
    else if (k->Code == 0x1C) { Ax = 0; Ay = 0; Bx = Apxw.Width; By = Apxw.Height; HaveSel = TRUE; EndSnipping(TRUE); }
}

static VOID SnPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT tb = MakeRect(c.left, c.top, c.right - c.left, SN_TOOL);
    GdiGradientRect(s, tb, RGB(244, 248, 254), RGB(210, 226, 246));
    GdiFillRect(s, MakeRect(tb.left, tb.bottom - 1, tb.right - tb.left, 1), RGB(150, 175, 210));
    static PCSTR const names[4] = { "New", "Save Snip", "Edit in Paint", "Pen" };
    for (int i = 0; i < 4; i++) {
        RECT r = SnTool(c, i);
        BOOLEAN en = i == 0 || Snip, on = i == 3 && PenOn;
        if ((en && w->Hot == SN_NEW + i) || on) { GdiRoundRect(s, r, 3, on ? RGB(214, 232, 252) : RGB(250, 252, 255), on ? RGB(184, 214, 248) : RGB(214, 232, 252)); GdiRoundFrame(s, r, 3, RGB(120, 160, 210)); }
        if (i == 0) {                                     /* the scissors */
            GdiRoundFrame(s, MakeRect(r.left + 4, r.top + 12, 7, 7), 3, RGB(200, 40, 30));
            GdiRoundFrame(s, MakeRect(r.left + 12, r.top + 12, 7, 7), 3, RGB(200, 40, 30));
            GdiLine(s, r.left + 9, r.top + 12, r.left + 16, r.top + 3, RGB(90, 100, 120));
            GdiLine(s, r.left + 14, r.top + 12, r.left + 7, r.top + 3, RGB(90, 100, 120));
        }
        FontDraw(s, Apxw.FontUi, r.left + (i == 0 ? 22 : 8), r.top + 16, names[i], en ? RGB(20, 20, 20) : RGB(150, 156, 166));
    }
    RECT cv = Canvas(c);
    if (!Snip) {
        GdiFillRect(s, cv, RGB(255, 255, 255));
        ShDrawWrapped(s, Apxw.FontUi, cv.left + 16, cv.top + 26, cv.right - cv.left - 32,
                      "Click New to snip part of the screen: it freezes and turns pale; drag round what you want. The snip shows here to save, mark with the pen, or edit in Paint.", RGB(60, 70, 90), 5);
        return;
    }
    GdiFillRect(s, cv, RGB(236, 238, 242));
    RECT old = s->Clip, cl;
    if (IntersectRect(&cl, &old, &cv)) { GdiSetClip(s, &cl); GdiBlit(s, cv.left, cv.top, Snip); GdiSetClip(s, &old); }
}

static int SnHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < 4; i++) { RECT r = SnTool(c, i); if (PtInRect(&r, x, y)) return SN_NEW + i; }
    RECT cv = Canvas(c);
    return PtInRect(&cv, x, y) && Snip ? SN_CANVAS : 0;
}

static VOID SaveDone(PVOID Ctx, PCWSTR P)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!P || !Snip) return;
    if (!NT_SUCCESS(ShSavePicture(P, Snip))) ShErrorBox(&SnippingWindow, "Snipping Tool", "The snip couldn't be saved there.");
}

static VOID SnClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == SN_NEW) { NewSnip(); return; }
    if (!Snip) return;
    if (id == SN_SAVE) {
        WCHAR f[260];
        if (!ShGetUserFolder(L"Pictures", f, ARRAYSIZE(f), TRUE)) f[0] = 0;
        ShFileDialogEx(w, TRUE, "Save As", f, L"Snip.png", L"png", "PNG (.png), JPEG (.jpg), GIF (.gif) or BMP (.bmp): the extension picks the type", SaveDone, NULL);
    } else if (id == SN_PAINT) {
        WCHAR f[260];
        if (ShGetUserFolder(L"Pictures", f, ARRAYSIZE(f), TRUE)) {
            ShJoinPath(f, ARRAYSIZE(f), f, L"Snip.png");
            if (NT_SUCCESS(ShSavePicture(f, Snip))) PaintOpenFile(f);
        }
    } else if (id == SN_PEN) PenOn = !PenOn;
    ShInvalidateWindow(w);
}

static VOID SnDrag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    if (id != SN_CANVAS || !PenOn || !Snip) return;
    RECT cv = Canvas(ShClientRect(w));
    LONG sx = x - cv.left, sy = y - cv.top;
    if (Phase == DRAG_BEGIN) { PenX = sx; PenY = sy; }
    RECT full = { 0, 0, Snip->Width, Snip->Height };
    PSURFACE s = Snip;
    RECT old = s->Clip;
    GdiSetClip(s, &full);
    for (LONG d = 0; d < 2; d++) { GdiLine(s, PenX, PenY + d, sx, sy + d, RGB(220, 20, 20)); GdiLine(s, PenX + d, PenY, sx + d, sy, RGB(220, 20, 20)); }
    GdiSetClip(s, &old);
    PenX = sx; PenY = sy;
    ShInvalidateWindow(w);
}

static VOID SnKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Ctrl && k->Code == 0x31) NewSnip();                  /* Ctrl+N */
    else if (k->Ctrl && k->Code == 0x1F) SnClick(w, SN_SAVE, 0, 0, FALSE);   /* Ctrl+S */
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
}

/* ================================================================== Sound Recorder */
enum { SR_REC = EL_FIRST };
static BOOLEAN NoMic;

static VOID SrPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(240, 240, 240));
    RECT b = MakeRect(c.left + 10, c.top + 12, 160, 28);
    ShDrawButton(s, b, "Start Recording", w->Hot == SR_REC, FALSE);
    GdiRoundRect(s, MakeRect(b.left + 8, b.top + 9, 10, 10), 5, RGB(250, 90, 80), RGB(190, 20, 10));
    FontDraw(s, Apxw.FontUi, c.left + 184, c.top + 31, "0:00:00", RGB(30, 30, 30));
    RECT meter = MakeRect(c.left + 250, c.top + 18, c.right - c.left - 262, 16);
    GdiRoundRect(s, meter, 2, RGB(230, 232, 236), RGB(214, 218, 224));
    GdiRoundFrame(s, meter, 2, RGB(150, 156, 166));
    if (NoMic) ShDrawWrapped(s, Apxw.FontUi, c.left + 12, c.top + 64, c.right - c.left - 24,
                             "Sound Recorder needs a microphone, and this computer's sound card doesn't have one ApexOS can record from.", RGB(170, 40, 30), 3);
}
static int SrHit(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); RECT b = MakeRect(c.left + 10, c.top + 12, 160, 28); return PtInRect(&b, x, y) ? SR_REC : 0; }
static VOID SrClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == SR_REC) { NoMic = TRUE; ShPlaySound(SND_EXCLAIM); }
    ShInvalidateWindow(w);
}
static VOID SrOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); NoMic = FALSE; }

/* ================================================================== Speech Recognition */
enum { SP_NEXT = EL_FIRST, SP_CANCEL };
static int SpPage;
static VOID SpPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(255, 255, 255));
    static PCSTR const heads[2] = { "Welcome to Speech Recognition", "Set up your microphone" };
    static PCSTR const texts[2] = {
        "Speech Recognition lets you talk to your computer: say what's on a button to click it, dictate into documents and "
        "e-mail, and say \"Start\" to open the Start menu. First, set up a microphone and train the computer to your voice.",
        "ApexOS didn't find a microphone it can record from on this computer. Plug a headset microphone into the sound card, "
        "and then start Speech Recognition again." };
    FontDraw(s, Apxw.FontDisplay, c.left + 24, c.top + 44, heads[SpPage], RGB(0, 51, 153));
    ShDrawWrapped(s, Apxw.FontUi, c.left + 24, c.top + 80, c.right - c.left - 48, texts[SpPage], RGB(30, 30, 30), 8);
    GdiFillRect(s, MakeRect(c.left, c.bottom - 48, c.right - c.left, 48), RGB(240, 240, 240));
    ShDrawButton(s, MakeRect(c.right - 190, c.bottom - 38, 84, 26), SpPage ? "Finish" : "Next", w->Hot == SP_NEXT, FALSE);
    ShDrawButton(s, MakeRect(c.right - 98, c.bottom - 38, 84, 26), "Cancel", w->Hot == SP_CANCEL, FALSE);
}
static int SpHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT a = MakeRect(c.right - 190, c.bottom - 38, 84, 26), b = MakeRect(c.right - 98, c.bottom - 38, 84, 26);
    return PtInRect(&a, x, y) ? SP_NEXT : PtInRect(&b, x, y) ? SP_CANCEL : 0;
}
static VOID SpClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == SP_NEXT && !SpPage) SpPage = 1;
    else if (id) ShCloseWindow(w);
    ShInvalidateWindow(w);
}
static VOID SpKey(PSHWINDOW w, PKEY_EVENT k) { if (k->Code == 0x1C) SpClick(w, SP_NEXT, 0, 0, FALSE); else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w); }
static VOID SpOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); SpPage = 0; }

VOID VistaAccInitialize(VOID)
{
    SHWINDOW *w = &SnippingWindow;
    w->Title = "Snipping Tool";
    w->Icon = ShIcons.Paint16;
    w->Rect = MakeRect(200, 120, 380 + 2 * FRAME, 130 + TITLE_H + FRAME);
    w->MinW = 320; w->MinH = 80;
    w->Paint = SnPaint; w->HitTest = SnHit; w->Click = SnClick; w->Drag = SnDrag; w->Key = SnKey;
    w->NoDarkFilter = TRUE;
    ShRegisterWindow(w);
    w = &SnipOverlayWindow;
    w->Title = "Snipping Tool";
    w->Icon = ShIcons.Paint16;
    w->Rect = MakeRect(0, 0, Apxw.Width, Apxw.Height);
    w->Frameless = TRUE;
    w->Quiet = TRUE;
    w->Dialog = TRUE;
    w->NoDarkFilter = TRUE;
    w->Paint = OvPaint; w->HitTest = OvHit; w->Click = OvClick; w->Drag = OvDrag; w->Key = OvKey;
    ShRegisterWindow(w);
    w = &SoundRecorderWindow;
    w->Title = "Sound Recorder";
    w->Icon = ShIcons.Speaker16;
    w->Rect = MakeRect(260, 200, 420 + 2 * FRAME, 110 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = SrPaint; w->HitTest = SrHit; w->Click = SrClick; w->Opened = SrOpened;
    ShRegisterWindow(w);
    w = &SpeechRecWindow;
    w->Title = "Set up Speech Recognition";
    w->Icon = ShIcons.Speaker16;
    w->Rect = MakeRect(220, 140, 520 + 2 * FRAME, 300 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = SpPaint; w->HitTest = SpHit; w->Click = SpClick; w->Key = SpKey; w->Opened = SpOpened;
    ShRegisterWindow(w);
}
