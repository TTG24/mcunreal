// Guide.cs: small hints over the Minecraft Launcher while we wait for the player's sign-in there.
// Twice a second it looks at that one window, in memory only: no picture is written, sent or kept, and nothing about it is logged. As soon as another window of
// that program is open (Microsoft's sign-in), it does not look at all.
// Guided mode: a shade over the inside of that window leaves one opening at the next step and swallows clicks beside it. It never makes, moves or passes on a click:
// the player presses the real button through the opening. The shade is only there while the page is known, the looks are fresh and nothing else is in front.
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Threading;
namespace MCUnrealLauncher;

static class Win
{
    public struct RECT { public int L, T, R, B; public readonly int W => R - L; public readonly int H => B - T; public readonly bool Hits(RECT o) => L < o.R && o.L < R && T < o.B && o.T < B; public override readonly string ToString() => $"{L},{T} {W}x{H}"; }
    public struct POINT { public int X, Y; } struct MONITORINFO { public int Size; public RECT All, Work; public int Flags; }
    [StructLayout(LayoutKind.Sequential)] struct BITMAPINFO { public int Size, W, H; public short Planes, Bits; public int Compression, Image, X, Y, Used, Important, Pad; }
    delegate bool Each(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumWindows(Each f, IntPtr l); [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h, out int pid); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h); [DllImport("user32.dll")] static extern bool IsIconic(IntPtr h); [DllImport("user32.dll")] static extern bool IsHungAppWindow(IntPtr h);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r); [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref POINT p); [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r); [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow(); [DllImport("user32.dll")] public static extern int GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] static extern bool GetCursorPos(out POINT p); [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, int m, IntPtr a, IntPtr b); [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(POINT p); [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr h, int f); [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr h, int f); [DllImport("user32.dll")] static extern bool GetMonitorInfoW(IntPtr m, ref MONITORINFO i); [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int a, out int v, int n);
    [DllImport("user32.dll", EntryPoint = "GetWindowLongPtrW")] static extern IntPtr GetLong(IntPtr h, int i); [DllImport("user32.dll", EntryPoint = "SetWindowLongPtrW")] static extern IntPtr SetLong(IntPtr h, int i, IntPtr v); [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int hh, uint f);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, int f); [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr dc); [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr dc); [DllImport("gdi32.dll")] static extern IntPtr CreateDIBSection(IntPtr dc, ref BITMAPINFO i, int use, out IntPtr bits, IntPtr s, int o); [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr dc, IntPtr o); [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr o); [DllImport("kernel32.dll", EntryPoint = "RtlZeroMemory")] static extern void Zero(IntPtr p, nint n);

    /// The visible top level windows of these programs, small helpers left out, biggest first.
    public static List<IntPtr> Of(HashSet<int> pids) { var l = new List<(IntPtr H, long A)>(); EnumWindows((h, _) => { GetWindowThreadProcessId(h, out int p); if (pids.Contains(p) && IsWindowVisible(h) && (Program.Hidden || (Style(h) & 0x80) == 0) && (DwmGetWindowAttribute(h, 14, out int cloaked, 4) != 0 || cloaked == 0)) { GetWindowRect(h, out var r); if (IsIconic(h) || (r.W > 220 && r.H > 160)) l.Add((h, IsIconic(h) ? long.MaxValue : (long)r.W * r.H)); } return true; }, IntPtr.Zero); return [.. l.OrderByDescending(x => x.A).Select(x => x.H)]; }
    public static bool Usable(IntPtr h) => IsWindowVisible(h) && !IsIconic(h) && !IsHungAppWindow(h);
    public static RECT Inside(IntPtr h) { GetClientRect(h, out var r); var p = new POINT(); ClientToScreen(h, ref p); return new RECT { L = p.X, T = p.Y, R = p.X + r.R, B = p.Y + r.B }; }
    public static RECT Outside(IntPtr h) { GetWindowRect(h, out var r); return r; }
    public static RECT Work(IntPtr h) { var i = new MONITORINFO { Size = Marshal.SizeOf<MONITORINFO>() }; GetMonitorInfoW(MonitorFromWindow(h, 2), ref i); return i.Work; }
    public static IntPtr RootAt(int x, int y) => GetAncestor(WindowFromPoint(new POINT { X = x, Y = y }), 2);
    public static void Ghost(IntPtr h, bool through = true) => SetLong(h, -20, GetLong(h, -20) & ~0x20 | (through ? 0x20 : 0) | 0x80 | 0x80000 | 0x8000000);           // clicks go through (or not), no taskbar button, layered, never active
    [DllImport("gdi32.dll")] static extern IntPtr CreateRectRgn(int l, int t, int r, int b); [DllImport("gdi32.dll")] static extern int CombineRgn(IntPtr to, IntPtr a, IntPtr b, int how); [DllImport("gdi32.dll")] static extern bool PtInRegion(IntPtr g, int x, int y); [DllImport("user32.dll")] static extern int SetWindowRgn(IntPtr h, IntPtr g, bool draw); [DllImport("user32.dll")] static extern int GetWindowRgn(IntPtr h, IntPtr g);
    /// Cuts a hole into a window: there it does not exist, neither for the eye nor for the mouse. The region belongs to Windows afterwards.
    public static void Cut(IntPtr h, int w, int hh, RECT hole) { var a = CreateRectRgn(0, 0, w, hh); var b = CreateRectRgn(hole.L, hole.T, hole.R, hole.B); CombineRgn(a, a, b, 4); DeleteObject(b); if (SetWindowRgn(h, a, true) == 0) DeleteObject(a); }
    /// Is this place a part of the window?
    public static bool Takes(IntPtr h, int x, int y) { GetWindowRect(h, out var r); var g = CreateRectRgn(0, 0, 0, 0); try { return GetWindowRgn(h, g) > 1 && PtInRegion(g, x - r.L, y - r.T); } finally { DeleteObject(g); } }
    public static bool MouseIn(RECT r) { GetCursorPos(out var p); return p.X >= r.L && p.X < r.R && p.Y >= r.T && p.Y < r.B; }
    /// Does a window of another program lie above this one and over that place? Ours, helpers that let clicks through, and cloaked ones do not count.
    public static bool Covered(IntPtr main, RECT place)
    {
        bool found = false; EnumWindows((h, _) =>
        {
            if (h == main) return false; if (!IsWindowVisible(h) || IsIconic(h) || (Style(h) & 0x20) != 0) return true; GetWindowThreadProcessId(h, out int p); if (p == Environment.ProcessId) return true;
            GetWindowRect(h, out var r); if (r.W < 2 || r.H < 2 || !r.Hits(place) || DwmGetWindowAttribute(h, 14, out int cloaked, 4) == 0 && cloaked != 0) return true; found = true; return false;
        }, IntPtr.Zero); return found;
    }
    public static long Style(IntPtr h) => GetLong(h, -20);

    /// Hands the picture of the window's inside to f and wipes it at once.
    public static T Peek<T>(IntPtr h, Func<int[], int, int, T> f, T none)
    {
        GetClientRect(h, out var r); int w = r.R, hh = r.B; if (w < 50 || hh < 50 || (long)w * hh > 40_000_000) return none; var i = new BITMAPINFO { Size = 40, W = w, H = -hh, Planes = 1, Bits = 32 }; var dc = CreateCompatibleDC(IntPtr.Zero); var bmp = CreateDIBSection(dc, ref i, 0, out var bits, IntPtr.Zero, 0); if (bmp == IntPtr.Zero) { DeleteDC(dc); return none; }
        var old = SelectObject(dc, bmp); int[] ink = null; try { if (!PrintWindow(h, dc, 3)) return none; ink = new int[w * hh]; Marshal.Copy(bits, ink, 0, ink.Length); return f(ink, w, hh); }
        finally { if (ink != null) Array.Clear(ink); Zero(bits, (nint)w * hh * 4); SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); }
    }
}

