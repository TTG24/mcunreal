// Program.cs: the window, the pictures for the README, and the checks without a window that tests/run_tests.py uses.
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
namespace MCUnrealLauncher;

static class Program
{
    public const string Version = "1.0.12"; public static bool Removing;
    public static bool Hidden;                                     // everything stays off the screen and nothing takes the focus
    [STAThread] static int Main(string[] args)
    {
        // A test or a tool never shows anything on the screen: no window, no dialog. A switch this program does not know ends it, so that an older build cannot take a test for a normal start.
        var odd = args.Where(a => a.StartsWith("--")).Except(["--test", "--data", "--project", "--dry-run", "--show", "--check", "--pictures", "--measure", "--walk", "--minecraft", "--from-minecraft", "--look", "--fresh", "--install-to", "--uninstall"]).ToArray(); if (odd.Length > 0) { Console.Error.WriteLine("unknown: " + string.Join(" ", odd)); return 2; }
        Hidden = args.Any(a => a is "--from-minecraft" or "--look" or "--check" or "--pictures" or "--measure" or "--walk") || (args.Contains("--test") && !args.Contains("--show"));
        try { Paths.Read(args); }
        catch (Trouble e) { if (Hidden) Console.Error.WriteLine(e.Message); else MessageBox.Show(e.Message, e.Title); return 2; }
        catch (ArgumentException e) { Console.Error.WriteLine(e.Message); return 2; }
        Removing = args.Contains("--uninstall") && Paths.Installed; if (args.Contains("--from-minecraft")) return Handover.Deliver().GetAwaiter().GetResult();
        int i = Array.IndexOf(args, "--check"); if (i >= 0) return Checks.Run(args[i + 1], args.Skip(i + 2).ToArray()).GetAwaiter().GetResult();
        i = Array.IndexOf(args, "--look"); if (i >= 0) return Looks();
        i = Array.IndexOf(args, "--pictures"); if (i >= 0) return Pictures(Path.GetFullPath(args[i + 1]), args.Skip(i + 2).TakeWhile(a => !a.StartsWith("--")).ToArray());
        i = Array.IndexOf(args, "--measure"); bool measure = i >= 0; int k = Array.IndexOf(args, "--walk"); bool walk = k >= 0 && Paths.Test != null;
        using var one = new Mutex(true, "MCUnrealLauncher " + Paths.Data.ToLowerInvariant().Replace('\\', '/'), out bool mine); if (!mine && !Hidden) { Front(); return 0; }
        if (Paths.Installed) Home.Sweep(); var app = new Application { ShutdownMode = ShutdownMode.OnMainWindowClose }; app.DispatcherUnhandledException += (_, e) => { if (Hidden) { Console.Error.WriteLine(e.Exception); Environment.Exit(3); } MessageBox.Show(e.Exception.Message, "MCUnreal Launcher"); e.Handled = true; };
        var w = new Main(measure); if (walk) w.Loaded += (_, _) => Walk(w, args[k + 1]); if (measure) w.Loaded += (_, _) => Measure(w); return app.Run(w);
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindow(string c, string t); [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr h, int c); [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
    static void Front() { var h = FindWindow(null, "MCUnreal Launcher"); if (h != IntPtr.Zero) { ShowWindow(h, 9); SetForegroundWindow(h); } }

    /// Draws each screen into a file without ever opening a window.
    static int Pictures(string dir, string[] only)
    {
        _ = new Application(); Directory.CreateDirectory(dir); var watch = System.Diagnostics.Stopwatch.StartNew();
        (string File, string Pose, double Time, double Scale)[] all = [("17-install", "place", 0.93, 1), ("18-install-day", "place", 0.47, 1), ("19-official", "official", 0.93, 1), ("20-official-day", "official", 0.47, 1), ("21-game", "game", 0.965, 1), ("22-settings-day", "settings", 0.47, 1), ("23-remove", "remove", 0.965, 1), ("26-news", "news", 0.965, 1), ("27-news-day", "news", 0.47, 1), ("24-crash-day", "crash", 0.44, 1), ("25-report-day", "report", 0.47, 1), ("1-sign-in", "signin", 0.705, 1), ("2-waiting", "wait", 0.60, 1), ("3-ready-evening", "ready", 0.735, 1), ("4-ready-night", "ready", 0.93, 1), ("5-ready-day", "ready", 0.40, 1), ("6-downloading", "downloading", 0.33, 1), ("7-settings", "settings", 0.62, 1), ("8-error", "error", 0.80, 1), ("9-crash", "crash", 0.66, 1), ("13-run-out", "over", 0.36, 1), ("14-code", "code", 0.60, 1), ("15-report", "report", 0.66, 1), ("16-report-sent", "thanks", 0.66, 1), ("10-app-id", "app", 0.45, 1), ("11-ready-150-percent", "ready", 0.72, 1.5), ("12-settings-150-percent", "settings", 0.27, 1.5)];
        foreach (var (file, pose, time, scale) in all)
        {
            if (only.Length > 0 && !only.Contains(file.Split('-')[0])) continue; var s = new Shell(new Settings { Theme = time is > 0.36 and < 0.6 ? "light" : "dark", Mods = pose == "settings" ? "fabric" : "none" }, true); s.Scene.Jump(time, 40); s.Pose(pose); var box = new Border { Child = s, Width = 1120, Height = 680 };
            for (int k = 0; k < 3; ++k) { box.Measure(new Size(1120, 680)); box.Arrange(new Rect(0, 0, 1120, 680)); box.UpdateLayout(); Pump(); } s.Pose(pose == "settings" ? "" : pose); box.UpdateLayout(); Pump();
            int m = 2; int w = (int)(1120 * scale), h = (int)(680 * scale); var back = new RenderTargetBitmap(w * m, h * m, 96 * scale * m, 96 * scale * m, PixelFormats.Pbgra32); back.Render(s.Scene);                                   // the landscape twice as fine, as the graphics card smooths its edges
            var smooth = new RenderTargetBitmap(w, h, 96 * scale, 96 * scale, PixelFormats.Pbgra32); var v = new DrawingVisual(); RenderOptions.SetBitmapScalingMode(v, BitmapScalingMode.HighQuality); using (var d = v.RenderOpen()) d.DrawImage(back, new Rect(0, 0, 1120, 680)); smooth.Render(v); s.Scene.Visibility = Visibility.Hidden; box.UpdateLayout(); smooth.Render(box);
            var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(smooth)); using var o = File.Create(Path.Combine(dir, file + ".png")); png.Save(o); Console.WriteLine($"{file} {watch.ElapsedMilliseconds} ms");
        }
        return 0;
    }
    /// Test only: each line of standard input is "picture|dpi scale|was ready (0/1)|picture to write or nothing". Says what the page is and where a hint would go, and draws it over the picture.
    static int Looks()
    {
        _ = new Application(); while (Console.ReadLine() is { Length: > 0 } line)
        {
            var a = line.Split('|'); var b = new FormatConvertedBitmap(BitmapFrame.Create(new Uri(Path.GetFullPath(a[0])), BitmapCreateOptions.PreservePixelFormat, BitmapCacheOption.OnLoad), PixelFormats.Bgr32, null, 0); int w = b.PixelWidth, h = b.PixelHeight; double s = double.Parse(a[1], System.Globalization.CultureInfo.InvariantCulture); var ink = new int[w * h]; b.CopyPixels(ink, w * 4, 0);
            var known = Sight.None; if (a[2] != "0") known = new Look(ink, w, h, s).Read(false, default); if (a[2].StartsWith('@')) { var n = a[2][1..].Split(',').Select(int.Parse).ToArray(); known = new(Page.Ready, new Int32Rect(n[0], n[1], n[2], n[3]), default, s); }
            var t = System.Diagnostics.Stopwatch.StartNew(); var q = new Look(ink, w, h, s).Read(a[2] != "0", known.At); long ms = t.ElapsedMilliseconds; int pad = a.Length > 4 ? int.Parse(a[4]) : 0; var win = new Win.RECT { R = w, B = h }; Win.RECT Rc(Int32Rect r) => new() { L = r.X, T = r.Y, R = r.X + r.Width, B = r.Y + r.Height };
            var hole = q.At.HasArea ? Opening.Find(q.Page, Rc(q.At), win, (int)Math.Round(180 * q.Scale), s) : default; if (hole.W > 0) hole = new Win.RECT { L = Math.Max(0, hole.L), T = Math.Max(0, hole.T), R = Math.Min(w, hole.R), B = Math.Min(h, hole.B) }; var size = Bubble.Measure(q.Page); int bw = (int)Math.Ceiling(size.Width * s), bh = (int)Math.Ceiling(size.Height * s); var target = Rc(q.At); var at = Place.Find(q.Page, target, Rc(q.Play), win, new Win.RECT { L = -pad, T = -pad / 4, R = w + pad, B = h + pad / 4 }, bw, bh, s, []);
            Console.WriteLine($"{q.Page}|{q.At.X},{q.At.Y},{q.At.Width},{q.At.Height}|{q.Scale:0.000}|{(at is { } z ? $"{z.At.L},{z.At.T},{z.At.W},{z.At.H}|{z.Side}" : "none|none")}|{ms}|{hole.L},{hole.T},{hole.W},{hole.H}|{(at is { } y && hole.W > 0 && Opening.Stop(y.At, hole, win, target, s) is { } e ? $"{e.L},{e.T},{e.W},{e.H}" : "none")}"); if (a.Length < 4 || a[3] == "" || at is not { } g) continue;
            var bubble = new Bubble(q.Page, g.Side, g.Side == Place.Side.None ? 0 : Bubble.Shift(g.At, target, g.Side, s), true); bubble.Measure(size); bubble.Arrange(new Rect(size)); bubble.UpdateLayout(); Pump(); var over = new RenderTargetBitmap(bw, bh, 96 * s, 96 * s, PixelFormats.Pbgra32); over.Render(bubble);
            FrameworkElement Ready(FrameworkElement f, double fw, double fh) { f.Measure(new Size(fw, fh)); f.Arrange(new Rect(0, 0, fw, fh)); f.UpdateLayout(); Pump(); return f; } RenderTargetBitmap Shot(Visual f, int fw, int fh) { var b2 = new RenderTargetBitmap(fw, fh, 96 * s, 96 * s, PixelFormats.Pbgra32); b2.Render(f); return b2; }
            bool dark = hole.W > 0 && a.Length > 5 && a[5] == "guide"; var sheet = new ShadeWindow.Sheet(); RenderTargetBitmap shade = null, stopping = null; Win.RECT? stopAt = dark ? Opening.Stop(g.At, hole, win, target, s) : null; if (dark) { sheet.Set(w / s, h / s, new Rect(hole.L / s, hole.T / s, hole.W / s, hole.H / s), 1); shade = Shot(Ready(sheet, w / s, h / s), w, h); } if (stopAt is { } sa) stopping = Shot(Ready(StopWindow.Face(), StopWindow.Need.Width, StopWindow.Need.Height), sa.W, sa.H);
            var v = new DrawingVisual(); using (var d = v.RenderOpen()) { d.DrawRectangle(new SolidColorBrush(Color.FromRgb(0x5B, 0x6A, 0x86)), null, new Rect(0, 0, w + 2 * pad, h + pad / 2)); d.DrawImage(b, new Rect(pad, pad / 4, w, h)); if (shade != null) d.DrawImage(shade, new Rect(pad, pad / 4, w, h)); if (stopping != null) d.DrawImage(stopping, new Rect(pad + stopAt.Value.L, pad / 4 + stopAt.Value.T, stopAt.Value.W, stopAt.Value.H)); d.DrawImage(over, new Rect(pad + g.At.L, pad / 4 + g.At.T, bw, bh)); }
            var o = new RenderTargetBitmap(w + 2 * pad, h + pad / 2, 96, 96, PixelFormats.Pbgra32); o.Render(v); var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(o)); using var f = File.Create(a[3]); png.Save(f);
        }
        return 0;
    }
    static void Pump() { var f = new DispatcherFrame(); Dispatcher.CurrentDispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle, () => f.Continue = false); Dispatcher.PushFrame(f); }

    /// Test only: the real window, far off the screen and never in front, goes the player's way by itself; a picture of every new state goes to the folder.
    static async void Walk(Main w, string dir)
    {
        if (Environment.GetEnvironmentVariable("MCU_FILM") != null) // every change of the big button, as it happens
        {
            Directory.CreateDirectory(dir); string was = ""; int k = 0; var t = System.Diagnostics.Stopwatch.StartNew(); long next = 0; CompositionTarget.Rendering += (_, _) =>
            {
                var l = w.shell.Look; if (l == was || k > 400 || t.ElapsedMilliseconds < next) return; was = l; next = t.ElapsedMilliseconds + 15; var e = w.shell.Whole; if (e.ActualWidth < 1) { Console.WriteLine($"film {t.ElapsedMilliseconds} {l}"); return; }
                var v = new DrawingVisual(); using (var d = v.RenderOpen()) { d.DrawRectangle(Brushes.SlateGray, null, new Rect(0, 0, 460, 140)); d.DrawRectangle(new VisualBrush(e) { Stretch = Stretch.None, AlignmentX = AlignmentX.Center, AlignmentY = AlignmentY.Bottom }, null, new Rect(0, 0, 460, 140)); }
                var b = new RenderTargetBitmap(460, 140, 96, 96, PixelFormats.Pbgra32); b.Render(v); var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(b)); using (var o = File.Create(Path.Combine(dir, $"film{++k:000}.png"))) png.Save(o); Console.WriteLine($"film {t.ElapsedMilliseconds} #{k} {l}");
            };
        }
        Directory.CreateDirectory(dir); string last = ""; int n = 0, clicks = 0; var end = DateTime.UtcNow.AddSeconds(150); int same = 0;
        var file = Paths.Minecraft == null ? null : Path.Combine(Paths.Minecraft, "test_walk.txt"); var jobs = file != null && File.Exists(file) ? File.ReadAllLines(file).Select(l => l.Split('|')).ToList() : [];
        while (DateTime.UtcNow < end)
        {
            await Task.Delay(120); if (jobs.FirstOrDefault(j => (j[0].Contains(':') || j[1] is "update" or "later") && w.shell.State.Text.StartsWith(j[0])) is { } act) { jobs.Remove(act); Console.WriteLine($"act {act[1]} on {w.shell.State.Text}"); w.shell.Act(act[1]); await Task.Delay(700); if (w.shell.State.Text.StartsWith("report:")) File.WriteAllText(Path.Combine(dir, "shown.json"), w.shell.ReportShown); continue; }
            if (w.shell.Leading is { } lead && jobs.FirstOrDefault(j => lead.Now.StartsWith(j[0])) is { } job)
            {
                jobs.Remove(job); string was = lead.Now, said = "", after; if (job[1] is "press" or "stop") { said = await Task.Run(() => lead.Press(job[1] == "stop")); await Task.Delay(150); after = lead.Now; } else { if (job[1] == "pause") Guide.Pause = Environment.TickCount64 + 3600; else Guide.Hang = true; await Task.Delay(1500); string mid = lead.Now; await Task.Delay(1500); after = lead.Now; said = "at first " + mid; Guide.Hang = false; }
                Console.WriteLine($"do {job[1]} on {was} -> {said} -> {after}"); continue;
            } var (state, idle) = w.shell.State; state += w.shell.Hint == "none" ? "" : " hint " + w.shell.Hint; if (state == last) { if (++same > 110) break; if (idle) { if (++clicks > 3) break; w.shell.PressMain(); } continue; } last = state; same = 0; await Task.Delay(500); if (w.shell.State.Text + (w.shell.Hint == "none" ? "" : " hint " + w.shell.Hint) != state) { last = ""; if (n > 12) continue; }
            var b = new RenderTargetBitmap(1120, 680, 96, 96, PixelFormats.Pbgra32); b.Render(w.shell); var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(b)); using (var o = File.Create(Path.Combine(dir, $"{++n:00}.png"))) png.Save(o); Console.WriteLine($"{n:00} {w.shell.State.Text} | hint {w.shell.Hint} | in front {w.IsActive} | {(w.IsVisible ? "shown" : "hidden")} at {w.Left:0},{w.Top:0}");
        }
        w.Close();
    }
    /// How much work the window makes while it is shown and while it is hidden. It opens far off the screen and never takes the focus.
    static async void Measure(Main w)
    {
        var p = System.Diagnostics.Process.GetCurrentProcess(); async Task<double> Load(int s) { p.Refresh(); var a = p.TotalProcessorTime; var t = System.Diagnostics.Stopwatch.StartNew(); await Task.Delay(s * 1000); p.Refresh(); return 100 * (p.TotalProcessorTime - a).TotalMilliseconds / t.ElapsedMilliseconds; }
        await Task.Delay(3000); double on = await Load(5); w.Quiet(false); await Task.Delay(500); double off = await Load(5); p.Refresh(); File.WriteAllText(Path.Combine(Paths.Data, "measure.txt"), $"shown {on:0.0}% of one core, hidden {off:0.00}%, memory {p.WorkingSet64 / 1048576} MB, tier {RenderCapability.Tier >> 16}"); Application.Current.Shutdown();
    }
}

