/*
 * vistagames.c - ApexOS 2008's new games, after Vista's:
 *
 *   Chess Titans  you're white, the computer is black. Click a piece, then where it goes (or use the arrow
 *                 keys and Enter). Castling, en passant and promotion (to a queen) all work; the computer
 *                 looks three moves ahead. Check, checkmate and stalemate are announced.
 *   Purble Pairs  twenty tiles face down: turn two at a time and find the ten pairs in as few turns as you can.
 *   InkBall       balls roll out of the middle; draw ink with the mouse to steer each one into the hole of its
 *                 own colour (grey holes take any ball). A wrong hole ends the game. Each line of ink vanishes
 *                 when a ball bounces off it.
 *   Hold 'em      Texas Hold 'em against three computer players: two cards each, five shared, the best five of
 *                 seven win. Fold, Check or Call, Raise.
 */
#include "shell.h"

SHWINDOW ChessWindow, PurbleWindow, InkBallWindow, HoldemWindow;

static ULONG Rng = 0x2008;
static ULONG Rand(ULONG n) { Rng = Rng * 1103515245u + 12345u; return n ? ((Rng >> 16) & 0x7FFF) % n : 0; }
static VOID Seed(VOID) { Rng ^= (ULONG)KeQueryTickCount() * 2654435761u; }

static VOID Banner(PSURFACE s, RECT c, PCSTR Text)
{
    LONG w = FontMeasure(Apxw.FontDisplay, Text) + 48;
    RECT b = MakeRect((c.left + c.right - w) / 2, (c.top + c.bottom) / 2 - 30, w, 60);
    GdiRoundRect(s, b, 10, ARGB(220, 20, 40, 80), ARGB(220, 6, 16, 40));
    GdiRoundFrame(s, b, 10, ARGB(200, 160, 200, 255));
    FontDrawGlow(s, Apxw.FontDisplay, b.left + 24, b.top + 40, Text, RGB(255, 255, 255), ARGB(120, 0, 60, 160));
}

/* ================================================================== Chess Titans */
enum { EMPTY, PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };
typedef struct { signed char B[64]; signed char Side; UCHAR Castle; signed char Ep; } POS;   /* Castle: 1 K, 2 Q (white), 4 k, 8 q */
static POS Pos;
static int ChSel = -1, ChCur = 12, ChFrom = -1, ChTo = -1;
static volatile BOOLEAN Thinking;
static int ChResult;                 /* 0 playing, 1 white won, 2 black won, 3 stalemate */
static BOOLEAN InCheckNow;
#define SQ_FILE(s) ((s) & 7)
#define SQ_RANK(s) ((s) >> 3)

static VOID ChReset(VOID)
{
    static const signed char back[8] = { ROOK, KNIGHT, BISHOP, QUEEN, KING, BISHOP, KNIGHT, ROOK };
    RtlZeroMemory(&Pos, sizeof(Pos));
    for (int f = 0; f < 8; f++) { Pos.B[f] = back[f]; Pos.B[8 + f] = PAWN; Pos.B[48 + f] = -PAWN; Pos.B[56 + f] = (signed char)-back[f]; }
    Pos.Side = 1; Pos.Castle = 15; Pos.Ep = -1;
    ChSel = -1; ChCur = 12; ChFrom = ChTo = -1; ChResult = 0; InCheckNow = FALSE;
}

static BOOLEAN Attacked(const POS *p, int sq, int by)        /* by: 1 white, -1 black */
{
    int r = SQ_RANK(sq), f = SQ_FILE(sq);
    int pr = r - by;                                          /* pawns that attack sq sit one rank behind, from by's side */
    if (pr >= 0 && pr < 8) for (int df = -1; df <= 1; df += 2) { int ff = f + df; if (ff >= 0 && ff < 8 && p->B[pr * 8 + ff] == by * PAWN) return TRUE; }
    static const int kn[8][2] = { { 1, 2 }, { 2, 1 }, { -1, 2 }, { -2, 1 }, { 1, -2 }, { 2, -1 }, { -1, -2 }, { -2, -1 } };
    for (int i = 0; i < 8; i++) { int rr = r + kn[i][0], ff = f + kn[i][1]; if (rr >= 0 && rr < 8 && ff >= 0 && ff < 8 && p->B[rr * 8 + ff] == by * KNIGHT) return TRUE; }
    for (int dr = -1; dr <= 1; dr++) for (int df = -1; df <= 1; df++) {
        if (!dr && !df) continue;
        int rr = r + dr, ff = f + df, n = 1;
        while (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) {
            int pc = p->B[rr * 8 + ff];
            if (pc) {
                if (pc * by > 0) {
                    int t = pc * by;
                    if (t == QUEEN || (t == KING && n == 1) || (t == ROOK && (!dr || !df)) || (t == BISHOP && dr && df)) return TRUE;
                }
                break;
            }
            rr += dr; ff += df; n++;
        }
    }
    return FALSE;
}

static int KingSq(const POS *p, int side) { for (int i = 0; i < 64; i++) if (p->B[i] == side * KING) return i; return -1; }

/* a move: from | to << 6 */
static int Gen(const POS *p, USHORT *M)
{
    int n = 0, side = p->Side;
    for (int sq = 0; sq < 64; sq++) {
        int pc = p->B[sq] * side;
        if (pc <= 0) continue;
        int r = SQ_RANK(sq), f = SQ_FILE(sq);
        if (pc == PAWN) {
            int fr = r + side;
            if (fr < 0 || fr > 7) continue;
            if (!p->B[fr * 8 + f]) {
                M[n++] = (USHORT)(sq | (fr * 8 + f) << 6);
                int start = side > 0 ? 1 : 6;
                if (r == start && !p->B[(r + 2 * side) * 8 + f]) M[n++] = (USHORT)(sq | ((r + 2 * side) * 8 + f) << 6);
            }
            for (int df = -1; df <= 1; df += 2) {
                int ff = f + df;
                if (ff < 0 || ff > 7) continue;
                int t = fr * 8 + ff;
                if (p->B[t] * side < 0 || t == p->Ep) M[n++] = (USHORT)(sq | t << 6);
            }
        } else if (pc == KNIGHT || pc == KING) {
            static const int kn[8][2] = { { 1, 2 }, { 2, 1 }, { -1, 2 }, { -2, 1 }, { 1, -2 }, { 2, -1 }, { -1, -2 }, { -2, -1 } };
            static const int kg[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };
            for (int i = 0; i < 8; i++) {
                int rr = r + (pc == KNIGHT ? kn[i][0] : kg[i][0]), ff = f + (pc == KNIGHT ? kn[i][1] : kg[i][1]);
                if (rr < 0 || rr > 7 || ff < 0 || ff > 7) continue;
                if (p->B[rr * 8 + ff] * side <= 0) M[n++] = (USHORT)(sq | (rr * 8 + ff) << 6);
            }
            if (pc == KING) {                                 /* castling: the squares empty and not attacked */
                int home = side > 0 ? 4 : 60;
                if (sq == home && !Attacked(p, sq, -side)) {
                    UCHAR ks = side > 0 ? 1 : 4, qs = side > 0 ? 2 : 8;
                    if ((p->Castle & ks) && !p->B[sq + 1] && !p->B[sq + 2] && p->B[sq + 3] == side * ROOK && !Attacked(p, sq + 1, -side)) M[n++] = (USHORT)(sq | (sq + 2) << 6);
                    if ((p->Castle & qs) && !p->B[sq - 1] && !p->B[sq - 2] && !p->B[sq - 3] && p->B[sq - 4] == side * ROOK && !Attacked(p, sq - 1, -side)) M[n++] = (USHORT)(sq | (sq - 2) << 6);
                }
            }
        } else {
            for (int dr = -1; dr <= 1; dr++) for (int df = -1; df <= 1; df++) {
                if (!dr && !df) continue;
                if (pc == ROOK && dr && df) continue;
                if (pc == BISHOP && (!dr || !df)) continue;
                int rr = r + dr, ff = f + df;
                while (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) {
                    int t = p->B[rr * 8 + ff];
                    if (t * side > 0) break;
                    M[n++] = (USHORT)(sq | (rr * 8 + ff) << 6);
                    if (t) break;
                    rr += dr; ff += df;
                }
            }
        }
    }
    return n;
}

