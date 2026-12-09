/*
 * moviemk.c - Apex Movie Maker and Apex DVD Maker (ApexOS 2008), after Vista's.
 *
 * Movie Maker: your pictures (Pictures and the Sample Pictures) in the collection at the top left; the
 *   preview monitor at the right plays the movie; the storyboard along the bottom is the movie, a picture
 *   every four seconds, each fading into the next with a slow zoom. AutoMovie puts every picture on the
 *   storyboard; double-click (or Enter) adds the one picked; Delete takes one off. The title is shown over the
 *   first picture. Publish Movie writes it to Videos as an AVI (Motion JPEG, 640 x 480) that Media Center and
 *   other players open.
 *
 * DVD Maker: the same storyboard, a DVD menu to look at (the title over the first picture, Play and Scenes),
 *   and Burn: the movie goes into the CD Burning folder and the CD Writing Wizard writes the disc.
 */
#include "shell.h"
#include "fp_codec.h"

SHWINDOW MovieMakerWindow, DvdMakerWindow;

#define MAX_ITEMS 64
#define SLIDE_MS  4000
#define FADE_MS   800
#define OUT_W     640
#define OUT_H     480
#define OUT_FPS   10

typedef struct { WCHAR Path[200]; PSURFACE Thumb; BOOLEAN Tried; } ITEM;
static ITEM *Items;
static ULONG ItemCount;
static int Board[MAX_ITEMS], BoardN;
static int MmSel = -1, BdSel = -1;
static CHAR MovieTitle[64] = "My Movie";
static BOOLEAN Playing;
static ULONGLONG PlayStart;
static PSURFACE PrevA, PrevB;              /* the preview's two pictures at the monitor's size */
static int PrevAIdx = -1, PrevBIdx = -1;
/* publishing */
static volatile BOOLEAN Busy;
static volatile LONG Done, Total;
static CHAR Result[200];
static BOOLEAN ForDvd;

enum { MM_TASK = EL_FIRST, MM_ITEM = 40, MM_BOARD = 120, MM_PLAY = 200, MM_TITLE, MM_BURN, MM_BACK };

