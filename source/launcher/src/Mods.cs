// Mods.cs: puts a mod loader (Fabric, NeoForge or Forge) into the launcher's data folder, from its makers' own servers and checked, and says in loader.json how it is started. The game reads that (Net/MCMods.cpp) and runs own worlds inside it.
using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace MCUnrealLauncher;

static class Mods
{
    public static readonly string[] Loaders = ["none", "fabric", "neoforge", "forge"];
    public static string Name(string l) => l switch { "fabric" => "Fabric", "neoforge" => "NeoForge", "forge" => "Forge", _ => "None" };
    public static string Folder(string l) => Path.Combine(Paths.Data, "mods", l); static string Sheet(string l) => Path.Combine(Folder(l), "loader.json");
    /// Where the players put their mods: the folder "mods" beside their worlds, as in Minecraft.
    public static string Jars => Path.Combine(Paths.Saved, "BundledServer", "mods");
    public static int Count { get { try { return Directory.Exists(Jars) ? Directory.GetFiles(Jars, "*.jar").Count(f => !Path.GetFileName(f).StartsWith("mcunreal-")) : 0; } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return 0; } } }

    // the makers' own servers; a test puts the stand-in on this computer in their place
    static string At(string real, string test) => Paths.Test is { } t ? t + test : real;
    static string FabricList => At("https://meta.fabricmc.net", "/fabric") + "/v2/versions/loader/" + Paths.Version; static string FabricFiles => At("https://maven.fabricmc.net", "/fabricmaven") + "/";
    static string NeoList => At("https://maven.neoforged.net", "/neo") + "/api/maven/versions/releases/net/neoforged/neoforge"; static string NeoFiles => At("https://maven.neoforged.net", "/neo") + "/releases/net/neoforged/neoforge/";
    static string ForgeList => At("https://files.minecraftforge.net", "/forge") + "/net/minecraftforge/forge/promotions_slim.json"; static string ForgeFiles => At("https://maven.minecraftforge.net", "/forge") + "/net/minecraftforge/forge/";

    /// Ready to play with this loader: what is there and whole is kept, the rest is fetched. Without a connection the one that is there will do.
    public static async Task Ensure(string loader, Action<Step> tell, CancellationToken stop, Settings s = null)
    {
        if (loader == "none") return; string have = Installed(loader), name = Name(loader); tell(new("Looking for " + name, -1));
        try { var (version, get) = await Newest(loader, stop); if (have != version) await get(tell); if (loader == "fabric") await Api(tell, stop); }
        catch (Trouble t) when (t.Kind == "network" && have != null) { }
        try { await Client(loader, s ?? new Settings(), tell, stop); } catch (Exception e) when (e is Trouble or IOException or UnauthorizedAccessException or JsonException) { } // worlds with mods work without it; the next start tries again
    }
    /// Nearly every mod for Fabric needs Fabric API, so it comes along. It lies beside the loader and not among the player's mods; when they have it too, Fabric takes the newer one.
    static async Task Api(Action<Step> tell, CancellationToken stop)
    {
        string at = FabricFiles + "net/fabricmc/fabric-api/fabric-api/", file = Path.Combine(Folder("fabric"), "fabric-api.jar"), newest; var o = JsonNode.Parse(File.ReadAllText(Sheet("fabric"))); var have = File.Exists(file) ? (string)o["api"] : null;
        try { newest = System.Text.RegularExpressions.Regex.Matches(System.Text.Encoding.UTF8.GetString(await Get(at + "maven-metadata.xml", stop)), "<version>([0-9A-Za-z.+_-]+)</version>").Select(m => m.Groups[1].Value).LastOrDefault(v => v.EndsWith("+" + Paths.Version)); } catch (Trouble t) when (t.Kind == "network") { return; } // the loader works without it
        if (newest == null || newest == have) return; tell(new("Getting Fabric API", -1)); Paths.Write(file, await Checked($"{at}{newest}/fabric-api-{newest}.jar", null, stop)); o["api"] = newest; o["mods"] = new JsonArray("fabric-api.jar"); Paths.Write(Sheet("fabric"), JsonSerializer.SerializeToUtf8Bytes(o, new JsonSerializerOptions { WriteIndented = true }));
    }
    /// The version that is there, or null when anything of it is missing.
    static string Installed(string loader)
    {
        try
        {
            var o = JsonNode.Parse(File.ReadAllText(Sheet(loader))); var dir = Folder(loader); if (o["file"] is { } f && !File.Exists(Path.Combine(dir, (string)f))) return null; foreach (var c in o["classes"] as JsonArray ?? []) if (!File.Exists(Path.Combine(dir, (string)c))) return null; return (string)o["version"];
        }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException or NullReferenceException) { return null; }
    }
    static void Done(string loader, string version, string main, IEnumerable<string> classes, string file)
    {
        var o = new JsonObject { ["loader"] = loader, ["version"] = version, ["main"] = main, ["classes"] = new JsonArray([.. classes.Select(c => (JsonNode)c)]), ["java"] = new JsonArray() }; if (file != null) o["file"] = file; Paths.Write(Sheet(loader), JsonSerializer.SerializeToUtf8Bytes(o, new JsonSerializerOptions { WriteIndented = true }));
    }

    static async Task<byte[]> Get(string url, CancellationToken stop)
    {
        for (int t = 0; ; ++t) try { using var time = CancellationTokenSource.CreateLinkedTokenSource(stop); time.CancelAfter(120_000); return await Web.Http.GetByteArrayAsync(url, time.Token); }
            catch (Exception e) when ((e is HttpRequestException or IOException or OperationCanceledException) && !stop.IsCancellationRequested) { if (t == 2) throw Web.NoNetwork(url); await Task.Delay(500 << t, stop); }
    }
    static async Task<JsonNode> Ask(string url, CancellationToken stop) { try { return JsonNode.Parse(await Get(url, stop)); } catch (JsonException) { throw new Trouble("list", "The list of versions looks wrong", "The answer of the mod loader's server could not be read. Try again later."); } }
    static Trouble NotYet(string loader) => new("mods", $"{Name(loader)} is not there yet", $"{Name(loader)} has no version for Minecraft {Paths.Version} at the moment. Choose another mod loader in the settings, or play without mods.");
    static string Sum(byte[] b) => Convert.ToHexStringLower(System.Security.Cryptography.SHA1.HashData(b));
    static async Task<byte[]> Checked(string url, string sha1, CancellationToken stop) // the checksum lies beside every file when the list does not say it
    {
        sha1 ??= System.Text.Encoding.ASCII.GetString(await Get(url + ".sha1", stop)).Trim().Split(' ')[0]; for (int t = 0; t < 3; ++t) { var b = await Get(url, stop); if (Sum(b).Equals(sha1, StringComparison.OrdinalIgnoreCase)) return b; } throw new Trouble("damaged", "A file arrives damaged", "A file of the mod loader does not match its checksum, even after several tries. Try again later.");
    }

    static async Task<(string, Func<Action<Step>, Task>)> Newest(string loader, CancellationToken stop)
    {
        if (loader == "fabric")
        {
            var all = await Ask(FabricList, stop) as JsonArray; var one = all?.FirstOrDefault(v => (bool?)v["loader"]?["stable"] == true) ?? all?.FirstOrDefault() ?? throw NotYet(loader); return ((string)one["loader"]["version"], tell => Fabric(one, tell, stop));
        }
        if (loader == "neoforge")
        {
            var v = ((await Ask(NeoList, stop))["versions"] as JsonArray)?.Select(x => (string)x).LastOrDefault(x => x.StartsWith(Paths.Version + ".")) ?? throw NotYet(loader); return (v, tell => Installer(loader, v, From(loader, v), "--install-server", tell, stop));
        }
        var p = (await Ask(ForgeList, stop))["promos"]; var f = (string)(p?[Paths.Version + "-recommended"] ?? p?[Paths.Version + "-latest"]) ?? throw NotYet(loader); return (f, tell => Installer(loader, f, From(loader, f), "--installServer", tell, stop));
    }

    /// "group.of.maker:thing:1.0" lies at group/of/maker/thing/1.0/thing-1.0.jar
    static string PathOf(string maven) { var p = maven.Split(':'); if (p.Length < 3 || p.Any(x => x == "" || x.Contains("..") || x.IndexOfAny(['/', '\\']) >= 0)) throw new Trouble("list", "The file list looks wrong", "A name in the mod loader's list leads out of the launcher's folder. Nothing was downloaded."); return $"{p[0].Replace('.', '/')}/{p[1]}/{p[2]}/{p[1]}-{p[2]}{(p.Length > 3 ? "-" + p[3] : "")}.jar"; }
    static async Task Fabric(JsonNode one, Action<Step> tell, CancellationToken stop)
    {
        var parts = new List<(string Name, string Sha)> { ((string)one["loader"]["maven"], null) }; foreach (var kind in new[] { "common", "server" }) foreach (var l in one["launcherMeta"]?["libraries"]?[kind] as JsonArray ?? []) parts.Add(((string)l["name"], (string)l["sha1"])); int n = 0; var classes = new List<string>();
        foreach (var (name, sha) in parts) { tell(new("Getting Fabric", (double)n++ / parts.Count)); var rel = PathOf(name); var file = Path.Combine(Folder("fabric"), "libraries", rel.Replace('/', '\\')); if (sha == null || !File.Exists(file) || await GameFiles.Hash(file, stop) != sha) Paths.Write(file, await Checked(FabricFiles + rel, sha, stop)); classes.Add("libraries/" + rel); }
        Done("fabric", (string)one["loader"]["version"], (string)one["launcherMeta"]?["mainClass"]?["server"] is { } m && m.Contains("Knot") ? m : "net.fabricmc.loader.impl.launch.knot.KnotServer", classes, null);
    }
    /// For what mods show on the screen (ModClient.cs) NeoForge and Forge change Minecraft's client too. Their installer makes that in a folder of ours that looks like Minecraft's; the player's own stays as it is. Only when a mod wants it, and once for every version.
    static async Task Client(string loader, Settings s, Action<Step> tell, CancellationToken stop)
    {
        if (loader is not ("neoforge" or "forge") || !ModClient.Wanted(loader)) return; var o = JsonNode.Parse(File.ReadAllText(Sheet(loader))); var v = (string)o["version"]; if ((string)o["client"] == v && ModClient.Theirs(loader) != null) return;
        var own = MinecraftFolder.Find(s); var game = MinecraftFolder.Places(own, $"versions/{Paths.Version}/client.jar").FirstOrDefault(File.Exists); var sheet = own == null ? null : Path.Combine(own, "versions", Paths.Version, Paths.Version + ".json"); if (game == null || !File.Exists(sheet) || Setup.Java() is not { } java) return;
        string dir = Path.Combine(Folder(loader), "client_files"), name = Name(loader), old = Path.Combine(dir, "versions", Paths.Version); tell(new($"Getting what {name} needs for the screen", -1)); var bytes = await Checked(From(loader, v), null, stop); if (Directory.Exists(dir)) Directory.Delete(dir, true); Directory.CreateDirectory(old);
        var jar = Path.Combine(dir, "installer.jar"); Paths.Write(jar, bytes); Paths.Write(Path.Combine(dir, "launcher_profiles.json"), "{\"profiles\":{},\"settings\":{},\"version\":3}"u8.ToArray()); File.Copy(sheet, Path.Combine(old, Paths.Version + ".json")); File.Copy(game, Path.Combine(old, Paths.Version + ".jar"));
        if (await Run(java, jar, loader == "forge" ? "--installClient" : "--install-client", dir, $"Setting up {name} for the screen, this takes a minute", name, tell, stop) != 0 || ModClient.Theirs(loader) == null) throw new Trouble("mods", name + " could not be set up", $"Its installer stopped with an error. What it said lies in {Path.Combine(dir, "installer.txt")}.");
        foreach (var f in new[] { jar, jar + ".log" }) try { File.Delete(f); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } Directory.Delete(old, true); // Minecraft's own two files are taken from the player's folder
        o["client"] = v; Paths.Write(Sheet(loader), JsonSerializer.SerializeToUtf8Bytes(o, new JsonSerializerOptions { WriteIndented = true }));
    }
    static string From(string loader, string v) => loader == "forge" ? $"{ForgeFiles}{Paths.Version}-{v}/forge-{Paths.Version}-{v}-installer.jar" : $"{NeoFiles}{v}/neoforge-{v}-installer.jar";
    static async Task<int> Run(string java, string jar, string how, string dir, string say, string name, Action<Step> tell, CancellationToken stop)
    {
        tell(new(say, -1)); using var p = new Process { StartInfo = new ProcessStartInfo(java) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true, WorkingDirectory = dir } }; foreach (var a in new[] { "-jar", jar, how, dir }) p.StartInfo.ArgumentList.Add(a);
        try { p.Start(); } catch (System.ComponentModel.Win32Exception) { throw new Trouble("mods", name + " could not be set up", "Windows could not start Java."); }
        using var _ = stop.Register(() => { try { p.Kill(true); } catch (InvalidOperationException) { } }); var said = p.StandardOutput.ReadToEndAsync(CancellationToken.None); var wrong = p.StandardError.ReadToEndAsync(CancellationToken.None); await p.WaitForExitAsync(CancellationToken.None); stop.ThrowIfCancellationRequested(); File.WriteAllText(Path.Combine(dir, "installer.txt"), await said + "\n" + await wrong); return p.ExitCode;
    }
    /// NeoForge and Forge change Minecraft's server themselves: their own installer does it, with files from their servers and from Mojang.
    static async Task Installer(string loader, string version, string url, string how, Action<Step> tell, CancellationToken stop)
    {
        string name = Name(loader), dir = Folder(loader); tell(new("Getting " + name, -1)); var jar = Path.Combine(dir, "installer.jar"); Paths.Write(jar, await Checked(url, null, stop)); var java = Setup.Java() ?? throw new Trouble("java", "Java was not found", "Start Minecraft: Java Edition once in the Minecraft Launcher: it brings the Java that the mod loader needs.");
        var ended = await Run(java, jar, how, dir, $"Setting up {name}, this takes a minute", name, tell, stop);
        var args = Directory.Exists(Path.Combine(dir, "libraries")) ? Directory.EnumerateFiles(Path.Combine(dir, "libraries"), "win_args.txt", SearchOption.AllDirectories).OrderByDescending(File.GetLastWriteTimeUtc).FirstOrDefault(f => f.Contains(version)) : null; if (ended != 0 || args == null) throw new Trouble("mods", name + " could not be set up", $"Its installer stopped with an error. What it said lies in {Path.Combine(dir, "installer.txt")}.");
        if (Directory.GetFiles(dir, "forge-*-shim.jar").FirstOrDefault() is { } small) args = Plain(small, args, name);
        try { File.Delete(jar); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } Done(loader, version, "", [], Path.GetRelativePath(dir, args).Replace('\\', '/'));
    }
    /// Forge's small starter looks for its files in the folder it is started in, and worlds are opened in another one: what it would do is written down with the files' places.
    static string Plain(string starter, string args, string name)
    {
        using var z = System.IO.Compression.ZipFile.OpenRead(starter); string[] Lines(string f) { using var r = new StreamReader((z.GetEntry(f) ?? throw new Trouble("mods", name + " could not be set up", "Its starter looks different from what the launcher knows.")).Open()); return r.ReadToEnd().Split('\n', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries); }
        var set = Lines("bootstrap-shim.properties").Select(l => l.Split('=', 2)).Where(p => p.Length == 2).ToDictionary(p => p[0].Trim(), p => p[1].Trim()); var files = Lines("bootstrap-shim.list").Select(l => l.Split('\t')).Where(p => p.Length == 3).Select(p => "libraries/" + p[2]).ToArray();
        if (!set.TryGetValue("Main-Class", out var main) || files.Length == 0) throw new Trouble("mods", name + " could not be set up", "Its starter looks different from what the launcher knows.");
        var ours = Path.Combine(Path.GetDirectoryName(args), "mcunreal_args.txt"); var java = File.ReadAllText(args); var at = java.IndexOf("-jar ", StringComparison.Ordinal); File.WriteAllText(ours, $"{(at < 0 ? "" : java[..at].Trim())}\n-cp\n{string.Join(';', files)}\n{main} {set.GetValueOrDefault("Arguments", "")}\n"); return ours;
    }
    public static void Open() { Directory.CreateDirectory(Jars); try { Process.Start(new ProcessStartInfo("explorer.exe", $"\"{Jars}\"") { UseShellExecute = false })?.Dispose(); } catch (System.ComponentModel.Win32Exception) { } }
}
