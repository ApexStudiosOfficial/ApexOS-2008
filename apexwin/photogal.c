/*
 * photogal.c - Apex Photo Gallery (ApexOS 2008), like Vista's Windows Photo Gallery:
 *
 *   the toolbar      File, Fix, Info, Burn, Make a Movie, Open - on a dark blue strip
 *   the navigation   All Pictures and Videos, Pictures, Recently Imported, Tags, Date Taken (by year),
 *                    Ratings (one star and up ... five stars), Folders
 *   the gallery      thumbnails on white, grouped as you've filtered them; hover one for a bigger preview
 *   the Info pane    the picture's name, date, size, its rating (click the stars) and its tags
 *   the controls     a blue glass strip along the bottom: smaller and bigger thumbnails, previous, the big
 *                    Play Slide Show button, next, rotate, delete
 *
 * The pictures are your Pictures folder and the Sample Pictures. Ratings and tags are kept in gallery.ini in
 * your Pictures folder. Double-click a picture (or press Enter) to open it in the Picture Viewer; the slide
 * show fills the screen and moves on every four seconds (Esc stops it).
 */
#include "shell.h"

SHWINDOW PhotoGalleryWindow;

#define MAX_PICS   256
#define NAV_W      190
#define INFO_W     200
#define TOOL_H     32
#define CTRL_H     50

typedef struct {
    WCHAR Path[200];
    ULONG Year, Day;                 /* the file's date: its year, and yyyymmdd */
    ULONG Size;
    UCHAR Rating;                    /* 0 = not rated, 1..5 stars */
    CHAR Tags[40];
    BOOLEAN Sample, Recent;
    PSURFACE Thumb;
    BOOLEAN ThumbTried;
} PIC;

static PIC *Pics;
static ULONG PicCount;
static int Shown[MAX_PICS], ShownCount;
static int Sel = -1, Filter, Scroll;
static LONG ThumbSize = 120;
static BOOLEAN Slide;
static ULONGLONG SlideAt;
static int SlideIdx;
static PSURFACE SlidePic;
static int SlidePicIdx = -1;

enum { PG_NAV = EL_FIRST, PG_PIC = 100, PG_TOOL = 60, PG_STAR = 70, PG_SMALLER = 80, PG_BIGGER, PG_PREV, PG_SLIDE, PG_NEXT, PG_ROTL, PG_ROTR, PG_DELETE, PG_TAGS };

/* the navigation tree's rows: what each one shows */
enum { NF_ALL, NF_PICTURES, NF_RECENT, NF_TAGHDR, NF_NOTAG, NF_TAGGED, NF_DATEHDR, NF_YEAR0, NF_YEAR1, NF_YEAR2, NF_RATEHDR,
       NF_STAR1, NF_STAR2, NF_STAR3, NF_STAR4, NF_STAR5, NF_FOLDHDR, NF_MYPICS, NF_SAMPLES, NF_COUNT };
static ULONG Years[3];               /* the newest three years with pictures */

static PCSTR NavText(int i, PCHAR Buf)
{
    static PCSTR const fixed[NF_COUNT] = { "All Pictures and Videos", "Pictures", "Recently Imported", "Tags", "Not Tagged", "Tagged",
        "Date Taken", "", "", "", "Ratings", "1 star", "2 stars", "3 stars", "4 stars", "5 stars", "Folders", "Pictures", "Sample Pictures" };
    if (i >= NF_YEAR0 && i <= NF_YEAR2) { if (!Years[i - NF_YEAR0]) return NULL; _snprintf(Buf, 16, "%u", Years[i - NF_YEAR0]); return Buf; }
    return fixed[i];
}
static BOOLEAN NavHeader(int i) { return i == NF_TAGHDR || i == NF_DATEHDR || i == NF_RATEHDR || i == NF_FOLDHDR; }
static int NavIndent(int i) { return i == NF_ALL || NavHeader(i) ? 0 : i == NF_PICTURES || i == NF_RECENT ? 14 : 22; }

/* ------------------------------------------------------------ the collection */
static VOID GalleryIni(PWCHAR Out)
{
    Out[0] = 0;
    if (ShGetUserFolder(L"Pictures", Out, 260, FALSE)) ShJoinPath(Out, 260, Out, L"gallery.ini");
}