static VOID Make(POS *p, USHORT m)
{
    int from = m & 63, to = m >> 6, pc = p->B[from], side = p->Side;
    if (pc * side == PAWN && to == p->Ep) p->B[to - 8 * side] = 0;            /* en passant */
    p->Ep = -1;
    if (pc * side == PAWN && (to - from == 16 || from - to == 16)) p->Ep = (signed char)((from + to) / 2);
    if (pc * side == KING && (to - from == 2 || from - to == 2)) {           /* the rook jumps over */
        int rf = to > from ? from + 3 : from - 4, rt = to > from ? from + 1 : from - 1;
        p->B[rt] = p->B[rf]; p->B[rf] = 0;
    }
    p->B[to] = (signed char)pc;
    p->B[from] = 0;
    if (pc * side == PAWN && (SQ_RANK(to) == 7 || SQ_RANK(to) == 0)) p->B[to] = (signed char)(side * QUEEN);
    if (from == 4 || to == 4) p->Castle &= ~3;
    if (from == 60 || to == 60) p->Castle &= ~12;
    if (from == 0 || to == 0) p->Castle &= ~2;
    if (from == 7 || to == 7) p->Castle &= ~1;
    if (from == 56 || to == 56) p->Castle &= ~8;
    if (from == 63 || to == 63) p->Castle &= ~4;
    p->Side = (signed char)-side;
}

static int Legal(const POS *p, USHORT *M)
{
    USHORT all[160];
    int n = Gen(p, all), k = 0;
    for (int i = 0; i < n; i++) {
        POS q = *p;
        Make(&q, all[i]);
        if (!Attacked(&q, KingSq(&q, p->Side), q.Side)) M[k++] = all[i];
    }
    return k;
}

static int Eval(const POS *p)                    /* for white; a little for the centre */
{
    static const int val[7] = { 0, 100, 310, 325, 500, 900, 0 };
    int s = 0;
    for (int i = 0; i < 64; i++) {
        int pc = p->B[i];
        if (!pc) continue;
        int t = pc > 0 ? pc : -pc, f = SQ_FILE(i), r = SQ_RANK(i);
        int cen = (t == PAWN || t == KNIGHT || t == BISHOP) ? (3 - (f < 4 ? 3 - f : f - 4)) * 4 + (3 - (r < 4 ? 3 - r : r - 4)) * 3 : 0;
        if (t == PAWN) cen += (pc > 0 ? r : 7 - r) * 4;
        s += (pc > 0 ? 1 : -1) * (val[t] + cen);
    }
    return s;
}

static int Search(POS *p, int Depth, int Alpha, int Beta)
{
    USHORT m[160];
    int n = Legal(p, m);
    if (!n) return Attacked(p, KingSq(p, p->Side), -p->Side) ? -30000 - Depth : 0;
    if (!Depth) return Eval(p) * p->Side;
    for (int i = 0; i < n; i++) {                 /* captures first */
        if (p->B[m[i] >> 6]) { USHORT t = m[0]; m[0] = m[i]; m[i] = t; break; }
    }
    for (int i = 0; i < n; i++) {
        POS q = *p;
        Make(&q, m[i]);
        int v = -Search(&q, Depth - 1, -Beta, -Alpha);
        if (v > Alpha) Alpha = v;
        if (Alpha >= Beta) break;
    }
    return Alpha;
}

static VOID AfterMove(VOID)
{
    USHORT m[160];
    int n = Legal(&Pos, m);
    InCheckNow = Attacked(&Pos, KingSq(&Pos, Pos.Side), -Pos.Side);
    if (!n) { ChResult = InCheckNow ? (Pos.Side > 0 ? 2 : 1) : 3; ShPlaySound(ChResult == 1 ? SND_NOTIFY : SND_EXCLAIM); }
}

static VOID ThinkThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    USHORT m[160];
    int n = Legal(&Pos, m), best = -1, bestV = -100000;
    ULONGLONG t0 = KeQueryTickCount();
    for (int i = 0; i < n; i++) {
        POS q = Pos;
        Make(&q, m[i]);
        int v = -Search(&q, 2, -100000, -bestV) + (int)Rand(6);
        if (v > bestV || best < 0) { bestV = v; best = i; }
    }
    while (KeQueryTickCount() - t0 < 500) KeSleepMs(50);
    if (best >= 0) { ChFrom = m[best] & 63; ChTo = m[best] >> 6; Make(&Pos, m[best]); AfterMove(); }
    Thinking = FALSE;
    ShInvalidateWindow(&ChessWindow);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID TryMove(int From, int To)
{
    USHORT m[160];
    int n = Legal(&Pos, m);
    for (int i = 0; i < n; i++) if ((m[i] & 63) == From && (m[i] >> 6) == To) {
        Make(&Pos, m[i]);
        ChFrom = From; ChTo = To; ChSel = -1;
        ShPlaySound(SND_NAVIGATE);
        AfterMove();
        if (!ChResult) { Thinking = TRUE; if (!NT_SUCCESS(PsCreateSystemThread(NULL, ThinkThread, NULL, 8, "WebChessThink"))) Thinking = FALSE; }
        return;
    }
    ChSel = Pos.B[To] > 0 ? To : -1;
}

static LONG ChSq(RECT c) { return MAX(24L, MIN((c.right - c.left - 40) / 8, (c.bottom - c.top - 60) / 8)); }
static RECT SqRect(RECT c, int sq) { LONG s = ChSq(c), ox = c.left + (c.right - c.left - 8 * s) / 2, oy = c.top + 20; return MakeRect(ox + SQ_FILE(sq) * s, oy + (7 - SQ_RANK(sq)) * s, s, s); }

