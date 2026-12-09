/*
 * contacts.c - ApexOS 2008's Contacts and Calendar, like Vista's Windows Contacts and Windows Calendar.
 *
 * Contacts: your Contacts folder (Users\<you>\Contacts), one .contact file for each person - plain lines
 *   Name=, E-mail=, Phone=, Address=, Notes=. The list on the left, the card on the right; click a field to
 *   change it. New Contact, Delete, and E-mail (Apex Mail, addressed to them).
 *
 * Calendar: a little month on the left to pick the day, and the day's hours (or the whole month) on the
 *   right. New Appointment puts one at the hour picked; click an appointment to rename or delete it. They're
 *   kept in Calendar\Apex Calendar.ics in your folder, as iCalendar, so other calendars can read them.
 */
#include "shell.h"

SHWINDOW ContactsWindow, CalendarWindow;

#define BLUE  RGB(0, 51, 153)
#define INK   RGB(30, 30, 30)
#define SOFT  RGB(90, 100, 120)

static VOID Toolbar(PSURFACE s, RECT c, PCSTR const *Names, int Count, int Hot, int First)
{
    RECT tb = MakeRect(c.left, c.top, c.right - c.left, 30);
    GdiGradientRect(s, tb, RGB(236, 244, 253), RGB(204, 222, 246));
    GdiFillRect(s, MakeRect(tb.left, tb.bottom - 1, tb.right - tb.left, 1), RGB(150, 175, 210));
    LONG x = c.left + 8;
    for (int i = 0; i < Count; i++) {
        LONG w = FontMeasure(Apxw.FontUi, Names[i]) + 16;
        RECT r = MakeRect(x, c.top + 4, w, 22);
        if (Hot == First + i) { GdiRoundRect(s, r, 3, RGB(250, 252, 255), RGB(214, 232, 252)); GdiRoundFrame(s, r, 3, RGB(120, 160, 210)); }
        FontDraw(s, Apxw.FontUi, x + 8, c.top + 19, Names[i], INK);
        x += w + 4;
    }
}
static RECT ToolBtn(RECT c, PCSTR const *Names, int i)
{
    LONG x = c.left + 8;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, Names[k]) + 20;
    return MakeRect(x, c.top + 4, FontMeasure(Apxw.FontUi, Names[i]) + 16, 22);
}

/* ================================================================== Contacts */
#define MAX_CONTACTS 128
#define FIELDS 5
static PCSTR const FieldNames[FIELDS] = { "Name", "E-mail", "Phone", "Address", "Notes" };
typedef struct { WCHAR File[64]; CHAR F[FIELDS][96]; } CONTACT;
static CONTACT *Cts;
static ULONG CtCount;
static int CtSel = -1;
enum { CT_TOOL = EL_FIRST, CT_ROW = 40, CT_FIELD = 200 };
static PCSTR const CtTools[3] = { "New Contact", "Delete", "E-mail" };

static BOOLEAN ContactsDir(PWCHAR Out) { return ShGetUserFolder(L"Contacts", Out, 260, TRUE); }

static VOID ParseContact(CONTACT *c, PCHAR d, ULONG n)
{
    ULONG i = 0;
    while (i < n) {
        CHAR line[200]; ULONG k = 0;
        while (i < n && d[i] != '\n' && d[i] != '\r') { if (k < sizeof(line) - 1) line[k++] = d[i]; i++; }
        line[k] = 0;
        while (i < n && (d[i] == '\n' || d[i] == '\r')) i++;
        for (int f = 0; f < FIELDS; f++) {
            SIZE_T l = strlen(FieldNames[f]);
            if (!_strnicmp(line, FieldNames[f], l) && line[l] == '=') strncpy(c->F[f], line + l + 1, sizeof(c->F[f]) - 1);
        }
    }
}