static VOID LoadMeta(VOID)
{
    WCHAR p[260];
    GalleryIni(p);
    PCHAR d; ULONG n;
    if (!p[0] || !NT_SUCCESS(IoReadWholeFile(p, (PVOID *)&d, &n))) return;
    ULONG i = 0;
    while (i < n) {                                    /* name|rating|tags */
        CHAR line[300]; ULONG k = 0;
        while (i < n && d[i] != '\n' && d[i] != '\r') { if (k < sizeof(line) - 1) line[k++] = d[i]; i++; }
        line[k] = 0;
        while (i < n && (d[i] == '\n' || d[i] == '\r')) i++;
        PCHAR bar = strchr(line, '|');
        if (!bar) continue;
        *bar = 0;
        for (ULONG j = 0; j < PicCount; j++) {
            CHAR leaf[128];
            _snprintf(leaf, sizeof(leaf), "%S", ShLeafName(Pics[j].Path));
            if (_stricmp(leaf, line)) continue;
            Pics[j].Rating = (UCHAR)MIN(bar[1] - '0', 5);
            PCHAR t = strchr(bar + 1, '|');
            if (t) strncpy(Pics[j].Tags, t + 1, sizeof(Pics[j].Tags) - 1);
        }
    }
    ExFreePool(d);
}

static VOID SaveMeta(VOID)
{
    WCHAR p[260];
    GalleryIni(p);
    if (!p[0]) return;
    PCHAR b = ExAllocatePoolWithTag(NonPagedPool, PicCount * 200 + 16, 'laGP');
    if (!b) return;
    ULONG n = 0;
    for (ULONG j = 0; j < PicCount; j++)
        if (Pics[j].Rating || Pics[j].Tags[0]) n += (ULONG)_snprintf(b + n, 200, "%S|%u|%s\r\n", ShLeafName(Pics[j].Path), Pics[j].Rating, Pics[j].Tags);
    IoWriteWholeFile(p, b, n);
    ExFreePool(b);
}

