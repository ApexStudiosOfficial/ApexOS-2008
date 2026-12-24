/*
 * upgrade.c - ApexOS Setup for upgrading (SETUP.EXE in the root of every ApexOS disc,
 * Milestone 29).
 *
 * Booted, the disc installs ApexOS. Opened from a running ApexOS, its SETUP.EXE
 * upgrades that ApexOS in place, like running Windows Setup from the desktop:
 *
 *   1. checks the disc fits: the same kind of ApexOS (x86 or x86-64, which the
 *      program itself is), an edition disc for the same edition or the Full disc,
 *      and not older than what's installed
 *   2. makes a restore point
 *   3. copies the disc's \APEX over C:\ApexOS: the system's files only; your
 *      accounts, settings, programs (Program Files) and files (Users) aren't touched,
 *      and parts left out when ApexOS was installed stay left out
 *   4. writes the new boot manager and the start-up files in front of drive C:
 *      (the same as Setup does), then the UEFI boot files in C:\EFI\BOOT
 *   5. notes the upgrade in setup.ini and offers to restart
 *
 * It's an Apex program (the older ApexOS runs it), so it only uses what ApexOS
 * exports to programs, and carries its own copy of the boot modules' compressor.
 */
#include "apexprog.h"
#include "../boot/inc/apxlz.h"

typedef VOID (*EACH)(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx);
static VOID Each(PCWSTR Folder, EACH Fn, PVOID Ctx);
static VOID To2003Look(PCWSTR Path);
static VOID UserTo2003(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx);

static PVOID UpLdr;                     /* APXLDR.BIN with the new boot table */
static ULONG UpLdrSize;

static SHWINDOW Win;

enum { PG_WELCOME, PG_READY, PG_WORK, PG_DONE, PG_FAILED, PG_CANT };
static int Page;
static WCHAR Disc[64];                       /* "D:\" */
static PAPXIMAGE BigIcon;
static CHAR FailText[400], CantText[400], Current[160];
static CHAR DiscEdition[32], InstalledEdition[32];
static ULONG DiscMilestone = APEX_MILESTONE, InstalledMilestone;
static CHAR Components[200];

enum { EL_NEXT = 1, EL_BACK, EL_CANCEL, EL_LATER };

/* ------------------------------------------------------------ what's here */
static BOOLEAN Exists(PCWSTR Path, BOOLEAN Dir)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, Dir ? FILE_DIRECTORY_FILE : 0))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static VOID IniValue(PCWSTR File, PCSTR Key, PCHAR Out, ULONG Size)
{
    Out[0] = 0;
    PCHAR d;
    ULONG n, kl = (ULONG)strlen(Key);
    if (!NT_SUCCESS(IoReadWholeFile(File, (PVOID *)&d, &n))) return;
    for (ULONG i = 0; i + kl < n; i++) {
        if ((i && d[i - 1] != '\n') || _strnicmp(d + i, Key, kl) || d[i + kl] != '=') continue;
        ULONG m = 0;
        for (ULONG j = i + kl + 1; j < n && d[j] != '\r' && d[j] != '\n' && m + 1 < Size; j++) Out[m++] = d[j];
        Out[m] = 0;
        break;
    }
    ExFreePool(d);
}

static BOOLEAN Was2003;                     /* the ApexOS here is already ApexOS 2008 (Product= in its EDITION.INI), not an older release */
static CHAR InstalledProduct[48];           /* what it calls itself: "Apex99", "ApexOS 2003"... */
static CHAR NewEdition[32], NewKey[32];     /* from an older release: the edition the key typed in Setup is for, and the key */
static VOID Check(VOID)
{
    Page = PG_WELCOME;
    Was2003 = FALSE;
    IniValue(L"C:\\ApexOS\\EDITION.INI", "Product", InstalledProduct, sizeof(InstalledProduct));
    if (!InstalledProduct[0]) strcpy(InstalledProduct, "ApexOS");
    Was2003 = !_stricmp(InstalledProduct, "ApexOS 2008");
    /* the running ApexOS: "ApexOS 0.28 (Milestone 28, x86-64)" */
    InstalledMilestone = 0;
    PCSTR v = strstr(NtVersionString, "Milestone ");
    if (v) for (v += 10; *v >= '0' && *v <= '9'; v++) InstalledMilestone = InstalledMilestone * 10 + (ULONG)(*v - '0');
    int e = ShEffectiveEdition();
    strncpy(InstalledEdition, e >= 0 && e < ED_COUNT ? ShEditionNames[e] : "", sizeof(InstalledEdition) - 1);
    WCHAR p[96];
    _snwprintf(p, ARRAYSIZE(p), L"%sAPEX\\EDITION.INI", Disc);
    IniValue(p, "Edition", DiscEdition, sizeof(DiscEdition));
    IniValue(L"C:\\ApexOS\\setup.ini", "Components", Components, sizeof(Components));

    if (KeHasBootOption("/BOOTMEDIA=CD") || IoQueryDriveKind('C') != DRIVE_KIND_FIXED || !Exists(L"C:\\ApexOS\\setup.ini", FALSE)) {
        strcpy(CantText, "This ApexOS 2008 is running from the disc, not from the hard disk, so there's nothing to upgrade. "
                         "To install ApexOS 2008, restart and start the computer from this disc.");
        Page = PG_CANT;
    } else if (Was2003 && DiscEdition[0] && _stricmp(DiscEdition, InstalledEdition) && !(!_stricmp(DiscEdition, "MediaCenter") && !_stricmp(InstalledEdition, "Media Center"))) {
        _snprintf(CantText, sizeof(CantText), "This is the ApexOS 2008 %s disc, and this computer has ApexOS %s. Upgrade with the %s disc, or the Full disc.",
                  DiscEdition, InstalledEdition, InstalledEdition);
        Page = PG_CANT;
    } else if (InstalledMilestone > DiscMilestone) {
        _snprintf(CantText, sizeof(CantText), "This disc has ApexOS 2008 Milestone %u, older than the Milestone %u already on this computer. "
                  "Setup only upgrades to a newer ApexOS 2008.", DiscMilestone, InstalledMilestone);
        Page = PG_CANT;
    } else {
        _snwprintf(p, ARRAYSIZE(p), L"%sBOOT\\APXLDR.BIN", Disc);
        if (!Exists(p, FALSE)) { strcpy(CantText, "This doesn't look like an ApexOS 2008 disc: its BOOT folder is missing."); Page = PG_CANT; }
    }
}

static ULONG Permille;

/* ------------------------------------------------------------ the work */
typedef struct { WCHAR Rel[120]; BOOLEAN Dir; } ITEM;
#define MAX_ITEMS 3000
static ITEM *Items;
static ULONG ItemCount, ItemDone, Phase;
static ULONGLONG BytesDone;

static VOID Fail(PCSTR What, NTSTATUS St)
{
    CHAR why[96];
    ShStatusText(St, why, sizeof(why));
    _snprintf(FailText, sizeof(FailText), "%s\n\n%s\n\nThe computer still starts the ApexOS it had: the start-up files are only "
              "replaced at the end. Try again, or use System Restore.", What, why);
    Page = PG_FAILED;
    ShInvalidateWindow(&Win);
}

static BOOLEAN Component(PCSTR Name)
{
    if (!Components[0]) return TRUE;                 /* installed before components: everything */
    SIZE_T n = strlen(Name);
    for (PCSTR p = Components; *p;) {
        PCSTR e = strchr(p, ',');
        SIZE_T l = e ? (SIZE_T)(e - p) : strlen(p);
        if (l == n && !_strnicmp(p, Name, n)) return TRUE;
        if (!e) break;
        p = e + 1;
    }
    return FALSE;
}

/* what isn't copied: the edition's own pictures (already there), and parts left out at install */
static BOOLEAN Skip(PCWSTR Rel, BOOLEAN Dir)
{
    if (Was2003 && (!_wcsicmp(Rel, L"WEB\\EDITIONS") || !_wcsicmp(Rel, L"WEB\\EDITION.JPG") || !_wcsicmp(Rel, L"WEB\\EDTHUMB.AIM") || !_wcsicmp(Rel, L"EDITION.INI"))) return TRUE;
    if (!_wcsicmp(Rel, L"MEDIA\\PICTURES") || !_wcsicmp(Rel, L"MEDIA\\MUSIC") || !_wcsicmp(Rel, L"MEDIA\\VIDEOS")) return !Component("Media");
    if (!_wcsicmp(Rel, L"MEDIA\\SPACE") || !_wcsicmp(Rel, L"MEDIA\\SEA") || !_wcsicmp(Rel, L"MEDIA\\FIELD")) return !Component("Sounds");
    if (!_wcsicmp(Rel, L"PINBALL")) return !Component("Games");
    if (!Dir && !_wcsnicmp(Rel, L"WEB\\", 4) && !Component("Backgrounds")) {
        SIZE_T n = wcslen(Rel);
        if (n > 4 && !_wcsicmp(Rel + n - 4, L".JPG") && _wcsicmp(Rel, L"WEB\\LOGON.JPG")) {
            WCHAR there[160];
            _snwprintf(there, ARRAYSIZE(there), L"C:\\ApexOS\\%s", Rel);
            return !Exists(there, FALSE);                /* only the pictures it already has */
        }
    }
    return FALSE;
}

