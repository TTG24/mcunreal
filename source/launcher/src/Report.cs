// Report.cs: a crash report, made only when the player asks for it and sent only when he presses Send.
// It is not a cleaned log. Only lines whose whole form is known get in, with numbers in the places where numbers belong; everything else stays out. What is shown is what is sent.
using System.IO;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
namespace MCUnrealLauncher;

/// What the launcher itself knows about the run that just ended.
record Run(DateTime Ended, int Seconds, int Code, Dictionary<string, long> Bases);

class Report
{
    public const int MostBytes = 24 * 1024, MostComment = 1000; const int Frames = 60, Lines = 40;
    static string Address => Paths.Test is { } t ? t + "/api/crash" : "https://mcunreal.sommnas.org/api/crash";
    public readonly string Id = NewId(); readonly JsonObject body; readonly List<string> secrets; string comment = "";
    /// A number to name the report by. Random, made for this report only.
    static string NewId() { const string abc = "23456789ABCDEFGHJKMNPQRSTVWXYZ"; var c = new char[9]; for (int i = 0; i < 9; ++i) c[i] = i == 4 ? '-' : abc[RandomNumberGenerator.GetInt32(abc.Length)]; return new(c); }

    // ---- the log lines that may go along: the whole line must fit, # stands for a number. {..} is left out: it says where the player is, or a path.
    const string N = @"-?\d+(?:\.\d+)?";
    static readonly (Regex Form, string Keep)[] Harmless = [.. new[]
    {
        "GPUTERRAIN: # columns, # quads, # of # clusters drawn, # MB in # blocks, # refused, radius # of #, card # of # MB, water # columns (# normal chunks, # with their own), glass #",
        "GPUTERRAIN: # columns, # quads, # of # clusters drawn, # MB in # blocks, # refused, radius # of #, card # of # MB, water # columns, glass #, # quads and orders, # clusters drawn in order",
        "FARCHUNKS: # with blocks (# MB), # asked, # done, water # quads in # columns, # normal chunks; made: # M walls, # M floors, # M plants",
        "FARMISSING: # not received, # with blocks, # asked{.*}", "FARMISSING: asked the server for # chunks again",
        "GPUMODELS #: # parts, # quads in # draws, # fixed quads on the card",
        "MESHJOB depth=# running=# results=# dropped=# builds=#", "MESHJOB pool init: # worker threads{.*}", "MESHJOB pool shutdown: builds=# dropped=#", "MESHJOB threads: # (option #, at most #)",
        "World: # chunks stored, # meshed, # queued, # actors", "World: # chunks stored, # meshed, # queued, # actors, # shown",
        "GTICK n=# p50=# p99=# max=# ms (TickWorld body, game thread)", "HOLES: # chunks inside the distance had no mesh and are made now (# so far)",
        "PREDICTION: {\\(#,#,#\\) }was guessed as #, the server says #",
        "GRAPHICS: D3D12", "GRAPHICS: D3D11", "GRAPHICS: Vulkan", "GRAPHICS: none", "GRAPHICS: dx12 from the next start on", "GRAPHICS: vulkan from the next start on",
        "WEA biomes: #", "WEA cols: rain=# snow=# intensity=#{ cam=.*}", "WEA tick: rainLevel=# intensity=#{ cam=\\(#,#,#\\)} conn=# bound=# bolts=# particles=# skyFlash=#", "WEA texture missing{: .*}",
        "WEA resources: tex rain=# snow=# splash=# generic=# white=# | mat rain=# snow=# particle=# smoke=# bolt=#",
        "GUI: cannot load the GUI atlas (run Tools/build_gui_atlas.py)", "P6M atlas: cannot read{ .*}", "P6M atlas: PNG decode failed{ .*}", "Screen atlas: cannot read{ .*}", "Screen atlas: PNG decode failed{ .*}", "LANG atlas: cannot read{ .*}", "LANG atlas: PNG decode failed{ .*}",
        "PACK: the block textures of this pack do not fit in one # atlas; keeping the plain ones", "PACK: block atlas stitched again, #x#, # textures (# new)",
    }.Select(Make)];
    static (Regex, string) Make(string form)
    {
        var r = new StringBuilder("^"); var keep = new StringBuilder(); int n = 0;
        foreach (Match m in Regex.Matches(form, @"\{([^}]*)\}|#|[^{#]+")) if (m.Value == "#") { r.Append('(').Append(N).Append(')'); keep.Append('$').Append('{').Append(++n).Append('}'); } else if (m.Value[0] == '{') r.Append("(?:").Append(m.Groups[1].Value.Replace("#", N)).Append(')'); else { r.Append(Regex.Escape(m.Value)); keep.Append(m.Value.Replace("$", "$$")); }
        return (new Regex(r.Append('$').ToString(), RegexOptions.CultureInvariant, TimeSpan.FromMilliseconds(200)), keep.ToString());
    }
    static readonly Regex Shader = new(@"\b(\w{1,60}\.us[fh])\((\d{1,6})[^)]{0,12}\):?\s*(error|warning)\s*(X\d{3,5})?", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static readonly Regex Head = new(@"^\[(\d{4})\.(\d\d)\.(\d\d)-(\d\d)\.(\d\d)\.(\d\d):(\d{3})\]\[\s*\d+\](\w+): (?:(Warning|Error|Display|Fatal|Verbose|VeryVerbose|Log): )?(.*)$", RegexOptions.CultureInvariant);
    static string LogLine(string kind, string text)
    {
        if (text.Length > 600) return null;
        try { if (kind == "LogMCUnreal") foreach (var (f, k) in Harmless) if (f.Match(text) is { Success: true } m) return m.Result(k); } catch (RegexMatchTimeoutException) { return null; }
        if (kind is "LogShaders" or "LogShaderCompilers" && Shader.Match(text) is { Success: true } s) return $"SHADER: {s.Groups[1].Value}({s.Groups[2].Value}): {s.Groups[3].Value.ToLowerInvariant()} {s.Groups[4].Value}".TrimEnd(); return null;
    }

    // ---- the error: its place in the source always, its words only when their form is known
    static readonly Regex Place = new(@"\[File:([^\]]*)\]\s*\[Line:\s*(\d{1,7})\]", RegexOptions.CultureInvariant);
    static readonly Regex[] Words =
    [
        new(@"^Unhandled Exception: (EXCEPTION_[A-Z_]{3,40}|0x[0-9a-fA-F]{1,16})(?: (?:reading|writing|executing) address (?:0x)?[0-9a-fA-F]{1,16})?$"), new(@"^Assertion failed: [\w :<>=!&|()\[\].,+*/%~^?-]{1,200}$"), new(@"^Array index out of bounds: -?\d+ (?:into|from) an array of size \d+$"),
        new(@"^Ran out of memory allocating \d+(?: \(\d+[\d.]* [KMG]iB\))? bytes with alignment \d+(?: \(\d+ [KMG]?i?B\))?\.?.{0,0}$"), new(@"^Crashing the gamethread at your request$"), new(@"^Pure virtual function being called$"), new(@"^Stack overflow$", RegexOptions.IgnoreCase),
        new(@"^GPU [Cc]rash(?:ed)?(?: dump triggered| or D3D [Dd]evice [Rr]emoved)?\.?$"), new(@"\b(DXGI_ERROR_[A-Z_]{3,40}|VK_ERROR_[A-Z_]{3,40})\b"),
    ];
    static string FileOnly(string path) { var f = path.Split('\\', '/')[^1].Trim(); return Regex.IsMatch(f, @"^\w{1,80}\.(cpp|h|inl|c|cc|hpp)$") ? f : null; }
    static JsonObject Error(List<string> lines, int code)
    {
        var o = new JsonObject { ["exitCode"] = code }; string words = null, file = null; int line = 0, left = 0;
        foreach (var raw in lines)
        {
            var t = raw.Trim(); if (t.Length == 0) continue; if (Place.Match(t) is { Success: true } p) { file ??= FileOnly(p.Groups[1].Value); if (line == 0) int.TryParse(p.Groups[2].Value, out line); t = t[..p.Index].Trim(); } if (t is "" or "Fatal error:") continue; string got = null;
            foreach (var w in Words) if (w.Match(t) is { Success: true } m) { got = m.Groups.Count > 1 && w.ToString().StartsWith(@"\b") ? m.Value : t; break; } if (got == null) ++left; else words ??= got;
        }
        if (words != null) o["message"] = words; if (file != null) o["source"] = file + ":" + line; if (left > 0) o["otherTextLeftOut"] = true; if (lines.Count == 0) o["message"] = "The log has no error text"; return o;
    }

    static readonly Regex Frame = new(@"^\[Callstack\] 0x([0-9a-fA-F]{1,16}) ([\w.+-]{1,60}\.(?:dll|exe))!(.*?)(?: \[(.*)\])?$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static string OneFrame(Match m, Dictionary<string, long> bases)
    {
        var s = new StringBuilder(m.Groups[2].Value); if (bases.TryGetValue(m.Groups[2].Value.ToLowerInvariant(), out long b) && long.TryParse(m.Groups[1].Value, System.Globalization.NumberStyles.HexNumber, null, out long at) && at - b is >= 0 and < 0x40000000 and var d) s.Append("+0x").Append(d.ToString("x"));
        var f = Regex.Replace(m.Groups[3].Value.Trim(), @"\([^()]*\)$", "()"); if (f != "UnknownFunction" && Regex.IsMatch(f, @"^[\w~`'][\w:<>,~&*'` ()=+!|-]{0,160}$")) s.Append(' ').Append(f); if (Regex.Match(m.Groups[4].Value, @"^(.*):(\d{1,7})$") is { Success: true } q && FileOnly(q.Groups[1].Value) is { } n) s.Append(' ').Append(n).Append(':').Append(q.Groups[2].Value); return s.ToString();
    }

    // ---- the computer: from the lines Unreal writes at its start
    static string Pick(string text, string pattern, string makers) { var m = Regex.Match(text, pattern, RegexOptions.CultureInvariant); if (!m.Success) return null; var v = Regex.Replace(m.Groups[1].Value, @"\s+", " ").Trim(); return !Regex.IsMatch(v, @"^[\w .()@+/,\[\]-]{1,90}$") || !Regex.IsMatch(v, makers, RegexOptions.IgnoreCase) ? "other" : v; }

    public static string ReadLog(string file, DateTime since)
    {
        try
        {
            var f = new FileInfo(file); if (!f.Exists || f.LastWriteTimeUtc < since) return ""; using var s = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete); const int part = 6_000_000;
            string Text(long at, int n) { s.Position = at; var b = new byte[n]; int k = s.ReadAtLeast(b, n, false); return Encoding.UTF8.GetString(b, 0, k); } return s.Length <= 2 * part ? Text(0, (int)s.Length) : Text(0, part) + "\n" + Text(s.Length - part, part);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return ""; }
    }
    /// A made-up log for the picture in the README.
    public const string Example = "LogInit: OS: Windows 11 (26H2) [10.0.26300.10253] (), CPU: AMD Ryzen 7 7800X3D 8-Core Processor, GPU: NVIDIA GeForce RTX 4070\nLogMemory: Memory total: Physical=31.8GB (32GB approx)\nLogD3D12RHI: Driver Version: 621.35\n[2026.12.27-18.41.40:100][  1]LogMCUnreal: GRAPHICS: D3D12\n[2026.12.27-18.41.45:100][  2]LogMCUnreal: MESHJOB depth=4 running=2 results=0 dropped=0 builds=5120\n[2026.12.27-18.41.50:100][  3]LogMCUnreal: GPUTERRAIN: 637 columns, 2041397 quads, 3375 of 44509 clusters drawn, 125 MB in 1 blocks, 0 refused, radius 12 of 12, card 1181 of 11750 MB, water 516 columns (516 normal chunks, 121 with their own), glass 0\n[2026.12.27-18.41.55:200][  4]LogWindows: Error: === Critical error: ===\n[2026.12.27-18.41.55:200][  4]LogWindows: Error: Unhandled Exception: EXCEPTION_ACCESS_VIOLATION reading address 0x0000000000000018\n[2026.12.27-18.41.55:200][  4]LogWindows: Error: [Callstack] 0x00007ff9b51b9db5 UnrealEditor-MCUnreal.dll!FMCWeather::Draw() [D:\\x\\MCWeather.cpp:214]\n[2026.12.27-18.41.55:200][  4]LogWindows: Error: [Callstack] 0x00007ffa414534f4 UnrealEditor-Engine.dll!UnknownFunction []\n";
    public static bool HasCrash(string log) => log.Contains("=== Critical error: ===");

    public Report(string log, Run run, Player who)
    {
        secrets = [who?.Name, who?.Id, Environment.UserName, Environment.MachineName, Path.GetFileName(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile))]; if (Guid.TryParse(who?.Id, out var g)) secrets.Add(g.ToString()); secrets.RemoveAll(x => string.IsNullOrWhiteSpace(x) || x.Length < 2);
        var stack = new JsonArray(); var error = new List<string>(); var lines = new List<(double At, string Text)>(); double end = 0; bool inside = false;
        foreach (var l in log.Split('\n'))
        {
            var m = Head.Match(l.TrimEnd('\r')); if (!m.Success) continue; string kind = m.Groups[8].Value, text = m.Groups[10].Value; double at = 0; if (DateTime.TryParseExact(string.Concat(Enumerable.Range(1, 7).Select(i => m.Groups[i].Value)), "yyyyMMddHHmmssfff", null, System.Globalization.DateTimeStyles.None, out var t)) at = t.Ticks / 1e7;
            if (text == "=== Critical error: ===") { inside = true; if (end == 0) end = at; continue; }
            if (inside) { if (kind != "LogWindows") { inside = false; continue; } if (Frame.Match(text) is { Success: true } f) { if (stack.Count < Frames && Clean(OneFrame(f, run.Bases)) is { } one) stack.Add(one); } else if (stack.Count == 0 && error.Count < 12) error.Add(text); continue; }
            if (end == 0 && LogLine(kind, text) is { } ok && Clean(ok) is { } fine) { lines.Add((at, fine)); if (lines.Count > Lines) lines.RemoveAt(0); }
        }
        if (end == 0 && lines.Count > 0) end = lines[^1].At; var kept = new JsonArray(); foreach (var (at, text) in lines) kept.Add($"-{Math.Max(0, end - at):0} s  {text}");
        var os = Pick(log, @"LogInit: OS: (Windows[^,]*?)\s*\(\), CPU:", "Windows"); var api = Regex.Match(log, @"RHI (D3D12|D3D11|Vulkan)[^\r\n]{0,60} will be used|GRAPHICS: (D3D12|D3D11|Vulkan)\s"); var memory = Regex.Match(log, @"\((\d{1,4})GB approx\)"); var driver = Regex.Match(log, @"Driver Version: ([\d.]{2,24})");
        body = new JsonObject
        {
            ["format"] = 1, ["id"] = Id, ["time"] = run.Ended.ToUniversalTime().ToString("yyyy-MM-ddTHH:mmZ"), ["game"] = Built(Game.HasPackage ? Game.Packaged : Path.Combine(Paths.GameProject, "Binaries", "Win64", "UnrealEditor-MCUnreal.dll")), ["launcher"] = "1.0, " + Built(typeof(Report).Assembly.Location), ["secondsPlayed"] = Math.Clamp(run.Seconds, 0, 864000),
            ["error"] = Error(error, run.Code), ["callStack"] = stack,
            ["computer"] = new JsonObject { ["graphicsCard"] = Pick(log, @"LogInit: OS: [^\r\n]*?, GPU: ([^\r\n]+)", "nvidia|geforce|amd|radeon|intel|arc|qualcomm|adreno|microsoft"), ["driver"] = driver.Success ? driver.Groups[1].Value : null, ["graphicsApi"] = api.Success ? api.Groups[1].Value + api.Groups[2].Value : null, ["memoryGB"] = memory.Success ? int.Parse(memory.Groups[1].Value) : Settings.RamTotal, ["processor"] = Pick(log, @"LogInit: OS: [^\r\n]*?, CPU: ([^,\r\n]+), GPU:", "amd|intel|qualcomm|snapdragon"), ["windows"] = os ?? Environment.OSVersion.Version.ToString() },
            ["settings"] = Options(), ["log"] = kept, ["comment"] = ""
        };
    }
    static string Built(string file) { try { return File.Exists(file) ? "built " + File.GetLastWriteTimeUtc(file).ToString("yyyy-MM-ddTHH:mmZ") : null; } catch (IOException) { return null; } }
    /// Three lines of the game's options, no others.
    static JsonObject Options()
    {
        var o = new JsonObject { ["renderDistance"] = null, ["preset"] = null, ["fabulousLook"] = null };
        try
        {
            foreach (var l in File.ReadLines(Path.Combine(Paths.Saved, "options.txt")))
            {
                var p = l.Split(':', 2); if (p.Length < 2) continue; var v = p[1].Trim().Trim('"'); if (p[0] == "renderDistance" && int.TryParse(v, out int d) && d is >= 0 and <= 1024) o["renderDistance"] = d;
                else if (p[0] == "graphicsPreset" && v is "fast" or "fancy" or "fabulous" or "ultra_fabulous" or "potato" or "custom" && p[0] == "graphicsPreset") o["preset"] = v; else if (p[0] == "fabulousLook" && Regex.IsMatch(v, @"^\d(\.0+)?$")) o["fabulousLook"] = new[] { "off", "fast", "balanced", "everything" }.ElementAtOrDefault(v[0] - '0');
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } return o;
    }

    // ---- the second net: even a line of a known form is dropped when it holds something that belongs to the player
    static readonly Regex[] Private =
    [
        new(@"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)+"), new(@"(?<![\d.])(?:\d{1,3}\.){3}\d{1,3}(?::\d{1,5})?(?![\d.])"), new(@"(?<![\w:])(?:[0-9a-fA-F]{1,4}:){3,7}[0-9a-fA-F]{0,4}(?![\w:])|(?<![\w:])(?:[0-9a-fA-F]{1,4}:)*:(?::?[0-9a-fA-F]{1,4}){2,}"), new(@"(?:https?|ftp|file|wss?)://\S+", RegexOptions.IgnoreCase),
        new(@"\b[A-Za-z]:[\\/][^""<>|\r\n]*"), new(@"\\\\[^\s\\]+\\\S*"), new(@"\beyJ[\w-]{8,}(?:\.[\w-]*)*"), new(@"\b[0-9a-fA-F]{8}-?(?:[0-9a-fA-F]{4}-?){3}[0-9a-fA-F]{12}\b"), new(@"\b(?=[\w+/-]*\d)(?=[\w+/-]*[A-Za-z])[A-Za-z0-9_+/-]{32,}={0,2}"), new(@"\b(?:[a-z0-9-]+\.)+(?:com|net|org|gg|io|de|me|eu|uk|fr|nl|info|online|fun|xyz|host|server|local|lan|club|pro|world|games?|tv|co|us)\b(?::\d{1,5})?", RegexOptions.IgnoreCase),
    ];
    Regex Own() => own ??= secrets.Count == 0 ? new Regex("(?!)") : new Regex("(?<![A-Za-z0-9_])(?:" + string.Join("|", secrets.OrderByDescending(s => s.Length).Select(Regex.Escape)) + ")(?![A-Za-z0-9_])", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant); Regex own;
    string Clean(string s) => s == null || Own().IsMatch(s) || Private.Any(r => r.IsMatch(s)) ? null : s;

    /// The comment is the player's own text. Things that look private are still taken out, and he sees the result above the button.
    public void Say(string text)
    {
        text = new string([.. (text ?? "").ReplaceLineEndings("\n").Where(c => c == '\n' || !char.IsControl(c))]); if (text.Length > MostComment) text = text[..MostComment]; foreach (var r in Private) text = r.Replace(text, "[removed]"); comment = Own().Replace(text, "[removed]");
    }
    /// Exactly what is shown and exactly what is sent.
    public string Text()
    {
        body["comment"] = comment; var log = (JsonArray)body["log"]; var stack = (JsonArray)body["callStack"]; string s;
        while (Encoding.UTF8.GetByteCount(s = body.ToJsonString(Nice)) > MostBytes) if (log.Count > 0) log.RemoveAt(0); else if (stack.Count > 0) stack.RemoveAt(stack.Count - 1); else break; return s;
    }
    static readonly JsonSerializerOptions Nice = new() { WriteIndented = true, Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping };

    /// One try, ten seconds, no cookies and no name of this program beyond the one header. Null = taken, else plain words why not.
    public static async Task<string> Send(string text, CancellationToken stop)
    {
        using var http = new HttpClient(new SocketsHttpHandler { AllowAutoRedirect = false, UseCookies = false, Credentials = null, UseProxy = Paths.Test == null }) { Timeout = TimeSpan.FromSeconds(10) }; using var q = new HttpRequestMessage(HttpMethod.Post, Address) { Content = new ByteArrayContent(Encoding.UTF8.GetBytes(text)) };
        q.Content.Headers.ContentType = new MediaTypeHeaderValue("application/json"); q.Headers.Add("X-MCUnreal", "crash-1");
        try
        {
            using var r = await http.SendAsync(q, HttpCompletionOption.ResponseHeadersRead, stop);
            return r.StatusCode switch { HttpStatusCode.NoContent => null, HttpStatusCode.TooManyRequests => "There are many reports right now. Please try again later.", HttpStatusCode.NotFound or HttpStatusCode.ServiceUnavailable => "Reports are closed at the moment.", _ => $"The website did not take the report (answer {(int)r.StatusCode})." };
        }
        catch (Exception e) when (e is HttpRequestException or IOException || e is OperationCanceledException && !stop.IsCancellationRequested) { return "The website cannot be reached. The report was not sent."; }
    }
}
