// Paths.cs: where things lie, the few settings, and the sealed files.
using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
namespace MCUnrealLauncher;

/// Something the player has to know. Title and text are shown as they are.
class Trouble : Exception
{
    public string Title, Link, LinkText, Kind;
    public Trouble(string kind, string title, string text, string linkText = null, string link = null) : base(text) { Kind = kind; Title = title; LinkText = linkText; Link = link; }
}

static class Paths
{
    public const string Version = "26.4.1";
    public static string Project, Data, Minecraft, Test;        // Test: address of the stand-in server on this computer, or null
    public static bool DryRun;
    /// Fresh: this is the downloaded program, MCUnreal is not installed yet. Installed: it runs out of a folder Home.cs has made. Neither: the maker's own project folder.
    public static bool Fresh, Installed; public const string Mark = "mcunreal.home.json"; public static string InstallTo;
    public static byte[] Own(string name) { using var s = typeof(Paths).Assembly.GetManifestResourceStream(name); var b = new byte[s.Length]; s.ReadExactly(b); return b; }       // what is packed into the program itself
    /// The game's own files (Content/MCUnreal): in an installed MCUnreal they lie inside the program's folder.
    public static string Content => Installed ? Path.Combine(GameProject, "Game", "MCUnreal", "Content", "MCUnreal") : Path.Combine(GameProject, "Content", "MCUnreal");
    public static readonly string Tools = Path.GetDirectoryName(AppContext.BaseDirectory.TrimEnd('\\'));       // the launcher's own folder, above bin
    public static string Launcher => Path.Combine(Project, "launcher");
    public static string GameProject => Path.Combine(Project, "mcunreal");
    public static string Saved => Path.Combine(GameProject, "Saved");
    public static string Files => Path.Combine(Data, "game");
    public static string Built => Path.Combine(Data, "content");
    public static string Account => Path.Combine(Data, "account", "account.dat");
    public static string Refresh => Path.Combine(Data, "account", "signin.dat");
    public static string Owner => Path.Combine(Data, "account", "owner.dat");
    public static string AppId => Path.Combine(Data, "app_id.txt");
    /// Goes along with the launcher to every player: with it nobody but its maker ever sees the page about the app id. An id is public, not a secret. Tests leave it alone.
    public static string AppIdForAll => Test != null && Launcher.Equals(Tools, StringComparison.OrdinalIgnoreCase) ? null : Path.Combine(Launcher, "app_id.txt");
    public static string AppIdOfSignin => Path.Combine(Saved, "signin_app_id.txt");   // signin.py keeps it here; only read
    public static string Log => Path.Combine(Saved, "Logs", "Player.log");

    public static void Read(string[] args)
    {
        string Arg(string n) { int i = Array.IndexOf(args, n); return i >= 0 && i + 1 < args.Length ? args[i + 1] : null; }
#if MCTEST // build.bat tests: the stand-in for Microsoft and Mojang. The launcher that is given out does not know it (and the game asks Mojang itself in any case)
        Test = Arg("--test"); if (Test != null && !Regex.IsMatch(Test, @"^http://127\.0\.0\.1:\d+$")) throw new ArgumentException("--test takes only http://127.0.0.1:PORT");
#endif
        DryRun = args.Contains("--dry-run"); Minecraft = Arg("--minecraft") is { } m ? Path.GetFullPath(m) : null; if (Minecraft != null && Test == null) throw new ArgumentException("--minecraft is for tests; the folder is chosen in the settings");
        InstallTo = Arg("--install-to"); Project = args.Contains("--fresh") ? null : Arg("--project") ?? Up(AppContext.BaseDirectory);
        if (Project == null) { Fresh = true; Project = Path.Combine(Path.GetTempPath(), "MCUnreal Setup"); Data = Path.GetFullPath(Arg("--data") ?? Path.Combine(Project, "data")); Directory.CreateDirectory(Data); return; }
        Project = Path.GetFullPath(Project);
        Installed = File.Exists(Path.Combine(Project, Mark)); Data = Path.GetFullPath(Arg("--data") ?? Path.Combine(Launcher, Test == null ? "data" : "data-test"));       // a test never touches the real data
        if (Test != null && string.Equals(Data.TrimEnd('\\'), Path.Combine(Launcher, "data"), StringComparison.OrdinalIgnoreCase)) throw new ArgumentException("a test needs its own --data folder");
        foreach (var no in new[] { "Content", "Saved" }) if ((Data + "\\").StartsWith(Path.Combine(GameProject, no) + "\\", StringComparison.OrdinalIgnoreCase)) throw new ArgumentException("--data must not lie in the game's own folders");
        Directory.CreateDirectory(Data);
    }
    static string Up(string d) { for (; d != null; d = Path.GetDirectoryName(d)) if (File.Exists(Path.Combine(d, Mark)) || File.Exists(Path.Combine(d, "mcunreal", "MCUnreal.uproject"))) return d; return null; }

    /// Writes beside the file first, so that a power cut never leaves half a file.
    public static void Write(string path, byte[] b) { Directory.CreateDirectory(Path.GetDirectoryName(path)); File.WriteAllBytes(path + ".new", b); File.Move(path + ".new", path, true); }
}