static VOID LoadContacts(VOID)
{
    if (!Cts) Cts = ExAllocatePoolWithTag(NonPagedPool, sizeof(CONTACT) * MAX_CONTACTS, 'tcnC');
    CtCount = 0;
    if (!Cts) return;
    WCHAR dir[260];
    if (!ContactsDir(dir)) return;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'tcnC');
    BOOLEAN first = TRUE;
    ULONG got;
    while (buf && CtCount < MAX_CONTACTS && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, TRUE, first, &got))) {
        first = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        WCHAR name[64];
        ULONG n = MIN(d->FileNameLength / 2, 63u);
        memcpy(name, d->FileName, n * 2);
        name[n] = 0;
        if (n < 9 || _wcsicmp(name + n - 8, L".contact")) continue;
        CONTACT *c = &Cts[CtCount];
        RtlZeroMemory(c, sizeof(*c));
        wcscpy(c->File, name);
        WCHAR p[260];
        ShJoinPath(p, ARRAYSIZE(p), dir, name);
        PCHAR data; ULONG size;
        if (NT_SUCCESS(IoReadWholeFile(p, (PVOID *)&data, &size))) { ParseContact(c, data, size); ExFreePool(data); }
        if (!c->F[0][0]) _snprintf(c->F[0], sizeof(c->F[0]), "%.*S", (int)(n - 8), name);
        CtCount++;
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
    for (ULONG i = 1; i < CtCount; i++)                     /* by name */
        for (ULONG k = i; k && _stricmp(Cts[k - 1].F[0], Cts[k].F[0]) > 0; k--) { CONTACT t = Cts[k]; Cts[k] = Cts[k - 1]; Cts[k - 1] = t; }
    if (CtSel >= (int)CtCount) CtSel = (int)CtCount - 1;
}

static VOID SaveContact(CONTACT *c)
{
    WCHAR dir[260], p[260];
    if (!ContactsDir(dir)) return;
    ShJoinPath(p, ARRAYSIZE(p), dir, c->File);
    CHAR b[700];
    int n = 0;
    for (int f = 0; f < FIELDS; f++) n += _snprintf(b + n, sizeof(b) - n, "%s=%s\r\n", FieldNames[f], c->F[f]);
    IoWriteWholeFile(p, b, (ULONG)n);
}

static RECT CtRow(RECT c, int i) { return MakeRect(c.left + 4, c.top + 36 + i * 40, 236, 38); }
static RECT CtField(RECT c, int f) { return MakeRect(c.left + 380, c.top + 120 + f * 30, c.right - c.left - 400, 24); }

static VOID CtPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!Cts) LoadContacts();
    GdiFillRect(s, c, RGB(255, 255, 255));
    Toolbar(s, c, CtTools, 3, w->Hot, CT_TOOL);
    RECT list = MakeRect(c.left, c.top + 30, 248, c.bottom - c.top - 30);
    GdiGradientRect(s, list, RGB(246, 249, 253), RGB(232, 240, 250));
    GdiFillRect(s, MakeRect(list.right - 1, list.top, 1, list.bottom - list.top), RGB(180, 196, 220));
    for (ULONG i = 0; i < CtCount; i++) {
        RECT r = CtRow(c, (int)i);
        if (r.top > c.bottom) break;
        if ((int)i == CtSel) GdiRoundRect(s, r, 3, RGB(214, 234, 255), RGB(190, 220, 252));
        else if (w->Hot == CT_ROW + (int)i) GdiFillRect(s, r, RGB(238, 246, 255));
        GdiDrawImageScaled(s, ShIcons.Users, MakeRect(r.left + 4, r.top + 3, 32, 32), 255);
        FontDrawFit(s, Apxw.FontUiBold, r.left + 42, r.top + 17, Cts[i].F[0], INK, r.right - r.left - 46);
        FontDrawFit(s, Apxw.FontSmall, r.left + 42, r.top + 32, Cts[i].F[1], SOFT, r.right - r.left - 46);
    }
    if (!CtCount) ShDrawWrapped(s, Apxw.FontUi, list.left + 12, list.top + 30, 220, "You don't have any contacts yet. Click New Contact to add someone.", SOFT, 4);
    if (CtSel < 0 || CtSel >= (int)CtCount) return;
    CONTACT *ct = &Cts[CtSel];
    LONG x = c.left + 270;
    GdiDrawImageScaled(s, ShIcons.Users, MakeRect(x, c.top + 48, 64, 64), 255);
    FontDrawFit(s, Apxw.FontDisplay, x + 80, c.top + 86, ct->F[0], BLUE, c.right - x - 100);
    for (int f = 0; f < FIELDS; f++) {
        RECT r = CtField(c, f);
        FontDraw(s, Apxw.FontUi, x, r.top + 16, FieldNames[f], SOFT);
        GdiFillRect(s, r, w->Hot == CT_FIELD + f ? RGB(240, 247, 255) : RGB(255, 255, 255));
        GdiRoundFrame(s, r, 2, w->Hot == CT_FIELD + f ? RGB(60, 127, 177) : RGB(200, 210, 224));
        FontDrawFit(s, Apxw.FontUi, r.left + 6, r.top + 16, ct->F[f][0] ? ct->F[f] : "", INK, r.right - r.left - 12);
    }
    FontDraw(s, Apxw.FontSmall, x, CtField(c, FIELDS - 1).bottom + 22, "Click a box to change it.", SOFT);
}