static VOID AddFolder(PCWSTR Dir, BOOLEAN Sample)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'laGP');
    BOOLEAN restart = TRUE;
    ULONG got;
    TIME_FIELDS now = { 0 };
    HalQueryRealTimeClock(&now);
    ULONG today = now.Year * 10000u + now.Month * 100u + now.Day;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, TRUE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        WCHAR name[128];
        ULONG n = MIN(d->FileNameLength / 2, 127u);
        memcpy(name, d->FileName, n * 2);
        name[n] = 0;
        if ((d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !ShIsPictureFileName(name) || PicCount >= MAX_PICS) continue;
        PIC *p = &Pics[PicCount++];
        RtlZeroMemory(p, sizeof(*p));
        ShJoinPath(p->Path, ARRAYSIZE(p->Path), Dir, name);
        TIME_FIELDS t = { 0 };
        RtlTimeToTimeFields(&d->LastWriteTime, &t);
        p->Year = t.Year >= 1990 ? t.Year : now.Year;
        p->Day = p->Year * 10000u + t.Month * 100u + t.Day;
        p->Recent = !Sample && today - p->Day < 100;      /* this month or last */
        p->Size = (ULONG)d->EndOfFile.QuadPart;
        p->Sample = Sample;
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

static VOID FreeAll(VOID)
{
    for (ULONG i = 0; i < PicCount; i++) if (Pics[i].Thumb) GdiFreeSurface(Pics[i].Thumb);
    PicCount = 0;
    if (SlidePic) { GdiFreeSurface(SlidePic); SlidePic = NULL; }
    SlidePicIdx = -1;
}

static BOOLEAN Matches(const PIC *p)
{
    switch (Filter) {
    case NF_PICTURES: case NF_ALL: return TRUE;
    case NF_RECENT: return p->Recent;
    case NF_NOTAG: return !p->Tags[0];
    case NF_TAGGED: case NF_TAGHDR: return p->Tags[0] != 0;
    case NF_YEAR0: case NF_YEAR1: case NF_YEAR2: return p->Year == Years[Filter - NF_YEAR0];
    case NF_DATEHDR: return TRUE;
    case NF_RATEHDR: return p->Rating > 0;
    case NF_MYPICS: return !p->Sample;
    case NF_SAMPLES: return p->Sample;
    case NF_FOLDHDR: return TRUE;
    }
    if (Filter >= NF_STAR1 && Filter <= NF_STAR5) return p->Rating >= Filter - NF_STAR1 + 1;
    return TRUE;
}

static VOID Refilter(VOID)
{
    ShownCount = 0;
    for (ULONG i = 0; i < PicCount && ShownCount < MAX_PICS; i++) if (Matches(&Pics[i])) Shown[ShownCount++] = (int)i;
    if (Sel >= ShownCount) Sel = ShownCount - 1;
    Scroll = 0;
}

static VOID Load(VOID)
{
    if (!Pics) Pics = ExAllocatePoolWithTag(NonPagedPool, sizeof(PIC) * MAX_PICS, 'laGP');
    if (!Pics) return;
    FreeAll();
    WCHAR p[260];
    if (ShGetUserFolder(L"Pictures", p, ARRAYSIZE(p), FALSE)) AddFolder(p, FALSE);
    AddFolder(L"\\SystemRoot\\MEDIA\\PICTURES", TRUE);
    LoadMeta();
    RtlZeroMemory(Years, sizeof(Years));
    for (ULONG i = 0; i < PicCount; i++) {                 /* the three newest years */
        ULONG y = Pics[i].Year;
        if (y == Years[0] || y == Years[1] || y == Years[2]) continue;
        if (y > Years[0]) { Years[2] = Years[1]; Years[1] = Years[0]; Years[0] = y; }
        else if (y > Years[1]) { Years[2] = Years[1]; Years[1] = y; }
        else if (y > Years[2]) Years[2] = y;
    }
    Refilter();
}

/* ------------------------------------------------------------ layout */
static RECT Gallery(RECT c) { return (RECT){ c.left + NAV_W, c.top + TOOL_H, c.right - INFO_W, c.bottom - CTRL_H }; }
static RECT NavRow(RECT c, int i) { return MakeRect(c.left + 8, c.top + TOOL_H + 10 + i * 20 + (i > NF_RECENT ? 6 : 0) + (i > NF_TAGGED ? 6 : 0) + (i > NF_YEAR2 ? 6 : 0) + (i > NF_STAR5 ? 6 : 0), NAV_W - 16, 19); }
static int Cols(RECT g) { return (int)MAX(1, (g.right - g.left - 16) / (ThumbSize + 24)); }
static RECT Cell(RECT c, int k)
{
    RECT g = Gallery(c);
    int cols = Cols(g);
    LONG cw = (g.right - g.left - 16) / cols, ch = ThumbSize + 28;
    return MakeRect(g.left + 8 + (k % cols) * cw, g.top + 34 + (k / cols) * ch - Scroll, cw - 6, ch - 6);
}
static RECT ToolRect(RECT c, int i)
{
    static const LONG w[6] = { 50, 44, 46, 50, 104, 56 };
    LONG x = c.left + 8;
    for (int k = 0; k < i; k++) x += w[k];
    return MakeRect(x, c.top + 4, w[i] - 4, TOOL_H - 8);
}
static RECT CtrlRect(RECT c, int id)
{
    LONG cx = (c.left + c.right) / 2, cy = c.bottom - CTRL_H / 2;
    switch (id) {
    case PG_SMALLER: return MakeRect(c.left + 14, cy - 11, 22, 22);
    case PG_BIGGER: return MakeRect(c.left + 40, cy - 11, 22, 22);
    case PG_PREV: return MakeRect(cx - 58, cy - 13, 26, 26);
    case PG_SLIDE: return MakeRect(cx - 20, cy - 20, 40, 40);
    case PG_NEXT: return MakeRect(cx + 32, cy - 13, 26, 26);
    case PG_ROTL: return MakeRect(cx + 90, cy - 11, 22, 22);
    case PG_ROTR: return MakeRect(cx + 116, cy - 11, 22, 22);
    case PG_DELETE: return MakeRect(cx + 160, cy - 11, 22, 22);
    }
    return MakeRect(0, 0, 0, 0);
}
static RECT StarRect(RECT c, int k) { return MakeRect(c.right - INFO_W + 16 + k * 18, c.top + TOOL_H + 236, 16, 16); }
static RECT TagsRect(RECT c) { return MakeRect(c.right - INFO_W + 16, c.top + TOOL_H + 290, INFO_W - 32, 20); }

/* ------------------------------------------------------------ painting */
static VOID Star(PSURFACE s, RECT r, BOOLEAN On)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    ULONG c = On ? RGB(250, 190, 30) : RGB(200, 206, 214);
    for (LONG k = 0; k < 6; k++) GdiFillRect(s, MakeRect(cx - k / 2, cy - 7 + k, k + 1, 1), c);
    GdiFillRect(s, MakeRect(cx - 7, cy - 2, 15, 3), c);
    for (LONG k = 0; k < 6; k++) { GdiFillRect(s, MakeRect(cx - 5 + k / 3, cy + 1 + k, 4, 1), c); GdiFillRect(s, MakeRect(cx + 2 - k / 3, cy + 1 + k, 4, 1), c); }
    GdiFillRect(s, MakeRect(cx - 4, cy + 1, 9, 3), c);
}

