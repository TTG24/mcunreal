// ModClient.cs: many mods have a half that is written for Minecraft's own game: pages, keys, displays. For them the game starts the player's own Minecraft beside it, unseen (Net/MCShadow.cpp, Tools/shadow). Here stands how that is started: with the files that the Minecraft Launcher has brought, the mod loader and the mods.
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace MCUnrealLauncher;

static class ModClient
{
    static string Home(string loader) => Path.Combine(Mods.Folder(loader), "client"); static string Ours => Path.Combine(Paths.Content, "Data", "mcshadow.jar");

    /// The file with the arguments for Java, or null when no mod needs it or something for it is not there. Then the game does without, as before.
    public static string Prepare(Settings s, Player who)
    {
        try
        {
            var l = s.Mods; if (l == "none" || !File.Exists(Ours)) return null; var jars = Jars; if (!jars.Any(j => Needs(j, l))) return null; var home = Home(l); string U(string p) => p.Replace('\\', '/'); string Q(string a) => a.Contains(' ') ? $"\"{a}\"" : a;
            var dir = MinecraftFolder.Find(s); if (dir == null) return null; string At(string rel) => MinecraftFolder.Places(dir, rel).FirstOrDefault(File.Exists); var sheet = Path.Combine(dir, "versions", Paths.Version, Paths.Version + ".json"); var game = At($"versions/{Paths.Version}/client.jar"); if (game == null || !File.Exists(sheet)) return null;
            var v = JsonNode.Parse(File.ReadAllText(sheet)); Directory.CreateDirectory(Path.Combine(home, "natives")); Options(home); var natives = U(Path.Combine(home, "natives")); var libs = Libraries(v, Path.Combine(dir, "libraries")); if (libs == null) return null; List<string> path, java = [], last = []; string main;
            if (l == "fabric")
            {
                var o = JsonNode.Parse(File.ReadAllText(Path.Combine(Mods.Folder(l), "loader.json"))); path = [.. o["classes"].AsArray().Select(c => Path.Combine(Mods.Folder(l), (string)c)), .. libs.Values, game]; main = "net.fabricmc.loader.impl.launch.knot.KnotClient";
                java.Add("-Dfabric.addMods=" + U(string.Join(';', new[] { Ours }.Concat((o["mods"] as JsonArray ?? []).Select(m => Path.Combine(Mods.Folder(l), (string)m))).Concat(jars))));
            }
            else
            {
                var of = Theirs(l); if (of == null) return null; var t = JsonNode.Parse(File.ReadAllText(of)); var at = Path.Combine(Mods.Folder(l), "client_files", "libraries"); var more = Libraries(t, at); if (more == null) return null; foreach (var m in more.Keys) libs.Remove(m); path = [.. more.Values, .. libs.Values, game]; main = (string)t["mainClass"];
                foreach (var arg in t["arguments"]["jvm"] as JsonArray ?? []) if (arg is JsonValue) java.Add(((string)arg).Replace("${library_directory}", U(at)).Replace("${classpath_separator}", ";").Replace("${version_name}", Paths.Version)); foreach (var arg in t["arguments"]["game"] as JsonArray ?? []) if (arg is JsonValue) last.Add((string)arg);
                var there = Directory.CreateDirectory(Path.Combine(home, "mods")).FullName; var want = jars.Append(Ours).ToDictionary(Path.GetFileName, StringComparer.OrdinalIgnoreCase); foreach (var f in Directory.GetFiles(there, "*.jar")) if (!want.ContainsKey(Path.GetFileName(f))) File.Delete(f); // these two look for their mods in a folder of their own
                foreach (var (name, from) in want) { var to = Path.Combine(there, name); if (!File.Exists(to) || new FileInfo(to).Length != new FileInfo(from).Length || File.GetLastWriteTimeUtc(to) != File.GetLastWriteTimeUtc(from)) File.Copy(from, to, true); }
                Directory.CreateDirectory(Path.Combine(home, "config")); File.WriteAllText(Path.Combine(home, "config", "fml.toml"), "earlyWindowControl = false\nversionCheck = false\n");
            }
            string[] a = ["-Dfabric.noGui=true", "-Djava.awt.headless=true", "-Xmx2G", "-XX:+UseSerialGC", "-XX:+UseCompactObjectHeaders", "-Xss1M", "--enable-native-access=ALL-UNNAMED", "--sun-misc-unsafe-memory-access=allow", "--add-exports", "java.base/jdk.internal.misc=ALL-UNNAMED", .. new[] { "java.library.path", "org.lwjgl.system.SharedLibraryExtractPath", "io.netty.native.workdir", "jna.tmpdir" }.Select(k => $"-D{k}={natives}"),
                "-Dhttps.proxyHost=127.0.0.1", "-Dhttps.proxyPort=9", "-Dhttp.proxyHost=127.0.0.1", "-Dhttp.proxyPort=9", // it has no account, and Minecraft itself reaches nobody: MCUnreal talks to the server. Mods may ask their own servers (Tools/shadow, Extras.net)
                .. Paths.Test != null ? new[] { "-Dmcunreal.shadow.offline=true" } : [], .. java, "-cp", U(string.Join(';', path)), main, "--username", who.Name, "--version", Paths.Version, "--gameDir", U(home), "--resourcePackDir", U(Path.Combine(Paths.Saved, "resourcepacks")), "--assetsDir", U(Path.Combine(dir, "assets")), "--assetIndex", (string)v["assetIndex"]["id"],
                "--uuid", who.Id.Replace("-", ""), "--accessToken", "0", "--versionType", "release", "--width", "1280", "--height", "720", "--proxyHost", "127.0.0.1", "--proxyPort", "9", .. last];
            var file = Path.Combine(home, "start.txt"); Paths.Write(file, new UTF8Encoding(false).GetBytes(string.Join('\n', a.Select(Q)) + "\n")); return file;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException or NullReferenceException) { return null; }
    }
    static string[] Jars => Directory.Exists(Mods.Jars) ? [.. Directory.GetFiles(Mods.Jars, "*.jar").Where(f => !Path.GetFileName(f).StartsWith("mcunreal-")).Order()] : [];
    /// Whether the client's files of NeoForge or Forge are wanted: they are fetched only then (Mods.cs).
    public static bool Wanted(string loader) => File.Exists(Ours) && Jars.Any(j => Needs(j, loader));
    /// What NeoForge or Forge has written down about its client.
    public static string Theirs(string loader) { var d = Path.Combine(Mods.Folder(loader), "client_files", "versions"); return Directory.Exists(d) ? Directory.GetDirectories(d).Where(p => Path.GetFileName(p) != Paths.Version).Select(p => Path.Combine(p, Path.GetFileName(p) + ".json")).FirstOrDefault(File.Exists) : null; }
    /// The jars of a version by what they are, so that a newer one can take the place of an older; null when one is missing.
    static Dictionary<string, string> Libraries(JsonNode v, string at)
    {
        var all = new Dictionary<string, string>(); foreach (var l in v["libraries"].AsArray()) { var name = (string)l["name"]; if (!Allowed(l) || name.Contains("arm64")) continue; var f = Path.Combine(at, ((string)l["downloads"]["artifact"]["path"]).Replace('/', '\\')); if (!File.Exists(f)) return null; var p = name.Split(':'); all[$"{p[0]}:{p[1]}:{(p.Length > 3 ? p[3] : "")}"] = f; } return all;
    }
    static bool Allowed(JsonNode l) { var rules = l["rules"] as JsonArray; if (rules == null) return true; bool yes = false; foreach (var r in rules) { var os = (string)r["os"]?["name"]; if (os == null || os == "windows") yes = (string)r["action"] == "allow"; } return yes; }
    /// Does this mod bring anything for the player's own game? NeoForge and Forge do not write it down, so there every mod may.
    static bool Needs(string jar, string loader)
    {
        try
        {
            using var z = ZipFile.OpenRead(jar); if (loader != "fabric") return z.GetEntry("META-INF/" + (loader == "neoforge" ? "neoforge.mods.toml" : "mods.toml")) != null; if (z.GetEntry("fabric.mod.json") is not { } e) return false; using var r = new StreamReader(e.Open()); var o = JsonNode.Parse(r.ReadToEnd(), null, new JsonDocumentOptions { AllowTrailingCommas = true, CommentHandling = JsonCommentHandling.Skip });
            if ((string)o["environment"] == "server") return false; if ((string)o["environment"] == "client" || o["entrypoints"]?["client"] != null) return true; return (o["mixins"] as JsonArray ?? []).Any(m => m is JsonObject c && (string)c["environment"] == "client");
        }
        catch (Exception e) when (e is IOException or InvalidDataException or JsonException or InvalidOperationException) { return false; }
    }
    /// Its own settings stay as the mods have left them; only what must be so is put right before every start: no sound, few pictures, nothing to click away.
    static void Options(string home)
    {
        var file = Path.Combine(home, "options.txt"); var must = new Dictionary<string, string> { ["soundCategory_master"] = "0.0", ["maxFps"] = "60", ["onboardAccessibility"] = "false", ["skipMultiplayerWarning"] = "true", ["pauseOnLostFocus"] = "false", ["tutorialStep"] = "none", ["renderDistance"] = "8", ["narrator"] = "0" };
        var game = Path.Combine(Paths.Saved, "options.txt"); if (File.Exists(game)) foreach (var l in File.ReadAllLines(game)) { var at = l.IndexOf(':'); if (at < 1) continue; var k = l[..at]; if (k.StartsWith("key_") || k is "lang" or "resourcePacks" or "incompatibleResourcePacks" or "advancedItemTooltips" or "forceUnicodeFont") must[k] = l[(at + 1)..]; } // the players' keys, language and packs hold there too
        var lines = File.Exists(file) ? File.ReadAllLines(file).Where(l => !must.ContainsKey(l.Split(':')[0])).ToList() : []; lines.AddRange(must.Select(m => m.Key + ":" + m.Value)); File.WriteAllText(file, string.Join('\n', lines) + "\n");
    }
}