static int CtHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 3; i++) { r = ToolBtn(c, CtTools, i); if (PtInRect(&r, x, y)) return CT_TOOL + i; }
    for (ULONG i = 0; i < CtCount; i++) { r = CtRow(c, (int)i); if (PtInRect(&r, x, y)) return CT_ROW + (int)i; }
    if (CtSel >= 0) for (int f = 0; f < FIELDS; f++) { r = CtField(c, f); if (PtInRect(&r, x, y)) return CT_FIELD + f; }
    return 0;
}

static int EditField;
static VOID FieldDone(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || CtSel < 0 || CtSel >= (int)CtCount) return;
    strncpy(Cts[CtSel].F[EditField], Text, sizeof(Cts[0].F[0]) - 1);
    Cts[CtSel].F[EditField][sizeof(Cts[0].F[0]) - 1] = 0;
    SaveContact(&Cts[CtSel]);
    ShInvalidateWindow(&ContactsWindow);
}

static VOID NewDone(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0] || !Cts || CtCount >= MAX_CONTACTS) return;
    CONTACT c;
    RtlZeroMemory(&c, sizeof(c));
    strncpy(c.F[0], Text, sizeof(c.F[0]) - 1);
    ULONG k = 0;
    for (PCSTR p = Text; *p && k < 40; p++) if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == ' ') c.File[k++] = (WCHAR)*p;
    if (!k) c.File[k++] = L'C';
    wcscpy(c.File + k, L".contact");
    SaveContact(&c);
    LoadContacts();
    for (ULONG i = 0; i < CtCount; i++) if (!_wcsicmp(Cts[i].File, c.File)) CtSel = (int)i;
    ShInvalidateWindow(&ContactsWindow);
}

static VOID DeleteAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button || CtSel < 0 || CtSel >= (int)CtCount) return;
    WCHAR dir[260], p[260];
    if (!ContactsDir(dir)) return;
    ShJoinPath(p, ARRAYSIZE(p), dir, Cts[CtSel].File);
    ZwDeleteFile(p);
    LoadContacts();
    ShInvalidateWindow(&ContactsWindow);
}

static VOID CtClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == CT_TOOL) ShInputBox(w, "New Contact", "The person's name:", "", "OK", NULL, FALSE, NewDone, NULL);
    else if (id == CT_TOOL + 1 && CtSel >= 0) {
        static PCSTR const yn[2] = { "Yes", "No" };
        ShMessageBox(w, "Delete Contact", "Are you sure you want to delete this contact?", MB_ICON_WARNING, yn, 2, 0, 1, DeleteAnswer, NULL);
    } else if (id == CT_TOOL + 2 && CtSel >= 0) MailComposeTo(Cts[CtSel].F[1]);
    else if (id >= CT_ROW && id < CT_ROW + (int)CtCount) CtSel = id - CT_ROW;
    else if (id >= CT_FIELD && id < CT_FIELD + FIELDS && CtSel >= 0) {
        EditField = id - CT_FIELD;
        CHAR p[48];
        _snprintf(p, sizeof(p), "%s:", FieldNames[EditField]);
        ShInputBox(w, Cts[CtSel].F[0], p, Cts[CtSel].F[EditField], "OK", NULL, FALSE, FieldDone, NULL);
    }
    ShInvalidateWindow(w);
}