static VOID Shape(PSURFACE s, int t, LONG x, LONG y, LONG z, ULONG col)      /* a piece's silhouette, z = its square */
{
    LONG cx = x + z / 2, by = y + z * 86 / 100;
    GdiRoundRect(s, MakeRect(cx - z * 32 / 100, by - z * 12 / 100, z * 64 / 100, z * 12 / 100), z / 20, col, col);     /* the base */
    switch (t) {
    case PAWN:
        GdiRoundRect(s, MakeRect(cx - z * 16 / 100, by - z * 36 / 100, z * 32 / 100, z * 26 / 100), z / 10, col, col);
        GdiRoundRect(s, MakeRect(cx - z * 12 / 100, by - z * 54 / 100, z * 24 / 100, z * 22 / 100), z * 12 / 100, col, col);
        break;
    case ROOK:
        GdiFillRect(s, MakeRect(cx - z * 20 / 100, by - z * 52 / 100, z * 40 / 100, z * 42 / 100), col);
        for (int k = 0; k < 3; k++) GdiFillRect(s, MakeRect(cx - z * 24 / 100 + k * z * 18 / 100, by - z * 64 / 100, z * 12 / 100, z * 14 / 100), col);
        GdiFillRect(s, MakeRect(cx - z * 24 / 100, by - z * 56 / 100, z * 48 / 100, z * 6 / 100), col);
        break;
    case KNIGHT:
        GdiRoundRect(s, MakeRect(cx - z * 18 / 100, by - z * 46 / 100, z * 34 / 100, z * 36 / 100), z / 12, col, col);
        GdiRoundRect(s, MakeRect(cx - z * 26 / 100, by - z * 66 / 100, z * 40 / 100, z * 22 / 100), z / 10, col, col);   /* the head, looking left */
        GdiFillRect(s, MakeRect(cx + z * 4 / 100, by - z * 74 / 100, z * 8 / 100, z * 12 / 100), col);                 /* an ear */
        break;
    case BISHOP:
        GdiRoundRect(s, MakeRect(cx - z * 16 / 100, by - z * 58 / 100, z * 32 / 100, z * 48 / 100), z * 16 / 100, col, col);
        GdiRoundRect(s, MakeRect(cx - z * 5 / 100, by - z * 70 / 100, z * 10 / 100, z * 10 / 100), z / 20, col, col);
        break;
    case QUEEN:
        GdiRoundRect(s, MakeRect(cx - z * 20 / 100, by - z * 50 / 100, z * 40 / 100, z * 40 / 100), z / 10, col, col);
        for (int k = -2; k <= 2; k++) GdiRoundRect(s, MakeRect(cx + k * z * 9 / 100 - z * 4 / 100, by - z * 64 / 100 + (k < 0 ? -k : k) * z * 3 / 100, z * 8 / 100, z * 8 / 100), z / 25, col, col);
        break;
    case KING:
        GdiRoundRect(s, MakeRect(cx - z * 20 / 100, by - z * 52 / 100, z * 40 / 100, z * 42 / 100), z / 10, col, col);
        GdiFillRect(s, MakeRect(cx - z * 3 / 100, by - z * 76 / 100, z * 6 / 100, z * 22 / 100), col);
        GdiFillRect(s, MakeRect(cx - z * 9 / 100, by - z * 70 / 100, z * 18 / 100, z * 5 / 100), col);
        break;
    }
}

static VOID Piece(PSURFACE s, RECT r, int pc)
{
    int t = pc > 0 ? pc : -pc;
    LONG z = r.right - r.left;
    ULONG edge = pc > 0 ? RGB(60, 50, 40) : RGB(200, 210, 225), fill = pc > 0 ? RGB(246, 240, 226) : RGB(40, 44, 54);
    for (int d = 0; d < 4; d++) Shape(s, t, r.left + (d == 0 ? -1 : d == 1 ? 1 : 0), r.top + (d == 2 ? -1 : d == 3 ? 1 : 0), z, edge);
    Shape(s, t, r.left, r.top, z, fill);
    Shape(s, t, r.left - z / 30, r.top - z / 30, z * 96 / 100, pc > 0 ? RGB(255, 252, 244) : RGB(70, 76, 90));     /* a little light from the top left */
}

static VOID ChPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    GdiGradientRect(s, c, RGB(40, 50, 70), RGB(10, 14, 22));
    for (int sq = 0; sq < 64; sq++) {
        RECT r = SqRect(c, sq);
        BOOLEAN light = (SQ_FILE(sq) + SQ_RANK(sq)) % 2;
        GdiGradientRect(s, r, light ? RGB(236, 222, 196) : RGB(150, 110, 76), light ? RGB(222, 204, 172) : RGB(128, 90, 60));
        if (sq == ChFrom || sq == ChTo) GdiFillRect(s, r, ARGB(70, 255, 220, 60));
        if (sq == ChSel) GdiFillRect(s, r, ARGB(90, 60, 170, 255));
        if (InCheckNow && Pos.B[sq] == Pos.Side * KING) GdiFillRect(s, r, ARGB(110, 240, 40, 30));
    }
    if (ChSel >= 0) {                                    /* where the picked piece may go */
        USHORT m[160];
        int n = Legal(&Pos, m);
        for (int i = 0; i < n; i++) if ((m[i] & 63) == ChSel) { RECT r = SqRect(c, m[i] >> 6); LONG z = r.right - r.left; GdiRoundRect(s, MakeRect(r.left + z / 2 - z / 8, r.top + z / 2 - z / 8, z / 4, z / 4), z / 8, ARGB(150, 40, 160, 60), ARGB(150, 20, 120, 40)); }
    }
    RECT cur = SqRect(c, ChCur);
    GdiRoundFrame(s, InflateRectR(cur, -1), 2, RGB(60, 170, 255));
    for (int sq = 0; sq < 64; sq++) if (Pos.B[sq]) Piece(s, SqRect(c, sq), Pos.B[sq]);
    RECT b0 = SqRect(c, 56), b7 = SqRect(c, 7);
    GdiRoundFrame(s, MakeRect(b0.left - 3, b0.top - 3, b7.right - b0.left + 6, b7.bottom - b0.top + 6), 3, RGB(90, 70, 50));
    PCSTR st = ChResult == 1 ? "Checkmate - you win!" : ChResult == 2 ? "Checkmate - the computer wins." : ChResult == 3 ? "Stalemate: a draw." :
               Thinking ? "The computer is thinking..." : InCheckNow ? "Check! Your move." : "Your move (white).";
    FontDraw(s, Apxw.FontUi, c.left + 16, c.bottom - 14, st, RGB(230, 236, 246));
    FontDraw(s, Apxw.FontSmall, c.right - 16 - FontMeasure(Apxw.FontSmall, "F2: new game"), c.bottom - 14, "F2: new game", RGB(160, 170, 190));
    if (ChResult) Banner(s, c, ChResult == 1 ? "You win!" : ChResult == 2 ? "Checkmate" : "Stalemate");
}

static int ChHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int sq = 0; sq < 64; sq++) { RECT r = SqRect(c, sq); if (PtInRect(&r, x, y)) return EL_FIRST + sq; }
    return 0;
}

static VOID ChPick(int sq)
{
    if (Thinking || ChResult || Pos.Side < 0) return;
    if (ChSel >= 0 && sq != ChSel) TryMove(ChSel, sq);
    else if (Pos.B[sq] > 0) ChSel = sq == ChSel ? -1 : sq;
}

static VOID ChClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= EL_FIRST && id < EL_FIRST + 64) { ChCur = id - EL_FIRST; ChPick(ChCur); }
    else if (ChResult) ChReset();
    ShInvalidateWindow(w);
}

static VOID ChKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && k->Code == 0x48) ChCur = MIN(ChCur + 8, ChCur | 56);
    else if (k->E0 && k->Code == 0x50) ChCur = ChCur >= 8 ? ChCur - 8 : ChCur;
    else if (k->E0 && k->Code == 0x4B) ChCur = SQ_FILE(ChCur) ? ChCur - 1 : ChCur;
    else if (k->E0 && k->Code == 0x4D) ChCur = SQ_FILE(ChCur) < 7 ? ChCur + 1 : ChCur;
    else if (k->Code == 0x1C || k->Code == 0x39) { if (ChResult) ChReset(); else ChPick(ChCur); }
    else if (k->Code == 0x3C && !Thinking) ChReset();          /* F2 */
    else if (k->Code == 0x01 && !k->E0) ChSel = -1;
    ShInvalidateWindow(w);
}
static VOID ChTick(PSHWINDOW w) { static BOOLEAN was; if (was != Thinking) { was = Thinking; ShInvalidateWindow(w); } }
static VOID ChOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (!Thinking) { Seed(); ChReset(); } }
static BOOLEAN ChQuery(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return !Thinking; }

