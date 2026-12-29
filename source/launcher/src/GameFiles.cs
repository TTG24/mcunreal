// GameFiles.cs: gets Minecraft 26.4.1 from Mojang's servers and checks every file by size and SHA-1. Broken downloads go on where they stopped.
using System.Collections.Concurrent;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace MCUnrealLauncher;

record Wanted(string Url, string Path, long Size, string Sha1);
record Step(string Words, double Part);                                  // Part 0..1, or -1 when unknown

class GameFiles(Action<Step> tell, string minecraft = null)
{
    readonly ConcurrentDictionary<string, string> good = LoadStamps();      // file -> size, time and SHA-1 at its last full check
    public int Taken, Fetched, Resumed, Repaired, Checked;
    static string StampFile => Path.Combine(Paths.Files, "checked.json");
    static ConcurrentDictionary<string, string> LoadStamps() { try { return JsonSerializer.Deserialize<ConcurrentDictionary<string, string>>(File.ReadAllText(StampFile)) ?? new(); } catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { return new(); } }
    static string Stamp(FileInfo f, string sha) => $"{f.Length} {f.LastWriteTimeUtc.Ticks} {sha}";
    static string Full(string rel) => System.IO.Path.Combine(Paths.Files, rel.Replace('/', '\\'));
    static string Str(JsonNode n) => (string)n ?? throw new Trouble("list", "The file list looks wrong", "Mojang's list of files could not be read. Try again later.");
    static bool IsSha(string s) => s.Length == 40 && s.All(char.IsAsciiHexDigit);

    /// Everything: lists, game, server, libraries, languages, sounds.
    public async Task Run(CancellationToken stop)
    {
        tell(new("Checking files", -1));
        try
        {
            var game = new List<Wanted>(); var rest = new List<Wanted>(); var sounds = new List<Wanted>();
            var manifest = await List(Web.Manifest, null, 0, System.IO.Path.Combine("versions", "version_manifest_v2.json"), stop);
            var entry = (manifest["versions"] as JsonArray)?.FirstOrDefault(v => (string)v?["id"] == Paths.Version) ?? throw new Trouble("list", "This version is gone", $"Mojang's list no longer has Minecraft {Paths.Version}, which MCUnreal needs.");
            var version = await List(Web.Allowed(Str(entry["url"])), Str(entry["sha1"]), 0, $"versions/{Paths.Version}/{Paths.Version}.json", stop);
            foreach (var k in new[] { "client", "server" }) game.Add(One(version["downloads"]?[k], $"versions/{Paths.Version}/{k}.jar"));
            foreach (var l in version["libraries"] as JsonArray ?? []) if (ForWindows(l) && l["downloads"]?["artifact"] is JsonObject a) game.Add(One(a, "libraries/" + Safe(Str(a["path"]))));
            var ix = version["assetIndex"]; var id = Safe(Str(ix?["id"])); var index = await List(Web.Allowed(Str(ix["url"])), Str(ix["sha1"]), (long)ix["size"], $"assets/indexes/{id}.json", stop);
            var seen = new HashSet<string>();
            foreach (var (name, o) in index["objects"] as JsonObject ?? [])
            {
                var h = Str(o["hash"]); if (!IsSha(h)) throw new Trouble("list", "The file list looks wrong", "Mojang's list of files could not be read. Try again later."); if (name.StartsWith("icons/") || !seen.Add(h)) continue;     // the game's window pictures are not used
                (name.StartsWith("minecraft/sounds/") ? sounds : rest).Add(new($"{Web.Assets}/{h[..2]}/{h}", $"assets/objects/{h[..2]}/{h}", (long)o["size"], h));
            }
            var all = new[] { ("Getting the game", game), ("Getting languages", rest), ("Getting sounds", sounds) }; long total = all.Sum(g => g.Item2.Sum(w => w.Size)), done = 0;
            var lack = new List<(string, List<Wanted>)>(); int n = 0, count = all.Sum(g => g.Item2.Count);
            foreach (var (words, list) in all)
            {
                var bag = new ConcurrentBag<Wanted>();
                await Parallel.ForEachAsync(list, new ParallelOptions { MaxDegreeOfParallelism = Math.Clamp(Environment.ProcessorCount / 2, 2, 8), CancellationToken = stop }, async (w, c) =>
                {
                    if (await IsGood(w, c)) Interlocked.Add(ref done, w.Size); else bag.Add(w);
                    int i = Interlocked.Increment(ref n); if (i % 50 == 0 || i == count) tell(new("Checking files", (double)i / count));
                });
                lack.Add((words, [.. bag]));
            }
            long need = lack.Sum(l => l.Item2.Sum(w => w.Size)); var free = new DriveInfo(System.IO.Path.GetPathRoot(Paths.Files)).AvailableFreeSpace;
            if (need > 0 && free < need + 1_500_000_000L) throw new Trouble("space", "Not enough space", $"The game's files need {(need + 1_500_000_000L) / 1e9:0.0} GB on drive {System.IO.Path.GetPathRoot(Paths.Files)}, but only {free / 1e9:0.0} GB are free.");
            foreach (var (words, list) in lack)
            {
                if (list.Count == 0) continue; long mine = 0, all1 = list.Sum(w => w.Size); long last = 0;
                void Got(long b) { long m = Interlocked.Add(ref mine, b), t = Environment.TickCount64, l = Interlocked.Read(ref last); if (t - l > 60 && Interlocked.CompareExchange(ref last, t, l) == l) tell(new($"{words}, {Math.Min(99, Math.Max(0, 100 * m / Math.Max(1, all1)))}%", Math.Clamp((double)(Interlocked.Read(ref done) + m) / total, 0, 1))); }
                Got(0); await Parallel.ForEachAsync(list.OrderByDescending(w => w.Size), new ParallelOptions { MaxDegreeOfParallelism = 8, CancellationToken = stop }, async (w, c) => await Fetch(w, Got, c));
                done += all1;
            }
        }
        finally { try { Paths.Write(StampFile, JsonSerializer.SerializeToUtf8Bytes(good)); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } }
    }
    static Wanted One(JsonNode n, string path) { var sha = Str(n?["sha1"]); if (!IsSha(sha)) throw new Trouble("list", "The file list looks wrong", "Mojang's list of files could not be read. Try again later."); return new(Web.Allowed(Str(n["url"])), path, (long)n["size"], sha); }
    static string Safe(string rel) => rel.Contains("..") || rel.Contains(':') || rel.Contains('\\') || rel.StartsWith('/') ? throw new Trouble("list", "The file list looks wrong", "A file name in the list leads out of the launcher's folder. Nothing was downloaded.") : rel;
    static bool ForWindows(JsonNode l)
    {
        if ((string)l["name"] is { } n && (n.EndsWith("-arm64") || n.EndsWith("-x86"))) return false; if (l["rules"] is not JsonArray rules) return true; bool ok = false;
        foreach (var r in rules) if (r["os"] == null || (string)r["os"]["name"] is null or "windows") ok = (string)r["action"] == "allow"; return ok;
    }