static VOID CtKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50) && CtCount) CtSel = CLAMP(CtSel + (k->Code == 0x48 ? -1 : 1), 0, (int)CtCount - 1);
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
    ShInvalidateWindow(w);
}

static VOID CtOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); LoadContacts(); if (CtSel < 0 && CtCount) CtSel = 0; }

/* the Mail program's Contacts button, and anyone else's: the names and addresses (Out gets "Name <address>;" ...) */
ULONG ShContactsList(PCHAR Out, ULONG Size)
{
    LoadContacts();
    ULONG n = 0;
    if (Size) Out[0] = 0;
    for (ULONG i = 0; i < CtCount && n + 120 < Size; i++) if (Cts[i].F[1][0]) n += (ULONG)_snprintf(Out + n, Size - n, "%s <%s>\n", Cts[i].F[0], Cts[i].F[1]);
    return CtCount;
}

/* ================================================================== Calendar */
#define MAX_APPTS 200
typedef struct { ULONG Day; UCHAR Hour, Len; CHAR Title[64]; } APPT;       /* Day yyyymmdd, Hour 0..23, Len hours */
static APPT *Appts;
static ULONG ApptCount;
static ULONG CalDay;                    /* the day picked, yyyymmdd */
static int CalHour = 9, CalView;        /* CalView 0 day, 1 month */
static int CalSelAppt = -1;
enum { CA_TOOL = EL_FIRST, CA_MINI = 40, CA_PREVM = 90, CA_NEXTM, CA_HOUR = 100, CA_APPT = 140, CA_MDAY = 400 };
static PCSTR const CaTools[5] = { "New Appointment", "Delete", "Today", "Day", "Month" };

static ULONG DaysIn(ULONG y, ULONG m) { static const UCHAR d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; return m == 2 && y % 4 == 0 && (y % 100 || y % 400 == 0) ? 29 : d[(m - 1) % 12]; }
static ULONG Weekday(ULONG y, ULONG m, ULONG d)       /* 0 Sunday */
{
    static const UCHAR t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}
static ULONG Today(VOID) { TIME_FIELDS t = { 0 }; HalQueryRealTimeClock(&t); return t.Year * 10000u + t.Month * 100u + t.Day; }

static BOOLEAN CalFile(PWCHAR Out)
{
    if (!ShGetUserFolder(L"Calendar", Out, 260, TRUE)) return FALSE;
    ShJoinPath(Out, 260, Out, L"Apex Calendar.ics");
    return TRUE;
}

static ULONG Num(PCSTR p, int n) { ULONG v = 0; while (n-- > 0 && *p >= '0' && *p <= '9') v = v * 10 + (ULONG)(*p++ - '0'); return v; }

static VOID LoadAppts(VOID)
{
    if (!Appts) Appts = ExAllocatePoolWithTag(NonPagedPool, sizeof(APPT) * MAX_APPTS, 'laCA');
    ApptCount = 0;
    WCHAR p[260];
    PCHAR d; ULONG n;
    if (!Appts || !CalFile(p) || !NT_SUCCESS(IoReadWholeFile(p, (PVOID *)&d, &n))) return;
    ULONG i = 0;
    APPT cur; BOOLEAN in = FALSE;
    while (i < n) {
        CHAR line[200]; ULONG k = 0;
        while (i < n && d[i] != '\n' && d[i] != '\r') { if (k < sizeof(line) - 1) line[k++] = d[i]; i++; }
        line[k] = 0;
        while (i < n && (d[i] == '\n' || d[i] == '\r')) i++;
        if (!strcmp(line, "BEGIN:VEVENT")) { RtlZeroMemory(&cur, sizeof(cur)); cur.Len = 1; in = TRUE; }
        else if (in && !strncmp(line, "DTSTART:", 8)) { cur.Day = Num(line + 8, 8); cur.Hour = (UCHAR)Num(line + 17, 2); }
        else if (in && !strncmp(line, "DTEND:", 6)) { ULONG h = Num(line + 15, 2); if (h > cur.Hour) cur.Len = (UCHAR)(h - cur.Hour); }
        else if (in && !strncmp(line, "SUMMARY:", 8)) strncpy(cur.Title, line + 8, sizeof(cur.Title) - 1);
        else if (in && !strcmp(line, "END:VEVENT")) { if (cur.Day && ApptCount < MAX_APPTS) Appts[ApptCount++] = cur; in = FALSE; }
    }
    ExFreePool(d);
}

