// Pack.cs: the game itself, from the releases of MCUnreal on GitHub. mcunreal.json there says what the newest version is, how big its files are and their SHA-256. Nothing of Mojang is in it: Minecraft's files come from
// Mojang (GameFiles.cs) and are made ready on this computer (Setup.cs).
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
namespace MCUnrealLauncher;

record Piece(string File, long Size, string Sha256);
record Release(string Version, string Tag, Piece Game, Piece Launcher, string Files, string[] News) { public string Name => Version.Trim(); public string Build => Game.Sha256[..16]; }         // Files: the version of the file builder; another one = Minecraft's files have to be made anew

static class Pack
{
    static string Base => Paths.Test is { } t ? t + "/releases" : "https://github.com/TTG24/mcunreal/releases";
    static readonly string[] Hosts = ["github.com", "objects.githubusercontent.com", "release-assets.githubusercontent.com"];
    static string HomeFile => Path.Combine(Paths.Project, Paths.Mark);
    static JsonObject Mark() { try { return JsonNode.Parse(File.ReadAllText(HomeFile)) as JsonObject ?? []; } catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { return []; } }
    public static string Have => ((string)Mark()["version"])?.Trim(); public static string HaveFiles => (string)Mark()["files"];
    static void Note(string key, string value) { var o = Mark(); o[key] = value; Paths.Write(HomeFile, JsonSerializer.SerializeToUtf8Bytes(o, new JsonSerializerOptions { WriteIndented = true })); }
    /// The same version can come out again with other files: then the build differs. A folder made by a launcher that did not note the build yet is told by the version text as it stands in mcunreal.json.
    public static bool IsNew(Release r) { var m = Mark(); if ((string)m["build"] is { } b) return b != r.Build; if ((string)m["version"] != r.Version) return true; Note("build", r.Build); return false; }
    /// An update has two halves: the new program, then Minecraft's files made anew for it. "due" stands in the folder from the first half on until the second is done, so an update that was paused or closed in between is finished and not played with the old files (that happened with 1.0.8).
    public static string Due => (string)Mark()["due"];
    public static void FilesMade(string files) { var o = Mark(); o["files"] = files; o.Remove("due"); Paths.Write(HomeFile, JsonSerializer.SerializeToUtf8Bytes(o, new JsonSerializerOptions { WriteIndented = true })); }
    /// The newest version is here, but its files were made for another one: a launcher before 1.0.9 has left an update half done.
    public static bool HalfDone(Release r) { if (IsNew(r) || r.Files == "" || HaveFiles == r.Files) return false; if (Due != r.Files) Note("due", r.Files); return true; }

