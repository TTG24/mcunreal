// Look.cs: what page does the Minecraft Launcher show? It gives no names to assistive tools, so its page is told by a few plain marks: lines and colours of the
// side bar, the small Java icon, our own icon, the wide green button. Measured on version 3.47.2. Rather no answer than a wrong one.
using System.Windows;
namespace MCUnrealLauncher;

enum Page { Unsure, SignedOut, OtherPage, OtherVersion, Ready, Notice, Working, Login }
record Sight(Page Page, Int32Rect At, Int32Rect Play, double Scale) { public static readonly Sight None = new(Page.Unsure, default, default, 1); }

/// One picture of the window's inside, 32 bits a pixel. Lives only as long as one look.
class Look(int[] ink, int w, int h, double dpi)
{
    const int Line = 0x514D4C, Body = 0x312D2C, Chosen = 0x262423, Hover = 0x464242, Green = 0x3C8527, OurBlue = 0x27315C, OurGreen = 0x79AF4E;
    int At(int x, int y) => (uint)x < (uint)w && (uint)y < (uint)h ? ink[y * w + x] & 0xFFFFFF : -1;
    static int R(int c) => c >> 16 & 255; static int G(int c) => c >> 8 & 255; static int B(int c) => c & 255;
    static bool Near(int a, int b, int t) => a >= 0 && Math.Abs(R(a) - R(b)) <= t && Math.Abs(G(a) - G(b)) <= t && Math.Abs(B(a) - B(b)) <= t;
    static bool Greenish(int c) => c >= 0 && G(c) is >= 95 and <= 180 && G(c) - R(c) >= 40 && G(c) - B(c) >= 55;                // also while the mouse is on the button; the pale notes are brighter
    static bool Ground(int c) => Near(c, Body, 6) || Near(c, Chosen, 6) || Near(c, Hover, 6);                                // a row at rest, the chosen one, the one under the mouse
    /// Length of one colour along a line. Snow, sparks and small creatures wander over the page, so short breaks do not end it.
    int Run(int x, int y, int most, int gap = 9) { int c = At(x, y), last = x, end = Math.Min(w, most); for (int i = x + 1; i < end && i - last <= gap; ++i) if (Near(At(i, y), c, 3)) last = i; return last - x + 1; }

    double s; int edge; readonly List<int> lines = [];
    /// The side bar: at least three light lines of the same length, set apart by whole rows of 56 units. Dim = the page lies in the shade of a dialog.
    bool Bar(bool dim)
    {
        lines.Clear(); var all = new List<(int Y, int End, int C)>(); const int x0 = 6;
        for (int y = 0; y < h; ++y)
        {
            int c = At(x0, y); double k = R(c) / 81.0; if (R(c) < 10 || Math.Abs(R(c) - G(c)) > 8 || Math.Abs(G(c) - B(c)) > 6 || (dim ? k is < 0.14 or > 0.86 : !Near(c, Line, 5))) continue;
            int n = Run(x0, y, 760); if (n < 110 || n >= 740) continue; int under = -1; for (int d = 2; d < 9 && under < 0; ++d) if (!Near(At(x0, y + d), c, 3)) under = At(x0, y + d);
            if (under >= 0 && (Math.Abs(R(under) - R(c) * 49.0 / 81) <= 4 && Math.Abs(G(under) - G(c) * 45.0 / 77) <= 4 || !dim && Math.Abs(R(under) - R(c) * 70.0 / 81) <= 4 && Math.Abs(G(under) - G(c) * 66.0 / 77) <= 4)) all.Add((y, x0 + n, c));
        }
        foreach (var g in all.GroupBy(a => a.End).OrderByDescending(g => g.Count()))
        {
            var top = g.Where(a => Near(a.C, g.First().C, 3)).Select(a => a.Y).ToList(); var starts = top.Where(y => !top.Contains(y - 1)).ToList(); if (starts.Count < 3) continue;
            double u = (g.Key + 2) / 180.0, row = 56 * u; if (u is < 0.7 or > 4) continue; int fit = 0; for (int i = 1; i < starts.Count; ++i) { double d = (starts[i] - starts[i - 1]) / row, whole = Math.Round(d); if (whole is >= 1 and <= 4 && Math.Abs(d - whole) * row <= 1.5 + u) ++fit; }
            if (fit < 2) continue;                                                                                          // the chosen row has no light line of its own, so a gap may be two rows
            s = u; edge = (int)Math.Round(180 * u); lines.AddRange(starts); return true;
        }
        return false;
    }