static VOID SaveAppts(VOID)
{
    WCHAR p[260];
    if (!CalFile(p)) return;
    PCHAR b = ExAllocatePoolWithTag(NonPagedPool, ApptCount * 200 + 200, 'laCA');
    if (!b) return;
    ULONG n = (ULONG)_snprintf(b, 200, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//ApexSoft//Apex Calendar//EN\r\n");
    for (ULONG i = 0; i < ApptCount; i++)
        n += (ULONG)_snprintf(b + n, 200, "BEGIN:VEVENT\r\nDTSTART:%08uT%02u0000\r\nDTEND:%08uT%02u0000\r\nSUMMARY:%s\r\nEND:VEVENT\r\n",
                              Appts[i].Day, Appts[i].Hour, Appts[i].Day, MIN(Appts[i].Hour + Appts[i].Len, 23), Appts[i].Title);
    n += (ULONG)_snprintf(b + n, 32, "END:VCALENDAR\r\n");
    IoWriteWholeFile(p, b, n);
    ExFreePool(b);
}

#define CAL_LEFT 200
static RECT MiniCell(RECT c, int i) { return MakeRect(c.left + 12 + (i % 7) * 25, c.top + 84 + (i / 7) * 20, 24, 19); }
static RECT HourRow(RECT c, int h) { return MakeRect(c.left + CAL_LEFT + 60, c.top + 70 + (h - 7) * 26, c.right - c.left - CAL_LEFT - 76, 26); }
static RECT MonthCell(RECT c, int i) { LONG cw = (c.right - c.left - CAL_LEFT - 32) / 7, ch = (c.bottom - c.top - 100) / 6; return MakeRect(c.left + CAL_LEFT + 16 + (i % 7) * cw, c.top + 84 + (i / 7) * ch, cw, ch); }

static VOID CaPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!Appts) LoadAppts();
    if (!CalDay) CalDay = Today();
    GdiFillRect(s, c, RGB(255, 255, 255));
    Toolbar(s, c, CaTools, 5, w->Hot, CA_TOOL);
    ULONG y = CalDay / 10000, m = CalDay / 100 % 100, d = CalDay % 100;
    static PCSTR const months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    static PCSTR const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    /* the little month */
    RECT left = MakeRect(c.left, c.top + 30, CAL_LEFT, c.bottom - c.top - 30);
    GdiGradientRect(s, left, RGB(246, 249, 253), RGB(232, 240, 250));
    GdiFillRect(s, MakeRect(left.right - 1, left.top, 1, left.bottom - left.top), RGB(180, 196, 220));
    CHAR t[64];
    _snprintf(t, sizeof(t), "%s %u", months[m - 1], y);
    FontDraw(s, Apxw.FontUiBold, c.left + 100 - FontMeasure(Apxw.FontUiBold, t) / 2, c.top + 54, t, BLUE);
    FontDraw(s, Apxw.FontUiBold, c.left + 14, c.top + 54, "<", w->Hot == CA_PREVM ? RGB(51, 153, 255) : BLUE);
    FontDraw(s, Apxw.FontUiBold, c.left + 180, c.top + 54, ">", w->Hot == CA_NEXTM ? RGB(51, 153, 255) : BLUE);
    for (int k = 0; k < 7; k++) { CHAR a[2] = { days[k][0], 0 }; FontDraw(s, Apxw.FontSmall, MiniCell(c, k).left + 8, c.top + 78, a, SOFT); }
    ULONG first = Weekday(y, m, 1), dim = DaysIn(y, m), today = Today();
    for (ULONG k = 1; k <= dim; k++) {
        RECT r = MiniCell(c, (int)(first + k - 1));
        ULONG day = y * 10000 + m * 100 + k;
        BOOLEAN has = FALSE;
        for (ULONG a = 0; a < ApptCount; a++) if (Appts[a].Day == day) has = TRUE;
        if (k == d) GdiRoundRect(s, r, 3, RGB(190, 220, 252), RGB(150, 196, 246));
        else if (w->Hot == CA_MINI + (int)k) GdiFillRect(s, r, RGB(226, 238, 252));
        if (day == today) GdiRoundFrame(s, r, 3, RGB(220, 120, 20));
        CHAR a[4]; _snprintf(a, sizeof(a), "%u", k);
        FontDraw(s, has ? Apxw.FontUiBold : Apxw.FontUi, r.left + 12 - FontMeasure(Apxw.FontUi, a) / 2, r.top + 14, a, INK);
    }
    FontDraw(s, Apxw.FontUiBold, c.left + 12, c.top + 240, "Calendars", RGB(30, 57, 91));
    GdiRoundRect(s, MakeRect(c.left + 16, c.top + 252, 12, 12), 2, RGB(120, 180, 250), RGB(40, 110, 210));
    CHAR who[64];
    if (ShCurrentAccount >= 0) _snprintf(who, sizeof(who), "%s's Calendar", ShAccounts[ShCurrentAccount].Name); else strcpy(who, "My Calendar");
    FontDrawFit(s, Apxw.FontUi, c.left + 34, c.top + 263, who, INK, CAL_LEFT - 44);
    /* the day, or the month */
    LONG mx = c.left + CAL_LEFT + 16;
    if (CalView == 0) {
        _snprintf(t, sizeof(t), "%s, %s %u, %u", days[Weekday(y, m, d)], months[m - 1], d, y);
        FontDraw(s, Apxw.FontDisplay, mx, c.top + 60, t, BLUE);
        RECT old = s->Clip, cl, area = MakeRect(c.left + CAL_LEFT, c.top + 70, c.right - c.left - CAL_LEFT, c.bottom - c.top - 70);
        IntersectRect(&cl, &old, &area);
        GdiSetClip(s, &cl);
        for (int h = 7; h <= 22; h++) {
            RECT r = HourRow(c, h);
            CHAR hh[8]; _snprintf(hh, sizeof(hh), "%u %s", h % 12 ? h % 12 : 12, h < 12 ? "AM" : "PM");
            FontDraw(s, Apxw.FontSmall, mx, r.top + 14, hh, SOFT);
            GdiFillRect(s, r, h == CalHour ? RGB(230, 242, 255) : w->Hot == CA_HOUR + h ? RGB(244, 249, 255) : RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), RGB(214, 224, 236));
        }
        for (ULONG a = 0; a < ApptCount; a++) {
            if (Appts[a].Day != CalDay || Appts[a].Hour < 7 || Appts[a].Hour > 22) continue;
            RECT r = HourRow(c, Appts[a].Hour);
            r.bottom = r.top + 26 * Appts[a].Len - 2;
            r.left += 4; r.right -= 4; r.top += 2;
            BOOLEAN on = (int)a == CalSelAppt;
            GdiRoundRect(s, r, 4, on ? RGB(150, 200, 255) : RGB(200, 226, 252), on ? RGB(90, 160, 240) : RGB(160, 200, 246));
            GdiRoundFrame(s, r, 4, RGB(60, 120, 200));
            FontDrawFit(s, Apxw.FontUiBold, r.left + 8, r.top + 16, Appts[a].Title, RGB(10, 30, 70), r.right - r.left - 16);
        }
        GdiSetClip(s, &old);
    } else {
        _snprintf(t, sizeof(t), "%s %u", months[m - 1], y);
        FontDraw(s, Apxw.FontDisplay, mx, c.top + 60, t, BLUE);
        for (int k = 0; k < 7; k++) FontDraw(s, Apxw.FontSmall, MonthCell(c, k).left + 4, c.top + 80, days[k], SOFT);
        for (ULONG k = 1; k <= dim; k++) {
            RECT r = MonthCell(c, (int)(first + k - 1));
            ULONG day = y * 10000 + m * 100 + k;
            GdiFillRect(s, r, k == d ? RGB(230, 242, 255) : RGB(255, 255, 255));
            GdiRoundFrame(s, r, 0, RGB(214, 224, 236));
            CHAR a[4]; _snprintf(a, sizeof(a), "%u", k);
            FontDraw(s, Apxw.FontUiBold, r.left + 4, r.top + 14, a, day == today ? RGB(220, 120, 20) : INK);
            LONG ay = r.top + 30;
            for (ULONG q = 0; q < ApptCount && ay < r.bottom; q++) if (Appts[q].Day == day) {
                GdiRoundRect(s, MakeRect(r.left + 2, ay - 12, r.right - r.left - 4, 15), 2, RGB(200, 226, 252), RGB(170, 206, 248));
                FontDrawFit(s, Apxw.FontSmall, r.left + 5, ay, Appts[q].Title, RGB(10, 30, 70), r.right - r.left - 8);
                ay += 16;
            }
        }
    }
}