    /// A small list file. With a known SHA-1 the copy on disk is enough; the manifest is always asked for, and the last one serves when there is no internet.
    async Task<JsonObject> List(string url, string sha, long size, string rel, CancellationToken stop)
    {
        var file = Full(rel); if (sha != null && File.Exists(file) && await Hash(file, stop) == sha) return Parse(await File.ReadAllBytesAsync(file, stop));
        for (int t = 0; ; ++t)
            try
            {
                using var time = CancellationTokenSource.CreateLinkedTokenSource(stop); time.CancelAfter(30_000); var b = await Web.Http.GetByteArrayAsync(url, time.Token);
                if (sha != null && (Convert.ToHexStringLower(SHA1.HashData(b)) != sha || (size > 0 && b.Length != size))) { if (t < 2) continue; throw new Trouble("damaged", "A file arrives damaged", "A list from Mojang does not match its checksum. Try again later."); }
                var o = Parse(b); Paths.Write(file, b); return o;
            }
            catch (Exception e) when ((e is HttpRequestException or IOException or OperationCanceledException) && !stop.IsCancellationRequested) { if (t < 2) { await Task.Delay(500 << t, stop); continue; } if (sha == null && File.Exists(file)) return Parse(await File.ReadAllBytesAsync(file, stop)); throw Web.NoNetwork(url); }
    }
    static JsonObject Parse(byte[] b) { try { return JsonNode.Parse(b) as JsonObject ?? throw new JsonException(); } catch (JsonException) { throw new Trouble("list", "The file list looks wrong", "Mojang's list of files could not be read. Try again later."); } }

