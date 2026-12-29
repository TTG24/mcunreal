// SceneView.cs: sky, sun and moon, stars, the landscape, fireflies. Moves gently, stands still when Windows is set to fewer animations, and does nothing while hidden.
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Media3D;
using System.Windows.Threading;
namespace MCUnrealLauncher;

class SceneView : Grid
{
    const double DayLength = 480;                                        // seconds from midnight to midnight
    static Landscape land; readonly GradientStop skyTop = new(Colors.Black, 0), skyMid = new(Colors.Black, 0.34), skyLow = new(Colors.Black, 0.60);
    readonly PerspectiveCamera eye = new(Landscape.Eye, Landscape.Look, new Vector3D(0, 1, 0), Landscape.View) { NearPlaneDistance = 4, FarPlaneDistance = 900 };      // from 0.125 to endless the depth is too coarse far away: flicker
    readonly Lights lights = new(); readonly Orb orb = new(); readonly Orb haze = new() { Haze = true };
    readonly DispatcherTimer clock = new(DispatcherPriority.Render); readonly System.Diagnostics.Stopwatch watch = new(); double seconds, painted = -9; public double Start = 0.675; public readonly bool Still; const double Noon = 0.47, Midnight = 0.965, Sway = 0.09, Turn = 3.2; bool free; double from, to, since = -9;
    public SceneView(bool still = false)
    {
        Still = still || !SystemParameters.ClientAreaAnimation; ClipToBounds = true; IsHitTestVisible = false; land ??= new Landscape();
        Background = new LinearGradientBrush([skyTop, skyMid, skyLow], new Point(0, 0), new Point(0, 1)); Children.Add(lights.Stars); Children.Add(orb);
        var all = new Model3DGroup(); all.Children.Add(new AmbientLight(Colors.White)); foreach (var c in land.Clouds) all.Children.Add(c.Model); all.Children.Add(land.Land);
        var v = new Viewport3D { Camera = eye, ClipToBounds = false }; v.Children.Add(new ModelVisual3D { Content = all }); Children.Add(v); Children.Add(haze); Children.Add(lights);
        clock.Tick += (_, _) => { double d = Math.Min(0.2, watch.Elapsed.TotalSeconds); watch.Restart(); seconds += d; Show(); };
        SizeChanged += (_, _) => Show(true);
    }
    public void Run(bool on, bool front = true) { if (on && !Still) { clock.Interval = TimeSpan.FromMilliseconds(front ? 33 : 80); if (!clock.IsEnabled) { watch.Restart(); clock.Start(); } } else clock.Stop(); }
    public void Jump(double time, double at = 0) { free = true; Start = time; seconds = at; Show(true); }
    /// Light is day, dark is night. When it changes, time runs forward for a few seconds: the sun sets, or it rises.
    public void Day(bool light, bool atOnce) { double now = Now(), goal = light ? Noon : Midnight; to = goal + Math.Floor(now) + (goal + Math.Floor(now) + 0.2 < now ? 1 : 0); from = atOnce || Still ? to : now; since = atOnce || Still ? -9 : seconds; Show(true); }
    double Now() { if (free) return Start + seconds / DayLength; double p = Math.Clamp((seconds - since) / Turn, 0, 1); p = p * p * (3 - 2 * p); return from + (to - from) * p + Sway * Math.Sin(seconds * 2 * Math.PI / DayLength); }
    void Show(bool whole = false)
    {
        double time = Now(); if (whole || seconds - painted > (seconds - since < Turn ? 0.03 : 0.12))
        {
            painted = seconds; var o = Moment.At(time); land.Paint(o, seconds); skyTop.Color = o.Top.Color(); skyMid.Color = V3.Mix(o.Top, o.Low, 0.55).Color(); skyLow.Color = o.Low.Color();
            orb.Set(o); haze.Set(o); lights.Night = o.Night; lights.Stars.Opacity = Math.Pow(o.Night, 2);
        }
        eye.Position = new Point3D(3.2 * Math.Sin(seconds * 0.05), Landscape.Eye.Y + 0.7 * Math.Sin(seconds * 0.083), Landscape.Eye.Z + 1.2 * Math.Sin(seconds * 0.037)); eye.LookDirection = new Vector3D(-0.018 * Math.Sin(seconds * 0.05), Landscape.Look.Y, -1);
        foreach (var c in land.Clouds) c.Move.OffsetX = (c.X + 260 + c.Speed * seconds) % 520 - 260; lights.Seconds = seconds; lights.InvalidateVisual();
    }