/* ================================================================== Purble Pairs */
static signed char Tile[20];         /* the pair each tile belongs to, 0..9 */
static UCHAR TileState[20];          /* 0 down, 1 up, 2 matched */
static int PpFirst = -1, PpSecond = -1, PpTurns, PpCur;
static ULONGLONG PpHideAt;
#define PP_COLS 5

static VOID PpReset(VOID)
{
    Seed();
    for (int i = 0; i < 20; i++) Tile[i] = (signed char)(i / 2);
    for (int i = 19; i > 0; i--) { int j = (int)Rand((ULONG)i + 1); signed char t = Tile[i]; Tile[i] = Tile[j]; Tile[j] = t; }
    RtlZeroMemory(TileState, sizeof(TileState));
    PpFirst = PpSecond = -1; PpTurns = 0; PpHideAt = 0;
}
static int PpMatched(VOID) { int n = 0; for (int i = 0; i < 20; i++) n += TileState[i] == 2; return n; }
static RECT PpRect(RECT c, int i) { LONG z = MIN((c.right - c.left - 40) / PP_COLS, (c.bottom - c.top - 80) / 4) - 8; LONG ox = c.left + (c.right - c.left - PP_COLS * (z + 8)) / 2; return MakeRect(ox + (i % PP_COLS) * (z + 8), c.top + 50 + (i / PP_COLS) * (z + 8), z, z); }

static VOID PpSymbol(PSURFACE s, RECT r, int k)
{
    static const ULONG cols[10] = { RGB(230, 60, 60), RGB(250, 160, 30), RGB(240, 210, 40), RGB(70, 180, 70), RGB(40, 170, 200),
                                    RGB(60, 100, 230), RGB(150, 80, 210), RGB(230, 90, 170), RGB(140, 90, 50), RGB(90, 100, 110) };
    LONG z = r.right - r.left, cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, a = z * 30 / 100;
    ULONG c = cols[k], d = RGB(GetR(c) * 6 / 10, GetG(c) * 6 / 10, GetB(c) * 6 / 10);
    switch (k % 5) {
    case 0: GdiRoundRect(s, MakeRect(cx - a, cy - a, 2 * a, 2 * a), a, c, d); break;
    case 1: GdiRoundRect(s, MakeRect(cx - a, cy - a, 2 * a, 2 * a), a / 4, c, d); break;
    case 2: for (LONG y = 0; y < 2 * a; y++) GdiFillRect(s, MakeRect(cx - y / 2, cy - a + y, y + 1, 1), y < a ? c : d); break;
    case 3: for (LONG y = -a; y <= a; y++) { LONG h = a - (y < 0 ? -y : y); GdiFillRect(s, MakeRect(cx - h, cy + y, 2 * h + 1, 1), y < 0 ? c : d); } break;
    case 4: GdiRoundRect(s, MakeRect(cx - a, cy - a / 3, 2 * a, a * 2 / 3), a / 4, c, d); GdiRoundRect(s, MakeRect(cx - a / 3, cy - a, a * 2 / 3, 2 * a), a / 4, c, d); break;
    }
    GdiRoundRect(s, MakeRect(cx - a / 2, cy - a + 2, a, a / 2), a / 4, ARGB(110, 255, 255, 255), ARGB(0, 255, 255, 255));
}

static VOID PpPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiGradientRect(s, c, RGB(150, 110, 210), RGB(70, 40, 130));
    CHAR t[64];
    _snprintf(t, sizeof(t), "Turns: %d      Pairs found: %d of 10", PpTurns, PpMatched() / 2);
    FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 30, t, RGB(255, 255, 255));
    for (int i = 0; i < 20; i++) {
        RECT r = PpRect(c, i);
        if (TileState[i] == 2) { GdiRoundRect(s, r, 8, ARGB(40, 255, 255, 255), ARGB(20, 255, 255, 255)); PpSymbol(s, r, Tile[i]); continue; }
        if (TileState[i] == 1) {
            GdiRoundRect(s, r, 8, RGB(255, 255, 255), RGB(230, 226, 240));
            PpSymbol(s, r, Tile[i]);
        } else {
            BOOLEAN hot = w->Hot == EL_FIRST + i || i == PpCur;
            GdiRoundRect(s, r, 8, hot ? RGB(200, 160, 250) : RGB(176, 120, 232), hot ? RGB(120, 70, 190) : RGB(100, 50, 170));
            GdiRoundRect(s, MakeRect(r.left + 4, r.top + 3, r.right - r.left - 8, (r.bottom - r.top) / 2), 6, ARGB(100, 255, 255, 255), ARGB(10, 255, 255, 255));
            GdiRoundFrame(s, r, 8, RGB(240, 220, 255));
            FontDraw(s, Apxw.FontDisplay, (r.left + r.right) / 2 - FontMeasure(Apxw.FontDisplay, "?") / 2, (r.top + r.bottom) / 2 + 10, "?", RGB(240, 230, 255));
        }
        if (i == PpCur) GdiRoundFrame(s, InflateRectR(r, 3), 10, RGB(255, 230, 120));
    }
    if (PpMatched() == 20) { _snprintf(t, sizeof(t), "All pairs in %d turns!", PpTurns); Banner(s, c, t); }
}
static int PpHit(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); for (int i = 0; i < 20; i++) { RECT r = PpRect(c, i); if (PtInRect(&r, x, y)) return EL_FIRST + i; } return 0; }
static VOID PpFlip(int i)
{
    if (PpMatched() == 20) { PpReset(); return; }
    if (PpHideAt || TileState[i]) return;
    TileState[i] = 1;
    ShPlaySound(SND_NAVIGATE);
    if (PpFirst < 0) { PpFirst = i; return; }
    PpSecond = i;
    PpTurns++;
    if (Tile[PpFirst] == Tile[PpSecond]) { TileState[PpFirst] = TileState[PpSecond] = 2; PpFirst = PpSecond = -1; ShPlaySound(SND_NOTIFY); }
    else PpHideAt = KeQueryTickCount() + 900;
}
static VOID PpClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= EL_FIRST && id < EL_FIRST + 20) { PpCur = id - EL_FIRST; PpFlip(PpCur); }
    else if (PpMatched() == 20) PpReset();
    ShInvalidateWindow(w);
}
static VOID PpKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && k->Code == 0x4B) PpCur = (PpCur + 19) % 20;
    else if (k->E0 && k->Code == 0x4D) PpCur = (PpCur + 1) % 20;
    else if (k->E0 && k->Code == 0x48) PpCur = (PpCur + 20 - PP_COLS) % 20;
    else if (k->E0 && k->Code == 0x50) PpCur = (PpCur + PP_COLS) % 20;
    else if (k->Code == 0x1C || k->Code == 0x39) PpFlip(PpCur);
    else if (k->Code == 0x3C) PpReset();
    ShInvalidateWindow(w);
}
static VOID PpTick(PSHWINDOW w)
{
    if (PpHideAt && KeQueryTickCount() >= PpHideAt) {
        TileState[PpFirst] = TileState[PpSecond] = 0;
        PpFirst = PpSecond = -1; PpHideAt = 0;
        ShInvalidateWindow(w);
    }
}
static VOID PpOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); PpReset(); PpCur = 0; }