    public static async Task<string> Hash(string file, CancellationToken stop) { await using var s = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 17, FileOptions.Asynchronous | FileOptions.SequentialScan); return Convert.ToHexStringLower(await SHA1.HashDataAsync(s, stop)); }
    async Task<bool> IsGood(Wanted w, CancellationToken stop)
    {
        var f = new FileInfo(Full(w.Path)); if (!f.Exists) return false; if (f.Length == w.Size && good.TryGetValue(w.Path, out var s) && s == Stamp(f, w.Sha1)) return true;   // unchanged since its last full check
        Interlocked.Increment(ref Checked); if (f.Length == w.Size && await Hash(f.FullName, stop) == w.Sha1) { good[w.Path] = Stamp(f, w.Sha1); return true; }
        Interlocked.Increment(ref Repaired); f.Delete(); return false;                                                                                                        // damaged: get it again
    }

    /// The Minecraft Launcher may have the same file already: copied from there when size and SHA-1 are right, so nothing is loaded twice.
    async Task<bool> Take(Wanted w, string file, CancellationToken stop)
    {
        foreach (var from in MinecraftFolder.Places(minecraft, w.Path))
            try
            {
                var f = new FileInfo(from); if (!f.Exists || f.Length != w.Size) continue; var copy = file + ".copy"; File.Copy(from, copy, true); if (await Hash(copy, stop) != w.Sha1) { File.Delete(copy); continue; }
                File.SetAttributes(copy, FileAttributes.Normal); File.Move(copy, file, true); good[w.Path] = Stamp(new FileInfo(file), w.Sha1); Interlocked.Increment(ref Taken); return true;
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return false;
    }

    async Task Fetch(Wanted w, Action<long> got, CancellationToken stop)
    {
        string file = Full(w.Path), part = file + ".part"; Directory.CreateDirectory(System.IO.Path.GetDirectoryName(file)); long counted = 0; Trouble why = null; if (await Take(w, file, stop)) { got(w.Size); return; }
        for (int t = 0; t < 5; ++t)
        {
            if (t > 0) await Task.Delay(300 << t, stop);
            try
            {
                long have = File.Exists(part) ? new FileInfo(part).Length : 0; if (have > w.Size) { File.Delete(part); have = 0; }
                if (have < w.Size)
                {
                    using var q = new HttpRequestMessage(HttpMethod.Get, w.Url); if (have > 0) q.Headers.Range = new RangeHeaderValue(have, null);
                    using var r = await Web.Http.SendAsync(q, HttpCompletionOption.ResponseHeadersRead, stop).WaitAsync(TimeSpan.FromSeconds(30), stop);
                    if (r.StatusCode == HttpStatusCode.PartialContent && r.Content.Headers.ContentRange?.From == have) Interlocked.Increment(ref Resumed); else if (r.StatusCode == HttpStatusCode.OK) have = 0; else { if (r.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable) File.Delete(part); throw new HttpRequestException("answer " + (int)r.StatusCode); }
                    got(have - counted); counted = have;
                    await using var o = new FileStream(part, have > 0 ? FileMode.Append : FileMode.Create, FileAccess.Write, FileShare.None, 1 << 16, FileOptions.Asynchronous); await using var s = await r.Content.ReadAsStreamAsync(stop); var buf = new byte[1 << 16];
                    while (true)
                    {
                        using var quiet = CancellationTokenSource.CreateLinkedTokenSource(stop); quiet.CancelAfter(30_000); int k = await s.ReadAsync(buf, quiet.Token); if (k == 0) break;
                        if ((have += k) > w.Size) throw new IOException("too long"); await o.WriteAsync(buf.AsMemory(0, k), stop); got(k); counted += k;
                    }
                }
                else { got(have - counted); counted = have; }
                if (new FileInfo(part).Length < w.Size) throw new IOException("cut off");
                if (await Hash(part, stop) != w.Sha1) { File.Delete(part); got(-counted); counted = 0; Interlocked.Increment(ref Repaired); why = new Trouble("damaged", "A file arrives damaged", "One of Mojang's files does not match its checksum, even after several tries. Try again later."); continue; }
                File.Move(part, file, true); good[w.Path] = Stamp(new FileInfo(file), w.Sha1); Interlocked.Increment(ref Fetched); return;
            }
            catch (Exception e) when ((e is HttpRequestException or IOException or OperationCanceledException or TimeoutException) && !stop.IsCancellationRequested) { why = Web.NoNetwork(w.Url); }
        }
        throw why ?? Web.NoNetwork(w.Url);
    }
}