/// Where a hint goes. All numbers are real pixels of the screen.
static class Place
{
    public enum Side { None, Below, Above, Left, Right }                                                                   // where the hint sits, seen from what it points at
    public static (Win.RECT At, Side Side)? Find(Page page, Win.RECT target, Win.RECT play, Win.RECT window, Win.RECT room, int w, int h, double s, List<Win.RECT> keepFree)
    {
        int gap = (int)(4 * s); bool Free(Win.RECT r) => r.L >= room.L && r.T >= room.T && r.R <= room.R && r.B <= room.B && (play.W == 0 || !r.Hits(play)) && (target.W == 0 || !r.Hits(target)) && !keepFree.Any(k => r.Hits(k)); Win.RECT Box(int x, int y) => new() { L = x, T = y, R = x + w, B = y + h };
        if (target.W == 0)                                                                                                 // points at nothing: beside the window, else in its lower right corner
        {
            int y = window.T + (window.H - h) / 2; foreach (var b in new[] { Box(window.R + 3 * gap, y), Box(window.L - w - 3 * gap, y), Box(window.R - w - 6 * gap, window.B - h - 6 * gap) }) if (Free(b)) return (b, Side.None); return null;
        }
        int cx = target.L + (target.W - w) / 2, cy = target.T + (target.H - h) / 2; int In(int v, int lo, int hi) => Math.Max(lo, Math.Min(v, hi)); int sx = In(cx, room.L, room.R - w), sy = In(cy, room.T, room.B - h);
        var order = page switch { Page.OtherPage => new[] { Side.Right }, Page.Notice => [Side.Below, Side.Right, Side.Left], Page.OtherVersion => [Side.Above, Side.Below], _ => [Side.Above, Side.Below, Side.Right] };
        foreach (var o in order) { var b = o switch { Side.Above => Box(sx, target.T - h - gap), Side.Below => Box(sx, target.B + gap), Side.Right => Box(target.R + gap, sy), _ => Box(target.L - w - gap, sy) }; if (Free(b)) return (b, o); }
        return null;
    }
}