    /// The colour most pixels around a place have: a few that something flies over do not count.
    (double R, double G, double B) Middle(double x, double y, double r)
    {
        int k = Math.Max(1, (int)(r * s)); var a = new List<int>(); var b = new List<int>(); var c = new List<int>(); for (int j = -k; j <= k; ++j) for (int i = -k; i <= k; ++i) { int p = At((int)x + i, (int)y + j); if (p < 0) continue; a.Add(R(p)); b.Add(G(p)); c.Add(B(p)); }
        if (a.Count == 0) return (0, 0, 0); a.Sort(); b.Sort(); c.Sort(); return (a[a.Count / 2], b[b.Count / 2], c[c.Count / 2]);
    }
    /// The little grass block of Java Edition stands on its corner: empty corners, bright green on top, brown below. Bedrock's fills its whole square.
    bool IsJava(double top)
    {
        int Empty(double x, double y) { int n = 0; foreach (var (i, j) in new[] { (0.0, 0.0), (1.5, 0.0), (0.0, 1.5), (-1.0, 0.0), (0.0, -1.0) }) if (Ground(At((int)Math.Round((x + i) * s), (int)Math.Round(top + (y + j) * s)))) ++n; return n; }
        int low = Empty(15.5, 38), right = Empty(35.5, 38), corners = (Empty(15, 14) >= 3 ? 1 : 0) + (Empty(36.5, 14) >= 2 ? 1 : 0) + (low >= 3 ? 1 : 0) + (right >= 3 ? 1 : 0); if (low < 3 && right < 3 || corners < 3) return false;
        var up = Middle(25.5 * s, top + 22 * s, 3); var left = Middle(19.5 * s, top + 33 * s, 2); var dark = Middle(32 * s, top + 33 * s, 2);
        return up.G > 165 && up.G - up.R > 40 && up.G - up.B > 60 && left.R > left.G + 12 && left.G > left.B + 5 && left.R > 70 && dark.R < 85 && dark.R + 4 >= dark.B && left.R > dark.R + 25;
    }
    /// The white mark at the left end of the chosen row.
    bool IsChosen(double top)
    {
        int white = 0; for (int y = (int)(top + 16 * s); y < top + 40 * s; ++y) if (Near(At((int)(3.5 * s), y), 0xFFFFFF, 12)) ++white; return white > 11 * s;
    }

    /// Wide green buttons right of x. Their middle is broken by the writing, so the unbroken strips above and below it are put together.
    List<(Int32Rect At, bool Plain)> Buttons(int from, double u, double least)
    {
        var strips = new List<(int X0, int X1, int Y0, int Y1, int C)>(); int step = Math.Max(1, (int)(2 * u));
        for (int y = 0; y < h; y += step)
            for (int x = from; x < w - least * u; )
            {
                int c = At(x, y); if (!Greenish(c)) { x += step; continue; } int a = x; for (int i0 = x - 1; i0 >= from && a - i0 <= 9; --i0) if (Near(At(i0, y), c, 5)) a = i0; int b = x; for (int i1 = x + 1; i1 < w && i1 - b <= 9; ++i1) if (Near(At(i1, y), c, 5)) b = i1; ++b; x = b + 1; if (b - a < least * u) continue;
                int i = strips.FindLastIndex(q => Math.Abs(q.X0 - a) <= 1 + 2 * u && Math.Abs(q.X1 - b) <= 1 + 2 * u && Near(q.C, c, 6) && y - q.Y1 <= 30 * u); if (i >= 0) { var q = strips[i]; strips[i] = (Math.Min(q.X0, a), Math.Max(q.X1, b), q.Y0, y, q.C); } else strips.Add((a, b, y, y, c));
            }
        return [.. strips.Where(q => q.Y1 - q.Y0 >= 22 * u && q.Y1 - q.Y0 <= 80 * u && q.X1 - q.X0 <= 640 * u && q.X1 - q.X0 >= 1.8 * (q.Y1 - q.Y0) && Full(q.X0, q.X1, q.Y0, q.Y1, q.C)).Select(q => (Outer(q.X0, q.Y0, q.X1, q.Y1 + step, u), Near(q.C, Green, 12)))];
    }
    static Int32Rect Outer(int x0, int y0, int x1, int y1, double u) { int a = (int)Math.Round(5 * u), b = (int)Math.Round(4 * u); return new(x0 - a, y0 - b, x1 - x0 + 2 * a, y1 - y0 + 2 * b); }   // with the button's darker edge
    /// Is there anything like a side bar at the left, even when its rows could not be read? Then nobody is signed out.
    bool Greys() { int n = 0, all = 0; for (int y = 0; y < h; y += 7) for (int x = 7; x < 13; x += 2) { ++all; if (Ground(At(x, y))) ++n; } return n > all * 0.25; }
    /// A button is filled; a green frame around a box is not.
    bool Full(int x0, int x1, int y0, int y1, int c) { int n = 0, all = 0; for (int j = 1; j < 12; ++j) for (int i = 1; i < 24; ++i) { ++all; if (Near(At(x0 + (x1 - x0) * i / 24, y0 + (y1 - y0) * j / 12), c, 8)) ++n; } return n > all * 0.55; }