/* ================================================================== InkBall */
#define IB_W 16
#define IB_H 12
#define IB_BALLS 8
#define IB_STROKES 24
#define IB_PTS 64
static UCHAR Cell[IB_H][IB_W];       /* 0 floor, 1 wall, 2.. holes (2 grey, 3 red, 4 blue, 5 green, 6 gold) */
typedef struct { LONG X, Y, Vx, Vy; UCHAR Color; BOOLEAN Live; } BALL;      /* in 1/256 of a cell */
static BALL Balls[IB_BALLS];
typedef struct { LONG X[IB_PTS], Y[IB_PTS]; int N; } STROKE;                 /* in 1/256 of a cell */
static STROKE Strokes[IB_STROKES];
static int StrokeCount, IbScore, IbOver, IbLaunched;
static ULONGLONG IbLast, IbNextLaunch;
static const ULONG IbColors[7] = { 0, 0, RGB(150, 156, 166), RGB(230, 60, 50), RGB(50, 110, 230), RGB(40, 170, 70), RGB(240, 190, 30) };

static VOID IbReset(VOID)
{
    Seed();
    RtlZeroMemory(Cell, sizeof(Cell));
    for (int x = 0; x < IB_W; x++) Cell[0][x] = Cell[IB_H - 1][x] = 1;
    for (int y = 0; y < IB_H; y++) Cell[y][0] = Cell[y][IB_W - 1] = 1;
    for (int x = 5; x < 11; x++) if (x != 7 && x != 8) Cell[3][x] = Cell[8][x] = 1;      /* two walls with gaps */
    Cell[1][1] = 3; Cell[1][IB_W - 2] = 4; Cell[IB_H - 2][1] = 5; Cell[IB_H - 2][IB_W - 2] = 6; Cell[1][7] = 2; Cell[IB_H - 2][8] = 2;
    RtlZeroMemory(Balls, sizeof(Balls));
    StrokeCount = 0; IbScore = 0; IbOver = 0; IbLaunched = 0;
    IbLast = KeQueryTickCount(); IbNextLaunch = IbLast + 1000;
}

static LONG IbCell(RECT c) { return MAX(16L, MIN((c.right - c.left) / IB_W, (c.bottom - c.top - 30) / IB_H)); }
static LONG IbOx(RECT c) { return c.left + (c.right - c.left - IB_W * IbCell(c)) / 2; }

static VOID Reflect(BALL *b, LONG ax, LONG ay, LONG bx, LONG by)       /* off the segment a-b */
{
    LONG dx = bx - ax, dy = by - ay;
    LONGLONG len2 = (LONGLONG)dx * dx + (LONGLONG)dy * dy;
    if (!len2) { b->Vx = -b->Vx; b->Vy = -b->Vy; return; }
    LONGLONG dot = (LONGLONG)b->Vx * dx + (LONGLONG)b->Vy * dy;           /* v' = 2 (v.d / d.d) d - v */
    b->Vx = (LONG)(2 * dot * dx / len2) - b->Vx;
    b->Vy = (LONG)(2 * dot * dy / len2) - b->Vy;
}

static VOID IbStep(VOID)
{
    for (int i = 0; i < IB_BALLS; i++) {
        BALL *b = &Balls[i];
        if (!b->Live) continue;
        LONG nx = b->X + b->Vx, ny = b->Y + b->Vy;
        int cx = (int)(nx / 256), cy = (int)(ny / 256);
        if (cx < 0 || cy < 0 || cx >= IB_W || cy >= IB_H) { b->Live = FALSE; continue; }
        if (Cell[cy][cx] == 1) {                                  /* a wall: which side did it come in by? */
            int ox = (int)(b->X / 256), oy = (int)(b->Y / 256);
            if (ox != cx && Cell[oy][cx] == 1) b->Vx = -b->Vx;
            else if (oy != cy && Cell[cy][ox] == 1) b->Vy = -b->Vy;
            else { b->Vx = -b->Vx; b->Vy = -b->Vy; }
            continue;
        }
        if (Cell[cy][cx] >= 2) {                                   /* a hole */
            LONG hx = cx * 256 + 128, hy = cy * 256 + 128;
            if ((nx - hx) * (nx - hx) + (ny - hy) * (ny - hy) < 90 * 90) {
                b->Live = FALSE;
                if (Cell[cy][cx] == 2 || Cell[cy][cx] == b->Color) { IbScore += Cell[cy][cx] == 2 ? 50 : 150; ShPlaySound(SND_NOTIFY); }
                else { IbOver = 1; ShPlaySound(SND_CRITICAL); }
                continue;
            }
        }
        for (int k = 0; k < StrokeCount; k++) {                    /* the ink */
            STROKE *st = &Strokes[k];
            BOOLEAN hit = FALSE;
            for (int j = 0; j + 1 < st->N && !hit; j++) {
                LONG ax = st->X[j], ay = st->Y[j], bx = st->X[j + 1], by = st->Y[j + 1];
                LONG dx = bx - ax, dy = by - ay;
                LONGLONG len2 = (LONGLONG)dx * dx + (LONGLONG)dy * dy;
                LONGLONG t = len2 ? ((LONGLONG)(nx - ax) * dx + (LONGLONG)(ny - ay) * dy) * 1024 / len2 : 0;
                t = t < 0 ? 0 : t > 1024 ? 1024 : t;
                LONG px = ax + (LONG)(dx * t / 1024), py = ay + (LONG)(dy * t / 1024);
                if ((LONGLONG)(nx - px) * (nx - px) + (LONGLONG)(ny - py) * (ny - py) < 70 * 70) { Reflect(b, ax, ay, bx, by); hit = TRUE; }
            }
            if (hit) { Strokes[k] = Strokes[--StrokeCount]; nx = b->X; ny = b->Y; break; }
        }
        b->X = nx; b->Y = ny;
    }
}

static VOID IbTick(PSHWINDOW w)
{
    if (IbOver || !w->Open || w->Minimized) return;
    ULONGLONG now = KeQueryTickCount();
    int steps = 0;
    while (IbLast + 16 <= now && steps < 8) { IbLast += 16; IbStep(); steps++; }
    if (IbLast + 200 < now) IbLast = now;
    if (now >= IbNextLaunch && IbLaunched < 30) {
        for (int i = 0; i < IB_BALLS; i++) if (!Balls[i].Live) {
            static const LONG dirs[4][2] = { { 6, 6 }, { -6, 6 }, { 6, -6 }, { -6, -6 } };
            int d = (int)Rand(4);
            Balls[i] = (BALL){ IB_W * 128, IB_H * 128, dirs[d][0] * 3, dirs[d][1] * 3, (UCHAR)(3 + Rand(4)), TRUE };
            IbLaunched++;
            break;
        }
        IbNextLaunch = now + 6000;
    }
    BOOLEAN any = FALSE;
    for (int i = 0; i < IB_BALLS; i++) any |= Balls[i].Live;
    if (!any && IbLaunched >= 30) IbOver = 2;
    if (steps) ShInvalidateWindow(w);
}