static int CaHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 5; i++) { r = ToolBtn(c, CaTools, i); if (PtInRect(&r, x, y)) return CA_TOOL + i; }
    r = MakeRect(c.left + 8, c.top + 40, 24, 20); if (PtInRect(&r, x, y)) return CA_PREVM;
    r = MakeRect(c.left + 172, c.top + 40, 24, 20); if (PtInRect(&r, x, y)) return CA_NEXTM;
    ULONG yy = CalDay / 10000, m = CalDay / 100 % 100, first = Weekday(yy, m, 1), dim = DaysIn(yy, m);
    for (ULONG k = 1; k <= dim; k++) { r = MiniCell(c, (int)(first + k - 1)); if (PtInRect(&r, x, y)) return CA_MINI + (int)k; }
    if (CalView == 0) {
        for (ULONG a = 0; a < ApptCount; a++) {
            if (Appts[a].Day != CalDay || Appts[a].Hour < 7 || Appts[a].Hour > 22) continue;
            r = HourRow(c, Appts[a].Hour); r.bottom = r.top + 26 * Appts[a].Len;
            if (PtInRect(&r, x, y)) return CA_APPT + (int)a;
        }
        for (int h = 7; h <= 22; h++) { r = HourRow(c, h); if (PtInRect(&r, x, y)) return CA_HOUR + h; }
    } else for (ULONG k = 1; k <= dim; k++) { r = MonthCell(c, (int)(first + k - 1)); if (PtInRect(&r, x, y)) return CA_MDAY + (int)k; }
    return 0;
}