    /// Our own icon left of Play: its blue ground and its light green, both, and about 32 units in size.
    bool Ours(Int32Rect box)
    {
        int blue = 0, green = 0, x0 = w, x1 = 0, y0 = h, y1 = 0;
        for (int y = box.Y; y < box.Y + box.Height; ++y) for (int x = box.X; x < box.X + box.Width; ++x) { int c = At(x, y); if (Near(c, OurBlue, 7)) { ++blue; x0 = Math.Min(x0, x); x1 = Math.Max(x1, x); y0 = Math.Min(y0, y); y1 = Math.Max(y1, y); } else if (Near(c, OurGreen, 9)) ++green; }
        double q = s * s; return blue > 220 * q && blue < 1000 * q && green > 40 * q && green < 260 * q && x1 - x0 >= 24 * s && x1 - x0 <= 38 * s && y1 - y0 >= 24 * s && y1 - y0 <= 38 * s;
    }
    /// The box with the version: one even strip of the bar's grey, 280 units long, beginning beside the side bar.
    Int32Rect Box(int middle)
    {
        int y0 = -1, y1 = -1, x = edge + (int)(8 * s), miss = 0; bool Grey(int y) { int n = 0; foreach (double i in new[] { 6, 7.5, 9, 10.5, 12 }) { int c = At(edge + (int)(i * s), y); if (Near(c, Body, 4) || Near(c, Hover, 4)) ++n; } return n >= 3; }
        for (int y = Math.Max(0, middle - (int)(45 * s)); y < Math.Min(h, middle + (int)(55 * s)); ++y) if (Grey(y)) { if (y0 < 0) y0 = y; y1 = y; miss = 0; } else if (y0 >= 0 && ++miss > 1) { if (y1 - y0 > 36 * s) break; y0 = -1; miss = 0; }
        if (y0 < 0 || y1 - y0 < 38 * s || y1 - y0 > 54 * s) return default; int n = 0; foreach (int y in new[] { y0 + 2, y0 + 3, y0 + 4, y1 - 4, y1 - 3, y1 - 2 }) { int k = Run(x, y, w); if (Math.Abs(k - 272 * s) < 14 * s) ++n; } if (n < 3) return default;
        return new Int32Rect(edge + (int)(4 * s), y0, (int)(280 * s), y1 - y0 + 1);
    }

    /// wasReady: the page before was ours with Play. Only then a dialog in front of it can be the notice about modified versions.
    public Sight Read(bool wasReady, Int32Rect knownPlay)
    {
        if (w < 500 || h < 350) return Sight.None;
        if (HasBar = Bar(false))
        {
            // Which row is Java is told by its icon, not by its place: the order of the rows is not known for every PC.
            var tops = new HashSet<double>(); foreach (var y in lines) { tops.Add(y); tops.Add(y - 56 * s); tops.Add(y + 56 * s); } var java = tops.Where(t => t > 0 && t < h - 40 * s && IsJava(t)).OrderBy(t => t).ToList(); if (java.Count == 0 || java[^1] - java[0] > 4 * s) return Sight.None; double top = java[java.Count / 2];
            var row = new Int32Rect(0, (int)top, edge, (int)(56 * s)); if (!IsChosen(top)) return new(Page.OtherPage, row, default, s);
            var play = Buttons(edge + (int)(8 * s), s, 150).Where(b => b.At.Height >= 34 * s).ToList();                          // lighter while the mouse is on it
            if (play.Count == 1)
            {
                var p = play[0].At; int mid = p.Y + p.Height / 2; var side = new Int32Rect(edge + 1, Math.Max(0, mid - (int)(36 * s)), (int)(64 * s), (int)(80 * s)); if (Ours(side)) return new(Page.Ready, p, p, s);
                var box = Box(mid); return box.HasArea ? new(Page.OtherVersion, box, p, s) : Sight.None;
            }
            // Play gone, our icon still beside its old place: the Minecraft Launcher is working. Without the icon the page may only be scrolled: no answer.
            if (play.Count == 0 && wasReady && knownPlay.HasArea && Ours(new Int32Rect(edge + 1, Math.Max(0, knownPlay.Y + knownPlay.Height / 2 - (int)(36 * s)), (int)(64 * s), (int)(80 * s)))) return new(Page.Working, default, default, s);
            return Sight.None;
        }
        if (Bar(true)) { var b = Buttons(0, s, 80).Where(q => q.Plain).ToList(); return wasReady && b.Count == 1 ? new(Page.Notice, b[0].At, default, s) : Sight.None; }
        // Not seen yet, only expected: no side bar and one single wide green button. The side bar must not have been there before (Judge looks after that).
        s = dpi; if (Greys()) return Sight.None; var one = Buttons(0, s, 150).Where(q => q.Plain).ToList(); return one.Count == 1 && one[0].At.Height >= 30 * s ? new(Page.SignedOut, one[0].At, default, s) : Sight.None;
    }
    /// A handful of colours inside a target, to see later whether it is still there. Tells nothing about what the window shows.
    public int[] Mark(Int32Rect r) { if (!r.HasArea) return null; var m = new int[84]; for (int i = 0; i < m.Length; ++i) m[i] = At(r.X + r.Width * (2 * (i % 14) + 1) / 28, r.Y + r.Height * (2 * (i / 14) + 1) / 12); return m; }
    /// Is the target still there? The mouse makes rows and buttons lighter, creatures cover a part. Plain grey proves nothing, other pages have that too: writing, icon or button must be there.
    public bool Still(Int32Rect r, int[] mark)
    {
        var now = Mark(r); if (now == null || mark == null) return false; int same = 0, own = 0, sameOwn = 0;
        for (int i = 0; i < now.Length; ++i) { bool like = Near(now[i], mark[i], 34), grey = Math.Abs(R(mark[i]) - B(mark[i])) < 14 && R(mark[i]) < 90; if (like) ++same; if (!grey) { ++own; if (like) ++sameOwn; } }
        return same > now.Length * 0.68 && own >= 6 && sameOwn > own * 0.6;
    }
    public bool HasBar { get; private set; } public int Edge => edge;
    public static bool Same(Int32Rect a, Int32Rect b, double s) => Math.Abs(a.X - b.X) <= 6 * s && Math.Abs(a.Y - b.Y) <= 6 * s && Math.Abs(a.Width - b.Width) <= 8 * s && Math.Abs(a.Height - b.Height) <= 8 * s;
}