/// The hint itself, drawn by us: dark blue, a line of amber, and a small arrow that nods towards the place.
class Bubble : Grid
{
    const double Arrow = 13; readonly bool still; readonly TranslateTransform nod = new();
    public static string Text(Page p) => p switch { Page.SignedOut => "Sign in here first", Page.OtherPage => "Click here for Java Edition", Page.OtherVersion => "Choose MCUnreal here", Page.Ready => "Press Play once", Page.Notice => "This is normal for MCUnreal,\ngo on here", Page.Working => "Getting Minecraft 26.4.1,\njust wait", Page.Login => "Sign in to continue", _ => null };
    public Bubble(Page page, Place.Side side, double shift, bool still)
    {
        this.still = still; UseLayoutRounding = true; TextElement.SetFontFamily(this, new FontFamily("Segoe UI Variable Text, Segoe UI")); TextElement.SetForeground(this, Brushes.White); var amber = new SolidColorBrush(Color.FromRgb(0xFF, 0xC0, 0x62));
        var box = new Border { CornerRadius = new CornerRadius(12), Background = new SolidColorBrush(Color.FromRgb(0x14, 0x1B, 0x30)), BorderBrush = amber, BorderThickness = new Thickness(1.6), Padding = new Thickness(16, 10, 16, 11), Margin = new Thickness(Arrow + 5), Effect = new System.Windows.Media.Effects.DropShadowEffect { BlurRadius = 14, ShadowDepth = 2, Direction = 270, Opacity = 0.55 } };
        if (Text(page) is { } t) box.Child = new TextBlock { Text = t, FontSize = 16, FontWeight = FontWeights.SemiBold, LineHeight = 21, TextAlignment = TextAlignment.Center };
        else
        {
            var l = new StackPanel(); l.Children.Add(new TextBlock { Text = "In the Minecraft Launcher", FontSize = 15.5, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 5) }); int n = 0;
            foreach (var step in new[] { "Sign in, if it asks you to", "Choose Minecraft: Java Edition", "Press Play with MCUnreal picked" }) { var r = new TextBlock { FontSize = 14, Margin = new Thickness(0, 3, 0, 0) }; r.Inlines.Add(new System.Windows.Documents.Run($"{++n}   ") { Foreground = amber, FontWeight = FontWeights.Bold }); r.Inlines.Add(step); l.Children.Add(r); } box.Child = l;
        }
        Children.Add(box); if (side == Place.Side.None) return;
        var g = Geometry.Parse("M0,0 L22,0 L11,13 Z"); var a = new System.Windows.Shapes.Path { Data = g, Fill = amber, Width = 22, Height = Arrow, Stretch = Stretch.None }; double turn = side switch { Place.Side.Above => 0, Place.Side.Below => 180, Place.Side.Left => -90, _ => 90 };
        bool flat = side is Place.Side.Above or Place.Side.Below; var hold = new Grid { Width = flat ? 22 : Arrow, Height = flat ? Arrow : 22, HorizontalAlignment = side switch { Place.Side.Left => HorizontalAlignment.Right, Place.Side.Right => HorizontalAlignment.Left, _ => HorizontalAlignment.Center }, VerticalAlignment = side switch { Place.Side.Above => VerticalAlignment.Bottom, Place.Side.Below => VerticalAlignment.Top, _ => VerticalAlignment.Center }, Margin = new Thickness(5.5) };
        a.LayoutTransform = new RotateTransform(turn); hold.RenderTransform = new TransformGroup { Children = { new TranslateTransform(flat ? shift : 0, flat ? 0 : shift), nod } }; hold.Children.Add(a); Children.Add(hold);
        if (still) return; int way = side is Place.Side.Above or Place.Side.Left ? 1 : -1; nod.BeginAnimation(flat ? TranslateTransform.YProperty : TranslateTransform.XProperty, Slow(new DoubleAnimation(-1 * way, 4.5 * way, TimeSpan.FromMilliseconds(620)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = new SineEase { EasingMode = EasingMode.EaseInOut } }));
    }
    static DoubleAnimation Slow(DoubleAnimation a) { Timeline.SetDesiredFrameRate(a, 30); return a; }
    static readonly Dictionary<Page, Size> sizes = []; public static Size Measure(Page page) { if (sizes.TryGetValue(page, out var known)) return known; var b = new Bubble(page, Place.Side.None, 0, true); b.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity)); return sizes[page] = b.DesiredSize; }
    /// How far the arrow moves from the middle, so that it still meets the target when the hint had to give way at the edge of the screen.
    public static double Shift(Win.RECT at, Win.RECT target, Place.Side side, double s) { bool flat = side is Place.Side.Above or Place.Side.Below; double d = flat ? target.L + target.W / 2.0 - (at.L + at.W / 2.0) : target.T + target.H / 2.0 - (at.T + at.H / 2.0), most = (flat ? at.W : at.H) / 2.0 / s - 42; return Math.Clamp(d / s, -Math.Max(0, most), Math.Max(0, most)); }
}