static VOID ApptDone(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0]) return;
    int edit = (int)(LONG_PTR)Ctx - 1;
    if (edit >= 0 && edit < (int)ApptCount) strncpy(Appts[edit].Title, Text, sizeof(Appts[0].Title) - 1);
    else if (ApptCount < MAX_APPTS) {
        APPT *a = &Appts[ApptCount++];
        RtlZeroMemory(a, sizeof(*a));
        a->Day = CalDay; a->Hour = (UCHAR)CalHour; a->Len = 1;
        strncpy(a->Title, Text, sizeof(a->Title) - 1);
    }
    SaveAppts();
    ShInvalidateWindow(&CalendarWindow);
}

static VOID MoveMonth(int Dir)
{
    ULONG y = CalDay / 10000, m = CalDay / 100 % 100, d = CalDay % 100;
    if (Dir < 0) { if (m == 1) { m = 12; y--; } else m--; } else { if (m == 12) { m = 1; y++; } else m++; }
    d = MIN(d, DaysIn(y, m));
    CalDay = y * 10000 + m * 100 + d;
}

static VOID CaClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    ULONG ym = CalDay / 100 * 100;
    if (id == CA_TOOL) ShInputBox(w, "New Appointment", "What's the appointment?", "", "OK", NULL, FALSE, ApptDone, (PVOID)0);
    else if (id == CA_TOOL + 1 && CalSelAppt >= 0 && CalSelAppt < (int)ApptCount) {
        Appts[CalSelAppt] = Appts[--ApptCount];
        CalSelAppt = -1;
        SaveAppts();
    }
    else if (id == CA_TOOL + 2) CalDay = Today();
    else if (id == CA_TOOL + 3) CalView = 0;
    else if (id == CA_TOOL + 4) CalView = 1;
    else if (id == CA_PREVM) MoveMonth(-1);
    else if (id == CA_NEXTM) MoveMonth(1);
    else if (id >= CA_MINI && id < CA_MINI + 32) { CalDay = ym + (ULONG)(id - CA_MINI); CalSelAppt = -1; }
    else if (id >= CA_MDAY && id < CA_MDAY + 32) { CalDay = ym + (ULONG)(id - CA_MDAY); if (Dbl) CalView = 0; }
    else if (id >= CA_HOUR && id < CA_HOUR + 24) {
        CalHour = id - CA_HOUR; CalSelAppt = -1;
        if (Dbl) ShInputBox(w, "New Appointment", "What's the appointment?", "", "OK", NULL, FALSE, ApptDone, (PVOID)0);
    }
    else if (id >= CA_APPT && id < CA_APPT + (int)ApptCount) {
        CalSelAppt = id - CA_APPT;
        if (Dbl) ShInputBox(w, "Appointment", "Rename the appointment:", Appts[CalSelAppt].Title, "OK", NULL, FALSE, ApptDone, (PVOID)(LONG_PTR)(CalSelAppt + 1));
    }
    ShInvalidateWindow(w);
}

