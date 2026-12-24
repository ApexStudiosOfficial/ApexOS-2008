/*
 * upfinish.c - ApexOS 2008: the rest of an upgrade from the running ApexOS, after its restart
 *
 * The disc's SETUP.EXE, run from the release before, copies the files, writes the start-up files and leaves
 * \SystemRoot\UPFINISH.INI, then restarts the computer. The rest happens here, the way Windows Vista's upgrade went:
 *
 *   Stage 1  "Upgrading ApexOS 2008..." over the picture, the same list as before the restart, carrying on: Expanding files
 *            (every system file read through), Installing features and updates, Completing upgrade...; then a restart
 *   Stage 2  "Please wait a moment while ApexOS prepares to start for the first time...", then "Setup is checking video performance..."
 *            then Set Up ApexOS asks what an upgrade still needs (updates, the time zone, the network location),
 *            and the Welcome screen
 */
#include "shell.h"

#define UPFINISH_INI L"\\SystemRoot\\UPFINISH.INI"
static SHWINDOW UpWin;
static int Stage, Part;
static ULONGLONG At;
static ULONG Permille;
static CHAR From[48], Status[120];
static PAPXIMAGE Logo;

BOOLEAN UpFinishPending(VOID)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, UPFINISH_INI, FILE_NON_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static VOID ReadIni(VOID)
{
    PCHAR d;
    ULONG n;
    Stage = 1;
    strcpy(From, "ApexOS");
    if (!NT_SUCCESS(IoReadWholeFile(UPFINISH_INI, (PVOID *)&d, &n))) return;
    for (ULONG k = 0; k + 6 < n; k++) {
        if (k && d[k - 1] != '\n') continue;
        if (!_strnicmp(d + k, "Stage=", 6)) Stage = d[k + 6] - '0';
        if (!_strnicmp(d + k, "From=", 5)) {
            ULONG m = 0;
            for (ULONG j = k + 5; j < n && d[j] != '\r' && d[j] != '\n' && m + 1 < sizeof(From); j++) From[m++] = d[j];
            From[m] = 0;
        }
    }
    ExFreePool(d);
}
int UpFinishStage(VOID) { ReadIni(); return Stage; }

static VOID WriteStage(int S)
{
    CHAR t[200];
    ULONG n = (ULONG)_snprintf(t, sizeof(t), "; ApexOS 2008 Setup: the upgrade finishes at the next start\r\n[Upgrade]\r\nFrom=%s\r\nStage=%d\r\n", From, S);
    IoWriteWholeFile(UPFINISH_INI, t, n);
}

/* the OOBE's Finish: the upgrade is done */
VOID UpFinishDone(VOID)
{
    ZwDeleteFile(UPFINISH_INI);
    DbgPrint("Setup: the upgrade from %s to ApexOS 2008 is finished\n", From);
}

/* ------------------------------------------------------------ the files, read through */
typedef struct { WCHAR Rel[100]; } UPFILE;
static UPFILE *Files;
static ULONG Count, Done;
static VOID List(PCWSTR Rel, ULONG Depth)
{
    if (Depth > 3 || !Files) return;
    WCHAR dir[160];
    _snwprintf(dir, ARRAYSIZE(dir), Rel[0] ? L"\\SystemRoot\\%s" : L"\\SystemRoot", Rel);
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'nFpU');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[64];
            ULONG n = MIN(d->FileNameLength / 2, 63u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..") && _wcsicmp(name, L"Restore") && Count < 1500) {
                WCHAR r[100];
                _snwprintf(r, ARRAYSIZE(r), Rel[0] ? L"%s\\%s" : L"%s%s", Rel, name);
                if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) List(r, Depth + 1);
                else wcscpy(Files[Count++].Rel, r);
            }
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