/// What all three windows over the Minecraft Launcher have in common: above it, never active, no taskbar button, and in a test never on a real screen.
class Over : Window
{
    public IntPtr Handle; public Win.RECT At; protected readonly bool still = !SystemParameters.ClientAreaAnimation; readonly bool through; protected virtual IntPtr Hook(IntPtr h, int m, IntPtr a, IntPtr b, ref bool done) { if (m == 0x21) { done = true; return 3; } return 0; }   // WM_MOUSEACTIVATE: take the click, not the focus
    protected Over(bool through)
    {
        this.through = through; WindowStyle = WindowStyle.None; AllowsTransparency = true; Background = Brushes.Transparent; ShowActivated = false; ShowInTaskbar = false; Focusable = false; Topmost = true; ResizeMode = ResizeMode.NoResize; WindowStartupLocation = WindowStartupLocation.Manual; Left = Top = -30000; Width = Height = 10; Title = "";
        SourceInitialized += (_, _) => { Handle = new WindowInteropHelper(this).Handle; Win.Ghost(Handle, through); HwndSource.FromHwnd(Handle).AddHook(Hook); }; new WindowInteropHelper(this).EnsureHandle();
    }
    protected double Mine => VisualTreeHelper.GetDpi(this).DpiScaleX;
    /// True when it is there now, although it was not before.
    protected bool Lay(Win.RECT at, bool front)
    {
        if (Program.Hidden && at.Hits(Screen)) { Away(); return false; } bool was = IsVisible; if (was && !front && at.Equals(At) && Win.Outside(Handle).Equals(at)) return false; At = at; Win.SetWindowPos(Handle, new IntPtr(-1), at.L, at.T, at.W, at.H, 0x10 | 0x200);                // on top, without activating
        if (was) return false; BeginAnimation(OpacityProperty, null); Opacity = still ? 1 : 0; Show(); Win.Ghost(Handle, through); Win.SetWindowPos(Handle, new IntPtr(-1), at.L, at.T, at.W, at.H, 0x10 | 0x200); if (!still) BeginAnimation(OpacityProperty, new DoubleAnimation(0, 1, TimeSpan.FromMilliseconds(220))); return true;
    }
    public virtual void Away() { if (IsVisible) Hide(); At = default; }
    static Win.RECT Screen => new() { L = Native.Metric(76), T = Native.Metric(77), R = Native.Metric(76) + Native.Metric(78), B = Native.Metric(77) + Native.Metric(79) };
}