static VOID CaKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50) && CalView == 0) CalHour = CLAMP(CalHour + (k->Code == 0x48 ? -1 : 1), 7, 22);
    else if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D)) {
        ULONG y = CalDay / 10000, m = CalDay / 100 % 100, d = CalDay % 100;
        if (k->Code == 0x4D) { if (d < DaysIn(y, m)) d++; else { MoveMonth(1); d = 1; y = CalDay / 10000; m = CalDay / 100 % 100; } }
        else { if (d > 1) d--; else { MoveMonth(-1); y = CalDay / 10000; m = CalDay / 100 % 100; d = DaysIn(y, m); } }
        CalDay = y * 10000 + m * 100 + d;
    }
    else if (k->Code == 0x1C && !k->E0) ShInputBox(w, "New Appointment", "What's the appointment?", "", "OK", NULL, FALSE, ApptDone, (PVOID)0);
    else if (k->Code == 0x53 && CalSelAppt >= 0) CaClick(w, CA_TOOL + 1, 0, 0, FALSE);
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
    ShInvalidateWindow(w);
}

static VOID CaOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); LoadAppts(); CalDay = Today(); CalSelAppt = -1; }

VOID ContactsInitialize(VOID)
{
    SHWINDOW *w = &ContactsWindow;
    w->Title = "Contacts";
    w->Icon = ShIcons.Users16;
    w->Rect = MakeRect(110, 70, 720 + 2 * FRAME, 440 + TITLE_H + FRAME);
    w->MinW = 600; w->MinH = 360;
    w->Paint = CtPaint; w->HitTest = CtHit; w->Click = CtClick; w->Key = CtKey; w->Opened = CtOpened;
    ShRegisterWindow(w);
    w = &CalendarWindow;
    w->Title = "Apex Calendar";
    w->Icon = ShIcons.Clock16;
    w->Rect = MakeRect(80, 40, 800 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->MinW = 640; w->MinH = 480;
    w->Paint = CaPaint; w->HitTest = CaHit; w->Click = CaClick; w->Key = CaKey; w->Opened = CaOpened;
    ShRegisterWindow(w);
}
