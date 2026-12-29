// Official.cs: the official Minecraft Launcher and the Minecraft folder. We add one version and one profile, both called MCUnreal, the way mod loaders do.
// The files with the accounts of that launcher are never opened, listed or copied. No clicks or keys are ever sent to it.
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace MCUnrealLauncher;

/// The program itself: is it there, does it run, open it, and ask it to close again.
static class Official
{
    const string Family = "Microsoft.4297127D64EC6_8wekyb3d8bbwe", Package = "Microsoft.4297127D64EC6_";
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool QueryFullProcessImageNameW(IntPtr h, int flags, StringBuilder name, ref int size);
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr OpenProcess(int access, bool inherit, int id); [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    static string PathOf(int id) { var h = OpenProcess(0x1000, false, id); if (h == IntPtr.Zero) return ""; try { int n = 1024; var b = new StringBuilder(n); return QueryFullProcessImageNameW(h, 0, b, ref n) ? b.ToString() : ""; } finally { CloseHandle(h); } }
    static string Local => Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
    static string TestExe { get { var f = Paths.Minecraft == null ? null : Path.Combine(Paths.Minecraft, "test_official.txt"); return f != null && File.Exists(f) ? File.ReadAllText(f).Trim() : null; } }   // a test never sees the real one

    static string Classic() => new[] { Environment.SpecialFolder.ProgramFilesX86, Environment.SpecialFolder.ProgramFiles }.Select(f => Path.Combine(Environment.GetFolderPath(f), "Minecraft Launcher", "MinecraftLauncher.exe")).FirstOrDefault(File.Exists);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern int GetPackagesByPackageFamily(string family, ref int count, IntPtr names, ref int length, IntPtr buffer);
    static bool Store { get { int n = 0, len = 0; int e = GetPackagesByPackageFamily(Family, ref n, 0, ref len, 0); return e is 0 or 122 && n > 0; } }       // Windows itself is asked: the folder of an app can be there without the app
    public static bool Installed => Paths.Test != null ? TestExe != null : Store || Classic() != null;

    static List<Process> Running()
    {
        var l = new List<Process>(); var test = TestExe; if (Paths.Test != null && test == null) return l;
        foreach (var n in Paths.Test != null ? [Path.GetFileNameWithoutExtension(test)] : new[] { "Minecraft", "MinecraftLauncher" }) foreach (var p in Process.GetProcessesByName(n))
            { var f = PathOf(p.Id); if (Paths.Test != null ? string.Equals(Path.GetFullPath(test), f, StringComparison.OrdinalIgnoreCase) : f.Contains(Package) || f.Contains(@"\Minecraft Launcher\")) l.Add(p); else p.Dispose(); }   // by its place, so that no other program with that name is meant
        return l;
    }
    public static HashSet<int> Ids() { var l = Running(); var ids = l.Select(p => p.Id).ToHashSet(); foreach (var p in l) p.Dispose(); return ids; }
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
    /// The name of the program a window belongs to, never its title.
    public static string NameOf(IntPtr h) { if (h == IntPtr.Zero) return null; GetWindowThreadProcessId(h, out int id); var f = PathOf(id); return f == "" ? null : Path.GetFileNameWithoutExtension(f); }
    public static bool IsRunning { get { var l = Running(); foreach (var p in l) p.Dispose(); return l.Count > 0; } }

    public static void Open()
    {
        var i = Paths.Test != null ? new ProcessStartInfo(TestExe, $"\"{Paths.Minecraft}\"") { UseShellExecute = false } : Store ? new ProcessStartInfo("explorer.exe", $"shell:AppsFolder\\{Family}!Minecraft") { UseShellExecute = false } : new ProcessStartInfo(Classic()) { UseShellExecute = true };
        Process.Start(i)?.Dispose();
    }

    /// Only when we opened it: a normal close message. It comes back by itself when "the game" (our bridge) has ended, so we watch for a moment. Never ends the process.
    public static async Task CloseAgain()
    {
        var asked = new Dictionary<IntPtr, long>(); long end = Environment.TickCount64 + 25_000; int gone = 0;
        while (Environment.TickCount64 < end && gone < 4)
        {
            var l = Running(); gone = l.Count == 0 ? gone + 1 : 0;
            foreach (var p in l) using (p) try { var w = p.MainWindowHandle; if (w != IntPtr.Zero && (!asked.TryGetValue(w, out long t) || Environment.TickCount64 - t > 3000)) { asked[w] = Environment.TickCount64; p.CloseMainWindow(); } } catch (Exception e) when (e is InvalidOperationException or System.ComponentModel.Win32Exception) { }
            await Task.Delay(250);
        }
    }
}

/// Mojang's own installer, for a PC that has no Minecraft Launcher yet: loaded from Mojang, checked for Microsoft's signature, then opened. The player goes through it; nothing is clicked for them.
static class OfficialSetup
{
    static string Address => Paths.Test is { } t ? t + "/MinecraftInstaller.exe" : "https://launcher.mojang.com/download/MinecraftInstaller.exe"; const long Most = 300_000_000;
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct FileInfoW { public int Size; public string Path; public IntPtr File, Subject; }
    [StructLayout(LayoutKind.Sequential)] struct TrustData { public int Size; public IntPtr A, B; public int Ui, Revocation, Choice; public IntPtr File; public int Action; public IntPtr State, Url; public int Flags, Context; public IntPtr Settings; }
    [DllImport("wintrust.dll")] static extern int WinVerifyTrust(IntPtr h, ref Guid action, ref TrustData data);

    /// Is the file whole and signed, and is the name on the signature Microsoft's or Mojang's?
    public static bool Signed(string file)
    {
        var f = new FileInfoW { Path = file }; f.Size = Marshal.SizeOf(f); var at = Marshal.AllocHGlobal(f.Size);
        try
        {
            Marshal.StructureToPtr(f, at, false); var d = new TrustData { Ui = 2, Revocation = 0, Choice = 1, File = at, Action = 0, Flags = 0x1010 }; d.Size = Marshal.SizeOf(d); var generic = new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE"); if (WinVerifyTrust(-1, ref generic, ref d) != 0) return false;
#pragma warning disable SYSLIB0057
            using var c = new System.Security.Cryptography.X509Certificates.X509Certificate2(System.Security.Cryptography.X509Certificates.X509Certificate.CreateFromSignedFile(file)); return c.SubjectName.EnumerateRelativeDistinguishedNames().Any(n => !n.HasMultipleElements && n.GetSingleElementType().Value == "2.5.4.10" && n.GetSingleElementValue() is ("Microsoft Corporation" or "Mojang AB"));      // O=, the firm
#pragma warning restore SYSLIB0057
        }
        catch (CryptographicException) { return false; }
        finally { Marshal.DestroyStructure<FileInfoW>(at); Marshal.FreeHGlobal(at); }
    }
    static string At => Path.Combine(Paths.Data, "MinecraftInstaller.exe"); public static void Sweep() { try { File.Delete(At); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } }
    public static async Task Run(Action<Step> tell, CancellationToken stop)
    {
        var file = At; tell(new("Getting the Minecraft Launcher", -1));
        try
        {
            using var r = await Web.Http.GetAsync(Address, System.Net.Http.HttpCompletionOption.ResponseHeadersRead, stop).WaitAsync(TimeSpan.FromSeconds(30), stop); if (!r.IsSuccessStatusCode) throw new System.Net.Http.HttpRequestException("answer " + (int)r.StatusCode); long all = r.Content.Headers.ContentLength ?? 0, n = 0; if (all > Most) throw new IOException("too long");
            await using (var o = File.Create(file)) { await using var s = await r.Content.ReadAsStreamAsync(stop); var b = new byte[1 << 16]; while (true) { using var quiet = CancellationTokenSource.CreateLinkedTokenSource(stop); quiet.CancelAfter(30_000); int k = await s.ReadAsync(b, quiet.Token); if (k == 0) break; if ((n += k) > Most) throw new IOException("too long"); await o.WriteAsync(b.AsMemory(0, k), stop); if (all > 0) tell(new($"Getting the Minecraft Launcher, {100 * n / all}%", (double)n / all)); } }
            if (all > 0 && n != all) throw new IOException("cut off");
        }
        catch (Exception e) when (e is System.Net.Http.HttpRequestException or IOException or TimeoutException or OperationCanceledException && !stop.IsCancellationRequested) { throw new Trouble("installer", "The Minecraft Launcher could not be loaded", "Check your internet connection and try again, or get it from minecraft.net and come back.", "Open minecraft.net", "https://www.minecraft.net/download"); }
        if (Paths.Test == null && !await Task.Run(() => Signed(file), stop)) { File.Delete(file); throw new Trouble("installer", "The file is not Microsoft's", "What arrived carries no signature of Microsoft, so it was thrown away. Get the Minecraft Launcher from minecraft.net and come back.", "Open minecraft.net", "https://www.minecraft.net/download"); }
        try { Process.Start(new ProcessStartInfo(file) { UseShellExecute = Paths.Test == null, Arguments = Paths.Test != null ? $"\"{Paths.Minecraft}\"" : "" })?.Dispose(); } catch (System.ComponentModel.Win32Exception) { throw new Trouble("installer", "The installer did not start", "Windows did not start it, or you said no. Try again when you are ready."); }
    }
}

/// Our version and our profile in the Minecraft folder.
static class MinecraftFolder
{
    public const string Name = "MCUnreal", Key = "mcunreal", Lib = "libraries/mcunreal/bridge/1/bridge-1.jar", Mark = "mcunreal.Bridge";
    static readonly string[] Lists = ["launcher_profiles.json", "launcher_profiles_microsoft_store.json"];     // the only two files of the Minecraft Launcher that are opened
    static readonly JsonSerializerOptions Nice = new() { WriteIndented = true, Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping };
    static string In(string dir, string rel) => Path.Combine(dir, rel.Replace('/', '\\'));
    static string VersionFile(string dir) => In(dir, $"versions/{Name}/{Name}.json");

    public static string Find(Settings s)
    {
        if (Paths.Minecraft != null) return Fits(Paths.Minecraft) ? Paths.Minecraft : null; if (Paths.Test != null) return null;               // a test must name its own folder
        if (s.Minecraft != null && Fits(s.Minecraft)) return s.Minecraft; var d = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), ".minecraft"); return Fits(d) ? d : null;
    }
    public static bool Fits(string dir) => Lists.Any(f => File.Exists(Path.Combine(dir, f)));
    public static bool Installed(string dir) => dir != null && Ours(dir);
    static bool Ours(string dir) { try { return (string)JsonNode.Parse(File.ReadAllBytes(VersionFile(dir)))?["mainClass"] == Mark; } catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException or InvalidOperationException) { return false; } }

    static byte[] Jar => Paths.Own("bridge.jar");
    static byte[] Version(byte[] jar)
    {
        var jvm = new JsonArray("-Dmcunreal.launcher=" + Environment.ProcessPath.Replace('\\', '/')); if (Paths.Test != null) { jvm.Add("-Dmcunreal.args=" + string.Join('|', "--test", Paths.Test, "--project", Paths.Project, "--data", Paths.Data, "--minecraft", Paths.Minecraft)); jvm.Add("-Djava.awt.headless=true"); }
        return JsonSerializer.SerializeToUtf8Bytes(new JsonObject
        {
            ["id"] = Name, ["inheritsFrom"] = Paths.Version, ["type"] = "release", ["time"] = "2026-12-26T00:00:00+00:00", ["releaseTime"] = "2026-12-26T00:00:00+00:00", ["mainClass"] = Mark,
            ["arguments"] = new JsonObject { ["game"] = new JsonArray(), ["jvm"] = jvm },
            ["libraries"] = new JsonArray(new JsonObject { ["name"] = "mcunreal:bridge:1", ["downloads"] = new JsonObject { ["artifact"] = new JsonObject { ["path"] = Lib["libraries/".Length..], ["sha1"] = Convert.ToHexStringLower(SHA1.HashData(jar)), ["size"] = jar.Length, ["url"] = "" } } })
        }, Nice);
    }
    static bool Same(string file, byte[] b) { try { return File.ReadAllBytes(file).AsSpan().SequenceEqual(b); } catch (IOException) { return false; } }

    /// Would Install have to change more than the time of the last use? Then the Minecraft Launcher must not run: it writes its list back when it closes.
    public static bool UpToDate(string dir) { var jar = Jar; return Same(In(dir, Lib), jar) && Same(VersionFile(dir), Version(jar)) && Existing(dir).All(f => (string)Read(f).Root["profiles"]?[Key]?["lastVersionId"] == Name); }
    static IEnumerable<string> Existing(string dir) => Lists.Select(f => Path.Combine(dir, f)).Where(File.Exists);

    static (JsonObject Root, byte[] Raw) Read(string file)
    {
        var raw = File.ReadAllBytes(file); ReadOnlySpan<byte> s = raw; if (s.StartsWith(Encoding.UTF8.Preamble)) s = s[3..];
        try { if (JsonNode.Parse(s, null, new JsonDocumentOptions { AllowDuplicateProperties = false }) is JsonObject o && (o["profiles"] is JsonObject || !o.ContainsKey("profiles"))) return (o, raw); } catch (JsonException) { }
        throw new Trouble("profiles", "The list of the Minecraft Launcher cannot be read", $"{Path.GetFileName(file)} looks damaged, so nothing was changed. Open the Minecraft Launcher once and close it again, then try again.");
    }
    static void Write(string file, JsonObject root, byte[] raw)
    {
        // the copy leaves out what very old launchers kept about accounts in this file
        var copy = (JsonObject)root.DeepClone(); foreach (var k in copy.Select(p => p.Key).Where(k => k is not ("profiles" or "settings" or "version")).ToArray()) copy.Remove(k); var before = JsonNode.Parse(raw.AsSpan().StartsWith(Encoding.UTF8.Preamble) ? raw.AsSpan(3) : raw)["profiles"]; copy["profiles"] = before?.DeepClone();
        var dir = Path.Combine(Paths.Data, "backup"); Paths.Write(Path.Combine(dir, $"{Path.GetFileNameWithoutExtension(file)}.{DateTime.Now:yyyyMMdd-HHmmss-fff}.json"), JsonSerializer.SerializeToUtf8Bytes(copy, Nice)); foreach (var f in Directory.GetFiles(dir, "*.json").OrderByDescending(f => f).Skip(20)) File.Delete(f);
        var part = file + ".mcunreal"; File.WriteAllBytes(part, JsonSerializer.SerializeToUtf8Bytes(root, Nice));
        if (!Same(file, raw)) { File.Delete(part); throw new Trouble("profiles", "The Minecraft Launcher changed its list just now", "Close it and try again."); } File.Replace(part, file, null);
    }

    public static void Install(string dir)
    {
        var lists = Existing(dir).Select(f => (File: f, Read(f).Root, Read(f).Raw)).ToList(); if (lists.Count == 0) throw new Trouble("neverrun", "Open the Minecraft Launcher once", "It has not been used on this PC yet. Open it, close it, then sign in here.");      // all are read before anything is written
        if (Directory.Exists(Path.Combine(dir, "versions", Name)) && File.Exists(VersionFile(dir)) && !Ours(dir)) throw new Trouble("notours", "There is another version called MCUnreal", $"{VersionFile(dir)} was not made by this launcher, so it stays as it is.");
        var jar = Jar; var version = Version(jar); if (!Same(In(dir, Lib), jar)) Paths.Write(In(dir, Lib), jar); if (!Same(VersionFile(dir), version)) Paths.Write(VersionFile(dir), version);
        var now = DateTime.UtcNow.ToString("yyyy-MM-ddTHH:mm:ss.fffZ"); string icon = "data:image/png;base64," + Convert.ToBase64String(Paths.Own("icon.png"));
        foreach (var (file, root, raw) in lists)
        {
            if (root["profiles"] is not JsonObject all) root["profiles"] = all = []; if (all[Key] is not JsonObject mine) all[Key] = mine = new JsonObject { ["created"] = now, ["icon"] = icon, ["name"] = Name, ["type"] = "custom" };
            mine["lastUsed"] = now; mine["lastVersionId"] = Name; Write(file, root, raw);                       // used last = picked when the Minecraft Launcher opens
        }
    }
    /// Takes out exactly what Install has put in.
    public static void Remove(string dir)
    {
        foreach (var f in Existing(dir)) { var (root, raw) = Read(f); if (root["profiles"] is JsonObject all && all[Key] is JsonObject m && (string)m["lastVersionId"] == Name) { all.Remove(Key); Write(f, root, raw); } }
        if (Ours(dir)) foreach (var f in new[] { VersionFile(dir), Path.ChangeExtension(VersionFile(dir), ".jar") }) File.Delete(f); if (File.Exists(In(dir, Lib))) File.Delete(In(dir, Lib));       // the .jar: the game's own, when the Minecraft Launcher has put a copy there
        foreach (var d in new[] { "versions/" + Name, "libraries/mcunreal/bridge/1", "libraries/mcunreal/bridge", "libraries/mcunreal" }) { var p = In(dir, d); if (Directory.Exists(p) && !Directory.EnumerateFileSystemEntries(p).Any()) Directory.Delete(p); }
    }

    /// Where the Minecraft Launcher may already keep a file we want; it is only read, and checked while it is copied.
    public static IEnumerable<string> Places(string dir, string rel) => dir == null ? [] : rel == $"versions/{Paths.Version}/client.jar" ? [In(dir, $"versions/{Paths.Version}/{Paths.Version}.jar"), In(dir, $"versions/{Name}/{Name}.jar")] : rel.StartsWith("libraries/") || rel.StartsWith("assets/objects/") ? [In(dir, rel)] : [];
}