    /// The sun by day, the moon by night: plain squares with a wide soft light. As Haze only the light, drawn over the mountains.
    class Orb : FrameworkElement
    {
        Moment o; public bool Haze; public void Set(Moment m) { o = m; InvalidateVisual(); }
        static Color Bright(Color c) { double m = 255.0 / Math.Max(1.0, Math.Max((int)c.R, Math.Max((int)c.G, (int)c.B))); return Color.FromRgb((byte)Math.Min(255, c.R * m), (byte)Math.Min(255, c.G * m), (byte)Math.Min(255, c.B * m)); }
        protected override void OnRender(DrawingContext d)
        {
            if (ActualWidth < 1) return; bool moon = o.Time is < 0.22 or > 0.78; double u = ActualHeight / 680, x = ActualWidth * (0.5 + 0.40 * o.SunX), y = ActualHeight * (0.47 - 0.40 * o.SunY), s = (moon ? 19 : 25) * u, r = (moon ? 150 : 330) * u; var c = moon ? Color.FromRgb(190, 208, 255) : Bright(V3.Mix(o.Sun, new V3(1.4, 1.25, 1.0), 0.35).Color());
            Color A(double a) => Color.FromArgb((byte)(a * 255), c.R, c.G, c.B); double k = Haze ? (moon ? 0.16 : 0.45) : 1, low = moon ? 0.35 : 0.5 + 0.3 * (1 - o.SunY);
            var glow = new RadialGradientBrush([new(A(low * k), 0), new(A(low * 0.38 * k), 0.28), new(A(low * 0.1 * k), 0.62), new(A(0), 1)]); d.DrawEllipse(glow, null, new Point(x, y), r, r); if (Haze) return;
            d.DrawRectangle(new SolidColorBrush(moon ? Color.FromRgb(232, 238, 255) : Color.FromRgb(255, 246, 222)), null, new Rect(x - s, y - s, 2 * s, 2 * s)); if (moon) { var q = new SolidColorBrush(Color.FromRgb(205, 214, 240)); d.DrawRectangle(q, null, new Rect(x - s * 0.5, y - s * 0.6, s * 0.5, s * 0.5)); d.DrawRectangle(q, null, new Rect(x + s * 0.2, y + s * 0.1, s * 0.4, s * 0.4)); }
        }
    }
    /// Fireflies at night, drifting pollen by day; the stars lie in their own layer behind the mountains.
    class Lights : FrameworkElement
    {
        public double Seconds, Night; public readonly StarField Stars = new(); readonly (double X, double Y, double P, double S)[] all; static readonly Brush Warm = Soft(Color.FromRgb(255, 214, 120)), Pale = Soft(Color.FromRgb(255, 250, 232));
        static Brush Soft(Color c) { var b = new RadialGradientBrush([new(Color.FromArgb(230, c.R, c.G, c.B), 0), new(Color.FromArgb(150, c.R, c.G, c.B), 0.22), new(Color.FromArgb(34, c.R, c.G, c.B), 0.45), new(Color.FromArgb(0, c.R, c.G, c.B), 1)]); b.Freeze(); return b; }
        public Lights() { var r = new Random(7); all = [.. Enumerable.Range(0, 46).Select(_ => (r.NextDouble(), r.NextDouble(), r.NextDouble() * 6.28, 0.5 + r.NextDouble()))]; }
        protected override void OnRender(DrawingContext d)
        {
            double w = ActualWidth, h = ActualHeight, u = h / 680; if (w < 1) return;
            foreach (var (x, y, p, s) in all)
            {
                double px = (x + 0.012 * Seconds * s * 0.35 + 0.02 * Math.Sin(Seconds * 0.35 * s + p)) % 1 * w, py = (0.42 + 0.56 * y + 0.03 * Math.Sin(Seconds * 0.5 * s + p * 2)) * h, blink = Math.Pow(0.5 + 0.5 * Math.Sin(Seconds * 1.3 * s + p), 2), a = Night * (0.15 + 0.85 * blink) + (1 - Night) * 0.35 * (0.4 + 0.6 * blink), r = (Night > 0.5 ? 9 : 5) * s * u;
                d.PushOpacity(a); d.DrawEllipse(Night > 0.3 ? Warm : Pale, null, new Point(px, py), r, r); d.Pop();
            }
        }
    }
    class StarField : FrameworkElement
    {
        protected override void OnRender(DrawingContext d) { var r = new Random(3); double w = ActualWidth, h = ActualHeight, u = h / 680; for (int i = 0; i < 170; ++i) { double x = r.NextDouble() * w, y = r.NextDouble() * r.NextDouble() * h * 0.55, s = (0.6 + 1.3 * Math.Pow(r.NextDouble(), 3)) * u; d.DrawRectangle(new SolidColorBrush(Color.FromArgb((byte)(70 + r.Next(170)), 225, 233, 255)), null, new Rect(x, y, s * 1.3, s * 1.3)); } }
    }
}