static VOID IbPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    GdiFillRect(s, c, RGB(226, 222, 210));
    LONG z = IbCell(c), ox = IbOx(c), oy = c.top + 4;
    for (int y = 0; y < IB_H; y++) for (int x = 0; x < IB_W; x++) {
        RECT r = MakeRect(ox + x * z, oy + y * z, z, z);
        UCHAR t = Cell[y][x];
        if (t == 1) { GdiRoundRect(s, r, 2, RGB(176, 180, 190), RGB(120, 126, 138)); GdiRoundFrame(s, r, 2, RGB(90, 96, 108)); }
        else {
            GdiFillRect(s, r, (x + y) % 2 ? RGB(236, 232, 220) : RGB(230, 226, 214));
            if (t >= 2) { GdiRoundRect(s, InflateRectR(r, -2), z / 2 - 2, RGB(GetR(IbColors[t]) / 2, GetG(IbColors[t]) / 2, GetB(IbColors[t]) / 2), RGB(20, 20, 24)); GdiRoundFrame(s, InflateRectR(r, -2), z / 2 - 2, IbColors[t]); }
        }
    }
    for (int k = 0; k < StrokeCount; k++)
        for (int j = 0; j + 1 < Strokes[k].N; j++)
            for (LONG d = 0; d < 3; d++)
                GdiLine(s, ox + Strokes[k].X[j] * z / 256, oy + Strokes[k].Y[j] * z / 256 + d - 1, ox + Strokes[k].X[j + 1] * z / 256, oy + Strokes[k].Y[j + 1] * z / 256 + d - 1, RGB(20, 20, 30));
    for (int i = 0; i < IB_BALLS; i++) {
        if (!Balls[i].Live) continue;
        LONG bx = ox + Balls[i].X * z / 256, by = oy + Balls[i].Y * z / 256, br = z * 3 / 10;
        ULONG col = IbColors[Balls[i].Color];
        GdiRoundRect(s, MakeRect(bx - br, by - br, 2 * br, 2 * br), br, col, RGB(GetR(col) / 2, GetG(col) / 2, GetB(col) / 2));
        GdiRoundRect(s, MakeRect(bx - br / 2, by - br + 2, br, br * 2 / 3), br / 3, ARGB(150, 255, 255, 255), ARGB(10, 255, 255, 255));
    }
    CHAR t[64];
    _snprintf(t, sizeof(t), "Score: %d      Balls left: %d", IbScore, 30 - IbLaunched);
    FontDraw(s, Apxw.FontUiBold, c.left + 12, c.bottom - 8, t, RGB(40, 40, 50));
    FontDraw(s, Apxw.FontSmall, c.right - 12 - FontMeasure(Apxw.FontSmall, "Draw with the mouse. F2: new game"), c.bottom - 8, "Draw with the mouse. F2: new game", RGB(90, 96, 108));
    if (IbOver) Banner(s, c, IbOver == 1 ? "Game over: wrong hole!" : "Well played!");
}

static int IbHit(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(c); return EL_FIRST; }
static VOID IbDrag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(id);
    RECT c = ShClientRect(w);
    LONG z = IbCell(c), gx = (x - IbOx(c)) * 256 / z, gy = (y - c.top - 4) * 256 / z;
    if (IbOver) return;
    if (Phase == DRAG_BEGIN) {
        if (StrokeCount >= IB_STROKES) { for (int k = 1; k < StrokeCount; k++) Strokes[k - 1] = Strokes[k]; StrokeCount--; }
        Strokes[StrokeCount].N = 0;
        StrokeCount++;
    }
    if (!StrokeCount) return;
    STROKE *st = &Strokes[StrokeCount - 1];
    if (st->N < IB_PTS && (!st->N || (st->X[st->N - 1] - gx) * (st->X[st->N - 1] - gx) + (st->Y[st->N - 1] - gy) * (st->Y[st->N - 1] - gy) > 40 * 40)) {
        st->X[st->N] = gx; st->Y[st->N] = gy; st->N++;
    }
    ShInvalidateWindow(w);
}
static VOID IbClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl) { UNREFERENCED_PARAMETER(id); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl); if (IbOver) IbReset(); ShInvalidateWindow(w); }
static VOID IbKey(PSHWINDOW w, PKEY_EVENT k) { if (k->Code == 0x3C || (IbOver && k->Code == 0x1C)) IbReset(); else if (k->Code == 0x0E && StrokeCount) StrokeCount--; ShInvalidateWindow(w); }
static VOID IbOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); IbReset(); }

/* ================================================================== Hold 'em */
#define HP 4
static int Deck[52], DeckPos;
static int Hole[HP][2], Board[5], BoardN;
static LONG Chips[HP], Bet[HP], Pot, CurBet;
static BOOLEAN Folded[HP], Acted[HP], Showdown;
static int Turn, Dealer, Stage;            /* Stage 0 pre-flop .. 3 river, 4 over */
static CHAR HeMsg[120];
static ULONGLONG AiAt;
static const PCSTR HeNames[HP] = { "You", "Ava", "Max", "Leo" };
#define BIG 20

static ULONG Eval5(const int *c)
{
    int cnt[13] = { 0 }, suit0 = c[0] / 13;
    BOOLEAN flush = TRUE;
    for (int i = 0; i < 5; i++) { cnt[(c[i] % 13 + 12) % 13]++; if (c[i] / 13 != suit0) flush = FALSE; }   /* rank 0 deuce .. 12 ace */
    int straightHigh = -1;
    for (int h = 12; h >= 3; h--) {
        BOOLEAN ok = TRUE;
        for (int k = 0; k < 5; k++) { int r = h - k; if (r < 0) r = 12; if (!cnt[r]) { ok = FALSE; break; } }
        if (ok) { straightHigh = h; break; }
    }
    int groups[5], gn = 0;                                      /* ranks by count, then by rank */
    for (int n = 4; n >= 1; n--) for (int r = 12; r >= 0; r--) if (cnt[r] == n) groups[gn++] = r;
    ULONG tie = 0;
    for (int i = 0; i < gn; i++) tie = tie * 13 + (ULONG)groups[i];
    for (int i = gn; i < 5; i++) tie *= 13;
    int cat;
    if (straightHigh >= 0 && flush) { cat = 8; tie = (ULONG)straightHigh; }
    else if (cnt[groups[0]] == 4) cat = 7;
    else if (cnt[groups[0]] == 3 && gn > 1 && cnt[groups[1]] == 2) cat = 6;
    else if (flush) cat = 5;
    else if (straightHigh >= 0) { cat = 4; tie = (ULONG)straightHigh; }
    else if (cnt[groups[0]] == 3) cat = 3;
    else if (cnt[groups[0]] == 2 && cnt[groups[1]] == 2) cat = 2;
    else if (cnt[groups[0]] == 2) cat = 1;
    else cat = 0;
    return (ULONG)cat << 20 | tie;
}

static ULONG Best7(int Player, int Shown)
{
    int c[7], n = 0;
    c[n++] = Hole[Player][0]; c[n++] = Hole[Player][1];
    for (int i = 0; i < Shown; i++) c[n++] = Board[i];
    if (n < 5) {                                         /* before the flop: a pair, or how high the two are */
        int a = (c[0] % 13 + 12) % 13, b = (c[1] % 13 + 12) % 13;
        return (ULONG)(a == b ? 1 : 0) << 20 | (ULONG)(a + b);
    }
    if (n == 5) return Eval5(c);
    ULONG best = 0;
    for (int a = 0; a < n; a++)                          /* leave out one card (six), or two (seven) */
        for (int b = n == 7 ? a + 1 : a; b < n; b++) {
            if (n == 6 && b != a) break;
            int h[5], k = 0;
            for (int i = 0; i < n && k < 5; i++) if (i != a && i != b) h[k++] = c[i];
            ULONG v = Eval5(h);
            if (v > best) best = v;
        }
    return best;
}

static PCSTR CatName(ULONG v)
{
    static PCSTR const n[9] = { "high card", "a pair", "two pair", "three of a kind", "a straight", "a flush", "a full house", "four of a kind", "a straight flush" };
    return n[MIN(v >> 20, 8u)];
}