/* ------------------------------------------------------------ drawing */
static LONG Wrapped(PSURFACE s, PAPXFONT f, LONG x, LONG y, LONG MaxW, PCSTR Text, ULONG Color) { return ShDrawWrapped(s, f, x, y, MaxW, Text, Color, 8); }
static VOID Tick16(PSURFACE s, LONG x, LONG y, ULONG Ink)
{
    for (LONG k = 0; k < 3; k++) GdiFillRect(s, MakeRect(x + 2 + k, y - 6 + k, 2, 2), Ink);
    for (LONG k = 0; k < 7; k++) GdiFillRect(s, MakeRect(x + 5 + k, y - 4 - k, 2, 2), Ink);
}

static VOID PaintInstall(PSURFACE s, RECT c)
{
    if (Apxw.Wallpaper) GdiStretchSurface(s, c, Apxw.Wallpaper, MakeRect(0, 0, Apxw.Wallpaper->Width, Apxw.Wallpaper->Height), 0);
    else GdiGradientRect(s, c, RGB(10, 40, 70), RGB(20, 110, 80));
    LONG w = 640, h = 500;
    RECT win = MakeRect((c.left + c.right - w) / 2, (c.top + c.bottom - h) / 2, w, h);
    for (LONG i = 10; i >= 1; i--) GdiRoundRect(s, MakeRect(win.left - i, win.top - i + 4, w + 2 * i, h + 2 * i), 8 + i, ARGB(8, 0, 0, 0), ARGB(10, 0, 0, 0));
    GdiRoundRect(s, win, 6, RGB(204, 222, 246), RGB(170, 196, 230));
    GdiRoundFrame(s, win, 6, RGB(90, 110, 140));
    if (Logo) GdiDrawImageScaled(s, Logo, MakeRect(win.left + 8, win.top + 6, 16, 16), 255);
    FontDraw(s, Apxw.FontUi, win.left + 30, win.top + 20, "Install ApexOS 2008", RGB(20, 30, 45));
    RECT in = MakeRect(win.left + 6, win.top + 28, w - 12, h - 34);
    GdiFillRect(s, in, RGB(255, 255, 255));
    GdiGradientRect(s, MakeRect(in.left, in.top, in.right - in.left, 6), RGB(80, 170, 200), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(in.left, in.bottom - 52, in.right - in.left, 52), RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(in.left, in.bottom - 52, in.right - in.left, 1), RGB(223, 223, 223));
    FontDraw(s, Apxw.FontDisplay, in.left + 44, in.top + 38, "Upgrading ApexOS 2008...", RGB(0, 51, 153));
    RECT b = { in.left + 40, in.top + 76, in.right - 32, in.bottom - 56 };
    static PCSTR const items[5] = { "Copying ApexOS files", "Gathering files", "Expanding files", "Installing features and updates", "Completing upgrade..." };
    Wrapped(s, Apxw.FontUi, b.left, b.top + 8, b.right - b.left, "Your computer will restart several times. This might take several hours.", RGB(30, 30, 30));
    int cur = Part + 2;
    for (int i = 0; i < 5; i++) {
        LONG y = b.top + 60 + i * 26;
        if (i < cur) Tick16(s, b.left, y, RGB(30, 140, 40));
        CHAR line[96];
        if (i == cur) _snprintf(line, sizeof(line), "%s (%u%%)", items[i], MIN(Permille, 1000u) / 10); else strcpy(line, items[i]);
        FontDraw(s, i == cur ? Apxw.FontUiBold : Apxw.FontUi, b.left + 22, y, line, i <= cur ? RGB(30, 30, 30) : RGB(160, 160, 160));
    }
    FontDrawFit(s, Apxw.FontSmall, b.left + 22, b.top + 210, Status, RGB(110, 110, 110), b.right - b.left - 22);
}