/// The window that carries the hint. Clicks go through it.
class BubbleWindow() : Over(true)
{
    Page page; Place.Side side; double scale, shift = -999; public int Nods;
    public void Put(Page p, Win.RECT at, Place.Side sd, Win.RECT target, double s, bool front)
    {
        double sh = sd == Place.Side.None ? 0 : Bubble.Shift(at, target, sd, s), mine = Mine;
        if (p != page || sd != side || !IsVisible || Math.Abs(sh - shift) > 1 || Math.Abs(s / mine - scale) > 0.01) { page = p; side = sd; shift = sh; scale = s / mine; Content = new Bubble(p, sd, sh, still) { LayoutTransform = new ScaleTransform(scale, scale), RenderTransform = new TranslateTransform() }; }
        Lay(at, front);
    }
    /// The answer to a click beside the opening: "here it is".
    public void Nod() { ++Nods; if (still || Content is not Bubble { RenderTransform: TranslateTransform t }) return; bool flat = side is Place.Side.Left or Place.Side.Right; t.BeginAnimation(flat ? TranslateTransform.XProperty : TranslateTransform.YProperty, new DoubleAnimation(0, side is Place.Side.Above or Place.Side.Left ? 7 : -7, TimeSpan.FromMilliseconds(110)) { AutoReverse = true, RepeatBehavior = new RepeatBehavior(2) }); }
    public override void Away() { base.Away(); page = Page.Unsure; shift = -999; }
}

/// The shade. Its opening is a real hole in the window, so the click lands on the button below as if nothing lay there.
class ShadeWindow() : Over(false)
{
    Win.RECT hole; double scale; public Action Pressed; readonly Sheet sheet = new();
    protected override IntPtr Hook(IntPtr h, int m, IntPtr a, IntPtr b, ref bool done)
    {
        if (m is 0x201 or 0x204 or 0x207 or 0x20B) Pressed?.Invoke(); if (m is >= 0x201 and <= 0x20E) { done = true; return 0; } return base.Hook(h, m, a, b, ref done);                                                                                                // all buttons and the wheel end here
    }
    public bool Put(Win.RECT inside, Win.RECT opening, double s)
    {
        var o = new Win.RECT { L = Math.Max(opening.L, inside.L) - inside.L, T = Math.Max(opening.T, inside.T) - inside.T, R = Math.Min(opening.R, inside.R) - inside.L, B = Math.Min(opening.B, inside.B) - inside.T }; if (o.W < 20 || o.H < 10) { Away(); return false; }
        if (!o.Equals(hole) || !IsVisible || At.W != inside.W || At.H != inside.H || Math.Abs(scale - Mine) > 0.001) { hole = o; scale = Mine; Content = sheet; sheet.Set(inside.W / scale, inside.H / scale, new Rect(o.L / scale, o.T / scale, o.W / scale, o.H / scale), s / scale); Win.Cut(Handle, inside.W, inside.H, o); }
        return Lay(inside, false);
    }
    internal class Sheet : FrameworkElement
    {
        double w, h, s = 1; Rect hole; public void Set(double w, double h, Rect hole, double s) { (this.w, this.h, this.hole, this.s) = (w, h, hole, s); InvalidateVisual(); }
        protected override void OnRender(DrawingContext d)
        {
            if (w < 1) return; var g = new CombinedGeometry(GeometryCombineMode.Exclude, new RectangleGeometry(new Rect(0, 0, w, h)), new RectangleGeometry(hole)); d.DrawGeometry(new SolidColorBrush(Color.FromArgb(0x73, 0x06, 0x0A, 0x18)), null, g);
            double t = 2 * s; var ring = new CombinedGeometry(GeometryCombineMode.Exclude, new RectangleGeometry(Rect.Inflate(hole, t, t)), new RectangleGeometry(hole)); d.PushClip(new RectangleGeometry(new Rect(0, 0, w, h))); d.DrawGeometry(new SolidColorBrush(Color.FromRgb(0xFF, 0xC0, 0x62)), null, ring); d.Pop();
        }
    }
}