static VOID CtrlGlyph(PSURFACE s, RECT r, int id)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    ULONG c = RGB(255, 255, 255);
    switch (id) {
    case PG_PREV: case PG_NEXT:
        for (LONG k = 0; k < 6; k++) GdiFillRect(s, MakeRect(id == PG_NEXT ? cx - 3 + k : cx + 3 - k, cy - 6 + k, 1, 12 - 2 * k), c);
        break;
    case PG_SLIDE: {
        RECT f = MakeRect(cx - 9, cy - 7, 18, 13);
        GdiRoundFrame(s, f, 1, c);
        for (LONG k = 0; k < 4; k++) GdiFillRect(s, MakeRect(cx - 2 + k, cy - 4 + k, 1, 7 - 2 * k), c);
        GdiFillRect(s, MakeRect(cx - 4, cy + 7, 8, 2), c);
        break;
    }
    case PG_SMALLER: case PG_BIGGER:
        GdiRoundFrame(s, MakeRect(cx - 6, cy - 6, 10, 10), 5, c);
        GdiLine(s, cx + 3, cy + 3, cx + 7, cy + 7, c);
        GdiFillRect(s, MakeRect(cx - 4, cy - 2, 6, 2), c);
        if (id == PG_BIGGER) GdiFillRect(s, MakeRect(cx - 2, cy - 4, 2, 6), c);
        break;
    case PG_ROTL: case PG_ROTR:
        GdiRoundFrame(s, MakeRect(cx - 6, cy - 6, 12, 12), 6, c);
        for (LONG k = 0; k < 4; k++) GdiFillRect(s, MakeRect(id == PG_ROTR ? cx + 3 - k : cx - 6 + k, cy - 8 + k, 2 * k + 1 > 7 ? 7 : 2 * k + 1, 1), c);
        break;
    case PG_DELETE:
        for (LONG d = -5; d <= 5; d++) { GdiFillRect(s, MakeRect(cx + d, cy + d, 2, 2), RGB(255, 120, 100)); GdiFillRect(s, MakeRect(cx + d, cy - d, 2, 2), RGB(255, 120, 100)); }
        break;
    }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!PicCount && Pics == NULL) Load();
    if (Slide) {                                           /* the slide show: the picture on black, filling the screen */
        GdiFillRect(s, c, RGB(0, 0, 0));
        if (ShownCount && SlidePic) {
            LONG sw = SlidePic->Width, sh = SlidePic->Height, cw = c.right - c.left, ch = c.bottom - c.top;
            LONG dw = cw, dh = sh * cw / MAX(sw, 1);
            if (dh > ch) { dh = ch; dw = sw * ch / MAX(sh, 1); }
            GdiStretchSurface(s, MakeRect(c.left + (cw - dw) / 2, c.top + (ch - dh) / 2, dw, dh), SlidePic, MakeRect(0, 0, sw, sh), 0);
        }
        return;
    }
    /* the toolbar: dark blue glass */
    RECT tb = MakeRect(c.left, c.top, c.right - c.left, TOOL_H);
    GdiGradientRect(s, tb, RGB(56, 96, 150), RGB(20, 48, 92));
    static PCSTR const tools[6] = { "File", "Fix", "Info", "Burn", "Make a Movie", "Open" };
    for (int i = 0; i < 6; i++) {
        RECT r = ToolRect(c, i);
        if (w->Hot == PG_TOOL + i) { GdiRoundRect(s, r, 3, ARGB(90, 255, 255, 255), ARGB(30, 255, 255, 255)); GdiRoundFrame(s, r, 3, ARGB(120, 255, 255, 255)); }
        FontDraw(s, Apxw.FontUi, r.left + 6, r.top + 16, tools[i], RGB(255, 255, 255));
    }
    /* the navigation */
    RECT nav = MakeRect(c.left, c.top + TOOL_H, NAV_W, c.bottom - c.top - TOOL_H - CTRL_H);
    GdiGradientRect(s, nav, RGB(240, 245, 252), RGB(222, 232, 246));
    GdiFillRect(s, MakeRect(nav.right - 1, nav.top, 1, nav.bottom - nav.top), RGB(180, 196, 220));
    for (int i = 0; i < NF_COUNT; i++) {
        CHAR b[16];
        PCSTR t = NavText(i, b);
        if (!t) continue;
        RECT r = NavRow(c, i);
        if (i == Filter) GdiRoundRect(s, r, 2, RGB(214, 234, 255), RGB(190, 220, 252));
        else if (w->Hot == PG_NAV + i) GdiFillRect(s, r, RGB(232, 243, 255));
        LONG x = r.left + 4 + NavIndent(i);
        if (i >= NF_STAR1 && i <= NF_STAR5) {
            for (int k = 0; k < 5; k++) Star(s, MakeRect(x + k * 14, r.top + 2, 14, 15), k <= i - NF_STAR1);
            continue;
        }
        PAPXIMAGE ic = i == NF_ALL || i == NF_PICTURES || i == NF_MYPICS || i == NF_SAMPLES ? ShIcons.FPictures16 : i == NF_FOLDHDR ? ShIcons.Folder16 : NULL;
        if (ic) { GdiDrawImageScaled(s, ic, MakeRect(x, r.top + 2, 16, 16), 255); x += 20; }
        FontDraw(s, NavHeader(i) || i == NF_ALL ? Apxw.FontUiBold : Apxw.FontUi, x, r.top + 14, t, RGB(20, 40, 70));
    }
    /* the gallery */
    RECT g = Gallery(c);
    GdiFillRect(s, g, RGB(255, 255, 255));
    CHAR head[64];
    { CHAR b[16]; _snprintf(head, sizeof(head), "%s", NavText(Filter, b) ? NavText(Filter, b) : ""); }
    FontDraw(s, Apxw.FontDisplay, g.left + 12, g.top + 26, head, RGB(0, 51, 153));
    CHAR cnt[32];
    _snprintf(cnt, sizeof(cnt), "%d item%s", ShownCount, ShownCount == 1 ? "" : "s");
    FontDraw(s, Apxw.FontUi, g.right - 12 - FontMeasure(Apxw.FontUi, cnt), g.top + 24, cnt, RGB(110, 120, 140));
    RECT old = s->Clip, cl, area = MakeRect(g.left, g.top + 32, g.right - g.left, g.bottom - g.top - 32);
    if (IntersectRect(&cl, &old, &area)) {
        GdiSetClip(s, &cl);
        for (int k = 0; k < ShownCount; k++) {
            RECT r = Cell(c, k);
            if (r.bottom < area.top || r.top > area.bottom) continue;
            PIC *p = &Pics[Shown[k]];
            BOOLEAN on = k == Sel, hot = w->Hot == PG_PIC + k;
            if (on || hot) { GdiRoundRect(s, r, 4, on ? RGB(220, 238, 255) : RGB(242, 248, 255), on ? RGB(196, 224, 252) : RGB(228, 240, 252)); GdiRoundFrame(s, r, 4, on ? RGB(120, 170, 230) : RGB(184, 214, 251)); }
            if (p->Thumb) {
                LONG tw = p->Thumb->Width, th = p->Thumb->Height, dw = tw, dh = th;
                if (dw > ThumbSize || dh > ThumbSize) { if (tw > th) { dw = ThumbSize; dh = th * ThumbSize / tw; } else { dh = ThumbSize; dw = tw * ThumbSize / th; } }
                RECT d = MakeRect(r.left + (r.right - r.left - dw) / 2, r.top + 4 + (ThumbSize - dh) / 2, dw, dh);
                GdiFillRect(s, MakeRect(d.left + 3, d.top + 3, dw, dh), ARGB(60, 0, 0, 0));
                GdiStretchSurface(s, d, p->Thumb, MakeRect(0, 0, tw, th), 0);
                GdiRoundFrame(s, InflateRectR(d, 1), 0, RGB(255, 255, 255));
            } else GdiFillRect(s, MakeRect(r.left + (r.right - r.left - ThumbSize) / 2, r.top + 4, ThumbSize, ThumbSize * 3 / 4), RGB(236, 240, 246));
            CHAR name[64];
            _snprintf(name, sizeof(name), "%S", ShLeafName(p->Path));
            FontDrawFit(s, Apxw.FontSmall, r.left + 4, r.bottom - 6, name, RGB(40, 40, 40), r.right - r.left - 8);
        }
        if (!ShownCount) FontDraw(s, Apxw.FontUi, g.left + 16, g.top + 60, "There are no pictures here. Put pictures in your Pictures folder to see them in the gallery.", RGB(110, 120, 140));
        GdiSetClip(s, &old);
    }
    /* the Info pane */
    RECT ip = MakeRect(c.right - INFO_W, c.top + TOOL_H, INFO_W, c.bottom - c.top - TOOL_H - CTRL_H);
    GdiGradientRect(s, ip, RGB(246, 249, 253), RGB(232, 240, 250));
    GdiFillRect(s, MakeRect(ip.left, ip.top, 1, ip.bottom - ip.top), RGB(180, 196, 220));
    FontDraw(s, Apxw.FontUiBold, ip.left + 16, ip.top + 22, "Info", RGB(20, 40, 70));
    if (Sel >= 0 && Sel < ShownCount) {
        PIC *p = &Pics[Shown[Sel]];
        if (p->Thumb) {
            LONG tw = p->Thumb->Width, th = p->Thumb->Height, mw = INFO_W - 32, dw = mw, dh = th * mw / MAX(tw, 1);
            if (dh > 120) { dh = 120; dw = tw * 120 / MAX(th, 1); }
            GdiStretchSurface(s, MakeRect(ip.left + 16 + (mw - dw) / 2, ip.top + 34, dw, dh), p->Thumb, MakeRect(0, 0, tw, th), 0);
        }
        CHAR t[96];
        _snprintf(t, sizeof(t), "%S", ShLeafName(p->Path));
        FontDrawFit(s, Apxw.FontUiBold, ip.left + 16, ip.top + 176, t, RGB(20, 20, 20), INFO_W - 32);
        _snprintf(t, sizeof(t), "%u/%u/%u", p->Day / 100 % 100, p->Day % 100, p->Day / 10000);
        FontDraw(s, Apxw.FontUi, ip.left + 16, ip.top + 194, t, RGB(80, 90, 110));
        _snprintf(t, sizeof(t), "%u KB", (p->Size + 1023) / 1024);
        FontDraw(s, Apxw.FontUi, ip.left + 16, ip.top + 212, t, RGB(80, 90, 110));
        for (int k = 0; k < 5; k++) Star(s, StarRect(c, k), k < p->Rating);
        FontDraw(s, Apxw.FontUiBold, ip.left + 16, ip.top + 280, "Tags", RGB(20, 40, 70));
        RECT tr = TagsRect(c);
        FontDrawFit(s, Apxw.FontUi, tr.left, tr.top + 28, p->Tags[0] ? p->Tags : "Add Tags", p->Tags[0] ? RGB(20, 20, 20) : (w->Hot == PG_TAGS ? RGB(51, 153, 255) : RGB(0, 102, 204)), tr.right - tr.left);
    } else FontDrawFit(s, Apxw.FontUi, ip.left + 16, ip.top + 46, "Pick a picture to see its details.", RGB(110, 120, 140), INFO_W - 32);
    /* the controls: blue glass */
    RECT cb = MakeRect(c.left, c.bottom - CTRL_H, c.right - c.left, CTRL_H);
    GdiGradientRect(s, cb, RGB(70, 120, 180), RGB(16, 46, 96));
    GdiFillRect(s, MakeRect(cb.left, cb.top, cb.right - cb.left, 1), RGB(140, 180, 230));
    static const int ids[] = { PG_SMALLER, PG_BIGGER, PG_PREV, PG_NEXT, PG_ROTL, PG_ROTR, PG_DELETE, PG_SLIDE };
    for (ULONG i = 0; i < ARRAYSIZE(ids); i++) {
        RECT r = CtrlRect(c, ids[i]);
        LONG rad = (r.right - r.left) / 2;
        BOOLEAN hot = w->Hot == ids[i], big = ids[i] == PG_SLIDE;
        if (big || hot) {
            GdiRoundRect(s, r, rad, big ? (hot ? RGB(120, 220, 255) : RGB(60, 170, 240)) : RGB(100, 150, 210), big ? (hot ? RGB(20, 110, 200) : RGB(10, 70, 150)) : RGB(40, 80, 140));
            GdiRoundRect(s, MakeRect(r.left + 3, r.top + 2, r.right - r.left - 6, (r.bottom - r.top) / 2), rad - 3, ARGB(130, 255, 255, 255), ARGB(10, 255, 255, 255));
            GdiRoundFrame(s, r, rad, RGB(20, 50, 100));
        }
        CtrlGlyph(s, r, ids[i]);
    }
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    if (Slide) return PG_SLIDE;
    RECT r;
    for (int i = 0; i < 6; i++) { r = ToolRect(c, i); if (PtInRect(&r, x, y)) return PG_TOOL + i; }
    for (int i = 0; i < NF_COUNT; i++) { CHAR b[16]; if (!NavText(i, b)) continue; r = NavRow(c, i); if (PtInRect(&r, x, y)) return PG_NAV + i; }
    static const int ids[] = { PG_SMALLER, PG_BIGGER, PG_PREV, PG_SLIDE, PG_NEXT, PG_ROTL, PG_ROTR, PG_DELETE };
    for (ULONG i = 0; i < ARRAYSIZE(ids); i++) { r = CtrlRect(c, ids[i]); if (PtInRect(&r, x, y)) return ids[i]; }
    if (Sel >= 0) {
        for (int k = 0; k < 5; k++) { r = StarRect(c, k); if (PtInRect(&r, x, y)) return PG_STAR + k; }
        r = TagsRect(c); if (PtInRect(&r, x, y)) return PG_TAGS;
    }
    RECT g = Gallery(c);
    if (PtInRect(&g, x, y) && y > g.top + 32)
        for (int k = 0; k < ShownCount; k++) { r = Cell(c, k); if (PtInRect(&r, x, y)) return PG_PIC + k; }
    return 0;
}