/// Files only this Windows user on this computer can open (DPAPI), in the form signin.py writes and MCAccount.cpp reads.
static class Sealed
{
    public static void Save(string path, JsonObject o) { var plain = JsonSerializer.SerializeToUtf8Bytes(o); try { Paths.Write(path, ProtectedData.Protect(plain, null, DataProtectionScope.CurrentUser)); } finally { CryptographicOperations.ZeroMemory(plain); } }
    public static JsonObject Load(string path)
    {
        try { var plain = ProtectedData.Unprotect(File.ReadAllBytes(path), null, DataProtectionScope.CurrentUser); try { return JsonNode.Parse(plain) as JsonObject; } finally { CryptographicOperations.ZeroMemory(plain); } }
        catch (Exception e) when (e is IOException or CryptographicException or JsonException or UnauthorizedAccessException) { return null; }
    }
}

class Settings
{
    public int WorldRam { get; set; }                       // GB, 0 = the game decides
    public string Window { get; set; } = "1920x1080";       // or "fullscreen"
    public string While { get; set; } = "hide";             // hide, stay, close
    public string Help { get; set; } = "guide";             // over the Minecraft Launcher while it signs the player in: guide, hints, off
    public string Minecraft { get; set; }                   // the Minecraft folder, when it is not in the usual place
    public string Mods { get; set; } = "none";              // the mod loader of own worlds: none, fabric, neoforge, forge
    public string Theme { get; set; } = "auto";              // auto (as Windows), light, dark
    public string Engine { get; set; }                      // UnrealEditor.exe, once found

    static string File => Path.Combine(Paths.Data, "settings.json");
    public static Settings Load()
    {
        Settings s = null; try { s = JsonSerializer.Deserialize<Settings>(System.IO.File.ReadAllText(File)); } catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { }
        s ??= new Settings(); if (!MCUnrealLauncher.Mods.Loaders.Contains(s.Mods)) s.Mods = "none"; if (!Windows.Contains(s.Window)) s.Window = "1920x1080"; if (s.Help is not ("hints" or "off")) s.Help = "guide"; if (s.Theme is not ("light" or "dark")) s.Theme = "auto"; if (s.While is not ("stay" or "close")) s.While = "hide"; if (s.WorldRam != 0) s.WorldRam = Math.Clamp(s.WorldRam, RamMin, RamMax); return s;
    }
    public void Save() { if (Paths.Installed && !System.IO.File.Exists(Path.Combine(Paths.Project, Paths.Mark))) return; try { Paths.Write(File, JsonSerializer.SerializeToUtf8Bytes(this, new JsonSerializerOptions { WriteIndented = true })); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } }

    public static readonly string[] Windows = ["1280x720", "1600x900", "1920x1080", "2560x1440", "3840x2160", "fullscreen"];
    public const int RamMin = 2;
    public static readonly int RamTotal = (int)Math.Round(GC.GetGCMemoryInfo().TotalAvailableMemoryBytes / 1073741824.0);
    public static readonly int RamMax = Math.Clamp(RamTotal / 2, 3, 16);     // half of the PC stays free for Unreal and Windows; more than 16 GB does not help a world
}

/// Graphics API and Performance Mode live in the game's own options (Saved/options.txt). The launcher shows and changes those very lines, so there is one setting and not two.
static class GameOptions
{
    static string File => Path.Combine(Paths.Saved, "options.txt");
    static List<string> Lines() { try { return [.. System.IO.File.ReadAllLines(File)]; } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return []; } }
    static string Of(List<string> l, string key) => l.LastOrDefault(x => x.StartsWith(key + ":"))?[(key.Length + 1)..].Trim().Trim('"');
    static bool Performance(List<string> l) => Of(l, "performanceMode") == "true";
    static string Draws(List<string> l) => Of(l, "preferredGraphicsBackend") == "vulkan" && Of(l, "preferDXGIPresent") != "true" ? "vulkan" : "dx12";      // as MCApplyGraphicsApi in the game
    /// dx12, vulkan or performance: what the settings show.
    public static string Graphics { get { var l = Lines(); return Performance(l) ? "performance" : Draws(l); } }
    /// dx12 or vulkan: what the game is started with. Performance Mode runs with both.
    public static string Api => Draws(Lines());
    /// False: it could not be written.
    public static bool Choose(string what)
    {
        var l = Lines(); if (l.Count == 0 && System.IO.File.Exists(File) && new FileInfo(File).Length > 0) return false;                       // there, but not readable now: never replace it by three lines
        void Put(string key, string value) { int i = l.FindLastIndex(x => x.StartsWith(key + ":")); if (i >= 0) l[i] = key + ":" + value; else l.Add(key + ":" + value); }
        Put("performanceMode", what == "performance" ? "true" : "false"); Put("preferredGraphicsBackend", what == "vulkan" ? "vulkan" : "default"); if (what == "vulkan") Put("preferDXGIPresent", "false");
        try { Paths.Write(File, System.Text.Encoding.UTF8.GetBytes(string.Join("\n", l) + "\n")); return true; } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return false; }
    }
}