/// "Stop guiding": the only part of ours that can be pressed. It does not take the focus.
class StopWindow() : Over(false)
{
    double scale; public Action Pressed; public static readonly Size Need = new(116, 34);
    protected override IntPtr Hook(IntPtr h, int m, IntPtr a, IntPtr b, ref bool done) { if (m == 0x202) Pressed?.Invoke(); if (m is >= 0x201 and <= 0x20E) { done = true; return 0; } return base.Hook(h, m, a, b, ref done); }
    public static FrameworkElement Face()
    {
        var t = new TextBlock { Text = "Stop guiding", FontFamily = new FontFamily("Segoe UI Variable Text, Segoe UI"), FontSize = 13, FontWeight = FontWeights.SemiBold, Foreground = new SolidColorBrush(Color.FromRgb(0xD8, 0xE0, 0xF0)), HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
        return new Border { Width = Need.Width, Height = Need.Height, CornerRadius = new CornerRadius(9), Background = new SolidColorBrush(Color.FromRgb(0x14, 0x1B, 0x30)), BorderBrush = new SolidColorBrush(Color.FromRgb(0x6B, 0x78, 0x96)), BorderThickness = new Thickness(1), Child = t, Cursor = System.Windows.Input.Cursors.Hand };
    }
    public void Put(Win.RECT at, double s, bool front) { if (!IsVisible || Math.Abs(s / Mine - scale) > 0.01) { scale = s / Mine; var f = Face(); f.LayoutTransform = new ScaleTransform(scale, scale); Content = f; } Lay(at, front); }
}

/// What stays free under the shade, and where "Stop guiding" sits. Real pixels of the screen.
static class Opening
{
    public static Win.RECT Find(Page page, Win.RECT t, Win.RECT inside, int bar, double s)
    {
        int P(double v) => (int)Math.Round(v * s); int left = inside.L + bar;
        return page switch
        {
            Page.OtherPage => t,
            Page.Ready => t,
            Page.OtherVersion => new() { L = t.L - P(2), T = inside.T, R = t.R + P(8), B = inside.B },                                  // the list opens above or below the box
            Page.SignedOut => new() { L = t.L - P(70), T = inside.T, R = t.R + P(70), B = inside.B },                                 // other ways to sign in, the language
            Page.Notice => new() { L = Math.Max(left, t.L - P(460)), T = t.T - P(300), R = t.R + P(110), B = t.B + P(60) },           // the whole dialog: it may ask for a tick before its button works
            _ => default
        };
    }
    public static Win.RECT? Stop(Win.RECT bubble, Win.RECT hole, Win.RECT inside, Win.RECT target, double s)
    {
        int w = (int)Math.Ceiling(StopWindow.Need.Width * s), h = (int)Math.Ceiling(StopWindow.Need.Height * s), rim = (int)(18 * s), gap = (int)(6 * s); Win.RECT Box(int x, int y) => new() { L = x, T = y, R = x + w, B = y + h }; int cx = bubble.L + (bubble.W - w) / 2, cy = bubble.T + (bubble.H - h) / 2; var body = new Win.RECT { L = bubble.L + rim, T = bubble.T + rim, R = bubble.R - rim, B = bubble.B - rim };
        foreach (var b in new[] { Box(cx, body.T - gap - h), Box(cx, body.B + gap), Box(body.R + gap, cy), Box(body.L - gap - w, cy), Box(hole.R + 2 * gap, cy), Box(hole.L - 2 * gap - w, cy), Box(inside.R - w - 3 * gap, inside.B - h - 3 * gap) })
            if (b.L >= inside.L && b.R <= inside.R && b.T >= inside.T && b.B <= inside.B && !b.Hits(hole) && !b.Hits(target) && !b.Hits(body)) return b;
        return null;
    }
}

/// Watches from "waiting for the Minecraft Launcher" until the sign-in has arrived; Dispose ends it and takes everything away.
/// The windows live on a thread of their own, which does nothing else. The launcher's own thread gives a sign of life; without it, or without fresh looks, all goes away.
sealed class Guide : IDisposable
{
    const int Fresh = 2000; static readonly string[] Logins = ["Microsoft.AAD.BrokerPlugin", "CredentialUIBroker", "WWAHost", "LogonUI"];           // Windows' own sign-in windows, by the name of the program
    readonly CancellationTokenSource end = new(); readonly bool guard; readonly Judge judge = new(); readonly DispatcherTimer life = new(DispatcherPriority.Normal) { Interval = TimeSpan.FromMilliseconds(400) }; Dispatcher over; long alive = Environment.TickCount64, looked; volatile string now = "none"; public string Now => now; volatile bool signedIn; public bool SignedIn => signedIn;                       // a page was seen that only comes after the sign-in
    BubbleWindow bubble; ShadeWindow shade; StopWindow stop; DispatcherTimer follow; Sight shown = Sight.None; bool card, front, guarded, stopped; int bar; IntPtr main; List<IntPtr> others = []; Win.RECT target;
    public static long Pause;                                                                                                          // tests only: until then no look is made, or no sign of life given
    public static bool Hang;

