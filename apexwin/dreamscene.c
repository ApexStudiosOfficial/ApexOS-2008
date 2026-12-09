/*
 * dreamscene.c - Apex DreamScene (ApexOS 2008 Ultimate), after Vista Ultimate's Extra: the desktop background
 * moves. The picture is drawn six per cent bigger and drifts slowly round inside the screen, a few times a
 * second, so the desktop seems to breathe. Right-click the desktop: Apex DreamScene. Only Ultimate has it.
 */
#include "shell.h"

BOOLEAN ShDreamScene;
static PSURFACE Big, Source;           /* the picture, bigger; and which wallpaper it was made from */
static ULONGLONG Next, Start;

BOOLEAN ShDreamSceneAvailable(VOID) { return ShEditionHas(FEAT_ULTIMATE); }

static VOID Build(VOID)
{
    if (Big) { GdiFreeSurface(Big); Big = NULL; }
    PSURFACE wp = Apxw.Wallpaper;
    if (!wp) return;
    LONG w = wp->Width * 106 / 100, h = wp->Height * 106 / 100;
    Big = GdiCreateSurface(w, h);
    if (Big) GdiStretchSurface(Big, MakeRect(0, 0, w, h), wp, MakeRect(0, 0, wp->Width, wp->Height), 0);
    Source = wp;
}

VOID ShDreamSceneTick(VOID)
{
    if (!ShDreamScene || ShSetupMode || !ShDreamSceneAvailable()) return;
    ULONGLONG now = ShTicks();
    if (now < Next) return;
    Next = now + 200;
    if (!Start) Start = now;
    PSURFACE wp = Apxw.Wallpaper;
    if (!wp) return;
    if (wp != Source || !Big) Build();
    if (!Big) return;
    LONG t = (LONG)((now - Start) / 40);                  /* one slow circle in about a minute */
    LONG dx = Big->Width - wp->Width, dy = Big->Height - wp->Height;
    LONG ox = dx / 2 + (LONG)((LONGLONG)(dx / 2) * GdiSin(t % 1024) / 4096);
    LONG oy = dy / 2 + (LONG)((LONGLONG)(dy / 2) * GdiSin((t + 256) % 1024) / 4096);
    ox = CLAMP(ox, 0, dx); oy = CLAMP(oy, 0, dy);
    for (LONG y = 0; y < wp->Height; y++) memcpy(wp->Bits + y * wp->Stride, Big->Bits + (y + oy) * Big->Stride + ox, wp->Width * 4);
    ShInvalidateDesktop();
}

VOID ShSetDreamScene(BOOLEAN On)
{
    ShDreamScene = On && ShDreamSceneAvailable();
    Start = 0;
    if (!ShDreamScene && Big) {                    /* the picture back, still */
        GdiFreeSurface(Big); Big = NULL; Source = NULL;
        ShApplyAppearance(TRUE);
    }
}