    /// GitHub sends a download on to its file servers; only those are followed.
    static async Task<HttpResponseMessage> Get(string url, long from, CancellationToken stop)
    {
        for (int hop = 0; hop < 6; ++hop)
        {
            if (Paths.Test != null ? !url.StartsWith(Paths.Test + "/") : !(Uri.TryCreate(url, UriKind.Absolute, out var u) && u.Scheme == "https" && u.IsDefaultPort && Hosts.Contains(u.Host))) throw new Trouble("address", "Unexpected address", "The download leads to a server that does not belong to GitHub. Nothing was loaded from it.");
            using var q = new HttpRequestMessage(HttpMethod.Get, url); if (from > 0) q.Headers.Range = new RangeHeaderValue(from, null); var r = await Web.Http.SendAsync(q, HttpCompletionOption.ResponseHeadersRead, stop).WaitAsync(TimeSpan.FromSeconds(30), stop);
            if ((int)r.StatusCode is < 300 or > 399 || r.Headers.Location is not { } l) return r; r.Dispose(); url = new Uri(new Uri(url), l).AbsoluteUri;
        }
        throw new HttpRequestException("too many turns");
    }
    static Piece Read(JsonNode n) { string f = (string)n?["file"], h = (string)n?["sha256"]; long s = (long?)n?["size"] ?? 0; return f != null && Regex.IsMatch(f, @"^[A-Za-z0-9._-]{1,80}$") && h != null && Regex.IsMatch(h, "^[0-9a-f]{64}$") && s is > 0 and < 4_000_000_000 ? new(f, s, h) : throw new JsonException("piece"); }
    /// What is new, at most three short lines for the notice. Only shown as text.
    static string[] Lines(JsonNode n) => n is JsonArray a ? [.. a.OfType<JsonValue>().Select(v => v.TryGetValue(out string t) ? new string([.. t.Where(c => !char.IsControl(c))]).Trim() : "").Where(t => t.Length is > 0 and <= 70).Take(3)] : [];
    /// What is the newest version? null = GitHub cannot be reached right now.
    public static async Task<Release> Newest(CancellationToken stop)
    {
        try
        {
            using var time = CancellationTokenSource.CreateLinkedTokenSource(stop); time.CancelAfter(15_000); using var r = await Get(Base + "/latest/download/mcunreal.json", 0, time.Token); if (!r.IsSuccessStatusCode || r.Content.Headers.ContentLength > 100_000) return null; var o = JsonNode.Parse(await r.Content.ReadAsStringAsync(time.Token)); string v = (string)o["version"], tag = (string)o["tag"];
            return v != null && Regex.IsMatch(v, @"^\d{1,4}(\.\d{1,4}){1,3}$") && tag != null && Regex.IsMatch(tag, @"^[A-Za-z0-9._-]{1,40}$") ? new(v, tag, Read(o["game"]), Read(o["launcher"]), (string)o["files"] ?? "", Lines(o["news"])) : null;
        }
        catch (Exception e) when (e is HttpRequestException or IOException or TimeoutException or JsonException or InvalidOperationException or FormatException || e is OperationCanceledException && !stop.IsCancellationRequested) { return null; }
    }
    static async Task<string> Sha(string file, CancellationToken stop) { await using var s = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 17, FileOptions.Asynchronous | FileOptions.SequentialScan); return Convert.ToHexStringLower(await SHA256.HashDataAsync(s, stop)); }

    /// One file of a release, checked by size and SHA-256. A broken download goes on where it stopped. Some of GitHub's lines crawl at 10 KB/s while the next one is fast: a crawling one is left for a new one, at most eight times, so that a slow connection at home still gets there.
    static async Task<string> Fetch(Release r, Piece p, string words, Action<Step> tell, CancellationToken stop)
    {
        var dir = Path.Combine(Paths.Data, "download"); Directory.CreateDirectory(dir); string file = Path.Combine(dir, p.Sha256[..16] + "-" + p.File), part = file + ".part"; if (File.Exists(file) && new FileInfo(file).Length == p.Size && await Sha(file, stop) == p.Sha256) return file; foreach (var f in Directory.GetFiles(dir).Where(f => f != part && f != file)) File.Delete(f); bool damaged = false; long last = 0; int left = 0;
        for (int t = 0; t < 6; ++t)
        {
            if (t > 0) await Task.Delay(400 << t, stop);
            try
            {
                long have = File.Exists(part) ? new FileInfo(part).Length : 0; if (have > p.Size) { File.Delete(part); have = 0; }
                if (have < p.Size)
                {
                    using var a = await Get($"{Base}/download/{r.Tag}/{p.File}", have, stop); if (a.StatusCode == HttpStatusCode.OK) have = 0; else if (a.StatusCode != HttpStatusCode.PartialContent || a.Content.Headers.ContentRange?.From != have) { if (a.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable) File.Delete(part); throw new HttpRequestException("answer " + (int)a.StatusCode); }
                    await using var o = new FileStream(part, have > 0 ? FileMode.Append : FileMode.Create, FileAccess.Write, FileShare.None, 1 << 17, FileOptions.Asynchronous); await using var s = await a.Content.ReadAsStreamAsync(stop); var b = new byte[1 << 17]; long since = Environment.TickCount64, had = have;
                    while (true)
                    {
                        using var quiet = CancellationTokenSource.CreateLinkedTokenSource(stop); quiet.CancelAfter(30_000); int k = await s.ReadAsync(b, quiet.Token); if (k == 0) break; if ((have += k) > p.Size) throw new IOException("too long"); await o.WriteAsync(b.AsMemory(0, k), stop);
                        if (Environment.TickCount64 - since is var ms && ms > 6000) { if (left < 8 && (have - had) * 1000 / ms < 100_000) { ++left; t = -1; throw new IOException("crawls"); } since = Environment.TickCount64; had = have; }
                        if (Environment.TickCount64 - last > 80) { last = Environment.TickCount64; tell(new($"{words}, {Math.Min(99, 100 * have / p.Size)}%", (double)have / p.Size)); }
                    }
                }
                if (new FileInfo(part).Length < p.Size) throw new IOException("cut off"); tell(new("Checking what arrived", -1)); if (await Sha(part, stop) != p.Sha256) { File.Delete(part); damaged = true; continue; } File.Move(part, file, true); return file;
            }
            catch (Exception e) when ((e is HttpRequestException or IOException or OperationCanceledException or TimeoutException) && !stop.IsCancellationRequested) { damaged = false; }
        }
        throw damaged ? new Trouble("damaged", "The download arrives damaged", "MCUnreal's file on GitHub does not match its checksum, even after several tries. Try again later.") : Web.NoNetwork(Base);
    }

    /// Loads and unpacks the game. The old version stays until the new one is complete; Minecraft's files that were made on this computer move over.
    public static async Task Install(Release r, Action<Step> tell, CancellationToken stop)
    {
        if (new DriveInfo(Path.GetPathRoot(Paths.Project)).AvailableFreeSpace is var free && free < r.Game.Size * 3 + 300_000_000) throw new Trouble("space", "Not enough space", $"MCUnreal needs {(r.Game.Size * 3 + 300_000_000) / 1e9:0.0} GB for this step on drive {Path.GetPathRoot(Paths.Project)}, but only {free / 1e9:0.0} GB are free.");
        var zip = await Fetch(r, r.Game, "Getting MCUnreal", tell, stop); string game = Path.Combine(Paths.GameProject, "Game"), fresh = game + ".new", tools = Path.Combine(Paths.Launcher, "setup"), toolsNew = tools + ".new"; foreach (var d in new[] { fresh, toolsNew }) if (Directory.Exists(d)) Directory.Delete(d, true);
        try { await Task.Run(Unpack, stop); } catch (InvalidDataException) { File.Delete(zip); throw new Trouble("damaged", "The package cannot be opened", "MCUnreal's file on GitHub is damaged. Try again later."); }
        void Unpack()
        {
            using var z = ZipFile.OpenRead(zip); long all = Math.Max(1, z.Entries.Sum(e => e.Length)), n = 0, last = 0; if (all > 6_000_000_000) throw new Trouble("damaged", "The package looks wrong", "It is far bigger than MCUnreal can be. Nothing was unpacked.");
            foreach (var e in z.Entries)
            {
                stop.ThrowIfCancellationRequested(); if (e.FullName.EndsWith('/')) continue; string to = e.FullName.StartsWith("game/") ? Path.Combine(fresh, e.FullName[5..]) : e.FullName.StartsWith("setup/") ? Path.Combine(toolsNew, e.FullName[6..]) : null, root = e.FullName.StartsWith("game/") ? fresh : toolsNew; if (to == null) continue;
                to = Path.GetFullPath(to); if (!to.StartsWith(root + "\\", StringComparison.OrdinalIgnoreCase)) throw new Trouble("damaged", "The package looks wrong", "A file name in it leads out of MCUnreal's folder. Nothing was changed."); Directory.CreateDirectory(Path.GetDirectoryName(to)); e.ExtractToFile(to, true); n += e.Length;
                if (Environment.TickCount64 - last > 80) { last = Environment.TickCount64; tell(new($"Unpacking, {100 * n / all}%", (double)n / all)); }
            }
            if (!File.Exists(Path.Combine(fresh, "MCUnreal", "Binaries", "Win64", "MCUnreal.exe")) || !File.Exists(Path.Combine(toolsNew, "setup.bin"))) throw new Trouble("damaged", "The package is not complete", "MCUnreal's file on GitHub lacks a part. Try again later.");
            var made = Path.Combine(game, "MCUnreal", "Content", "MCUnreal"); if (Directory.Exists(made)) { var keep = Path.Combine(fresh, "MCUnreal", "Content", "MCUnreal"); if (Directory.Exists(keep)) Directory.Delete(keep, true); Directory.CreateDirectory(Path.GetDirectoryName(keep)); Directory.Move(made, keep); }
            if (Directory.Exists(game)) Directory.Delete(game, true); Directory.Move(fresh, game); if (Directory.Exists(tools)) Directory.Delete(tools, true); Directory.Move(toolsNew, tools);
        }
        if (r.Files != "" && r.Files != HaveFiles) Note("due", r.Files); Note("version", r.Version); Note("build", r.Build); try { File.Delete(zip); } catch (IOException) { }
    }
    /// A newer launcher takes the place of this one; it runs from the next start on. False = this one is the newest.
    public static async Task<bool> NewLauncher(Release r, Action<Step> tell, CancellationToken stop)
    {
        var me = Path.Combine(Paths.Project, Home.Exe); if (!File.Exists(me) || await Sha(me, stop) == r.Launcher.Sha256) return false; var file = await Fetch(r, r.Launcher, "Getting the new launcher", tell, stop); Home.Aside(me); File.Move(file, me); return true;
    }
}