    public Guide(bool guard)
    {
        this.guard = guard; life.Tick += (_, _) => { if (!Hang) Interlocked.Exchange(ref alive, Environment.TickCount64); }; life.Start();
        var t = new Thread(() =>
        {
            over = Dispatcher.CurrentDispatcher; bubble = new(); if (guard) { shade = new() { Pressed = () => bubble.Nod() }; stop = new() { Pressed = Stop }; } follow = new(DispatcherPriority.Background) { Interval = TimeSpan.FromMilliseconds(40) }; follow.Tick += (_, _) => { try { Follow(); } catch (Exception e) when (e is InvalidOperationException or System.ComponentModel.Win32Exception) { Clear(); } }; follow.Start();
            _ = Task.Run(Watch); Dispatcher.Run();
        }) { IsBackground = true, Name = "Guide" }; t.SetApartmentState(ApartmentState.STA); t.Start();
    }
    void Stop() { stopped = true; }

    async Task Watch()
    {
        while (!end.IsCancellationRequested)
        {
            try
            {
                if (Environment.TickCount64 >= Interlocked.Read(ref Pause))
                {
                    var pids = Official.Ids(); var all = pids.Count == 0 ? [] : Win.Of(pids); var m = all.Count > 0 ? all[0] : IntPtr.Zero; var fg = Win.GetForegroundWindow(); bool login = all.Count > 1 || (m != IntPtr.Zero && !Program.Hidden && IsLogin(fg)), up = Program.Hidden || fg == m || login; int edge = 0;
                    if (m != IntPtr.Zero && login) judge.Login();
                    else if (m != IntPtr.Zero && up && Win.Usable(m))
                    {
                        double dpi = Win.GetDpiForWindow(m) / 96.0; bool mouse = !Program.Hidden && target.W > 0 && Win.MouseIn(target);
                        Win.Peek(m, (ink, w, h) => { var l = new Look(ink, w, h, dpi); var s = l.Read(judge.WasReady, judge.KnownPlay); if (Win.Of(pids).Count > 1) judge.Login(); else judge.See(s, l, w, h, mouse, Environment.TickCount64); edge = l.Edge; return true; }, false);    // a sign-in window opened in this very moment: forget the look
                    }
                    if (end.IsCancellationRequested) return; var (sh, c, g) = (judge.Shown, judge.Card, judge.Guard);
                    await over.InvokeAsync(() => { if (end.IsCancellationRequested) return; main = m; others = [.. all.Skip(1)]; front = up; shown = sh; if (sh.Page is Page.OtherPage or Page.OtherVersion or Page.Ready) signedIn = true; card = c; guarded = g; if (edge > 0) bar = edge; looked = Environment.TickCount64; }, DispatcherPriority.Background);
                }
            }
            catch (Exception e) when (e is InvalidOperationException or System.ComponentModel.Win32Exception or ExternalException or TaskCanceledException) { }
            try { await Task.Delay(500, end.Token); } catch (OperationCanceledException) { return; }
        }
    }
    static bool IsLogin(IntPtr h) => Official.NameOf(h) is { } n && Logins.Contains(n, StringComparer.OrdinalIgnoreCase);
    void Clear() { shade?.Away(); stop?.Away(); bubble.Away(); now = "none"; }