/* stage 2's black screens: a line of white words under the middle (and the mark, for Windows Vista's) */
static PCSTR const Lines[] = { "Please wait a moment while ApexOS prepares to start for the first time...", "Setup is checking video performance..." };
static const ULONG LineMs[] = { 7000, 4000 };
static VOID PaintBlack(PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(0, 0, 0));
    if (0 && Logo) GdiDrawImageScaled(s, Logo, MakeRect((c.left + c.right) / 2 - 48, (c.top + c.bottom) / 2 - 120, 96, 96), 255);
    PCSTR t = Lines[MIN((ULONG)Part, (ULONG)ARRAYSIZE(Lines) - 1)];
    LONG tw = FontMeasure(Apxw.FontDisplay, t);
    FontDraw(s, Apxw.FontDisplay, (c.left + c.right - tw) / 2, (c.top + c.bottom) / 2 + 40, t, RGB(255, 255, 255));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    if (Stage == 1) PaintInstall(s, c); else PaintBlack(s, c);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(c); return 0; }

static VOID Tick(PSHWINDOW w)
{
    ShSetPointerHidden(Stage == 2);
    ULONG el = (ULONG)(ShTicks() - At);
    if (Stage == 1) {
        if (Part == 0) {                                 /* the files: read through, a few a pass */
            if (!Files) { Files = ExAllocatePoolWithTag(NonPagedPool, sizeof(UPFILE) * 1500, 'nFpU'); Count = Done = 0; List(L"", 0); }
            for (int k = 0; k < 3 && Done < Count; k++, Done++) {
                WCHAR p[140];
                _snwprintf(p, ARRAYSIZE(p), L"\\SystemRoot\\%s", Files[Done].Rel);
                HANDLE h;
                if (NT_SUCCESS(ZwOpenFile(&h, p, FILE_NON_DIRECTORY_FILE))) ZwClose(h);
                ShUtf16ToUtf8(Status, sizeof(Status), Files[Done].Rel, (ULONG)wcslen(Files[Done].Rel));
                KeSleepMs(10);
            }
            Permille = Count ? Done * 1000 / Count : 1000;
            if (Done >= Count) { Part = 1; At = ShTicks(); }
        } else if (Part == 1) {                          /* features and updates */
            if (el < 50) ShMakeMissingShortcuts();
            strcpy(Status, el < 4000 ? "Installing features" : "Installing updates");
            Permille = MIN(el / 8, 1000u);
            if (el >= 8000) { Part = 2; At = ShTicks(); }
        } else {                                         /* the last of it, then the restart */
            strcpy(Status, el < 6000 ? "Moving your settings across" : "ApexOS 2008 needs to restart to continue.");
            Permille = MIN(el / 6, 1000u);
            if (el >= 8000 && Part == 2) { Part = 3; WriteStage(2); ShCloseWindow(w); ShExitWindows(TRUE); return; }
        }
    } else {
        if (Part < (int)ARRAYSIZE(Lines) && el >= LineMs[Part]) { Part++; At = ShTicks(); }
        if (Part >= (int)ARRAYSIZE(Lines)) {             /* on to Set Up ApexOS: what an upgrade still asks */
            ShSetPointerHidden(FALSE);
            ShCloseWindow(w);
            OobeBeginUpgrade();
            return;
        }
    }
    static ULONGLONG last;
    if (ShTicks() - last > 150) { last = ShTicks(); ShInvalidateWindow(w); }
    ShWantFrames();
}
static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return TRUE; }

VOID UpFinishBegin(VOID)
{
    ReadIni();
    DbgPrint("Setup: finishing the upgrade from %s to ApexOS 2008, stage %d\n", From, Stage);
    Logo = Apxw.Logo ? Apxw.Logo : Apxw.Orb;
    Part = 0;
    At = ShTicks();
    Permille = 0;
    Status[0] = 0;
    SHWINDOW *w = &UpWin;
    w->Title = "Install ApexOS 2008";
    w->Rect = MakeRect(0, 0, Apxw.Width, Apxw.Height);
    w->Frameless = TRUE;
    w->FixedSize = TRUE;
    w->Dialog = TRUE;
    w->Quiet = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Tick = Tick;
    w->QueryClose = QueryClose;
    static BOOLEAN reg;
    if (!reg) { ShRegisterWindow(w); reg = TRUE; }
    ShOpenWindow(w);
    ShSetFullScreen(w, TRUE);
    ShBringToFront(w);
}
