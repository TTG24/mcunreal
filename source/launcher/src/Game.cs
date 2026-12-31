// Game.cs: finds Unreal Engine 5.9, builds the same command line as play.bat, starts the game and says how it ended.
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.Json.Nodes;
using Microsoft.Win32;
namespace MCUnrealLauncher;

record Ending(bool Crashed, int Code, string Note, Run Run = null);

static class Game
{
    const string EngineVersion = "5.9", Exe = @"Engine\Binaries\Win64\UnrealEditor.exe";

    /// The game as a program of its own, without Unreal's editor (dev/pack). When it is there, no engine is needed.
    public static string Packaged => Path.Combine(Paths.GameProject, "Game", "MCUnreal", "Binaries", "Win64", "MCUnreal.exe");
    public static bool HasPackage => File.Exists(Packaged);

    public static string FindEngine(Settings s)
    {
        if (s.Engine != null && File.Exists(s.Engine)) return s.Engine; string v = "UE_" + EngineVersion, home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile); var c = new List<string>();
        void Key(RegistryKey root, string path, string name) { try { using var k = root.OpenSubKey(path); if (k?.GetValue(name) is string d) c.Add(d); } catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.Security.SecurityException) { } }
        Key(Registry.LocalMachine, $@"SOFTWARE\EpicGames\Unreal Engine\{EngineVersion}", "InstalledDirectory"); Key(Registry.CurrentUser, @"Software\Epic Games\Unreal Engine\Builds", EngineVersion);
        try { foreach (var i in JsonNode.Parse(File.ReadAllText(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), @"Epic\UnrealEngineLauncher\LauncherInstalled.dat")))?["InstallationList"] as JsonArray ?? []) if ((string)i["AppName"] == v) c.Add((string)i["InstallLocation"]); } catch (Exception e) when (e is IOException or System.Text.Json.JsonException or UnauthorizedAccessException) { }
        c.Add(Path.Combine(home, "Epic Games", v));
        foreach (var d in DriveInfo.GetDrives()) if (d.DriveType == DriveType.Fixed && d.IsReady) foreach (var p in new[] { @"Program Files\Epic Games", "Epic Games", "Epic", "Games", "" }) c.Add(Path.Combine(d.RootDirectory.FullName, p, v));
        foreach (var d in c) if (!string.IsNullOrEmpty(d) && File.Exists(Path.Combine(d, Exe))) { s.Engine = Path.GetFullPath(Path.Combine(d, Exe)); s.Save(); return s.Engine; }
        return null;
    }
    public static bool TakeEngine(Settings s, string folder) { foreach (var f in new[] { Path.Combine(folder, Exe), Path.Combine(folder, "UnrealEditor.exe") }) if (File.Exists(f)) { s.Engine = f; s.Save(); return true; } return false; }

    /// The arguments of play.bat, plus the account, the memory and the window from the settings. Texts with spaces are quoted the way Unreal reads them.
    public static string Arguments(Settings s, Player who, string api)
    {
        string U(string p) => p.Replace('\\', '/'); var b = new StringBuilder(); void Add(string a) => b.Append(b.Length > 0 ? " " : "").Append(a);
        if (HasPackage) Add($"-UserDir=\"{U(Paths.GameProject)}/\""); else { Add($"\"{U(Path.Combine(Paths.GameProject, "MCUnreal.uproject"))}\""); Add("-game"); } Add(api == "vulkan" ? "-vulkan" : "-dx12");
        if (s.Window == "fullscreen") { Add("-fullscreen"); Add($"-ResX={Native.ScreenWidth} -ResY={Native.ScreenHeight}"); } else { var w = s.Window.Split('x'); Add("-windowed"); Add($"-ResX={w[0]} -ResY={w[1]}"); }
        Add("-mc.username=" + who.Name); Add($"-mcaccount=\"{U(Paths.Account)}\""); if (s.WorldRam > 0) Add("-mc.world.ram=" + s.WorldRam); if (s.Mods != "none") Add($"-mcmods=\"{U(Mods.Folder(s.Mods))}\" -mcagain"); if (ModClient.Prepare(s, who) is { } half) Add($"-mcmodclient=\"{U(half)}\"");
        if (Paths.Installed) { if (Setup.Java() is { } j) Add($"-mcjava=\"{U(j)}\""); Add($"-mcdata=\"{U(Path.GetDirectoryName(Setup.ServerJar))}\""); Add("\"-ExecCmds=t.MaxFPS 0\""); } else Add("\"-ExecCmds=mc.test.cmdfile.path mc_cmd_Player.txt,t.MaxFPS 0\""); Add("\"-LogCmds=LogMCNoise off\""); Add($"-abslog=\"{U(Paths.Log)}\""); return b.ToString();
    }

    static string Mark => Path.Combine(Paths.Saved, "vulkan_starting");
    /// play.bat's safety net: the game removes the mark when its title screen is up. Still there = Vulkan did not get that far, so this start uses DirectX 12.
    public static (string Api, string Note) ChooseApi(bool write)
    {
        if (File.Exists(Mark)) { if (write) File.Delete(Mark); return ("dx12", "Vulkan did not start last time, so this start uses DirectX 12."); }
        var api = GameOptions.Api; if (write && api == "vulkan") { Directory.CreateDirectory(Paths.Saved); File.WriteAllText(Mark, "started\r\n"); }
        return (api, null);
    }

    static string AgainFile => Path.Combine(Paths.Saved, "again.txt");
    /// A server with mods may count its things in another order. The game writes down that order and the server's name, ends, and is started once more with both. Only these two are taken from the file.
    static string Again()
    {
        try
        {
            if (!File.Exists(AgainFile)) return null; var t = File.ReadAllText(AgainFile); File.Delete(AgainFile); var m = System.Text.RegularExpressions.Regex.Match(t, "^-mcorder=\"[^\"]*/([0-9a-f]{32}\\.order)\" -quickPlayMultiplayer=\"([0-9A-Za-z._:-]{1,255})\"$"); if (!m.Success) return null;
            var order = Path.Combine(Paths.Saved, "ModTables", m.Groups[1].Value); return File.Exists(order) ? $" -mcorder=\"{order.Replace('\\', '/')}\" -quickPlayMultiplayer=\"{m.Groups[2].Value}\"" : null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return null; }
    }
    public static async Task<Ending> Play(Settings s, Player who, Action<string> started)
    {
        Again(); var end = await Once(s, who, "", started); for (int n = 0; n < 3 && !end.Crashed && Again() is { } more; ++n) end = await Once(s, who, more, _ => { }); return end; // one left from before does not count
    }
    static async Task<Ending> Once(Settings s, Player who, string more, Action<string> started)
    {
        var exe = HasPackage ? Packaged : FindEngine(s) ?? throw new Trouble("engine", "Unreal Engine 5.9 was not found", "Choose the folder UE_5.9, where the Epic Games Launcher has installed it. The launcher remembers it.");
        if (!Setup.IsBuilt) throw new Trouble("notbuilt", "The game is being built or was never built", "Its program file is missing. When a build is running, wait until it is done and try again.");
        var (api, note) = ChooseApi(!Paths.DryRun); var args = Arguments(s, who, api) + more;
        if (Paths.DryRun) { Paths.Write(Path.Combine(Paths.Data, "command.txt"), Encoding.UTF8.GetBytes($"\"{exe}\" {args}")); started(note); return new Ending(false, 0, "Dry run: the game was not started. The command line is in " + Path.Combine(Paths.Data, "command.txt")); }
        var begun = DateTime.UtcNow;
        using var p = Process.Start(new ProcessStartInfo(exe, args) { UseShellExecute = false, WorkingDirectory = Paths.Project }) ?? throw new Trouble("start", "The game did not start", "Windows could not start Unreal Engine.");
        started(note); var bases = new Dictionary<string, long>(); using var over = new CancellationTokenSource(); var watch = Task.Run(() => Modules(p.Id, bases, over.Token)); await p.WaitForExitAsync(); over.Cancel(); await watch; var ended = DateTime.UtcNow;
        bool bad = p.ExitCode != 0 || await Task.Run(() => Report.HasCrash(Report.ReadLog(Paths.Log, begun)));              // Unreal's own crash window and folder are switched off, so its log is asked
        return new Ending(bad, p.ExitCode, bad ? $"The game stopped unexpectedly (code {p.ExitCode}). The log shows what it did last." : "The game closed normally.", new Run(ended, (int)(ended - begun).TotalSeconds, p.ExitCode, bases));
    }
    /// Where the game's parts lie in memory, so that the call stack of a crash can be given as part + offset. The log has only the addresses of that one run.
    static async Task Modules(int id, Dictionary<string, long> bases, CancellationToken over)
    {
        for (int n = 0; !over.IsCancellationRequested; ++n)
        {
            try { await Task.Delay(n switch { 0 => 400, 1 => 6000, 2 => 20000, _ => 90000 }, over); using var g = Process.GetProcessById(id); foreach (ProcessModule m in g.Modules) using (m) bases[m.ModuleName.ToLowerInvariant()] = m.BaseAddress; }
            catch (OperationCanceledException) { return; } catch (Exception e) when (e is InvalidOperationException or System.ComponentModel.Win32Exception or ArgumentException) { }
        }
    }
}

static class Native
{
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern int GetSystemMetrics(int i);
    public static int Metric(int i) => GetSystemMetrics(i);
    public static int ScreenWidth => GetSystemMetrics(0);
    public static int ScreenHeight => GetSystemMetrics(1);
    [System.Runtime.InteropServices.DllImport("dwmapi.dll")] public static extern int DwmSetWindowAttribute(IntPtr h, int a, ref int v, int size);
}