/// Turns looks into what is shown. A new hint only after two equal looks; away at once when the page is another one. A look without an answer changes nothing as long as
/// the target itself is still there; only after four seconds without an answer comes the general card, and never while the mouse is over the target.
class Judge
{
    const long Quiet = 5000, Patience = 4000, Lean = 3000;             // Quiet: the Minecraft Launcher is still starting. Lean: so long the click guard trusts the target alone
    Sight last = Sight.None; int same; long begun = -1, sure, held; bool bar; int[] mark; int wide, high; Int32Rect play; long readyAt;
    public Sight Shown = Sight.None; public bool Card; public bool Guard; public bool WasReady { get; private set; } public Int32Rect KnownPlay => play;
    public void See(Sight n, Look look, int w, int h, bool mouseOnTarget, long now)
    {
        if (begun < 0) begun = sure = now; if (n.Page is Page.OtherPage or Page.OtherVersion or Page.Ready) bar = true; if (n.Page == Page.SignedOut && bar) n = Sight.None;                // it was signed in a moment ago
        if (WasReady && now - readyAt > 120_000) WasReady = false; if (n.Page is Page.OtherPage or Page.OtherVersion) WasReady = false; if (w != wide || h != high) { Shown = Sight.None; Guard = false; wide = w; high = h; mark = null; }
        if (n.Page == Page.Unsure)
        {
            same = 0; last = n; if (Shown.At.HasArea && look != null && look.Still(Shown.At, mark)) { if (held == 0) held = now; Guard = look.HasBar && now - held < Lean; if (now - held < 20_000) { Card = false; sure = now; return; } }
            Shown = Sight.None; Guard = false; Card = now - begun > Quiet && now - sure > Patience && !mouseOnTarget; return;
        }
        held = 0; sure = now; Card = false; bool fits = n.Page == last.Page && (!n.At.HasArea && !last.At.HasArea || Look.Same(n.At, last.At, n.Scale)); same = fits ? same + 1 : 1; last = n;
        if (same >= 2 || n.Page == Shown.Page && Look.Same(n.At, Shown.At, n.Scale)) { Shown = n; mark = look?.Mark(n.At); Guard = n.Page is not (Page.Working or Page.Login); if (n.Page == Page.Ready) { WasReady = true; play = n.At; readyAt = now; } }
        else { Shown = Sight.None; Guard = false; }                                                                                  // what is shown no longer fits
    }
    /// Microsoft's own window is open: nothing was looked at.
    public void Login() { last = Shown = new(Page.Login, default, default, 1); same = 2; Card = Guard = false; held = 0; if (begun < 0) begun = Environment.TickCount64; sure = Environment.TickCount64; }
}