    /// Between the looks only the place of the window is asked, so that all moves along and goes at once when another program comes in front.
    void Follow()
    {
        long t = Environment.TickCount64; bool list = card || stopped; target = default; if (main == IntPtr.Zero || t - Interlocked.Read(ref alive) > Fresh || t - looked > Fresh || (shown.Page == Page.Unsure && !list) || !Win.Usable(main) || !front || !InFront()) { Clear(); return; }
        var page = list ? Page.Unsure : shown.Page; double s = Win.GetDpiForWindow(main) / 96.0; var c = Win.Inside(main); var o = Win.Outside(main); Win.RECT On(Int32Rect r) => r.HasArea ? new() { L = c.L + r.X, T = c.T + r.Y, R = c.L + r.X + r.Width, B = c.T + r.Y + r.Height } : default;
        var goal = list ? default : On(shown.At); target = goal; bool covered = Win.Covered(main, goal.W > 0 ? goal : o); if (goal.W > 0 && covered) { Clear(); return; }                                                                                      // something lies over the place
        var size = Bubble.Measure(page); int w = (int)Math.Ceiling(size.Width * s), h = (int)Math.Ceiling(size.Height * s); var room = Program.Hidden ? new Win.RECT { L = o.L - 500, T = o.T - 300, R = o.R + 500, B = o.B + 300 } : Win.Work(main);
        var at = Place.Find(page, goal, list ? default : On(shown.Play), o, room, w, h, s, [.. others.Select(Win.Outside)]); if (at is not { } p) { Clear(); return; }

        bool dark = false, fresh = false; string proof = "";
        if (guard && !list && guarded && others.Count == 0 && !Win.Covered(main, c))
        {
            var hole = Opening.Find(page, goal, c, bar, s); fresh = hole.W > 0 && shade.Put(c, hole, s); dark = shade.IsVisible;
            if (dark)
            {
                int mx = goal.L + goal.W / 2, my = goal.T + goal.H / 2; if (Win.Takes(shade.Handle, mx, my) || !Program.Hidden && Win.RootAt(mx, my) != main) { shade.Away(); dark = false; }                                                                                                                              // the opening must really be open, else no shade at all
                else if (Program.Hidden) { bool T(int x, int y) => Win.Takes(shade.Handle, x, y); proof = T(c.L + 5, c.T + 5) && T(c.R - 5, c.B - 5) && !T(goal.L + 3, goal.T + 3) && !T(goal.R - 3, goal.B - 3) && !T(c.L + 40, c.T - 6) && !T(c.R + 6, c.T + 40) && (Win.Style(shade.Handle) & 0x8000020) == 0x8000000 ? " HOLDS" : " LEAKS"; }
            }
            if (dark && Opening.Stop(p.At, hole, c, goal, s) is { } q) stop.Put(q, s, fresh); else { stop.Away(); if (dark) { shade.Away(); dark = false; } }                                                                                                          // no shade without a way out
        }
        if (!dark) { shade?.Away(); stop?.Away(); }
        bubble.Put(page, p.At, p.Side, goal, s, fresh);
        if (Program.Hidden) now = $"{(stopped ? "stopped" : card ? "card" : page.ToString())}{(dark ? " shade" + proof : "")}{(Win.GetForegroundWindow() is var f && (f == bubble.Handle || f == shade?.Handle || f == stop?.Handle) ? " ACTIVE" : "")}{((Win.Style(bubble.Handle) & 0x80000A0) == 0x80000A0 ? "" : " TOUCHABLE")}"; else now = "on";
    }
    bool InFront() { if (Program.Hidden) return true; var f = Win.GetForegroundWindow(); return f == main || others.Contains(f) || shown.Page == Page.Login && IsLogin(f); }

    /// Tests only: presses our own windows (never the Minecraft Launcher) by a message, and tells what came of it.
    public string Press(bool stopping) { var h = stopping ? stop?.Handle : shade?.Handle; if (h is not { } x || x == IntPtr.Zero) return "no window"; int before = bubble.Nods; Win.PostMessageW(x, 0x201, 1, 0); Win.PostMessageW(x, 0x202, 0, 0); Win.PostMessageW(x, 0x20A, 0x780000, 0); Thread.Sleep(250); return stopping ? $"stopped {stopped}" : $"nods {bubble.Nods - before}"; }
    public void Dispose() { end.Cancel(); life.Stop(); over?.BeginInvoke(() => { follow.Stop(); shade?.Close(); stop?.Close(); bubble.Close(); over.InvokeShutdown(); }); }
}