static VOID List(PCWSTR Rel, ULONG Depth)
{
    if (Depth > 8) return;
    WCHAR dir[200];
    _snwprintf(dir, ARRAYSIZE(dir), Rel[0] ? L"%sAPEX\\%s" : L"%sAPEX", Disc, Rel);
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'grpU');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[100];
            ULONG n = MIN(d->FileNameLength / 2, 99u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..") && ItemCount < MAX_ITEMS) {
                BOOLEAN isDir = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                WCHAR r[120];
                _snwprintf(r, ARRAYSIZE(r), Rel[0] ? L"%s\\%s" : L"%s%s", Rel, name);
                if (!Skip(r, isDir)) {
                    wcscpy(Items[ItemCount].Rel, r);
                    Items[ItemCount++].Dir = isDir;
                    if (isDir) List(r, Depth + 1);
                }
            }
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

static NTSTATUS WriteSectors(PDEVICE_OBJECT Dev, ULONG Lba, PVOID Data, ULONG Length)
{
    ULONG padded = (Length + 511) & ~511u;
    PUCHAR b = ExAllocatePoolZero(NonPagedPool, padded, 'grpU');
    if (!b) return STATUS_INSUFFICIENT_RESOURCES;
    memcpy(b, Data, Length);
    NTSTATUS st = STATUS_SUCCESS;
    for (ULONG off = 0; off < padded && NT_SUCCESS(st); off += 65536)     /* in pieces the disk drivers take */
        st = IoReadWriteDevice(Dev, TRUE, (ULONGLONG)Lba * 512 + off, b + off, MIN(padded - off, 65536u));
    ExFreePool(b);
    return st;
}

/* the boot manager, as Setup writes it (setup.c InstallBootManager): APXLDR with its table of start-up
   modules (compressed) in the sectors in front of the first partition, the MBR's code, C: active */
#define LDR_LBA         1
#define LDR_MAX_SECTORS 62
#define MODULES_LBA     64
static NTSTATUS WriteBootManager(VOID)
{
    static const PCSTR modules[] = {
        "\\APEX\\SYSTEM32\\APEXKRNL.EXE", "\\APEX\\FONTS\\APXUI.FNT", "\\APEX\\FONTS\\APXUIB.FNT",
        "\\APEX\\FONTS\\APXDISP.FNT", "\\APEX\\FONTS\\APXSMALL.FNT", "\\APEX\\FONTS\\APXMONO.FNT",
        "\\APEX\\CURSORS\\ARROW.AIM", "\\APEX\\SYSTEM32\\ORB.AIM", "\\APEX\\SYSTEM32\\ORBHOT.AIM",
        "\\APEX\\SYSTEM32\\ORBBIG.AIM", "\\APEX\\SYSTEM32\\LOGO.AIM", "\\APEX\\SYSTEM32\\LOGOBLK.AIM" };
    WCHAR path[200];
    PVOID ldr = NULL, mbrCode = NULL;
    ULONG ldrSize, mbrSize;
    NTSTATUS st;
    PDEVICE_OBJECT dev;
    if (!NT_SUCCESS(IoGetDeviceObjectPointer(L"\\Device\\Harddisk0\\Partition0", &dev))) return STATUS_NO_SUCH_DEVICE;
    PVOID work = ExAllocatePoolWithTag(NonPagedPool, APXLZ_WORK_BYTES, 'grpU');
    DISK_LAYOUT *lay = ExAllocatePoolWithTag(NonPagedPool, sizeof(DISK_LAYOUT), 'grpU');
    PUCHAR *packedMods = ExAllocatePoolZero(NonPagedPool, sizeof(PUCHAR) * ARRAYSIZE(modules), 'grpU');
    ULONG packedSize[ARRAYSIZE(modules)];
    ULONG partStart = 0xFFFFFFFF, part = 0;
    if (!work || !lay || !packedMods || !NT_SUCCESS(IoQueryDiskLayout(0, lay)) || !lay->Count) { st = STATUS_UNRECOGNIZED_VOLUME; goto out; }
    for (ULONG i = 0; i < lay->Count; i++) {
        partStart = MIN(partStart, (ULONG)lay->Partitions[i].StartLba);
        if (lay->Partitions[i].Letter == 'C') part = lay->Partitions[i].Number;
    }
    if (!part) { st = STATUS_OBJECT_NAME_NOT_FOUND; goto out; }
    _snwprintf(path, ARRAYSIZE(path), L"%sBOOT\\APXLDR.BIN", Disc);
    if (!NT_SUCCESS(st = IoReadWholeFile(path, &ldr, &ldrSize))) goto out;
    _snwprintf(path, ARRAYSIZE(path), L"%sBOOT\\APXMBR.BIN", Disc);
    if (!NT_SUCCESS(st = IoReadWholeFile(path, &mbrCode, &mbrSize))) goto out;
    ULONG ldrSectors = (ldrSize + 511) / 512;
    if (ldrSectors > LDR_MAX_SECTORS || mbrSize > 440) { st = STATUS_INVALID_IMAGE_FORMAT; goto out; }
    PUCHAR tbl = NULL;
    for (ULONG i = 0; i + 24 < ldrSize; i++) if (!memcmp((PUCHAR)ldr + i, "APXBOOTTABLE", 12)) { tbl = (PUCHAR)ldr + i; break; }
    if (!tbl) { st = STATUS_INVALID_IMAGE_FORMAT; goto out; }
    ULONG maxEntries = *(PULONG)(tbl + 12);
    if (maxEntries < ARRAYSIZE(modules) + 1) { st = STATUS_INVALID_IMAGE_FORMAT; goto out; }

    /* everything is read and packed first, so a missing file leaves the old boot area alone */
    ULONG lba = MODULES_LBA;
    for (ULONG i = 0; i < ARRAYSIZE(modules); i++) {
        WCHAR rel[64];
        RtlAnsiToUnicode(rel, ARRAYSIZE(rel), modules[i] + 1);
        _snwprintf(path, ARRAYSIZE(path), L"%s%s", Disc, rel);
        PVOID data;
        ULONG size;
        if (!NT_SUCCESS(st = IoReadWholeFile(path, &data, &size))) goto out;
        PUCHAR packed = ExAllocatePoolWithTag(NonPagedPool, APXLZ_BOUND(size), 'grpU');
        if (packed) {
            ULONG ps = apxlz_compress(data, size, packed, work);
            if (ps < size) { ExFreePool(data); data = packed; size = ps; }
            else ExFreePool(packed);
        }
        packedMods[i] = data;
        packedSize[i] = size;
        lba += (((size + 511) / 512) + 7) & ~7u;
        _snprintf(Current, sizeof(Current), "Preparing the start-up files (%u of %u)", i + 1, (ULONG)ARRAYSIZE(modules));
    }
    if (lba + 8 >= partStart) { st = STATUS_DISK_FULL; goto out; }

    /* the boot screen picked in Personalize, from the old boot area's EDITION.INI */
    ULONG bootScreen = 0;
    {
        PUCHAR old = ExAllocatePoolWithTag(NonPagedPool, LDR_MAX_SECTORS * 512, 'grpU');
        if (old && NT_SUCCESS(IoReadWriteDevice(dev, FALSE, LDR_LBA * 512, old, LDR_MAX_SECTORS * 512))) {
            for (ULONG i = 0; i + 24 < LDR_MAX_SECTORS * 512; i++) {
                if (memcmp(old + i, "APXBOOTTABLE", 12)) continue;
                ULONG cnt = *(PULONG)(old + i + 12);
                for (ULONG k = 0; k < cnt && k < 32 && i + 24 + (k + 1) * 48 <= LDR_MAX_SECTORS * 512; k++) {
                    PUCHAR e = old + i + 24 + k * 48;
                    if (strcmp((PCHAR)e + 8, "\\APEX\\EDITION.INI")) continue;
                    CHAR ini[512];
                    if (*(PULONG)(e + 4) <= sizeof(ini) && NT_SUCCESS(IoReadWriteDevice(dev, FALSE, (ULONGLONG)*(PULONG)e * 512, ini, 512))) {
                        ini[511] = 0;
                        PCHAR b = strstr(ini, "BootScreen=");
                        if (b) for (b += 11; *b >= '0' && *b <= '9'; b++) bootScreen = bootScreen * 10 + (ULONG)(*b - '0');
                    }
                }
                break;
            }
        }
        if (old) ExFreePool(old);
    }

    *(PULONG)(tbl + 16) = 9;
    PUCHAR entries = tbl + 24;
    memset(entries, 0, maxEntries * 48);
    lba = MODULES_LBA;
    for (ULONG i = 0; i < ARRAYSIZE(modules); i++) {
        if (!NT_SUCCESS(st = WriteSectors(dev, lba, packedMods[i], packedSize[i]))) goto out;
        PUCHAR e = entries + i * 48;
        *(PULONG)(e + 0) = lba;
        *(PULONG)(e + 4) = packedSize[i];
        strncpy((PCHAR)e + 8, modules[i], 39);
        lba += (((packedSize[i] + 511) / 512) + 7) & ~7u;
    }
    {
        CHAR ini[256];
        memset(ini, ' ', sizeof(ini));
        ULONG n = (ULONG)_snprintf(ini, sizeof(ini), "Edition=%s\r\nBootScreen=%u\r\n", NewEdition[0] ? NewEdition : InstalledEdition, bootScreen);
        ini[n] = ' ';
        ini[254] = '\r'; ini[255] = '\n';
        if (!NT_SUCCESS(st = WriteSectors(dev, lba, ini, 256))) goto out;
        PUCHAR e = entries + ARRAYSIZE(modules) * 48;
        *(PULONG)(e + 0) = lba;
        *(PULONG)(e + 4) = 256;
        strcpy((PCHAR)e + 8, "\\APEX\\EDITION.INI");
    }
    if (!NT_SUCCESS(st = WriteSectors(dev, LDR_LBA, ldr, ldrSize))) goto out;
    UCHAR mbr[512];
    if (!NT_SUCCESS(st = IoReadWriteDevice(dev, FALSE, 0, mbr, 512))) goto out;
    memcpy(mbr, mbrCode, mbrSize);
    for (ULONG i = 0; i + 12 < 440; i++)
        if (!memcmp(mbr + i, "APXMBR", 6)) { *(PUSHORT)(mbr + i + 8 + 2) = (USHORT)ldrSectors; break; }
    for (ULONG p = 0; p < 4; p++) mbr[446 + p * 16] = p + 1 == part ? 0x80 : 0x00;
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
    st = IoReadWriteDevice(dev, TRUE, 0, mbr, 512);
    CcPurgeDevice(dev);
    UpLdr = ldr;                                    /* with its boot table: for UEFI's copy (Finish) */
    UpLdrSize = ldrSize;
    ldr = NULL;
    DbgPrint("Upgrade: boot manager written (%u loader sectors, partition %u, first partition at %u): %08x\n", ldrSectors, part, partStart, st);
out:
    if (packedMods) { for (ULONG i = 0; i < ARRAYSIZE(modules); i++) if (packedMods[i]) ExFreePool(packedMods[i]); ExFreePool(packedMods); }
    if (ldr) ExFreePool(ldr);
    if (mbrCode) ExFreePool(mbrCode);
    if (work) ExFreePool(work);
    if (lay) ExFreePool(lay);
    ObDereferenceObject(dev);
    return st;
}

