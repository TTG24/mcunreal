// Setup.cs: is the game complete, and the step that makes its own files (Content/MCUnreal) from what was downloaded.
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace MCUnrealLauncher;

static class Setup
{
    /// What still keeps the game from starting; empty = ready.
    public static List<string> Lacking()
    {
        var no = new List<string>(); var content = Paths.Content; int lost = 0; string first = null; if (Paths.Installed && !Game.HasPackage) no.Add("the game itself is missing"); if (Paths.Installed && Pack.Due != null) no.Add("the last update is not finished"); var list = Path.Combine(Paths.Launcher, "setup", "needed_files.txt");
        foreach (var l in File.Exists(list) ? File.ReadLines(list) : Encoding.UTF8.GetString(Paths.Own("needed_files.txt")).Split('\n').Select(l => l.Trim()))
        {
            if (l.Length == 0 || l[0] == '#') continue; var p = l.Split('|'); var f = Path.Combine(content, p[0].Replace('/', '\\'));      // "folder|number" or a file
            bool ok = p.Length == 2 ? Directory.Exists(f) && Directory.EnumerateFiles(f, "*", SearchOption.AllDirectories).Take(int.Parse(p[1])).Count() == int.Parse(p[1]) : File.Exists(f); if (!ok) { ++lost; first ??= p[0]; }
        }
        if (lost > 0) no.Add($"{lost} of the game's own files are missing, for example {first}");
        if (!File.Exists(ServerJar) && !File.Exists(Path.Combine(Paths.Saved, "OwnServer", Paths.Version, "classpath.txt"))) no.Add("the server file for singleplayer worlds is missing");
        return no;
    }
    public static string ServerJar => Path.Combine(Paths.Project, "mc264-data", $"server-{Paths.Version}.jar");       // where the game looks for it (mc.data.dir)
    public static bool IsBuilt => Game.HasPackage || File.Exists(Path.Combine(Paths.GameProject, "Binaries", "Win64", "UnrealEditor-MCUnreal.dll"));

    /// The Java that the Minecraft Launcher brought along: it makes the files and runs the player's own worlds. The bridge says where it is; the usual places are asked as well.
    public static string Java()
    {
        string app = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), x86 = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86); const string Rel = @"runtime\java-runtime-epsilon\windows-x64\java-runtime-epsilon"; var said = "";
        try { said = File.ReadAllText(JavaFile).Trim(); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return new[] { said, Path.Combine(local, @"Packages\Microsoft.4297127D64EC6_8wekyb3d8bbwe\LocalCache\Local", Rel), Path.Combine(app, ".minecraft", Rel), Path.Combine(x86, "Minecraft Launcher", Rel) }.Take(Paths.Test != null ? 1 : 4).Where(d => d != "").Select(d => Path.Combine(d, "bin", "java.exe")).FirstOrDefault(File.Exists);
    }
    static string JavaFile => Path.Combine(Paths.Data, "java.txt");
    public static void KeepJava(string home) { if (string.IsNullOrWhiteSpace(home) || !File.Exists(Path.Combine(home, "bin", "java.exe"))) return; try { Paths.Write(JavaFile, Encoding.UTF8.GetBytes(home)); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } }
    static string Tools => new[] { Path.Combine(Paths.Launcher, "setup"), Path.Combine(Paths.Project, "dev", "release", "setup") }.FirstOrDefault(d => File.Exists(Path.Combine(d, "setup.bin")));

    /// Runs setup.bin (setup/build_content.py): its result lies in data/content. Returns what is missing, empty = complete.
    public static async Task<List<string>> Build(Action<Step> tell, CancellationToken stop)
    {
        tell(new("Setting up", -1)); var t = Tools ?? throw new Trouble("setup", "A part of MCUnreal is missing", "The folder launcher\\setup is not complete. Press Try again to get it anew."); var java = Java() ?? throw new Trouble("java", "Java was not found", "Minecraft's own Java makes the game's files. Sign out in the settings, then press Play: the Minecraft Launcher brings it along.");
        var p = new Process { StartInfo = new ProcessStartInfo(Path.Combine(t, "python", "python.exe")) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true, WorkingDirectory = Paths.Data } };
        foreach (var a in new[] { Path.Combine(t, "setup.bin"), "--files", Paths.Files, "--out", Paths.Built, "--java", java, "--own", Paths.Installed ? Path.Combine(t, "own") : Path.Combine(Paths.Content, "Data") }) p.StartInfo.ArgumentList.Add(a);
        p.StartInfo.Environment["PYTHONIOENCODING"] = "utf-8"; p.StartInfo.Environment["PYTHONDONTWRITEBYTECODE"] = "1";
        try { p.Start(); } catch (System.ComponentModel.Win32Exception) { throw new Trouble("setup", "Setting up the files failed", "Windows could not start launcher\\setup\\python\\python.exe. Does a virus scanner hold it back?"); }
        using var _ = stop.Register(() => { try { p.Kill(true); } catch (InvalidOperationException) { } }); var err = p.StandardError.ReadToEndAsync(CancellationToken.None);
        while (await p.StandardOutput.ReadLineAsync(CancellationToken.None) is { } line) try { if (JsonNode.Parse(line) is JsonObject o && (string)o["step"] != "end") tell(new((string)o["words"], (double)o["done"] / (double)o["of"])); } catch (JsonException) { }
        await p.WaitForExitAsync(CancellationToken.None); stop.ThrowIfCancellationRequested(); var problem = await err;
        if (p.ExitCode != 0) throw new Trouble("setup", "Setting up the files failed", problem.Trim().Split('\n').LastOrDefault() ?? "The setup script stopped.");
        var r = JsonNode.Parse(await File.ReadAllTextAsync(Path.Combine(Paths.Built, "report.json"), CancellationToken.None)); var no = new List<string>();
        foreach (var m in r["missing"] as JsonArray) { var n = "Missing: " + (string)m["needs"]; if (!no.Contains(n)) no.Add(n); } foreach (var m in r["failed"] as JsonArray) no.Add($"{(string)m["step"]}: did not work, see data\\content\\report.json"); return no;
    }

    /// Puts the finished files into an installed MCUnreal and gives back the space of what they were made from. In the maker's own project folder it does nothing: there the files are looked after by hand.
    public static int Install()
    {
        if (!Paths.Installed) return 0; string from = Path.Combine(Paths.Built, "Content", "MCUnreal"), to = Paths.Content; if (!File.Exists(Path.Combine(Paths.Built, "report.json")) || !Directory.Exists(from)) return 0;
        if (JsonNode.Parse(File.ReadAllText(Path.Combine(Paths.Built, "report.json")))["complete"]?.GetValue<bool>() != true) return 0;
        int n = Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories).Count(); if (Directory.Exists(to)) Directory.Delete(to, true); Directory.CreateDirectory(Path.GetDirectoryName(to)); Directory.Move(from, to);
        var jar = Path.Combine(Paths.Files, "versions", Paths.Version, "server.jar"); if (File.Exists(jar)) { Directory.CreateDirectory(Path.GetDirectoryName(ServerJar)); File.Move(jar, ServerJar, true); }
        foreach (var d in new[] { Paths.Built, Paths.Files }) try { Directory.Delete(d, true); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return n;
    }
}