class Main : Window
{
    public readonly Shell shell; readonly bool test;
    public Main(bool measure)
    {
        test = Program.Hidden; Title = "MCUnreal Launcher"; WindowStyle = WindowStyle.None; ResizeMode = ResizeMode.CanMinimize; Background = new SolidColorBrush(Color.FromRgb(16, 22, 38)); var a = SystemParameters.WorkArea; double k = Math.Min(1, Math.Min(a.Width * 0.96 / 1120, a.Height * 0.96 / 680)); Width = 1120 * k; Height = 680 * k;
        if (test) { ShowActivated = false; ShowInTaskbar = false; WindowStartupLocation = WindowStartupLocation.Manual; Left = SystemParameters.VirtualScreenLeft - Width - 4000; Top = SystemParameters.VirtualScreenTop - Height - 4000; } else WindowStartupLocation = WindowStartupLocation.CenterScreen;
        shell = new Shell(Settings.Load()); Content = new Viewbox { Child = shell }; Icon = Badge();
        shell.Handle.MouseLeftButtonDown += (_, e) => { if (e.ButtonState == System.Windows.Input.MouseButtonState.Pressed) DragMove(); }; shell.Minimize += () => { if (test) Hide(); else WindowState = WindowState.Minimized; }; shell.Restore += () => { if (test && !IsVisible) Show(); if (WindowState == WindowState.Minimized) WindowState = WindowState.Normal; Turn(); }; shell.Close += Close;
        StateChanged += (_, _) => Turn(); Activated += (_, _) => Turn(); Deactivated += (_, _) => Turn(); IsVisibleChanged += (_, _) => Turn(); Closing += (_, _) => shell.Stop(); shell.Front += () => { if (WindowState == WindowState.Minimized) WindowState = WindowState.Normal; if (!test) { Activate(); } }; var end = new CancellationTokenSource(); Closed += (_, _) => end.Cancel(); if (Paths.Test != null) File.WriteAllText(Path.Combine(Paths.Data, "window_pid.txt"), Environment.ProcessId.ToString());
        Loaded += (_, _) => { if (!measure) _ = Handover.Listen(h => Dispatcher.Invoke(() => shell.Take(h)), end.Token); Turn(); if (!measure) shell.Begin(); else shell.Pose("ready"); };
        SourceInitialized += (_, _) => { int round = 2; _ = Native.DwmSetWindowAttribute(new WindowInteropHelper(this).Handle, 33, ref round, 4); };
    }
    void Turn() => shell.Run(IsVisible && WindowState != WindowState.Minimized, IsActive || test);
    public void Quiet(bool on) { if (!on) Hide(); Turn(); }
    static ImageSource Badge()
    {
        var v = new DrawingVisual(); using (var d = v.RenderOpen()) { Brush B(uint c) => new SolidColorBrush(Color.FromRgb((byte)(c >> 16), (byte)(c >> 8), (byte)c)); d.DrawRoundedRectangle(B(0x27315C), null, new Rect(0, 0, 64, 64), 13, 13); d.DrawRectangle(B(0xFFC062), null, new Rect(34, 12, 16, 16)); d.DrawRectangle(B(0x5C9C43), null, new Rect(8, 36, 24, 20)); d.DrawRectangle(B(0x79AF4E), null, new Rect(20, 28, 14, 28)); d.DrawRectangle(B(0x3F7FA5), null, new Rect(34, 44, 22, 12)); }
        var r = new RenderTargetBitmap(64, 64, 96, 96, PixelFormats.Pbgra32); r.Render(v); r.Freeze(); return r;
    }
}