/* ------------------------------------------------------------ the collection */
static VOID AddFolder(PCWSTR Dir)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'kMvM');
    BOOLEAN first = TRUE;
    ULONG got;
    while (buf && ItemCount < MAX_ITEMS && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, TRUE, first, &got))) {
        first = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        WCHAR name[128];
        ULONG n = MIN(d->FileNameLength / 2, 127u);
        memcpy(name, d->FileName, n * 2);
        name[n] = 0;
        if ((d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !ShIsPictureFileName(name)) continue;
        ITEM *it = &Items[ItemCount++];
        RtlZeroMemory(it, sizeof(*it));
        ShJoinPath(it->Path, ARRAYSIZE(it->Path), Dir, name);
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

static VOID LoadItems(VOID)
{
    if (!Items) Items = ExAllocatePoolWithTag(NonPagedPool, sizeof(ITEM) * MAX_ITEMS, 'kMvM');
    if (!Items || ItemCount) return;
    WCHAR p[260];
    if (ShGetUserFolder(L"Pictures", p, ARRAYSIZE(p), FALSE)) AddFolder(p);
    AddFolder(L"\\SystemRoot\\MEDIA\\PICTURES");
}

/* ------------------------------------------------------------ a frame of the movie */
/* the picture fitted into W x H on black, zoomed in by Zoom/1000 about its middle */
static VOID Fit(PSURFACE Dst, PSURFACE Pic, LONG Zoom)
{
    GdiFillRect(Dst, MakeRect(0, 0, Dst->Width, Dst->Height), RGB(0, 0, 0));
    if (!Pic) return;
    LONG pw = Pic->Width, ph = Pic->Height, dw = Dst->Width, dh = ph * Dst->Width / MAX(pw, 1);
    if (dh > Dst->Height) { dh = Dst->Height; dw = pw * Dst->Height / MAX(ph, 1); }
    LONG sw = pw * 1000 / Zoom, sh = ph * 1000 / Zoom;
    RECT full = { 0, 0, Dst->Width, Dst->Height };
    RECT old = Dst->Clip;
    GdiSetClip(Dst, &full);
    GdiStretchSurface(Dst, MakeRect((Dst->Width - dw) / 2, (Dst->Height - dh) / 2, dw, dh), Pic, MakeRect((pw - sw) / 2, (ph - sh) / 2, sw, sh), 0);
    GdiSetClip(Dst, &old);
}

static VOID TitleOver(PSURFACE Dst, ULONG Alpha)
{
    if (!MovieTitle[0] || !Alpha) return;
    LONG tw = FontMeasure(Apxw.FontDisplay, MovieTitle), x = Dst->Width / 2 - tw / 2, y = Dst->Height * 3 / 4;
    RECT full = { 0, 0, Dst->Width, Dst->Height }, old = Dst->Clip;
    GdiSetClip(Dst, &full);
    GdiFillRect(Dst, MakeRect(0, y - 34, Dst->Width, 50), ARGB(Alpha / 2, 0, 0, 0));
    FontDrawGlow(Dst, Apxw.FontDisplay, x, y, MovieTitle, ARGB(Alpha, 255, 255, 255), ARGB(Alpha / 2, 0, 40, 100));
    GdiSetClip(Dst, &old);
}

/* frame at T ms: A and B are the slide's picture and the next one's, at the frame's size or bigger */
static VOID RenderAt(PSURFACE Out, PSURFACE Scratch, LONG T, PSURFACE A, PSURFACE B)
{
    LONG k = T / SLIDE_MS, local = T % SLIDE_MS;
    LONG zoomA = 1000 + local * 80 / SLIDE_MS;
    Fit(Out, A, zoomA);
    if (local > SLIDE_MS - FADE_MS && B && k + 1 < BoardN) {
        Fit(Scratch, B, 1000 + (local - (SLIDE_MS - FADE_MS)) * 80 / SLIDE_MS);
        GdiCrossfade(Out, Out, Scratch, (ULONG)((local - (SLIDE_MS - FADE_MS)) * 256 / FADE_MS));
    }
    if (k == 0) TitleOver(Out, (ULONG)(local < 400 ? local * 255 / 400 : local > 3000 ? MAX(0, (3600 - local) * 255 / 600) : 255));
}

/* ------------------------------------------------------------ publishing (an AVI of JPEG pictures and silence) */
typedef struct { PUCHAR B; ULONG N, Cap; } BYTES;
static BOOLEAN Need(BYTES *b, ULONG More)
{
    if (b->N + More <= b->Cap) return TRUE;
    ULONG cap = MAX(b->Cap * 2, b->N + More + 4096);
    PUCHAR n = ExAllocatePoolWithTag(NonPagedPool, cap, 'kMvM');
    if (!n) return FALSE;
    if (b->B) { memcpy(n, b->B, b->N); ExFreePool(b->B); }
    b->B = n; b->Cap = cap;
    return TRUE;
}
static VOID P32(BYTES *b, ULONG v) { if (Need(b, 4)) { b->B[b->N++] = (UCHAR)v; b->B[b->N++] = (UCHAR)(v >> 8); b->B[b->N++] = (UCHAR)(v >> 16); b->B[b->N++] = (UCHAR)(v >> 24); } }
static VOID P16(BYTES *b, USHORT v) { if (Need(b, 2)) { b->B[b->N++] = (UCHAR)v; b->B[b->N++] = (UCHAR)(v >> 8); } }
static VOID P4(BYTES *b, PCSTR s) { if (Need(b, 4)) { memcpy(b->B + b->N, s, 4); b->N += 4; } }
static VOID Set32(BYTES *b, ULONG At, ULONG v) { b->B[At] = (UCHAR)v; b->B[At + 1] = (UCHAR)(v >> 8); b->B[At + 2] = (UCHAR)(v >> 16); b->B[At + 3] = (UCHAR)(v >> 24); }

static VOID Headers(BYTES *h, ULONG Frames, ULONG Samples, ULONG MoviBytes, ULONG IdxBytes, ULONG MaxChunk)
{
    h->N = 0;
    P4(h, "RIFF"); ULONG riffLen = h->N; P32(h, 0); P4(h, "AVI ");
    P4(h, "LIST"); ULONG hdrlLen = h->N; P32(h, 0); P4(h, "hdrl");
    P4(h, "avih"); P32(h, 56);
    P32(h, 1000000 / OUT_FPS); P32(h, MaxChunk * OUT_FPS + 176400); P32(h, 0); P32(h, 0x10 | 0x100);
    P32(h, Frames); P32(h, 0); P32(h, 2); P32(h, MaxChunk + 8);
    P32(h, OUT_W); P32(h, OUT_H); P32(h, 0); P32(h, 0); P32(h, 0); P32(h, 0);
    P4(h, "LIST"); ULONG v = h->N; P32(h, 0); P4(h, "strl");
    P4(h, "strh"); P32(h, 56);
    P4(h, "vids"); P4(h, "MJPG"); P32(h, 0); P16(h, 0); P16(h, 0); P32(h, 0);
    P32(h, 1); P32(h, OUT_FPS); P32(h, 0); P32(h, Frames); P32(h, MaxChunk); P32(h, 0xFFFFFFFF); P32(h, 0);
    P16(h, 0); P16(h, 0); P16(h, OUT_W); P16(h, OUT_H);
    P4(h, "strf"); P32(h, 40);
    P32(h, 40); P32(h, OUT_W); P32(h, OUT_H); P16(h, 1); P16(h, 24); P4(h, "MJPG"); P32(h, OUT_W * OUT_H * 3); P32(h, 0); P32(h, 0); P32(h, 0); P32(h, 0);
    Set32(h, v, h->N - v - 4);
    P4(h, "LIST"); ULONG a = h->N; P32(h, 0); P4(h, "strl");
    P4(h, "strh"); P32(h, 56);
    P4(h, "auds"); P32(h, 0); P32(h, 0); P16(h, 0); P16(h, 0); P32(h, 0);
    P32(h, 1); P32(h, 44100); P32(h, 0); P32(h, Samples); P32(h, 44100 / OUT_FPS * 4 + 16); P32(h, 0xFFFFFFFF); P32(h, 4);
    P16(h, 0); P16(h, 0); P16(h, 0); P16(h, 0);
    P4(h, "strf"); P32(h, 18);
    P16(h, 1); P16(h, 2); P32(h, 44100); P32(h, 176400); P16(h, 4); P16(h, 16); P16(h, 0);
    Set32(h, a, h->N - a - 4);
    Set32(h, hdrlLen, h->N - hdrlLen - 4);
    ULONG pad = 2048 - 12 - h->N - 8;
    P4(h, "JUNK"); P32(h, pad);
    if (Need(h, pad)) { memset(h->B + h->N, 0, pad); h->N += pad; }
    P4(h, "LIST"); P32(h, MoviBytes + 4); P4(h, "movi");
    Set32(h, riffLen, 2048 + MoviBytes + 8 + IdxBytes - 8);
}

static NTSTATUS Put(HANDLE f, PVOID d, ULONG n, PLARGE_INTEGER At)
{
    ULONG put = 0;
    NTSTATUS st = ZwWriteFile(f, d, n, At, &put);
    if (NT_SUCCESS(st) && put != n) st = STATUS_DISK_FULL;
    At->QuadPart += n;
    return st;
}

static WCHAR OutPath[260];
static VOID WebPublish(PVOID Ctx)                 /* "Web": the large stack, for the JPEG encoder */
{
    UNREFERENCED_PARAMETER(Ctx);
    ShFpuEnable();
    BYTES hdr = { 0 }, idx = { 0 };
    PSURFACE s = GdiCreateSurface(OUT_W, OUT_H), scratch = GdiCreateSurface(OUT_W, OUT_H), A = NULL, B = NULL;
    PULONG px = ExAllocatePoolWithTag(NonPagedPool, OUT_W * OUT_H * 4, 'kMvM');
    ULONG spf = 44100 / OUT_FPS;
    PSHORT pcm = ExAllocatePoolWithTag(NonPagedPool, spf * 4, 'kMvM');
    HANDLE f = NULL;
    int ai = -1;
    NTSTATUS st = STATUS_NO_MEMORY;
    if (!s || !scratch || !px || !pcm) goto done;
    RtlZeroMemory(pcm, spf * 4);
    st = ZwCreateFile(&f, OutPath, FILE_OVERWRITE_IF, FILE_NON_DIRECTORY_FILE, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (!NT_SUCCESS(st)) { f = NULL; goto done; }
    Headers(&hdr, 0, 0, 0, 0, 0);
    LARGE_INTEGER at = { .QuadPart = 0 };
    st = Put(f, hdr.B, hdr.N, &at);
    ULONG movi = 4, maxChunk = 0, samples = 0;
    for (LONG k = 0; k < Total && NT_SUCCESS(st); k++) {
        LONG t = k * 1000 / OUT_FPS, slide = t / SLIDE_MS;
        if (slide != ai) {                                     /* load this slide's picture and the next one's */
            if (A) GdiFreeSurface(A);
            A = B; B = NULL;
            if (!A) A = ShPictureThumbnail(Items[Board[slide]].Path, 800);
            if (slide + 1 < BoardN) B = ShPictureThumbnail(Items[Board[slide + 1]].Path, 800);
            ai = slide;
            ShFpuEnable();
        }
        RenderAt(s, scratch, t, A, B);
        for (LONG y = 0; y < OUT_H; y++) memcpy(px + y * OUT_W, s->Bits + y * s->Stride, OUT_W * 4);
        int len = 0;
        unsigned char *jpg = ApxEncodeJpg((const unsigned int *)px, OUT_W, OUT_H, 85, &len);
        if (!jpg) { st = STATUS_NO_MEMORY; break; }
        UCHAR head[8] = { '0', '0', 'd', 'c' };
        *(PULONG)(head + 4) = (ULONG)len;
        P4(&idx, "00dc"); P32(&idx, 0x10); P32(&idx, movi); P32(&idx, (ULONG)len);
        st = Put(f, head, 8, &at);
        if (NT_SUCCESS(st)) st = Put(f, jpg, (ULONG)len, &at);
        static UCHAR zero[2];
        if (NT_SUCCESS(st) && (len & 1)) st = Put(f, zero, 1, &at);
        movi += 8 + (((ULONG)len + 1) & ~1u);
        maxChunk = MAX(maxChunk, (ULONG)len);
        ShCodecFree(jpg);
        UCHAR ah[8] = { '0', '1', 'w', 'b' };
        *(PULONG)(ah + 4) = spf * 4;
        P4(&idx, "01wb"); P32(&idx, 0x10); P32(&idx, movi); P32(&idx, spf * 4);
        if (NT_SUCCESS(st)) st = Put(f, ah, 8, &at);
        if (NT_SUCCESS(st)) st = Put(f, pcm, spf * 4, &at);
        movi += 8 + spf * 4;
        samples += spf;
        Done = k + 1;
    }
    if (NT_SUCCESS(st)) {
        UCHAR ih[8] = { 'i', 'd', 'x', '1' };
        *(PULONG)(ih + 4) = idx.N;
        st = Put(f, ih, 8, &at);
        if (NT_SUCCESS(st) && idx.N) st = Put(f, idx.B, idx.N, &at);
        Headers(&hdr, (ULONG)Done, samples, movi - 4, idx.N + 8, maxChunk);
        LARGE_INTEGER z = { .QuadPart = 0 };
        if (NT_SUCCESS(st)) st = Put(f, hdr.B, hdr.N, &z);
    }
done:
    if (f) ZwClose(f);
    if (NT_SUCCESS(st)) _snprintf(Result, sizeof(Result), ForDvd ? "The movie is ready for the disc. The CD Writing Wizard will write it." : "Your movie was published to %S.", OutPath);
    else { _snprintf(Result, sizeof(Result), st == STATUS_DISK_FULL ? "The disk is full." : "The movie couldn't be written (error %08lx).", st); if (f) ZwDeleteFile(OutPath); }
    if (s) GdiFreeSurface(s);
    if (scratch) GdiFreeSurface(scratch);
    if (A) GdiFreeSurface(A);
    if (B) GdiFreeSurface(B);
    if (px) ExFreePool(px);
    if (pcm) ExFreePool(pcm);
    if (hdr.B) ExFreePool(hdr.B);
    if (idx.B) ExFreePool(idx.B);
    if (NT_SUCCESS(st) && ForDvd) ShNotifyAction("Apex DVD Maker", "Your movie is waiting to be burned. Click here to write the disc.", "cdburn.exe");
    else if (NT_SUCCESS(st)) ShNotify("Apex Movie Maker", "Your movie has been published to Videos.");
    Busy = FALSE;
    ShInvalidateWindow(ForDvd ? &DvdMakerWindow : &MovieMakerWindow);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID Publish(BOOLEAN Dvd)
{
    if (Busy) return;
    if (!BoardN) { strcpy(Result, "Put some pictures on the storyboard first (AutoMovie adds them all)."); return; }
    CHAR name[80];
    _snprintf(name, sizeof(name), "%s.avi", MovieTitle[0] ? MovieTitle : "My Movie");
    WCHAR wn[80];
    ULONG k = 0;
    for (PCSTR p = name; *p && k < 79; p++) if (!strchr("\\/:*?\"<>|", *p)) wn[k++] = (WCHAR)(UCHAR)*p;
    wn[k] = 0;
    if (!ShGetUserFolder(Dvd ? L"CD Burning" : L"Videos", OutPath, ARRAYSIZE(OutPath), TRUE)) { strcpy(Result, "There's nowhere to save the movie (on the ApexOS disc, nothing is kept)."); return; }
    ShJoinPath(OutPath, ARRAYSIZE(OutPath), OutPath, wn);
    ForDvd = Dvd;
    Total = BoardN * SLIDE_MS / 1000 * OUT_FPS;
    Done = 0;
    Busy = TRUE;
    strcpy(Result, "Publishing the movie...");
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, WebPublish, NULL, 8, "WebMoviePublish"))) Busy = FALSE;
}

/* ------------------------------------------------------------ layout */
#define TASK_W 180
#define BOARD_H 110
static RECT Collection(RECT c) { return (RECT){ c.left + TASK_W, c.top, c.left + TASK_W + (c.right - c.left - TASK_W) * 55 / 100, c.bottom - BOARD_H }; }
static RECT Monitor(RECT c) { RECT col = Collection(c); LONG w = c.right - col.right - 24, h = w * 3 / 4; return MakeRect(col.right + 12, c.top + 12, w, MIN(h, c.bottom - BOARD_H - c.top - 70)); }
static RECT PlayBtn(RECT c) { RECT m = Monitor(c); return MakeRect((m.left + m.right) / 2 - 18, m.bottom + 10, 36, 36); }
static RECT ItemRect(RECT c, int i) { RECT col = Collection(c); int cols = (int)MAX(1, (col.right - col.left - 16) / 96); return MakeRect(col.left + 10 + (i % cols) * 96, col.top + 36 + (i / cols) * 92, 88, 86); }
static RECT BoardRect(RECT c, int i) { return MakeRect(c.left + TASK_W + 12 + i * 92, c.bottom - BOARD_H + 22, 84, 70); }
static RECT TaskRect(RECT c, int i) { return MakeRect(c.left + 14, c.top + 40 + i * 22 + (i >= 3 ? 26 : 0) + (i >= 5 ? 26 : 0), TASK_W - 20, 20); }
static PCSTR const MmTasks[7] = { "Import Pictures", "AutoMovie", "Clear the storyboard", "Title...", "Preview", "This computer", "DVD" };

static VOID Thumb(PSURFACE s, ITEM *it, RECT r)
{
    if (it->Thumb) {
        LONG tw = it->Thumb->Width, th = it->Thumb->Height, mw = r.right - r.left, mh = r.bottom - r.top, dw = mw, dh = th * mw / MAX(tw, 1);
        if (dh > mh) { dh = mh; dw = tw * mh / MAX(th, 1); }
        GdiStretchSurface(s, MakeRect(r.left + (mw - dw) / 2, r.top + (mh - dh) / 2, dw, dh), it->Thumb, MakeRect(0, 0, tw, th), 0);
    } else GdiFillRect(s, r, RGB(60, 66, 80));
}

static VOID MonitorPaint(PSURFACE s, RECT m)
{
    GdiFillRect(s, m, RGB(0, 0, 0));
    if (!BoardN) { FontDraw(s, Apxw.FontUi, m.left + 12, m.top + 24, "The storyboard is empty.", RGB(160, 170, 190)); return; }
    LONG t = Playing ? (LONG)(KeQueryTickCount() - PlayStart) : 0;
    if (t >= BoardN * SLIDE_MS) { Playing = FALSE; t = 0; }
    LONG k = t / SLIDE_MS;
    if (PrevAIdx != Board[k]) { if (PrevA) GdiFreeSurface(PrevA); PrevA = ShPictureThumbnail(Items[Board[k]].Path, 400); PrevAIdx = Board[k]; }
    int nb = k + 1 < BoardN ? Board[k + 1] : -1;
    if (PrevBIdx != nb) { if (PrevB) GdiFreeSurface(PrevB); PrevB = nb >= 0 ? ShPictureThumbnail(Items[nb].Path, 400) : NULL; PrevBIdx = nb; }
    PSURFACE out = GdiCreateSurface(m.right - m.left, m.bottom - m.top), scr = GdiCreateSurface(m.right - m.left, m.bottom - m.top);
    if (out && scr) { RenderAt(out, scr, t, PrevA, PrevB); GdiBlit(s, m.left, m.top, out); }
    if (out) GdiFreeSurface(out);
    if (scr) GdiFreeSurface(scr);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    LoadItems();
    BOOLEAN dvd = w == &DvdMakerWindow;
    GdiFillRect(s, c, RGB(36, 42, 54));
    /* the tasks */
    RECT tp = MakeRect(c.left, c.top, TASK_W, c.bottom - c.top - BOARD_H);
    GdiGradientRect(s, tp, RGB(56, 66, 86), RGB(28, 34, 46));
    if (!dvd) {
        FontDraw(s, Apxw.FontUiBold, c.left + 12, c.top + 28, "Tasks", RGB(200, 220, 245));
        FontDraw(s, Apxw.FontUiBold, c.left + 12, TaskRect(c, 3).top - 8, "Edit", RGB(200, 220, 245));
        FontDraw(s, Apxw.FontUiBold, c.left + 12, TaskRect(c, 5).top - 8, "Publish to", RGB(200, 220, 245));
        for (int i = 0; i < 7; i++) { RECT r = TaskRect(c, i); FontDraw(s, Apxw.FontUi, r.left, r.top + 15, MmTasks[i], w->Hot == MM_TASK + i ? RGB(120, 200, 255) : RGB(230, 236, 246)); }
    } else {
        FontDraw(s, Apxw.FontUiBold, c.left + 12, c.top + 28, "Apex DVD Maker", RGB(200, 220, 245));
        ShDrawWrapped(s, Apxw.FontUi, c.left + 12, c.top + 52, TASK_W - 24, "Add pictures to the DVD (double-click them), give it a title, look at its menu, and burn it.", RGB(220, 228, 240), 6);
        for (int i = 1; i < 4; i++) { RECT r = TaskRect(c, i + 3); FontDraw(s, Apxw.FontUi, r.left, r.top + 15, i == 1 ? "Add all pictures" : i == 2 ? "Clear" : "DVD title...", w->Hot == MM_TASK + i + 3 ? RGB(120, 200, 255) : RGB(230, 236, 246)); }
    }
    /* the collection */
    RECT col = Collection(c);
    GdiFillRect(s, col, RGB(250, 251, 253));
    FontDraw(s, Apxw.FontUiBold, col.left + 10, col.top + 24, dvd ? "Pictures to add to the DVD" : "Imported pictures", RGB(30, 50, 80));
    RECT old = s->Clip, cl, area = MakeRect(col.left, col.top + 30, col.right - col.left, col.bottom - col.top - 30);
    if (IntersectRect(&cl, &old, &area)) {
        GdiSetClip(s, &cl);
        for (ULONG i = 0; i < ItemCount; i++) {
            RECT r = ItemRect(c, (int)i);
            if ((int)i == MmSel) GdiRoundRect(s, r, 3, RGB(214, 234, 255), RGB(190, 220, 252));
            else if (w->Hot == MM_ITEM + (int)i) GdiFillRect(s, r, RGB(236, 244, 254));
            Thumb(s, &Items[i], InflateRectR(r, -6));
        }
        GdiSetClip(s, &old);
    }
    /* the monitor, or the DVD's menu */
    RECT m = Monitor(c);
    if (dvd) {
        GdiFillRect(s, m, RGB(0, 0, 0));
        if (BoardN) { if (!Items[Board[0]].Thumb) Items[Board[0]].Thumb = ShPictureThumbnail(Items[Board[0]].Path, 160); Thumb(s, &Items[Board[0]], m); }
        GdiFillRect(s, m, ARGB(90, 0, 10, 30));
        FontDrawGlow(s, Apxw.FontDisplay, m.left + 16, m.top + 40, MovieTitle, RGB(255, 255, 255), ARGB(120, 0, 40, 100));
        FontDraw(s, Apxw.FontUiBold, m.left + 20, m.bottom - 46, "Play", RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUiBold, m.left + 20, m.bottom - 22, "Scenes", RGB(200, 210, 230));
    } else MonitorPaint(s, m);
    GdiRoundFrame(s, InflateRectR(m, 1), 0, RGB(90, 100, 120));
    RECT pb = PlayBtn(c);
    GdiRoundRect(s, pb, 18, w->Hot == MM_PLAY ? RGB(120, 220, 255) : RGB(60, 170, 240), RGB(10, 70, 150));
    GdiRoundRect(s, MakeRect(pb.left + 3, pb.top + 2, 30, 16), 12, ARGB(130, 255, 255, 255), ARGB(10, 255, 255, 255));
    if (dvd) FontDraw(s, Apxw.FontUiBold, pb.right + 10, pb.top + 23, Busy ? "Getting the disc ready..." : "Burn", RGB(230, 236, 246));
    if (Playing && !dvd) { GdiFillRect(s, MakeRect(pb.left + 12, pb.top + 11, 4, 14), RGB(255, 255, 255)); GdiFillRect(s, MakeRect(pb.left + 20, pb.top + 11, 4, 14), RGB(255, 255, 255)); }
    else for (LONG k = 0; k < 7; k++) GdiFillRect(s, MakeRect(pb.left + 14 + k, pb.top + 11 + k, 1, 14 - 2 * k), RGB(255, 255, 255));
    if (Busy) {
        RECT bar = MakeRect(m.left, pb.bottom + 14, m.right - m.left, 10);
        GdiRoundRect(s, bar, 3, RGB(60, 66, 80), RGB(40, 44, 54));
        if (Total) GdiRoundRect(s, MakeRect(bar.left, bar.top, (bar.right - bar.left) * Done / Total, 10), 3, RGB(120, 220, 120), RGB(30, 150, 40));
        ShInvalidateWindow(w);
    } else if (Result[0]) ShDrawWrapped(s, Apxw.FontUi, m.left, pb.bottom + 26, m.right - m.left, Result, RGB(200, 230, 200), 3);
    /* the storyboard */
    RECT sb = MakeRect(c.left, c.bottom - BOARD_H, c.right - c.left, BOARD_H);
    GdiGradientRect(s, sb, RGB(70, 80, 100), RGB(40, 46, 60));
    FontDraw(s, Apxw.FontUiBold, c.left + 12, sb.top + 16, "Storyboard", RGB(220, 230, 245));
    CHAR t[48];
    _snprintf(t, sizeof(t), "%d pictures, %d seconds", BoardN, BoardN * SLIDE_MS / 1000);
    FontDraw(s, Apxw.FontSmall, c.left + 12, sb.top + 34, t, RGB(180, 190, 210));
    for (int i = 0; i < BoardN; i++) {
        RECT r = BoardRect(c, i);
        if (r.right > c.right) break;
        GdiRoundRect(s, r, 3, i == BdSel ? RGB(120, 180, 250) : RGB(90, 100, 120), i == BdSel ? RGB(40, 100, 190) : RGB(60, 66, 80));
        if (!Items[Board[i]].Tried) { Items[Board[i]].Tried = TRUE; Items[Board[i]].Thumb = ShPictureThumbnail(Items[Board[i]].Path, 160); }
        Thumb(s, &Items[Board[i]], InflateRectR(r, -4));
    }
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    RECT r;
    BOOLEAN dvd = w == &DvdMakerWindow;
    for (int i = dvd ? 4 : 0; i < (dvd ? 7 : 7); i++) { r = TaskRect(c, i); r.right = r.left + 140; if (PtInRect(&r, x, y)) return MM_TASK + i; }
    r = PlayBtn(c); r.right += dvd ? 60 : 0; if (PtInRect(&r, x, y)) return MM_PLAY;
    RECT col = Collection(c);
    if (y > col.top + 30 && y < col.bottom) for (ULONG i = 0; i < ItemCount; i++) { r = ItemRect(c, (int)i); if (PtInRect(&r, x, y)) return MM_ITEM + (int)i; }
    for (int i = 0; i < BoardN; i++) { r = BoardRect(c, i); if (PtInRect(&r, x, y)) return MM_BOARD + i; }
    return 0;
}

static VOID TitleDone(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (Text) strncpy(MovieTitle, Text, sizeof(MovieTitle) - 1);
    ShInvalidateWindow(&MovieMakerWindow);
    ShInvalidateWindow(&DvdMakerWindow);
}

static VOID AddItem(int i) { if (BoardN < MAX_ITEMS && i >= 0 && i < (int)ItemCount) Board[BoardN++] = i; }

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    BOOLEAN dvd = w == &DvdMakerWindow;
    switch (id) {
    case MM_TASK: ShLaunch("photogallery.exe"); break;
    case MM_TASK + 1: BoardN = 0; for (ULONG i = 0; i < ItemCount; i++) AddItem((int)i); break;
    case MM_TASK + 2: BoardN = 0; BdSel = -1; Playing = FALSE; break;
    case MM_TASK + 3: ShInputBox(w, "Title", "The movie's title (shown over the first picture):", MovieTitle, "OK", NULL, FALSE, TitleDone, NULL); break;
    case MM_TASK + 4: if (dvd) { BoardN = 0; for (ULONG i = 0; i < ItemCount; i++) AddItem((int)i); } else { Playing = TRUE; PlayStart = KeQueryTickCount(); } break;
    case MM_TASK + 5: if (dvd) { BoardN = 0; BdSel = -1; } else Publish(FALSE); break;
    case MM_TASK + 6: if (dvd) ShInputBox(w, "DVD Title", "The disc's title:", MovieTitle, "OK", NULL, FALSE, TitleDone, NULL); else ShOpenWindow(&DvdMakerWindow); break;
    case MM_PLAY:
        if (dvd) Publish(TRUE);
        else { Playing = !Playing; PlayStart = KeQueryTickCount(); }
        break;
    default:
        if (id >= MM_ITEM && id < MM_ITEM + (int)ItemCount) { MmSel = id - MM_ITEM; if (Dbl) AddItem(MmSel); }
        else if (id >= MM_BOARD && id < MM_BOARD + BoardN) BdSel = id - MM_BOARD;
    }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C && MmSel >= 0) AddItem(MmSel);
    else if (k->Code == 0x53 && BdSel >= 0 && BdSel < BoardN) { for (int i = BdSel; i + 1 < BoardN; i++) Board[i] = Board[i + 1]; BoardN--; BdSel = -1; }
    else if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D) && ItemCount) MmSel = CLAMP(MmSel + (k->Code == 0x4B ? -1 : 1), 0, (int)ItemCount - 1);
    else if (k->Code == 0x39) { Playing = !Playing; PlayStart = KeQueryTickCount(); }
    else if (k->Ctrl && k->Code == 0x19) Publish(w == &DvdMakerWindow);                /* Ctrl+P */
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    if (Playing && w == &MovieMakerWindow) { static ULONGLONG last; ULONGLONG now = KeQueryTickCount(); if (now - last >= 80) { last = now; ShInvalidateWindow(w); } }
    for (ULONG i = 0; i < ItemCount; i++) if (!Items[i].Tried) { Items[i].Tried = TRUE; Items[i].Thumb = ShPictureThumbnail(Items[i].Path, 160); ShInvalidateWindow(w); return; }
}

static BOOLEAN QueryClose(PSHWINDOW w) { if (w == &MovieMakerWindow) Playing = FALSE; return !Busy; }

VOID MovieMakerInitialize(VOID)
{
    SHWINDOW *w = &MovieMakerWindow;
    w->Title = "Apex Movie Maker";
    w->Icon = ShIcons.Media16;
    w->Rect = MakeRect(50, 30, 880 + 2 * FRAME, 560 + TITLE_H + FRAME);
    w->MinW = 700; w->MinH = 460;
    w->Paint = Paint; w->HitTest = HitTest; w->Click = Click; w->Key = Key; w->Tick = Tick; w->QueryClose = QueryClose;
    w->NoDarkFilter = TRUE;
    ShRegisterWindow(w);
    w = &DvdMakerWindow;
    w->Title = "Apex DVD Maker";
    w->Icon = ShIcons.Cd16;
    w->Rect = MakeRect(90, 60, 840 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->MinW = 700; w->MinH = 460;
    w->Paint = Paint; w->HitTest = HitTest; w->Click = Click; w->Key = Key; w->Tick = Tick; w->QueryClose = QueryClose;
    w->NoDarkFilter = TRUE;
    ShRegisterWindow(w);
}
