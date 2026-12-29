// Stands in for the official Minecraft Launcher in the tests. Its window lies outside all monitors, takes no focus and has no taskbar button.
// It "presses Play" on the profile that was used last, starts that version's main class with the made-up player's data, hides meanwhile and comes back.
using System.Diagnostics; using System.Runtime.InteropServices; using System.Text.Json.Nodes;
Application.SetHighDpiMode(HighDpiMode.PerMonitorV2); var dir = args[0]; var o = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "test_player.json"))); void Log(string s) => File.AppendAllText(Path.Combine(dir, "test_log.txt"), s + "\n");
using var one = new Mutex(true, "standin_official " + dir.ToLowerInvariant().Replace('\\', '/'), out bool first); if (!first) { Log("opened again"); File.WriteAllText(Path.Combine(dir, "test_press.txt"), ""); return; }
Log("opened"); bool firstRun = !File.Exists(Path.Combine(dir, "launcher_profiles.json")); if (firstRun) File.WriteAllText(Path.Combine(dir, "launcher_profiles.json"), "{\"profiles\":{\"abc\":{\"name\":\"\",\"type\":\"latest-release\",\"lastVersionId\":\"latest-release\",\"lastUsed\":\"2026-12-20T10:00:00.000Z\"}},\"version\":4}"); var f = new Off(); var look = Path.Combine(dir, "test_look.txt"); if (File.Exists(look)) foreach (var l in File.ReadAllLines(look)) { var a = l.Split('|'); f.Pages.Add(((Bitmap)Image.FromFile(a[0]), double.Parse(a[1], System.Globalization.CultureInfo.InvariantCulture), a[2] == "login")); if (a[2] == "move") f.Moving.Add(f.Pages[^1].Picture); } if (firstRun && File.Exists(look)) File.Delete(look);        // used for the first time: these pages are shown once
bool pressed = false; var since = Stopwatch.StartNew(); var t = new System.Windows.Forms.Timer { Interval = 300 }; f.Asked += () => Log("closed politely");
t.Tick += async (_, _) =>
{
    if (File.Exists(Path.Combine(dir, "test_quit.txt"))) { File.Delete(Path.Combine(dir, "test_quit.txt")); Application.Exit(); return; }
    // test_look.txt: "picture|seconds|login" a line, shown one after the other before Play is pressed; login opens a second window, as Microsoft's sign-in does
    if (f.Pages.Count > 0) { var now = f.Pages[0]; if (f.Paper != now.Picture) { f.Paper = now.Picture; f.ClientSize = now.Picture.Size; f.Invalidate(); f.Turned = Environment.TickCount64; if (now.Login) { f.Second = new Off { Location = new Point(f.Left + 200, f.Top + 100), Size = new Size(500, 400) }; f.Second.Show(); } } else if (f.Moving.Contains(now.Picture) && Environment.TickCount64 - f.Turned is > 1500 and < 2700) { f.Left += 17; f.Top += 9; } else if (Environment.TickCount64 - f.Turned > now.Seconds * 1000) { f.Pages.RemoveAt(0); f.Second?.Close(); f.Second = null; } return; }
    if (pressed || since.ElapsedMilliseconds < 2200 || !((bool)o["press"] || File.Exists(Path.Combine(dir, "test_press.txt")))) return; pressed = true;
    var all = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "launcher_profiles.json")))["profiles"].AsObject(); var p = all.OrderByDescending(x => (string)x.Value["lastUsed"]).First().Value; var id = (string)p["lastVersionId"]; Log("play " + id); if (id != "MCUnreal") return;
    var v = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "versions", id, id + ".json"))); var i = new ProcessStartInfo((string)o["java"]) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true, RedirectStandardOutput = true, WorkingDirectory = dir };
    foreach (var a in v["arguments"]["jvm"].AsArray()) i.ArgumentList.Add((string)a); i.ArgumentList.Add("-cp"); i.ArgumentList.Add(Path.Combine(dir, "libraries", (string)v["libraries"][0]["downloads"]["artifact"]["path"])); i.ArgumentList.Add((string)v["mainClass"]);
    foreach (var a in new[] { "--username", (string)o["name"], "--version", id, "--gameDir", dir, "--assetsDir", dir + "\\assets", "--assetIndex", "36", "--uuid", (string)o["id"], "--accessToken", (string)o["token"], "--clientId", "c", "--xuid", "1", "--versionType", "release" }) i.ArgumentList.Add(a);
    f.Hide(); using var g = Process.Start(i); var said = await g.StandardError.ReadToEndAsync() + await g.StandardOutput.ReadToEndAsync(); await g.WaitForExitAsync(); Log($"game ended {g.ExitCode} {said.Trim().Replace("\r", "").Replace('\n', ' ')}"); Show(f.Handle, 8);
};
t.Start(); Application.Run(f);
[DllImport("user32.dll", EntryPoint = "ShowWindow")] static extern bool Show(IntPtr h, int c);
class Off : Form
{
    public Off() { StartPosition = FormStartPosition.Manual; var v = SystemInformation.VirtualScreen; Location = new Point(v.Left - 6000, v.Top - 5000); Size = new Size(300, 200); Text = "stand-in"; }
    public List<(Bitmap Picture, double Seconds, bool Login)> Pages = []; public HashSet<Bitmap> Moving = []; public Bitmap Paper; public long Turned; public Off Second; protected override void OnPaint(PaintEventArgs e) { if (Paper != null) e.Graphics.DrawImage(Paper, new Rectangle(0, 0, Paper.Width, Paper.Height)); }
    public event Action Asked; protected override void WndProc(ref Message m) { if (m.Msg == 0x10) Asked?.Invoke(); base.WndProc(ref m); }     // WM_CLOSE
    protected override bool ShowWithoutActivation => true; protected override CreateParams CreateParams { get { var c = base.CreateParams; c.ExStyle = (c.ExStyle & ~0x40000) | 0x80 | 0x8000000; return c; } }
}