static class Checks
{
    static void Out(string s) => Console.WriteLine(s);
    /// Only with the stand-in server or as a dry run: the launcher's steps one by one, answers on standard output, never a token.
    public static async Task<int> Run(string what, string[] args1)
    {
        if (Paths.Test == null && what is not ("ready" or "command" or "report" or "update")) { Console.Error.WriteLine("needs --test"); return 2; } using var stop = new CancellationTokenSource();
        try
        {
            switch (what)
            {
                case "signin": var d = await Account.Begin(stop.Token); Out("code " + d.Code); var p = await Account.Finish(d, null, stop.Token); Out($"player {p.Name} {p.Id}"); break;
                case "resume": var r = await Account.Resume(stop.Token); Out(r == null ? "nobody" : $"player {r.Name}{(r.Over ? " run out" : "")}"); break;
                case "accept": using (var i = new StreamReader(Console.OpenStandardInput())) { var l3 = (await i.ReadToEndAsync()).ReplaceLineEndings("\n").Split('\n'); var q = await Account.Accept(new Handed(l3[0], l3[1], l3[2]), stop.Token); Out($"player {q.Name} for {(q.Until - DateTime.UtcNow).TotalHours:0.0} hours"); } break;
                case "install": MinecraftFolder.Install(Paths.Minecraft); Out("installed " + MinecraftFolder.UpToDate(Paths.Minecraft)); break;
                case "remove": MinecraftFolder.Remove(Paths.Minecraft); Out("removed " + !MinecraftFolder.Installed(Paths.Minecraft)); break;
                case "signout": Account.SignOut(); Out("out"); break;
                case "mods": { var said = Environment.GetCommandLineArgs(); var which = said[Array.IndexOf(said, "mods") + 1]; await Mods.Ensure(which, _ => { }, stop.Token); Out("ready " + File.ReadAllText(Path.Combine(Mods.Folder(which), "loader.json")).ReplaceLineEndings("")); break; }
                case "download": if (await Account.Resume(stop.Token) is not { Over: false }) { Out("nobody"); return 1; } var g = new GameFiles(_ => { }, Paths.Minecraft); var t = System.Diagnostics.Stopwatch.StartNew(); await g.Run(stop.Token); Out($"taken {g.Taken} fetched {g.Fetched} resumed {g.Resumed} repaired {g.Repaired} hashed {g.Checked} ms {t.ElapsedMilliseconds}"); break;
                case "setup": var last = ""; var no = await Setup.Build(s => { if (s.Words != last) Out("  " + (last = s.Words)); }, stop.Token); Out($"setup gaps {no.Count} installed {Setup.Install()}"); foreach (var n in no) Out("  gap " + n); break;
                case "report": var pr = Sealed.Load(Paths.Account); var rep = new Report(Report.ReadLog(Paths.Log, DateTime.MinValue), new Run(DateTime.UtcNow, 61, 3, new() { ["unrealeditor-mcunreal.dll"] = 0x7ff9b0000000 }), pr == null ? null : new Player((string)pr["name"], (string)pr["id"])); rep.Say(await Console.In.ReadToEndAsync()); Out(rep.Text()); break;
                case "place": foreach (var pl in args1) Out($"{Home.Fit(pl)} | {Home.Judge(Home.Fit(pl)).Problem ?? "good"}"); break;
                case "signed": foreach (var sf in args1) Out($"{Path.GetFileName(sf)} {OfficialSetup.Signed(sf)}"); break;
                case "whole": var wn = await Pack.Newest(stop.Token) ?? throw new Trouble("network", "no release", ""); var wt = System.Diagnostics.Stopwatch.StartNew(); await Pack.Install(wn, _ => { }, stop.Token); Out($"game {wt.Elapsed.TotalSeconds:0} s"); await new GameFiles(_ => { }, MinecraftFolder.Find(Settings.Load())).Run(stop.Token); Out($"files {wt.Elapsed.TotalSeconds:0} s"); var wl = await Setup.Build(_ => { }, stop.Token); Out($"built {wt.Elapsed.TotalSeconds:0} s, missing {wl.Count} {string.Join("; ", wl)}"); Out("put in " + Setup.Install()); break;
                case "update": var nw = await Pack.Newest(stop.Token) ?? throw new Trouble("network", "no release", ""); await Pack.Install(nw, _ => { }, stop.Token); await Pack.NewLauncher(nw, _ => { }, stop.Token); Out("version " + Pack.Have); break;
                case "unhome": Home.Remove(args1.Contains("keep")); Out("gone"); break;
                case "new": Out(await Pack.Newest(stop.Token) is { } nn ? $"new {Pack.IsNew(nn)} {nn.Name}" : "no release"); break;
                case "ready": var l = Setup.Lacking(); Out(l.Count == 0 ? "ready" : "not ready: " + string.Join("; ", l)); break;
                case "modclient": Out("half " + (ModClient.Prepare(new Settings { Mods = Environment.GetCommandLineArgs()[^1] is "neoforge" or "forge" ? Environment.GetCommandLineArgs()[^1] : "fabric" }, new Player("Tester", "00000000-0000-0000-0000-000000000000")) ?? "none")); break;
                case "play": var end = await Game.Play(Settings.Load(), await Account.Resume(stop.Token) is { Over: false } ok ? ok : throw new Trouble("nobody", "Nobody is signed in", ""), n => Out("started " + n)); Out($"{(end.Crashed ? "crashed" : "ended")} {end.Code} {end.Note}"); break;
                case "scene": var ls = new Landscape(); var tw = ls.Twins(); Out($"faces {ls.Faces} flicker {tw.Count}"); foreach (var x in tw.Take(args1.Length > 0 ? int.Parse(args1[0]) : 0)) Out(x); break;
                case "graphics": if (args1.Length > 0) GameOptions.Choose(args1[0]); Out($"{GameOptions.Graphics} {GameOptions.Api}"); break;
                case "command": var s2 = Settings.Load(); Out($"\"{(Game.HasPackage ? Game.Packaged : Game.FindEngine(s2))}\" {Game.Arguments(s2, new Player("Player", ""), Game.ChooseApi(false).Api)}"); break;
                default: return 2;
            }
            return 0;
        }
        catch (Trouble e) { Out($"trouble {e.Kind}: {e.Title}. {e.Message}"); return 1; }
    }
}