static VOID SlideLoad(VOID)
{
    if (!ShownCount) return;
    SlideIdx = (SlideIdx % ShownCount + ShownCount) % ShownCount;
    if (SlidePicIdx == Shown[SlideIdx] && SlidePic) return;
    if (SlidePic) { GdiFreeSurface(SlidePic); SlidePic = NULL; }
    SlidePic = ShPictureThumbnail(Pics[Shown[SlideIdx]].Path, 1600);
    SlidePicIdx = Shown[SlideIdx];
}

static VOID SlideShow(PSHWINDOW w, BOOLEAN On)
{
    if (On && !ShownCount) return;
    Slide = On;
    if (On) { SlideIdx = Sel >= 0 ? Sel : 0; SlideLoad(); SlideAt = KeQueryTickCount() + 4000; }
    ShSetFullScreen(w, On);
    ShInvalidateWindow(w);
}

static VOID OpenSel(VOID) { if (Sel >= 0 && Sel < ShownCount) PhotosOpenFile(Pics[Shown[Sel]].Path); }

static VOID TagsDone(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || Sel < 0 || Sel >= ShownCount) return;
    strncpy(Pics[Shown[Sel]].Tags, Text, sizeof(Pics[0].Tags) - 1);
    SaveMeta();
    ShInvalidateWindow(&PhotoGalleryWindow);
}