static int Active(VOID) { int n = 0; for (int i = 0; i < HP; i++) n += !Folded[i]; return n; }
static int NextPlayer(int i) { for (int k = 1; k <= HP; k++) { int j = (i + k) % HP; if (!Folded[j] && Chips[j] > 0) return j; } return i; }

static VOID PutIn(int p, LONG amount)
{
    amount = MIN(amount, Chips[p]);
    Chips[p] -= amount; Bet[p] += amount; Pot += amount;
    if (Bet[p] > CurBet) CurBet = Bet[p];
}

static VOID EndHand(VOID)
{
    Stage = 4;
    Showdown = Active() > 1;
    ULONG best = 0;
    int winners[HP], wn = 0;
    for (int i = 0; i < HP; i++) {
        if (Folded[i]) continue;
        ULONG v = Showdown ? Best7(i, 5) : 1;
        if (v > best) { best = v; wn = 0; }
        if (v == best) winners[wn++] = i;
    }
    for (int k = 0; k < wn; k++) Chips[winners[k]] += Pot / wn;
    if (wn == 1) _snprintf(HeMsg, sizeof(HeMsg), "%s %s the pot of %d%s%s.", HeNames[winners[0]], winners[0] ? "wins" : "win", (int)Pot,
                           Showdown ? " with " : "", Showdown ? CatName(best) : "");
    else _snprintf(HeMsg, sizeof(HeMsg), "A split pot: %d each, with %s.", (int)(Pot / wn), CatName(best));
    Pot = 0;
    ShPlaySound(winners[0] == 0 ? SND_NOTIFY : SND_DING);
}

static VOID NextStage(VOID)
{
    for (int i = 0; i < HP; i++) { Bet[i] = 0; Acted[i] = FALSE; }
    CurBet = 0;
    Stage++;
    if (Stage == 1) { for (int k = 0; k < 3; k++) Board[BoardN++] = Deck[DeckPos++]; }
    else if (Stage <= 3) Board[BoardN++] = Deck[DeckPos++];
    else { EndHand(); return; }
    Turn = NextPlayer(Dealer);
}

static BOOLEAN RoundDone(VOID)
{
    for (int i = 0; i < HP; i++) if (!Folded[i] && Chips[i] > 0 && (!Acted[i] || Bet[i] < CurBet)) return FALSE;
    return TRUE;
}

static VOID Act(int p, int What)          /* 0 fold, 1 check/call, 2 raise */
{
    if (What == 0) { Folded[p] = TRUE; _snprintf(HeMsg, sizeof(HeMsg), "%s %s.", HeNames[p], p ? "folds" : "fold"); }
    else if (What == 1) {
        LONG need = CurBet - Bet[p];
        if (need > 0) { PutIn(p, need); _snprintf(HeMsg, sizeof(HeMsg), "%s %s %d.", HeNames[p], p ? "calls" : "call", (int)need); }
        else _snprintf(HeMsg, sizeof(HeMsg), "%s %s.", HeNames[p], p ? "checks" : "check");
    } else {
        LONG need = CurBet - Bet[p] + BIG * (Stage >= 2 ? 2 : 1);
        PutIn(p, need);
        _snprintf(HeMsg, sizeof(HeMsg), "%s %s to %d.", HeNames[p], p ? "raises" : "raise", (int)Bet[p]);
        for (int i = 0; i < HP; i++) if (i != p) Acted[i] = FALSE;
    }
    Acted[p] = TRUE;
    if (Active() == 1) { EndHand(); return; }
    if (RoundDone()) { NextStage(); return; }
    Turn = NextPlayer(p);
    AiAt = KeQueryTickCount() + 900;
}

static VOID AiMove(int p)
{
    ULONG v = Best7(p, BoardN);
    int strength = (int)(v >> 20) * 20 + (int)((v & 0xFFFFF) % 13);       /* rough */
    if (Stage == 0) strength = (int)(v >> 20) * 40 + (int)(v & 0xFF);       /* a pair or high cards */
    LONG need = CurBet - Bet[p];
    int r = (int)Rand(100);
    if (strength > 60 && r < 45 && Chips[p] > need + BIG * 2) Act(p, 2);
    else if (need == 0 || strength > 18 || r < 20 || need <= BIG / 2) Act(p, 1);
    else Act(p, 0);
}

static VOID DealHand(VOID)
{
    BOOLEAN anyone = FALSE;
    for (int i = 1; i < HP; i++) anyone |= Chips[i] > 0;
    if (Chips[0] <= 0 || !anyone) { for (int i = 0; i < HP; i++) Chips[i] = 1000; }
    Seed();
    for (int i = 0; i < 52; i++) Deck[i] = i;
    for (int i = 51; i > 0; i--) { int j = (int)Rand((ULONG)i + 1); int t = Deck[i]; Deck[i] = Deck[j]; Deck[j] = t; }
    DeckPos = 0; BoardN = 0; Pot = 0; CurBet = 0; Showdown = FALSE; Stage = 0;
    for (int i = 0; i < HP; i++) { Folded[i] = Chips[i] <= 0; Bet[i] = 0; Acted[i] = FALSE; Hole[i][0] = Deck[DeckPos++]; Hole[i][1] = Deck[DeckPos++]; }
    Dealer = NextPlayer(Dealer);
    int sb = NextPlayer(Dealer), bb = NextPlayer(sb);
    PutIn(sb, BIG / 2); PutIn(bb, BIG);
    Turn = NextPlayer(bb);
    strcpy(HeMsg, "New hand. The blinds are 10 and 20.");
    AiAt = KeQueryTickCount() + 900;
}

static RECT HeBtn(RECT c, int i) { return MakeRect(c.right - 3 * 104 - 10 + i * 104, c.bottom - 44, 96, 30); }
static VOID SeatPos(RECT c, int p, LONG *x, LONG *y)
{
    LONG cx = (c.left + c.right) / 2, cy = (c.top + c.bottom) / 2 - 20;
    switch (p) {
    case 0: *x = cx - 75; *y = c.bottom - 160; break;
    case 1: *x = c.left + 30; *y = cy - 50; break;
    case 2: *x = cx - 75; *y = c.top + 20; break;
    default: *x = c.right - 180; *y = cy - 50; break;
    }
}