static VOID Finish(VOID)
{
    /* UEFI's boot files, where UEFI PCs start from: C: when it's FAT32, else the System Reserved partition
       (Milestone 38: an exFAT or NTFS ApexOS), which has no letter - it's reached by its device name */
    static const PCWSTR efi[] = { L"BOOTX64.EFI", L"BOOTIA32.EFI", L"grubx64.efi", L"mmx64.efi" };
    WCHAR root[48] = L"C:";
    DISK_LAYOUT *lay = ExAllocatePoolWithTag(NonPagedPool, sizeof(DISK_LAYOUT), 'grpU');
    if (lay && NT_SUCCESS(IoQueryDiskLayout(0, lay))) {
        BOOLEAN cFat = TRUE;
        for (ULONG i = 0; i < lay->Count; i++) if (lay->Partitions[i].Letter == 'C') cFat = lay->Partitions[i].Type != 0x07;
        if (!cFat)
            for (ULONG i = 0; i < lay->Count; i++)
                if (lay->Partitions[i].Type == 0xEF && lay->Partitions[i].DeviceName[0]) { wcsncpy(root, lay->Partitions[i].DeviceName, 40); root[40] = 0; break; }
    }
    if (lay) ExFreePool(lay);
    HANDLE h;
    WCHAR dir[96];
    _snwprintf(dir, ARRAYSIZE(dir), L"%s\\EFI", root);
    if (NT_SUCCESS(ZwCreateFile(&h, dir, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
    _snwprintf(dir, ARRAYSIZE(dir), L"%s\\EFI\\BOOT", root);
    if (NT_SUCCESS(ZwCreateFile(&h, dir, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
    for (ULONG i = 0; i < ARRAYSIZE(efi); i++) {
        WCHAR from[96], to[112];
        _snwprintf(from, ARRAYSIZE(from), L"%sEFI\\BOOT\\%s", Disc, efi[i]);
        _snwprintf(to, ARRAYSIZE(to), L"%s\\EFI\\BOOT\\%s", root, efi[i]);
        PVOID d;
        ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(from, &d, &n))) { IoWriteWholeFile(to, d, n); ExFreePool(d); }
    }
    if (UpLdr) {                                    /* the boot table for UEFI's boot manager */
        _snwprintf(dir, ARRAYSIZE(dir), L"%s\\BOOT", root);
        if (NT_SUCCESS(ZwCreateFile(&h, dir, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        _snwprintf(dir, ARRAYSIZE(dir), L"%s\\BOOT\\APXLDR.BIN", root);
        NTSTATUS ws = IoWriteWholeFile(dir, UpLdr, UpLdrSize);
        DbgPrint("Upgrade: %S: %08x\n", dir, ws);
    }
    /* setup.ini: when, and to what */
    PCHAR old;
    ULONG size;
    CHAR text[2048];
    ULONG n = 0;
    if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\setup.ini", (PVOID *)&old, &size))) {
        for (PCHAR p = old, end = old + size; p < end && n < sizeof(text) - 200;) {
            PCHAR line = p;
            while (p < end && *p != '\n') p++;
            ULONG ln = (ULONG)(p - line);
            if (p < end) p++;
            if (NewEdition[0] && (!_strnicmp(line, "ProductKey=", 11) || !_strnicmp(line, "Edition=", 8))) continue;
            if (!_strnicmp(line, "Build=", 6) || !_strnicmp(line, "UpgradedOn=", 11) || !_strnicmp(line, "Milestone=", 10) || !_strnicmp(line, "UpgradedFrom=", 13)) continue;
            ln = MIN(ln, (ULONG)sizeof(text) - 200 - n);
            memcpy(text + n, line, ln);
            n += ln;
            if (!ln || text[n - 1] != '\r') text[n++] = '\r';
            text[n++] = '\n';
        }
        ExFreePool(old);
        TIME_FIELDS tf;
        HalQueryRealTimeClock(&tf);
        if (NewEdition[0]) n += (ULONG)_snprintf(text + n, sizeof(text) - n, "ProductKey=%s\r\nEdition=%s\r\n", NewKey, NewEdition);
        n += (ULONG)_snprintf(text + n, sizeof(text) - n, "UpgradedOn=%u/%u/%u\r\nUpgradedFrom=%u\r\nMilestone=%u\r\nBuild=%u\r\n",
                              tf.Month, tf.Day, tf.Year, InstalledMilestone, DiscMilestone, (ULONG)APEX_BUILD_NUMBER);
        IoWriteWholeFile(L"C:\\ApexOS\\setup.ini", text, n);
    }
    if (!Was2003) {                                        /* from 97, 99 or 2003: ApexOS Basic, the look every first upgrade starts in */
        To2003Look(L"C:\\ApexOS\\settings.ini");
        Each(L"C:\\Users", UserTo2003, NULL);
    }
    {   /* the rest is ApexOS 2008's own, after the restart (upfinish.c) */
        CHAR up[256];
        ULONG un = (ULONG)_snprintf(up, sizeof(up), "; ApexOS 2008 Setup: the upgrade finishes at the next start\r\n[Upgrade]\r\nFrom=%s\r\nEdition=%s\r\nStage=1\r\n",
                                    InstalledProduct, NewEdition[0] ? NewEdition : InstalledEdition);
        IoWriteWholeFile(L"C:\\ApexOS\\UPFINISH.INI", up, un);
    }
    DbgPrint("Upgrade: ApexOS upgraded from Milestone %u to %u (%u items, %u KB)\n", InstalledMilestone, DiscMilestone, ItemCount, (ULONG)(BytesDone / 1024));
    Page = PG_DONE;
    Permille = 1000;
    ShPlaySound(SND_NOTIFY);
}

/* a restore point, made the way System Restore makes them (restore.c), so it works the same with
   any ApexOS from Milestone 27 on and needs nothing the older ApexOS may not have */
static ULONG RestoreFiles;
static VOID CopyTo(PCWSTR From, PCWSTR To)
{
    PVOID d;
    ULONG n;
    if (NT_SUCCESS(IoReadWholeFile(From, &d, &n))) { if (NT_SUCCESS(IoWriteWholeFile(To, d, n))) RestoreFiles++; ExFreePool(d); }
}
static VOID Each(PCWSTR Folder, EACH Fn, PVOID Ctx)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Folder, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'grpU');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[100];
            ULONG n = MIN(d->FileNameLength / 2, 99u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) Fn(Folder, name, (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, Ctx);
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}
static VOID MaxPoint(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Folder);
    if (!Dir || (Name[0] != 'R' && Name[0] != 'r') || (Name[1] != 'P' && Name[1] != 'p')) return;
    ULONG v = 0;
    for (PCWSTR p = Name + 2; *p >= '0' && *p <= '9'; p++) v = v * 10 + (ULONG)(*p - '0');
    if (v > *(PULONG)Ctx) *(PULONG)Ctx = v;
}
static WCHAR PointDir[80];
static VOID SaveIni(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    SIZE_T n = wcslen(Name);
    if (Dir || n < 5 || _wcsicmp(Name + n - 4, L".ini")) return;
    WCHAR a[200], b[200];
    _snwprintf(a, ARRAYSIZE(a), L"%s\\%s", Folder, Name);
    _snwprintf(b, ARRAYSIZE(b), L"%s\\FILES\\%s", PointDir, Name);
    CopyTo(a, b);
}
static VOID SaveTheme(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Dir) return;
    WCHAR a[200], b[200];
    _snwprintf(a, ARRAYSIZE(a), L"%s\\%s", Folder, Name);
    _snwprintf(b, ARRAYSIZE(b), L"%s\\FILES\\Themes\\%s", PointDir, Name);
    CopyTo(a, b);
}
static VOID SaveUser(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Dir) return;
    WCHAR a[200], b[200];
    _snwprintf(a, ARRAYSIZE(a), L"%s\\%s\\settings.ini", Folder, Name);
    _snwprintf(b, ARRAYSIZE(b), L"%s\\FILES\\Users\\%s.ini", PointDir, Name);
    CopyTo(a, b);
}
/* ApexOS 2008 starts in ApexOS Basic (Aero once the computer's found able, in Personalization), in 32-bit colour: an upgraded Apex99 is changed to it, the same
   as a new install (the rest of each settings.ini is kept) */
static VOID To2003Look(PCWSTR Path)
{
    PCHAR old;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(Path, (PVOID *)&old, &size))) return;
    PCHAR text = ExAllocatePool(NonPagedPool, size + 256);
    if (!text) { ExFreePool(old); return; }
    ULONG n = 0;
    BOOLEAN colors = FALSE;
    for (PCHAR p = old, end = old + size; p < end;) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        ULONG ln = (ULONG)(p - line);
        if (p < end) p++;
        if (ln && line[ln - 1] == '\r') ln--;
        if (!_strnicmp(line, "Theme=", 6)) n += (ULONG)_snprintf(text + n, 32, "Theme=0\r\n");
        else if (!_strnicmp(line, "ThemeName=", 10)) n += (ULONG)_snprintf(text + n, 64, "ThemeName=ApexOS Basic\r\n");
        else if (!_strnicmp(line, "Colors=", 7)) { n += (ULONG)_snprintf(text + n, 32, "Colors=32\r\n"); colors = TRUE; }
        else {
            if (!colors && ln == 9 && !_strnicmp(line, "[Display]", 9)) { memcpy(text + n, "[Display]\r\nColors=32\r\n", 22); n += 22; colors = TRUE; continue; }
            memcpy(text + n, line, ln); n += ln;
            text[n++] = '\r'; text[n++] = '\n';
        }
    }
    IoWriteWholeFile(Path, text, n);
    ExFreePool(text);
    ExFreePool(old);
}
static VOID UserTo2003(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Dir) return;
    WCHAR a[200];
    _snwprintf(a, ARRAYSIZE(a), L"%s\\%s\\settings.ini", Folder, Name);
    To2003Look(a);
}
static VOID MkDir(PCWSTR Path) { HANDLE h; if (NT_SUCCESS(ZwCreateFile(&h, Path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h); }
static VOID MakeRestorePoint(VOID)
{
    ULONG num = 0;
    MkDir(L"C:\\ApexOS\\Restore");
    Each(L"C:\\ApexOS\\Restore", MaxPoint, &num);
    num++;
    _snwprintf(PointDir, ARRAYSIZE(PointDir), L"C:\\ApexOS\\Restore\\RP%03u", num);
    WCHAR p[120];
    MkDir(PointDir);
    _snwprintf(p, ARRAYSIZE(p), L"%s\\FILES", PointDir); MkDir(p);
    _snwprintf(p, ARRAYSIZE(p), L"%s\\FILES\\Themes", PointDir); MkDir(p);
    _snwprintf(p, ARRAYSIZE(p), L"%s\\FILES\\Users", PointDir); MkDir(p);
    RestoreFiles = 0;
    Each(L"C:\\ApexOS", SaveIni, NULL);
    Each(L"C:\\ApexOS\\Themes", SaveTheme, NULL);
    Each(L"C:\\Users", SaveUser, NULL);
    TIME_FIELDS t = { 0 };
    HalQueryRealTimeClock(&t);
    static const USHORT before[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    ULONG y = t.Year >= 2000 ? t.Year - 2000u : 0;
    ULONG day = y * 365 + (y + 3) / 4 + before[(t.Month - 1) % 12] + t.Day + (t.Month > 2 && t.Year % 4 == 0 ? 1 : 0);
    CHAR progs[256] = "";
    ULONG pn = 0;
    for (ULONG i = 0; i < ShProductCount && pn + 2 < sizeof(progs); i++)
        pn += (ULONG)_snprintf(progs + pn, sizeof(progs) - pn, "%s%s", i ? "|" : "", ShProducts[i].Name);
    CHAR ini[600];
    ULONG n = (ULONG)_snprintf(ini, sizeof(ini),
        "; an ApexOS 2008 restore point (System Restore)\r\n[Point]\r\nDescription=Before upgrading to ApexOS 2008 Milestone %u\r\nType=Upgrade\r\n"
        "When=%04u-%02u-%02u %02u:%02u\r\nDay=%u\r\nPrograms=%s\r\nFiles=%u\r\n",
        DiscMilestone, t.Year, t.Month, t.Day, t.Hour, t.Minute, day, progs, RestoreFiles);
    _snwprintf(p, ARRAYSIZE(p), L"%s\\POINT.INI", PointDir);
    NTSTATUS st = IoWriteWholeFile(p, ini, n);
    DbgPrint("Upgrade: restore point %u, %u files: %08x\n", num, RestoreFiles, st);
}

/* one step per pass: a file, or the next part */
static VOID Step(VOID)
{
    if (Phase == 0) {                                       /* the restore point, and the list of files */
        strcpy(Current, "Making a restore point");
        MakeRestorePoint();
        Items = ExAllocatePoolWithTag(NonPagedPool, sizeof(ITEM) * MAX_ITEMS, 'grpU');
        if (!Items) { Fail("There isn't enough memory to upgrade.", STATUS_INSUFFICIENT_RESOURCES); return; }
        ItemCount = ItemDone = 0;
        BytesDone = 0;
        List(L"", 0);
        if (ItemCount < 10) { Fail("The disc's ApexOS 2008 files couldn't be read.", STATUS_NO_MEDIA_IN_DEVICE); return; }
        Phase = 1;
        Permille = 20;
        return;
    }
    if (Phase == 1) {                                       /* the files, a few at a time */
        for (int k = 0; k < 4 && ItemDone < ItemCount; k++, ItemDone++) {
            ITEM *it = &Items[ItemDone];
            WCHAR from[200], to[200];
            _snwprintf(from, ARRAYSIZE(from), L"%sAPEX\\%s", Disc, it->Rel);
            _snwprintf(to, ARRAYSIZE(to), L"C:\\ApexOS\\%s", it->Rel);
            if (it->Dir) {
                HANDLE h;
                if (NT_SUCCESS(ZwCreateFile(&h, to, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
                continue;
            }
            ShUtf16ToUtf8(Current, sizeof(Current), it->Rel, (ULONG)wcslen(it->Rel));
            PVOID d;
            ULONG n;
            NTSTATUS st = IoReadWholeFile(from, &d, &n);
            if (NT_SUCCESS(st)) { st = IoWriteWholeFile(to, d, n); ExFreePool(d); BytesDone += n; }
            if (!NT_SUCCESS(st)) {
                CHAR m[200];
                _snprintf(m, sizeof(m), "%s couldn't be copied.", Current);
                Fail(m, st);
                return;
            }
        }
        Permille = 20 + ItemDone * 880 / MAX(ItemCount, 1u);
        if (ItemDone >= ItemCount) Phase = 2;
        return;
    }
    if (Phase == 2) {
        strcpy(Current, "Writing the start-up files in front of drive C:");
        Permille = 920;
        NTSTATUS st = WriteBootManager();
        if (!NT_SUCCESS(st)) {
            Fail(st == STATUS_DISK_FULL ? "There isn't room in front of drive C: for the new start-up files. ApexOS 2008's files are "
                                          "updated, but the computer still starts the old version." :
                                          "The new start-up files couldn't be written.", st);
            return;
        }
        Phase = 3;
        return;
    }
    Finish();
}


/* ------------------------------------------------------------ the look (ApexOS 2008: Windows Vista's Setup, run from the desktop)
 *
 * One window, "Install ApexOS 2008", page after page, the way Windows Vista's Setup went when it was started from the desktop
 * of the release before:
 *
 *   Install now          the picture, the mark, the big Install now button, "What to know before installing" and
 *                        "Check compatibility online"
 *   Get important updates for installation    go online for the latest updates (recommended) / don't
 *   Type your product key for activation       (the key says which edition: it must be this disc's, or any on the Full disc)
 *   Please read the license terms
 *   Which type of installation do you want?    Upgrade / Custom (advanced)
 *   Compatibility Report
 *   Upgrading ApexOS 2008...                      Copying ApexOS files (with a percentage), Gathering files, Expanding files, Installing features and updates, Completing upgrade...
 * and then the restart. After it ApexOS 2008 carries on with the same list (upfinish.c).
 */
static ULONG Permille;
enum { PG_START = 10, PG_UPDATES, PG_SEARCH, PG_KEY, PG_LICENSE, PG_TYPE, PG_COMPAT, PG_UPGRADING, PG_RESTART };
static int Pg = PG_START;
static BOOLEAN Accepted, AutoActivate = TRUE;
static SH_EDIT KeyEdit;
static CHAR KeyMsg[160];
static ULONGLONG PageAt, GatherAt;
static LONG LicTop;
static WCHAR PicPath[96];                           /* the disc's own desktop picture, behind Install now */
static PSURFACE Pic;                                /* (loaded at the first paint, the size of the window) */
static ULONG Since(ULONGLONG t) { return (ULONG)(ShTicks() - t); }

static const CHAR LicText[] =
    "APEXSOFT SOFTWARE LICENSE TERMS\nApexOS 2008\n\n"
    "These license terms are an agreement between ApexSoft and you. Please read them. They apply to the software named "
    "above, which includes the media on which you received it, if any. By using the software, you accept these terms. "
    "If you do not accept them, do not use the software.\n\n"
    "1. OVERVIEW. The software is licensed on a per copy per device basis. ApexOS 2008 is free software: you may share it, "
    "study it and change it under the terms of the GNU General Public License, version 2 or later.\n\n"
    "2. UPGRADE. To use upgrade software, you must first be licensed for the software that is eligible for the upgrade. "
    "Upon upgrade, this agreement takes the place of the agreement for the software you upgraded from. After you upgrade, "
    "you may no longer use the software you upgraded from.\n\n"
    "3. ACTIVATION. Activation associates the use of the software with a specific device. ApexOS 2008 checks your product "
    "key; nothing is sent anywhere.\n\n"
    "4. DISCLAIMER OF WARRANTY. The software is licensed \"as-is.\" You bear the risk of using it. ApexSoft gives no "
    "express warranties, guarantees or conditions.";

/* the product key: the disc's own check (prodkey.c), so the older ApexOS needn't know ApexOS 2008's keys */
static const CHAR KeyAlpha[] = "BCDFGHJKMPQRTVWXY2346789";
static const struct { PCSTR Salt, Edition; } Salts[] = { { "ApexOS 2008 Home Basic:", "Home Basic" }, { "ApexOS 2008 Home Premium:", "Home Premium" }, { "ApexOS 2008 Business:", "Business" }, { "ApexOS 2008 Ultimate:", "Ultimate" } };
static PCSTR KeyEditionOf(PCSTR In)
{
    CHAR k[32];
    ULONG n = 0;
    for (PCSTR p = In; *p; p++) {
        if (*p == '-' || *p == ' ') continue;
        if (n >= 25) return NULL;
        CHAR c = *p;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (!strchr(KeyAlpha, c)) return NULL;
        k[n++] = c;
    }
    if (n != 25) return NULL;
    for (ULONG e = 0; e < ARRAYSIZE(Salts); e++) {
        ULONG h = 0x811C9DC5;
        for (PCSTR s = Salts[e].Salt; *s; s++) { h ^= (UCHAR)*s; h *= 0x01000193; }
        for (int i = 0; i < 20; i++) { h ^= (UCHAR)k[i]; h *= 0x01000193; }
        h %= 24u * 24 * 24 * 24 * 24;
        BOOLEAN ok = TRUE;
        for (int i = 24; i >= 20 && ok; i--) { if (k[i] != KeyAlpha[h % 24]) ok = FALSE; h /= 24; }
        if (ok) return Salts[e].Edition;
    }
    return NULL;
}

static LONG Wrapped(PSURFACE s, PAPXFONT f, LONG x, LONG y, LONG MaxW, PCSTR Text, ULONG Color)
{
    CHAR line[256];
    PCSTR p = Text;
    while (*p) {
        ULONG n = 0, lastSpace = 0;
        PCSTR lastP = NULL;
        while (*p && *p != '\n' && n < sizeof(line) - 1) {
            line[n++] = *p;
            line[n] = 0;
            if (*p == ' ') { lastSpace = n - 1; lastP = p; }
            if (FontMeasure(f, line) > MaxW && lastP) { n = lastSpace; line[n] = 0; p = lastP; break; }
            p++;
        }
        line[n] = 0;
        FontDraw(s, f, x, y, line, Color);
        y += f->LineHeight + 2;
        if (*p == ' ' || *p == '\n') p++;
    }
    return y;
}

/* ---------------------------------------------------- drawing pieces */
#define TITLE_INK RGB(0, 51, 153)
#define INK       RGB(30, 30, 30)
#define DIM       RGB(110, 110, 110)
static RECT Body(RECT c) { return (RECT){ c.left + 40, c.top + 76, c.right - 32, c.bottom - 56 }; }
static RECT NextBtn(RECT c) { return MakeRect(c.right - 104, c.bottom - 40, 88, 26); }
static RECT BackBtn(RECT c) { return MakeRect(c.left + 10, c.top + 12, 30, 30); }
static RECT Link(RECT c, int i) { RECT b = Body(c); return MakeRect(b.left, b.top + 54 + i * 82, b.right - b.left, 74); }   /* the command links */
static RECT KeyBox(RECT c) { RECT b = Body(c); return MakeRect(b.left, b.top + 70, 300, 26); }
static RECT LicBox(RECT c) { RECT b = Body(c); return MakeRect(b.left, b.top + 4, b.right - b.left, b.bottom - b.top - 40); }
static RECT Check1(RECT c) { RECT b = Body(c); return MakeRect(b.left, Pg == PG_LICENSE ? b.bottom - 24 : b.top + 150, 320, 20); }
static RECT InstallNow(RECT c)       /* as wide as its arrow and words, with room either side */
{
    LONG w = 24 + 28 + 12 + FontMeasure(Apxw.FontDisplay, "Install now") + 28;
    return MakeRect((c.left + c.right - w) / 2, c.top + (c.bottom - c.top) / 2 + 10, w, 54);
}
static RECT StartLink(RECT c, int i) { return MakeRect(c.left + 30, c.bottom - 86 + i * 24, 320, 20); }

static VOID RoundArrow(PSURFACE s, RECT b, BOOLEAN Hot, BOOLEAN Back)
{
    LONG r = (b.bottom - b.top) / 2;
    GdiRoundRect(s, b, r, Hot ? RGB(120, 190, 250) : RGB(80, 150, 230), Hot ? RGB(20, 100, 200) : RGB(16, 70, 160));
    GdiRoundRect(s, MakeRect(b.left + 3, b.top + 2, b.right - b.left - 6, (b.bottom - b.top) / 2 - 2), r, ARGB(140, 255, 255, 255), ARGB(10, 255, 255, 255));
    LONG cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2;
    for (LONG k = 0; k < 6; k++) {
        LONG x = Back ? cx - 5 + k : cx + 5 - k;
        GdiFillRect(s, MakeRect(x, cy - k, 1, 2 * k + 1), RGB(255, 255, 255));
    }
    GdiFillRect(s, MakeRect(Back ? cx : cx - 7, cy - 2, 7, 5), RGB(255, 255, 255));
}
static VOID GreenArrow(PSURFACE s, LONG x, LONG y)
{
    for (LONG k = 0; k < 8; k++) GdiFillRect(s, MakeRect(x + 8 + k, y + k, 1, 16 - 2 * k), RGB(30, 160, 50));
    GdiFillRect(s, MakeRect(x, y + 5, 9, 6), RGB(30, 160, 50));
}
static VOID CheckBox(PSURFACE s, LONG x, LONG y, BOOLEAN On)
{
    GdiFillRect(s, MakeRect(x, y, 13, 13), RGB(255, 255, 255));
    GdiRoundFrame(s, MakeRect(x, y, 13, 13), 0, RGB(110, 120, 135));
    if (On) {
        for (LONG k = 0; k < 3; k++) GdiFillRect(s, MakeRect(x + 3 + k, y + 5 + k, 2, 2), RGB(30, 60, 140));
        for (LONG k = 0; k < 5; k++) GdiFillRect(s, MakeRect(x + 5 + k, y + 7 - k, 2, 2), RGB(30, 60, 140));
    }
}
static VOID Tick16(PSURFACE s, LONG x, LONG y, ULONG Ink)
{
    for (LONG k = 0; k < 3; k++) GdiFillRect(s, MakeRect(x + 2 + k, y - 6 + k, 2, 2), Ink);
    for (LONG k = 0; k < 7; k++) GdiFillRect(s, MakeRect(x + 5 + k, y - 4 - k, 2, 2), Ink);
}

/* what upgrading shows: the five lines, the one being done in bold with its percentage */
static VOID PaintUpgrading(PSURFACE s, RECT b, int Cur, ULONG Pct, PCSTR Status)
{
    static PCSTR const items[5] = { "Copying ApexOS files", "Gathering files", "Expanding files", "Installing features and updates", "Completing upgrade..." };
    LONG mw = b.right - b.left;
    Wrapped(s, Apxw.FontUi, b.left, b.top + 8, mw, "Your computer will restart several times. This might take several hours.", INK);
    for (int i = 0; i < 5; i++) {
        LONG y = b.top + 60 + i * 26;
        if (i < Cur) Tick16(s, b.left, y, RGB(30, 140, 40));
        CHAR line[96];
        if (i == Cur) _snprintf(line, sizeof(line), "%s (%u%%)", items[i], Pct); else strcpy(line, items[i]);
        FontDraw(s, i == Cur ? Apxw.FontUiBold : Apxw.FontUi, b.left + 22, y, line, i <= Cur ? INK : RGB(160, 160, 160));
    }
    if (Status && Status[0]) FontDrawFit(s, Apxw.FontSmall, b.left + 22, b.top + 210, Status, DIM, mw - 22);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (Pg == PG_START) {                               /* the picture, the mark, Install now */
        if (!Pic && PicPath[0] && !(Pic = ShLoadFillPicture(PicPath, c.right - c.left, c.bottom - c.top))) PicPath[0] = 0;
        if (Pic) GdiBlit(s, c.left, c.top, Pic);
        else GdiGradientRect(s, c, RGB(10, 50, 90), RGB(20, 120, 90));
        GdiFillRect(s, c, ARGB(60, 0, 20, 40));
        if (BigIcon) GdiDrawImageScaled(s, BigIcon, MakeRect((c.left + c.right) / 2 - 150, c.top + 70, 64, 64), 255);
        FontDrawGlow(s, Apxw.FontDisplay, (c.left + c.right) / 2 - 76, c.top + 114, "ApexOS 2008", RGB(255, 255, 255), ARGB(140, 0, 30, 60));
        RECT b = InstallNow(c);
        BOOLEAN hot = w->Hot == 20;
        GdiRoundRect(s, MakeRect(b.left - 2, b.top - 2, b.right - b.left + 4, b.bottom - b.top + 4), 10, ARGB(90, 255, 255, 255), ARGB(40, 255, 255, 255));
        GdiRoundRect(s, b, 8, hot ? RGB(90, 170, 250) : RGB(50, 130, 220), hot ? RGB(20, 90, 190) : RGB(14, 64, 150));
        GdiRoundRect(s, MakeRect(b.left + 2, b.top + 2, b.right - b.left - 4, (b.bottom - b.top) / 2), 7, ARGB(130, 255, 255, 255), ARGB(20, 255, 255, 255));
        RoundArrow(s, MakeRect(b.left + 24, b.top + 13, 28, 28), hot, FALSE);
        FontDraw(s, Apxw.FontDisplay, b.left + 64, b.top + 36, "Install now", RGB(255, 255, 255));
        static PCSTR const links[2] = { "What to know before installing ApexOS 2008", "Check compatibility online" };
        for (int i = 0; i < 2; i++) {
            RECT l = StartLink(c, i);
            FontDraw(s, Apxw.FontUi, l.left, l.top + 15, links[i], w->Hot == 21 + i ? RGB(255, 255, 255) : RGB(200, 228, 255));
            if (w->Hot == 21 + i) GdiFillRect(s, MakeRect(l.left, l.top + 17, FontMeasure(Apxw.FontUi, links[i]), 1), RGB(255, 255, 255));
        }
        FontDraw(s, Apxw.FontSmall, c.left + 30, c.bottom - 18, "Copyright (C) 2008 ApexSoft. All rights reserved.", RGB(200, 220, 230));
        return;
    }
    GdiFillRect(s, c, RGB(255, 255, 255));
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, 6), RGB(80, 170, 200), RGB(255, 255, 255));
    if (Pg != PG_UPGRADING && Pg != PG_RESTART && Page != PG_CANT) RoundArrow(s, BackBtn(c), w->Hot == EL_BACK, TRUE);
    static PCSTR const titles[] = { "", "Get important updates for installation", "Get important updates for installation",
        "Type your product key for activation", "Please read the license terms", "Which type of installation?",
        "Compatibility Report", "Upgrading ApexOS 2008...", "Upgrading ApexOS 2008..." };
    FontDrawFit(s, Apxw.FontDisplay, c.left + 50, c.top + 38, Page == PG_CANT ? "Setup can't upgrade this computer" : titles[Pg - PG_START], TITLE_INK, c.right - c.left - 70);
    RECT b = Body(c);
    LONG mw = b.right - b.left;
    if (Page == PG_CANT) Wrapped(s, Apxw.FontUi, b.left, b.top + 10, mw, CantText, INK);
    else switch (Pg) {
    case PG_UPDATES: {
        Wrapped(s, Apxw.FontUi, b.left, b.top + 8, mw, "These updates can help make sure that ApexOS 2008 installs successfully.", INK);
        static PCSTR const t[2] = { "Go online to get the latest updates for installation (recommended)", "Do not get the latest updates for installation" };
        static PCSTR const d[2] = { "Get the latest updates to help make sure the installation goes well. (Your computer must be connected to the Internet.)",
                                    "Without these updates, the installation might not go as well." };
        for (int i = 0; i < 2; i++) {
            RECT l = Link(c, i);
            if (w->Hot == 30 + i) { GdiRoundRect(s, l, 3, RGB(240, 248, 254), RGB(222, 238, 252)); GdiRoundFrame(s, l, 3, RGB(150, 200, 240)); }
            GreenArrow(s, l.left + 8, l.top + 10);
            FontDrawFit(s, Apxw.FontUiBold, l.left + 34, l.top + 22, t[i], TITLE_INK, l.right - l.left - 40);
            Wrapped(s, Apxw.FontSmall, l.left + 34, l.top + 42, l.right - l.left - 40, d[i], INK);
        }
        break;
    }
    case PG_SEARCH: {
        ULONG ms = Since(PageAt);
        Wrapped(s, Apxw.FontUi, b.left, b.top + 8, mw, ms < 3500 ? "Searching for installation updates..." :
                "There are no updates for this installation. Setup will continue with the files on this disc.", INK);
        RECT bar = MakeRect(b.left, b.top + 50, mw, 12);
        GdiRoundRect(s, bar, 3, RGB(236, 236, 236), RGB(218, 218, 218));
        LONG x = bar.left + (LONG)(ms / 60 % 30) * (bar.right - bar.left) / 30 - 50;
        RECT seg = MakeRect(MAX(x, bar.left), bar.top + 1, 100, 10);
        if (seg.right > bar.right) seg.right = bar.right;
        if (ms < 3500 && seg.right > seg.left) GdiRoundRect(s, seg, 3, RGB(140, 230, 120), RGB(30, 160, 40));
        break;
    }
    case PG_KEY: {
        Wrapped(s, Apxw.FontUi, b.left, b.top + 8, mw, "You can find your product key on the back of the disc's case, or in the README that came with it.", INK);
        FontDraw(s, Apxw.FontUi, b.left, b.top + 60, "Product key (dashes will be added automatically):", INK);
        ShEditPaint(s, KeyBox(c), &KeyEdit, TRUE, (Since(0) / 500) & 1);
        FontDraw(s, Apxw.FontSmall, b.left, b.top + 118, "The product key sticker looks like this:  XXXXX-XXXXX-XXXXX-XXXXX-XXXXX", DIM);
        RECT k = Check1(c);
        CheckBox(s, k.left, k.top + 3, AutoActivate);
        FontDraw(s, Apxw.FontUi, k.left + 20, k.top + 15, "Automatically activate ApexOS 2008 when I'm online", INK);
        if (KeyMsg[0]) Wrapped(s, Apxw.FontUi, b.left, b.top + 190, mw, KeyMsg, RGB(180, 30, 30));
        break;
    }
    case PG_LICENSE: {
        RECT l = LicBox(c);
        GdiFillRect(s, l, RGB(255, 255, 255));
        GdiRoundFrame(s, l, 0, RGB(171, 173, 179));
        RECT clip = s->Clip, lc;
        IntersectRect(&lc, &clip, &(RECT){ l.left + 1, l.top + 1, l.right - 1, l.bottom - 1 });
        GdiSetClip(s, &lc);
        Wrapped(s, Apxw.FontSmall, l.left + 8, l.top + 16 - LicTop, l.right - l.left - 20, LicText, INK);
        GdiSetClip(s, &clip);
        RECT k = Check1(c);
        CheckBox(s, k.left, k.top + 3, Accepted);
        FontDraw(s, Apxw.FontUi, k.left + 20, k.top + 15, "I accept the license terms", INK);
        break;
    }
    case PG_TYPE: {
        static PCSTR const t[2] = { "Upgrade", "Custom (advanced)" };
        static PCSTR const d[2] = { "Upgrade to a newer version of ApexOS and keep your files, settings, and programs. The option to upgrade is "
                                    "only available when an existing version of ApexOS is running.",
                                    "Install a clean copy of ApexOS, select where you want to install it, or make changes to disks and "
                                    "partitions. To do this, start the computer from this disc." };
        for (int i = 0; i < 2; i++) {
            RECT l = Link(c, i);
            l.top -= 40; l.bottom -= 40;
            l.bottom += 14;
            if (w->Hot == 30 + i) { GdiRoundRect(s, l, 3, RGB(240, 248, 254), RGB(222, 238, 252)); GdiRoundFrame(s, l, 3, RGB(150, 200, 240)); }
            if (BigIcon) GdiDrawImageScaled(s, BigIcon, MakeRect(l.left + 8, l.top + 10, 32, 32), i == 0 ? 255 : 150);
            FontDraw(s, Apxw.FontDisplay, l.left + 52, l.top + 30, t[i], TITLE_INK);
            Wrapped(s, Apxw.FontSmall, l.left + 52, l.top + 50, l.right - l.left - 60, d[i], INK);
        }
        break;
    }
    case PG_COMPAT: {
        Wrapped(s, Apxw.FontUi, b.left, b.top + 8, mw, "Setup checked your programs and devices for compatibility with ApexOS 2008.", INK);
        RECT r = MakeRect(b.left, b.top + 46, mw, 150);
        GdiFillRect(s, r, RGB(255, 255, 255));
        GdiRoundFrame(s, r, 0, RGB(171, 173, 179));
        CHAR m[400];
        _snprintf(m, sizeof(m), "No compatibility issues were found.\n\nYour files, settings and programs will be kept. %s is upgraded to %s%s%s.", InstalledProduct, "ApexOS 2008", NewEdition[0] ? " " : "", NewEdition);
        Tick16(s, r.left + 12, r.top + 22, RGB(30, 140, 40));
        Wrapped(s, Apxw.FontUi, r.left + 32, r.top + 20, mw - 44, m, INK);
        break;
    }
    case PG_UPGRADING: case PG_RESTART: {
        int cur = Page == PG_DONE || Pg == PG_RESTART ? 2 : Phase < 2 ? 0 : 1;
        ULONG pct = cur == 0 ? MIN(Permille, 900u) * 100 / 900 : cur == 1 ? MIN(Since(GatherAt) / 40, 100u) : 0;
        if (Pg == PG_RESTART) {
            ULONG left = Since(PageAt) < 10000 ? (10000 - Since(PageAt) + 999) / 1000 : 0;
            CHAR m[120];
            _snprintf(m, sizeof(m), "ApexOS 2008 needs to restart to continue. Restarting in %u second%s...", left, left == 1 ? "" : "s");
            PaintUpgrading(s, b, 2, 0, m);
        } else PaintUpgrading(s, b, cur, pct, Page == PG_FAILED ? FailText : Current);
        if (Page == PG_FAILED) Wrapped(s, Apxw.FontUi, b.left, b.top + 230, mw, FailText, RGB(180, 30, 30));
        break;
    }
    }
    GdiFillRect(s, MakeRect(c.left, c.bottom - 52, c.right - c.left, 52), RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(c.left, c.bottom - 52, c.right - c.left, 1), RGB(223, 223, 223));
    if (Page == PG_CANT || Page == PG_FAILED) ShDrawButton(s, NextBtn(c), "Close", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
    else if (Pg == PG_KEY || Pg == PG_LICENSE || Pg == PG_COMPAT || (Pg == PG_SEARCH && Since(PageAt) >= 3500))
        ShDrawButton(s, NextBtn(c), "Next", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (Pg == PG_START) {
        r = InstallNow(c); if (PtInRect(&r, x, y)) return 20;
        for (int i = 0; i < 2; i++) { r = StartLink(c, i); if (PtInRect(&r, x, y)) return 21 + i; }
        return 0;
    }
    r = NextBtn(c); if (PtInRect(&r, x, y)) return EL_NEXT;
    if (Pg == PG_UPGRADING || Pg == PG_RESTART || Page == PG_CANT) return 0;
    r = BackBtn(c); if (PtInRect(&r, x, y)) return EL_BACK;
    if (Pg == PG_UPDATES) for (int i = 0; i < 2; i++) { r = Link(c, i); if (PtInRect(&r, x, y)) return 30 + i; }
    if (Pg == PG_TYPE) for (int i = 0; i < 2; i++) { r = Link(c, i); r.top -= 40; r.bottom -= 26; if (PtInRect(&r, x, y)) return 30 + i; }
    if (Pg == PG_KEY || Pg == PG_LICENSE) { r = Check1(c); if (PtInRect(&r, x, y)) return 40; }
    if (Pg == PG_KEY) { r = KeyBox(c); if (PtInRect(&r, x, y)) return 41; }
    return 0;
}

static VOID StartUpgrade(PVOID Ctx, BOOLEAN Allowed)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Allowed) return;
    Pg = PG_UPGRADING;
    Page = PG_WORK;
    Phase = 0;
    Permille = 5;
    strcpy(Current, "Getting ready");
    ShInvalidateWindow(&Win);
}
static VOID Go(int P) { Pg = P; PageAt = ShTicks(); ShInvalidateWindow(&Win); }
static VOID Next_(VOID)
{
    static PCSTR const ok[] = { "OK" };
    switch (Pg) {
    case PG_SEARCH: if (Since(PageAt) >= 3500) Go(PG_KEY); break;
    case PG_KEY: {
        PCSTR ed = KeyEditionOf(KeyEdit.Text);
        if (!ed) { strcpy(KeyMsg, "The product key you typed can't be used for this installation. Check the key and type it again."); ShInvalidateWindow(&Win); return; }
        if (DiscEdition[0] && _stricmp(ed, DiscEdition) && !(!_stricmp(DiscEdition, "MediaCenter") && !_stricmp(ed, "Media Center"))) {
            _snprintf(KeyMsg, sizeof(KeyMsg), "That's a key for ApexOS 2008 %s; this is the %s disc. Type a %s key, or use the Full disc.", ed, DiscEdition, DiscEdition);
            ShInvalidateWindow(&Win);
            return;
        }
        if (Was2003 && _stricmp(ed, InstalledEdition)) {
            _snprintf(KeyMsg, sizeof(KeyMsg), "This computer has ApexOS 2008 %s. Type a key for that edition.", InstalledEdition);
            ShInvalidateWindow(&Win);
            return;
        }
        if (!Was2003) {
            strncpy(NewEdition, ed, sizeof(NewEdition) - 1);
            ULONG n = 0;
            for (PCSTR p = KeyEdit.Text; *p && n < 29; p++) { if (*p == '-' || *p == ' ') continue; if (n && n % 6 == 5) NewKey[n++] = '-'; NewKey[n++] = (*p >= 'a' && *p <= 'z') ? *p - 32 : *p; }
            NewKey[n] = 0;
        }
        Go(PG_LICENSE);
        break;
    }
    case PG_LICENSE: if (Accepted) Go(PG_TYPE); break;
    case PG_COMPAT:
        if (ShIsAdmin()) StartUpgrade(NULL, TRUE);
        else ShElevate("Install ApexOS 2008", BigIcon ? BigIcon : ShIcons.Setup, StartUpgrade, NULL);
        break;
    default: UNREFERENCED_PARAMETER(ok); break;
    }
}
static VOID Back_(VOID)
{
    switch (Pg) {
    case PG_UPDATES: Go(PG_START); break;
    case PG_SEARCH: case PG_KEY: Go(PG_UPDATES); break;
    case PG_LICENSE: Go(PG_KEY); break;
    case PG_TYPE: Go(PG_LICENSE); break;
    case PG_COMPAT: Go(PG_TYPE); break;
    }
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    static PCSTR const ok[] = { "OK" };
    if (Page == PG_CANT && Pg != PG_START) { if (id == EL_NEXT) ShCloseWindow(w); return; }
    if (Page == PG_FAILED) { if (id == EL_NEXT) ShCloseWindow(w); return; }
    switch (id) {
    case 20: Go(Page == PG_CANT ? PG_UPDATES : PG_UPDATES); break;
    case 21: ShMessageBox(w, "What to know before installing", "Before you install ApexOS 2008:\n\n- Save your work and close your programs.\n"
                          "- Have your product key handy.\n- Make sure there's room on drive C: (Setup checks).\n\nYour files, settings and programs are kept when you upgrade.",
                          MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL); break;
    case 22: {
        static CHAR m[400];
        if (Page == PG_CANT) _snprintf(m, sizeof(m), "%s", CantText);
        else _snprintf(m, sizeof(m), "This computer can run ApexOS 2008, and %s can be upgraded to it.", InstalledProduct);
        ShMessageBox(w, "Compatibility", m, Page == PG_CANT ? MB_ICON_WARNING : MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        break;
    }
    case 30: case 31:
        if (Pg == PG_UPDATES) Go(id == 30 ? PG_SEARCH : PG_KEY);
        else if (Pg == PG_TYPE) {
            if (id == 30) Go(PG_COMPAT);
            else ShMessageBox(w, "Install ApexOS 2008", "To install a clean copy of ApexOS 2008, restart the computer and start it from this disc. "
                              "Setup will then ask where to install it.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        }
        break;
    case 40: if (Pg == PG_KEY) AutoActivate = !AutoActivate; else Accepted = !Accepted; break;
    case EL_NEXT: Next_(); return;
    case EL_BACK: Back_(); return;
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up || Pg == PG_UPGRADING || Pg == PG_RESTART) return;
    if (k->Ch == '\n') { if (Pg == PG_START) Click(w, 20, 0, 0, FALSE); else Click(w, EL_NEXT, 0, 0, FALSE); return; }
    if (Pg == PG_KEY && ShEditKey(&KeyEdit, k)) { KeyMsg[0] = 0; ShInvalidateWindow(w); return; }
    if (Pg == PG_LICENSE && (k->Ch == ' ' || k->Ch == 'a' || k->Ch == 'A')) { Accepted = !Accepted; ShInvalidateWindow(w); return; }   /* the box, from the keyboard */
    if (Pg == PG_LICENSE && k->E0 && (k->Code == 0x51 || k->Code == 0x50)) { LicTop += k->Code == 0x51 ? 120 : 16; ShInvalidateWindow(w); }
    if (Pg == PG_LICENSE && k->E0 && (k->Code == 0x49 || k->Code == 0x48)) { LicTop = MAX(0L, LicTop - (k->Code == 0x49 ? 120 : 16)); ShInvalidateWindow(w); }
}
static VOID Wheel(PSHWINDOW w, LONG Delta) { if (Pg == PG_LICENSE) { LicTop = MAX(0L, MIN(LicTop - Delta / 2, 700L)); ShInvalidateWindow(w); } }
static VOID Tick(PSHWINDOW w)
{
    if (Pg == PG_UPGRADING && Page == PG_WORK) {
        Step();
        if (Page == PG_DONE) GatherAt = ShTicks();          /* (Finish set it) */
    }
    if (Pg == PG_UPGRADING && Page == PG_DONE && Since(GatherAt) > 4000) Go(PG_RESTART);
    if (Pg == PG_RESTART && Since(PageAt) >= 10000) { ShCloseWindow(w); ShExitWindows(TRUE); return; }
    static ULONGLONG last;
    if (Pg == PG_UPGRADING || Since(last) > 250) { last = ShTicks(); ShInvalidateWindow(w); }
    if (Pg == PG_UPGRADING) ShWantFrames();
}
static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return Pg != PG_UPGRADING && Pg != PG_RESTART; }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    wcsncpy(Disc, Args->Folder, ARRAYSIZE(Disc) - 2);
    SIZE_T n = wcslen(Disc);
    if (n && Disc[n - 1] != L'\\') { Disc[n] = L'\\'; Disc[n + 1] = 0; }
    if (Args->FirstRun) {
        WCHAR ip[96];
        _snwprintf(ip, ARRAYSIZE(ip), L"%sAPEX\\SYSTEM32\\ICONS\\SETUP.AIM", Disc);
        BigIcon = ShLoadImageFile(ip);
        _snwprintf(ip, ARRAYSIZE(ip), L"%sAPEX\\WEB\\AURORA.JPG", Disc);
        wcscpy(PicPath, ip);
        Win.Title = "Install ApexOS 2008";
        Win.Icon = ShIcons.Setup;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 640) / 2, wa.top + (wa.bottom - wa.top - 500) / 2, 640, 500);
        Win.FixedSize = TRUE;
        Win.Paint = Paint;
        Win.HitTest = HitTest;
        Win.Click = Click;
        Win.Key = Key;
        Win.Wheel = Wheel;
        Win.Tick = Tick;
        Win.QueryClose = QueryClose;
        ShRegisterWindow(&Win);
    }
    if (Win.Open) { ShBringToFront(&Win); return STATUS_SUCCESS; }
    Check();
    Pg = PG_START;
    ShEditSet(&KeyEdit, "", FALSE);
    {   /* ApexOS 2008's own start-up sound, from the disc, as its Setup opens */
        static PVOID wave;
        static ULONG waveSize;
        WCHAR wp[96];
        _snwprintf(wp, ARRAYSIZE(wp), L"%sAPEX\\MEDIA\\STARTUP.WAV", Disc);
        if (!wave && !NT_SUCCESS(IoReadWholeFile(wp, &wave, &waveSize))) wave = NULL;
        if (wave) ApxwPlaySound(wave, waveSize, 256);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