static VOID DeleteAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0 || Sel < 0 || Sel >= ShownCount) return;
    PIC *p = &Pics[Shown[Sel]];
    if (NT_SUCCESS(ZwDeleteFile(p->Path))) Load();
    ShInvalidateWindow(&PhotoGalleryWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (Slide) { SlideShow(w, FALSE); return; }
    if (id >= PG_NAV && id < PG_NAV + NF_COUNT) { Filter = id - PG_NAV; Sel = -1; Refilter(); }
    else if (id >= PG_PIC && id < PG_PIC + ShownCount) { Sel = id - PG_PIC; if (Dbl) OpenSel(); }
    else if (id >= PG_STAR && id < PG_STAR + 5 && Sel >= 0) {
        PIC *p = &Pics[Shown[Sel]];
        p->Rating = (UCHAR)(p->Rating == id - PG_STAR + 1 ? 0 : id - PG_STAR + 1);
        SaveMeta();
    }
    else if (id == PG_TAGS && Sel >= 0) ShInputBox(w, "Add Tags", "Tags for this picture (for example: Family, Holiday):", Pics[Shown[Sel]].Tags, "OK", NULL, FALSE, TagsDone, NULL);
    else if (id == PG_SMALLER) ThumbSize = MAX(64, ThumbSize - 24);
    else if (id == PG_BIGGER) ThumbSize = MIN(200, ThumbSize + 24);
    else if (id == PG_PREV && ShownCount) Sel = Sel <= 0 ? ShownCount - 1 : Sel - 1;
    else if (id == PG_NEXT && ShownCount) Sel = (Sel + 1) % ShownCount;
    else if (id == PG_SLIDE) { SlideShow(w, TRUE); return; }
    else if ((id == PG_ROTL || id == PG_ROTR || id == PG_TOOL + 1) && Sel >= 0) OpenSel();     /* Fix: in the Picture Viewer */
    else if (id == PG_DELETE && Sel >= 0) {
        static PCSTR const yn[2] = { "Yes", "No" };
        if (Pics[Shown[Sel]].Sample) { ShDing(); return; }
        ShMessageBox(w, "Delete File", "Are you sure you want to delete this picture?", MB_ICON_WARNING, yn, 2, 0, 1, DeleteAnswer, NULL);
    }
    else if (id == PG_TOOL) {                          /* File */
        static const SH_MENU_ITEM m[] = { { "Open", 1, .Bold = TRUE }, { "Refresh", 2 }, { NULL, 0 }, { "Exit", 3 } };
        RECT r = ToolRect(ShClientRect(w), 0);
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom + 2);
        return;
    }
    else if (id == PG_TOOL + 2) { if (Sel < 0 && ShownCount) Sel = 0; }
    else if (id == PG_TOOL + 3 && Sel >= 0) { PCWSTR p[1] = { Pics[Shown[Sel]].Path }; CdSendFiles(p, 1); }
    else if (id == PG_TOOL + 4) ShLaunch("moviemk.exe");
    else if (id == PG_TOOL + 5) OpenSel();
    ShInvalidateWindow(w);
}