static VOID HePaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(16, 24, 34));
    RECT felt = MakeRect(c.left + 20, c.top + 20, c.right - c.left - 40, c.bottom - c.top - 80);
    GdiRoundRect(s, InflateRectR(felt, 8), (felt.bottom - felt.top) / 2 + 8, RGB(120, 80, 50), RGB(70, 40, 20));
    GdiRoundRect(s, felt, (felt.bottom - felt.top) / 2, RGB(30, 120, 70), RGB(10, 70, 40));
    LONG cx = (c.left + c.right) / 2, cy = (c.top + c.bottom) / 2 - 40;
    for (int i = 0; i < 5; i++) {
        LONG x = cx - 2 * (SH_CARD_W + 6) - SH_CARD_W / 2 + i * (SH_CARD_W + 6), y = cy - SH_CARD_H / 2;
        if (i < BoardN) ShDrawCard(s, x, y, Board[i], TRUE);
        else GdiRoundFrame(s, MakeRect(x, y, SH_CARD_W, SH_CARD_H), 4, ARGB(80, 255, 255, 255));
    }
    CHAR t[96];
    _snprintf(t, sizeof(t), "Pot: %d", (int)Pot);
    FontDraw(s, Apxw.FontUiBold, cx - FontMeasure(Apxw.FontUiBold, t) / 2, cy + SH_CARD_H / 2 + 22, t, RGB(255, 240, 160));
    for (int p = 0; p < HP; p++) {
        LONG x, y;
        SeatPos(c, p, &x, &y);
        BOOLEAN up = p == 0 || (Showdown && !Folded[p]);
        if (!Folded[p] || p == 0) {
            ShDrawCard(s, x, y, Hole[p][0], up);
            ShDrawCard(s, x + 40, y, Hole[p][1], up);
            if (Folded[p]) GdiFillRect(s, MakeRect(x, y, SH_CARD_W + 40, SH_CARD_H), ARGB(150, 0, 0, 0));
        }
        _snprintf(t, sizeof(t), "%s  %d%s", HeNames[p], (int)Chips[p], Folded[p] ? "  (out)" : "");
        RECT tag = MakeRect(x, y + SH_CARD_H + 4, 150, 20);
        GdiRoundRect(s, tag, 4, p == Turn && Stage < 4 ? RGB(250, 210, 80) : RGB(40, 50, 64), p == Turn && Stage < 4 ? RGB(210, 150, 20) : RGB(20, 26, 36));
        FontDraw(s, Apxw.FontUiBold, tag.left + 8, tag.top + 15, t, p == Turn && Stage < 4 ? RGB(30, 20, 0) : RGB(230, 236, 246));
        if (Bet[p]) { _snprintf(t, sizeof(t), "bet %d", (int)Bet[p]); FontDraw(s, Apxw.FontSmall, tag.left + 8, tag.bottom + 14, t, RGB(255, 240, 160)); }
        if (p == Dealer) { GdiRoundRect(s, MakeRect(x + SH_CARD_W + 46, y, 20, 20), 10, RGB(255, 255, 255), RGB(210, 210, 210)); FontDraw(s, Apxw.FontUiBold, x + SH_CARD_W + 52, y + 15, "D", RGB(0, 0, 0)); }
    }
    FontDrawFit(s, Apxw.FontUi, c.left + 16, c.bottom - 24, HeMsg, RGB(230, 236, 246), c.right - c.left - 3 * 104 - 40);
    BOOLEAN mine = Turn == 0 && Stage < 4 && !Folded[0];
    LONG need = CurBet - Bet[0];
    CHAR call[24];
    if (need > 0) _snprintf(call, sizeof(call), "Call %d", (int)need); else strcpy(call, "Check");
    PCSTR labels[3] = { "Fold", call, "Raise" };
    if (Stage >= 4) { labels[0] = ""; labels[1] = ""; labels[2] = "Deal"; }
    else if (Folded[0]) { labels[0] = ""; labels[1] = ""; labels[2] = ""; }
    for (int i = 0; i < 3; i++) {
        if (!labels[i][0]) continue;
        RECT r = HeBtn(c, i);
        BOOLEAN en = mine || (i == 2 && Stage >= 4);
        BOOLEAN hot = en && w->Hot == EL_FIRST + i;
        GdiRoundRect(s, r, 5, !en ? RGB(70, 76, 86) : hot ? RGB(120, 200, 255) : RGB(60, 150, 230), !en ? RGB(40, 44, 52) : hot ? RGB(30, 110, 200) : RGB(20, 80, 160));
        GdiRoundRect(s, MakeRect(r.left + 3, r.top + 2, r.right - r.left - 6, 13), 4, ARGB(110, 255, 255, 255), ARGB(10, 255, 255, 255));
        FontDraw(s, Apxw.FontUiBold, (r.left + r.right) / 2 - FontMeasure(Apxw.FontUiBold, labels[i]) / 2, r.top + 20, labels[i], en ? RGB(255, 255, 255) : RGB(150, 156, 166));
    }
}

static int HeHit(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); for (int i = 0; i < 3; i++) { RECT r = HeBtn(c, i); if (PtInRect(&r, x, y)) return EL_FIRST + i; } return 0; }
static VOID HeDo(int i)
{
    if (Stage >= 4) { if (i == 2) DealHand(); return; }
    if (Turn != 0 || Folded[0]) return;
    Act(0, i);
}
static VOID HeClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= EL_FIRST && id < EL_FIRST + 3) HeDo(id - EL_FIRST);
    ShInvalidateWindow(w);
}
static VOID HeKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Ch == 'f' || k->Ch == 'F') HeDo(0);
    else if (k->Ch == 'c' || k->Ch == 'C' || k->Ch == ' ') HeDo(1);
    else if (k->Ch == 'r' || k->Ch == 'R') HeDo(2);
    else if (k->Code == 0x1C || k->Code == 0x3C) { if (Stage >= 4) HeDo(2); }
    ShInvalidateWindow(w);
}
static VOID HeTick(PSHWINDOW w)
{
    if (Stage >= 4 || KeQueryTickCount() < AiAt) return;
    if (RoundDone()) { NextStage(); AiAt = KeQueryTickCount() + 900; ShInvalidateWindow(w); return; }   /* everyone left is all in */
    if (Turn == 0 && !Folded[0] && Chips[0] > 0) return;              /* your move */
    if (Folded[Turn] || Chips[Turn] <= 0) { Turn = NextPlayer(Turn); return; }
    AiMove(Turn);
    ShInvalidateWindow(w);
}
static VOID HeOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); Chips[0] = 0; Dealer = 0; DealHand(); }

/* ------------------------------------------------------------ the windows */
static VOID Reg(SHWINDOW *w, PCSTR Title, PAPXIMAGE Icon, LONG W, LONG H)
{
    w->Title = Title;
    w->Icon = Icon;
    w->Rect = MakeRect(120, 50, W + 2 * FRAME, H + TITLE_H + FRAME);
    w->MinW = W * 3 / 4;
    w->MinH = H * 3 / 4;
    w->NoDarkFilter = TRUE;
}

VOID VistaGamesInitialize(VOID)
{
    Reg(&ChessWindow, "Chess Titans", ShIcons.Cards16, 560, 540);
    ChessWindow.Paint = ChPaint; ChessWindow.HitTest = ChHit; ChessWindow.Click = ChClick; ChessWindow.Key = ChKey;
    ChessWindow.Tick = ChTick; ChessWindow.Opened = ChOpened; ChessWindow.QueryClose = ChQuery;
    ShRegisterWindow(&ChessWindow);
    Reg(&PurbleWindow, "Purble Pairs", ShIcons.Cards16, 560, 520);
    PurbleWindow.Paint = PpPaint; PurbleWindow.HitTest = PpHit; PurbleWindow.Click = PpClick; PurbleWindow.Key = PpKey;
    PurbleWindow.Tick = PpTick; PurbleWindow.Opened = PpOpened;
    ShRegisterWindow(&PurbleWindow);
    Reg(&InkBallWindow, "InkBall", ShIcons.Cards16, 576, 470);
    InkBallWindow.Paint = IbPaint; InkBallWindow.HitTest = IbHit; InkBallWindow.Click = IbClick; InkBallWindow.Key = IbKey;
    InkBallWindow.Drag = IbDrag; InkBallWindow.Tick = IbTick; InkBallWindow.Opened = IbOpened;
    ShRegisterWindow(&InkBallWindow);
    Reg(&HoldemWindow, "Hold 'em", ShIcons.Cards16, 760, 560);
    HoldemWindow.Paint = HePaint; HoldemWindow.HitTest = HeHit; HoldemWindow.Click = HeClick; HoldemWindow.Key = HeKey;
    HoldemWindow.Tick = HeTick; HoldemWindow.Opened = HeOpened;
    ShRegisterWindow(&HoldemWindow);
}