static VOID MenuCmd(PSHWINDOW w, int Cmd)
{
    if (Cmd == 1) OpenSel();
    else if (Cmd == 2) Load();
    else if (Cmd == 3) ShCloseWindow(w);
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (Slide) {
        if (k->Code == 0x01 && !k->E0) SlideShow(w, FALSE);
        else if (k->E0 && (k->Code == 0x4D || k->Code == 0x4B)) { SlideIdx += k->Code == 0x4D ? 1 : -1; SlideLoad(); SlideAt = KeQueryTickCount() + 4000; ShInvalidateWindow(w); }
        return;
    }
    RECT c = ShClientRect(w);
    int cols = Cols(Gallery(c));
    if (k->E0 && ShownCount && (k->Code == 0x4B || k->Code == 0x4D || k->Code == 0x48 || k->Code == 0x50)) {
        int d = k->Code == 0x4B ? -1 : k->Code == 0x4D ? 1 : k->Code == 0x48 ? -cols : cols;
        Sel = Sel < 0 ? 0 : CLAMP(Sel + d, 0, ShownCount - 1);
    }
    else if (k->Code == 0x1C) OpenSel();
    else if (k->Code == 0x3F && !k->E0) { SlideShow(w, TRUE); return; }       /* F11 is taken: F5, like the viewer */
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
    ShInvalidateWindow(w);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    RECT c = ShClientRect(w), g = Gallery(c);
    int rows = (ShownCount + Cols(g) - 1) / Cols(g);
    LONG maxs = MAX(0, rows * (ThumbSize + 28) + 40 - (g.bottom - g.top));
    Scroll = CLAMP(Scroll - Delta / 120 * 60, 0, maxs);
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    if (Slide) {
        if (KeQueryTickCount() >= SlideAt) { SlideIdx++; SlideLoad(); SlideAt = KeQueryTickCount() + 4000; ShInvalidateWindow(w); }
        return;
    }
    for (int k = 0; k < ShownCount; k++) {               /* one thumbnail a pass, the ones on screen first */
        PIC *p = &Pics[Shown[k]];
        if (p->ThumbTried) continue;
        p->ThumbTried = TRUE;
        p->Thumb = ShPictureThumbnail(p->Path, 200);
        ShInvalidateWindow(w);
        return;
    }
}

static VOID Opened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); Filter = NF_ALL; Sel = -1; Load(); }
static BOOLEAN QueryClose(PSHWINDOW w) { if (Slide) SlideShow(w, FALSE); FreeAll(); if (Pics) Refilter(); return TRUE; }

VOID PhotoGalleryInitialize(VOID)
{
    SHWINDOW *w = &PhotoGalleryWindow;
    w->Title = "Apex Photo Gallery";
    w->Icon = ShIcons.Photos16 ? ShIcons.Photos16 : ShIcons.Picture16;
    w->Rect = MakeRect(60, 40, 860 + 2 * FRAME, 560 + TITLE_H + FRAME);
    w->MinW = 640;
    w->MinH = 420;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Wheel = Wheel;
    w->Tick = Tick;
    w->Opened = Opened;
    w->QueryClose = QueryClose;
    w->MenuCommand = MenuCmd;
    w->NoDarkFilter = TRUE;
    ShRegisterWindow(w);
}
