// Account.cs: Microsoft (device code) -> Xbox Live -> XSTS -> Minecraft -> does the account own the game -> profile.
// The password is typed on Microsoft's own page only. Tokens are never logged and never put on a command line.
using System.IO;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
namespace MCUnrealLauncher;

record Player(string Name, string Id, bool RunOut = false, DateTime Until = default)   // RunOut: only the name is still known, nothing can be played before a new sign-in
{
    public bool Over => RunOut || (!Renews && Until != default && Until < DateTime.UtcNow.AddMinutes(1)); public bool Renews;
}
record DeviceCode(string Code, string Page, DateTime Ends, int Wait, string Secret);

static class Web
{
    // the real addresses; a test replaces all of them at once with the stand-in on this computer
    public static string Microsoft => Paths.Test is { } t ? t + "/ms" : "https://login.microsoftonline.com/consumers/oauth2/v2.0";
    public static string Xbox => Paths.Test is { } t ? t + "/xbl" : "https://user.auth.xboxlive.com/user/authenticate";
    public static string Xsts => Paths.Test is { } t ? t + "/xsts" : "https://xsts.auth.xboxlive.com/xsts/authorize";
    public static string Services => Paths.Test is { } t ? t + "/mc" : "https://api.minecraftservices.com";
    public static string Manifest => Paths.Test is { } t ? t + "/meta/version_manifest_v2.json" : "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json";
    public static string Assets => Paths.Test is { } t ? t + "/res" : "https://resources.download.minecraft.net";
    static readonly string[] Mojang = ["piston-meta.mojang.com", "piston-data.mojang.com", "resources.download.minecraft.net", "libraries.minecraft.net", "textures.minecraft.net"];

    /// Files come from Mojang's own servers or, in a test, from the stand-in; whatever else a list names is refused.
    public static string Allowed(string url)
    {
        if (Paths.Test != null) return url != null && url.StartsWith(Paths.Test + "/", StringComparison.Ordinal) ? url : throw new Trouble("address", "Unexpected address", "A test may only use the stand-in server.");
        if (Uri.TryCreate(url, UriKind.Absolute, out var u) && u.IsDefaultPort && u.UserInfo == "" && Mojang.Contains(u.Host)) return "https://" + u.Host + u.PathAndQuery;    // skins are still listed with http
        throw new Trouble("address", "Unexpected address", "The file list names a server that does not belong to Mojang. Nothing was downloaded from it.");
    }
    public static readonly HttpClient Http = Make();
    static HttpClient Make() { var c = new HttpClient(new SocketsHttpHandler { AllowAutoRedirect = false, UseCookies = false, MaxConnectionsPerServer = 12, ConnectTimeout = TimeSpan.FromSeconds(15), PooledConnectionLifetime = TimeSpan.FromMinutes(5), UseProxy = Paths.Test == null }) { Timeout = Timeout.InfiniteTimeSpan }; c.DefaultRequestHeaders.UserAgent.ParseAdd("MCUnreal"); return c; }
    public static Trouble NoNetwork(string url) => new("network", "No connection", $"{(Uri.TryCreate(url, UriKind.Absolute, out var u) ? u.Host : "The server")} cannot be reached. Check your internet connection and try again.");
}

static class Account
{
    const string Scope = "XboxLive.signin offline_access";
    public static string AppId()
    {
        foreach (var f in new[] { Paths.AppIdForAll, Paths.AppId, Paths.AppIdOfSignin }) if (f != null) try { var t = File.ReadAllText(f).Trim(); if (IsAppId(t)) return t; } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return null;
    }
    public static bool CodeOnly => File.Exists(Paths.AppIdForAll) && AppId() != null;                // then the Minecraft Launcher is not used at all
    public static bool IsAppId(string t) => Regex.IsMatch(t ?? "", "^[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}$");
    public static void SaveAppId(string t) { var b = Encoding.ASCII.GetBytes(t.Trim()); Paths.Write(Paths.AppId, b); if (Paths.AppIdForAll is { } all) try { Paths.Write(all, b); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } }

    static async Task<(int Code, JsonObject Json)> Call(string url, HttpContent body, string token, CancellationToken stop)
    {
        using var q = new HttpRequestMessage(body == null ? HttpMethod.Get : HttpMethod.Post, url) { Content = body }; q.Headers.Accept.ParseAdd("application/json"); if (token != null) q.Headers.Authorization = new AuthenticationHeaderValue("Bearer", token);
        using var time = CancellationTokenSource.CreateLinkedTokenSource(stop); time.CancelAfter(TimeSpan.FromSeconds(25));
        try
        {
            using var r = await Web.Http.SendAsync(q, time.Token); JsonObject j = null; try { j = JsonNode.Parse(await r.Content.ReadAsStringAsync(time.Token)) as JsonObject; } catch (JsonException) { }
            return ((int)r.StatusCode, j ?? []);
        }
        catch (Exception e) when (e is HttpRequestException or IOException || (e is OperationCanceledException && !stop.IsCancellationRequested)) { throw Web.NoNetwork(url); }
    }
    static Task<(int, JsonObject)> Form(string url, CancellationToken stop, params (string, string)[] f) => Call(url, new FormUrlEncodedContent(f.Select(x => KeyValuePair.Create(x.Item1, x.Item2))), null, stop);
    static Task<(int, JsonObject)> Post(string url, JsonObject o, CancellationToken stop) => Call(url, new StringContent(o.ToJsonString(), Encoding.UTF8, "application/json"), null, stop);
    static string Text(JsonNode n) => n is JsonValue v && v.TryGetValue(out string s) ? s : null;
    static long Number(JsonNode n, long other) => n is JsonValue v && v.TryGetValue(out long s) ? s : other;
    static Trouble Busy(string who, int code) => new("server", who + " did not answer as expected", $"The sign-in stopped there (answer {code}). This is usually over soon, so try again in a few minutes.");

    public static async Task<DeviceCode> Begin(CancellationToken stop)
    {
        var id = AppId() ?? throw new Trouble("noapp", "", ""); var (c, d) = await Form(Web.Microsoft + "/devicecode", stop, ("client_id", id), ("scope", Scope));
        if (c is >= 400 and < 500 && c != 429) throw new Trouble("badapp", "Microsoft does not accept the app id", "Check that the id is right, that the app is made for personal Microsoft accounts, and that \"Allow public client flows\" is on.");
        if (c != 200 || Text(d["device_code"]) is not { } secret || Text(d["user_code"]) is not { } code) throw Busy("Microsoft", c);
        var page = Text(d["verification_uri"]); if (page == null || !page.StartsWith("https://")) page = "https://www.microsoft.com/link";
        return new DeviceCode(code, page, DateTime.UtcNow.AddSeconds(Number(d["expires_in"], 900)), (int)Math.Clamp(Number(d["interval"], 5), 1, 60), secret);
    }
    public static async Task<Player> Finish(DeviceCode d, Action signedIn, CancellationToken stop)
    {
        int wait = d.Wait, lost = 0;
        while (DateTime.UtcNow < d.Ends)
        {
            await Task.Delay(wait * 1000, stop); int c; JsonObject t;
            try { (c, t) = await Form(Web.Microsoft + "/token", stop, ("client_id", AppId()), ("grant_type", "urn:ietf:params:oauth:grant-type:device_code"), ("device_code", d.Secret)); lost = 0; }
            catch (Trouble e) when (e.Kind == "network" && ++lost < 6) { continue; }                 // a short break in the connection while the player types the code
            if (c == 200) { signedIn?.Invoke(); return await Minecraft(t, stop); }
            switch (Text(t["error"]))
            {
                case "authorization_pending": break;
                case "slow_down": wait += 5; break;
                case "authorization_declined" or "access_denied": throw new Trouble("declined", "The sign-in was cancelled", "You said no on Microsoft's page. Nothing was changed.");
                case "expired_token" or "bad_verification_code": throw new Trouble("late", "The code ran out", "Codes are only good for some minutes. Start again to get a new one.");
                default: throw Busy("Microsoft", c);
            }
        }
        throw new Trouble("late", "The code ran out", "Codes are only good for some minutes. Start again to get a new one.");
    }

    /// At the start of the launcher and again at every Play: renews the sign-in when needed and asks Mojang whether the account owns the game. Null = nobody is signed in. Without an answer from Mojang nobody plays, not even singleplayer.
    public static async Task<Player> Resume(CancellationToken stop)
    {
        var a = Sealed.Load(Paths.Account); var r = Text(Sealed.Load(Paths.Refresh)?["refresh"]); var id = r == null ? null : AppId(); if (a == null && id == null) return null; long now = DateTimeOffset.UtcNow.ToUnixTimeSeconds(), ends = Number(a?["expires"], 0);
        try
        {
            if (ends > now + (id != null ? 6 * 3600 : 60) && Text(a["accessToken"]) is { } pass)
                try { return await Check(pass, stop, null) with { Until = DateTimeOffset.FromUnixTimeSeconds(ends).UtcDateTime, Renews = id != null }; }
                catch (Trouble e) when (e.Kind == "pass") { if (id == null) { a["expires"] = now - 1; Sealed.Save(Paths.Account, a); } }  // no longer good
            if (id == null) return Earlier(a) is { } old ? old with { RunOut = true } : null;             // from the Minecraft Launcher: only the player can renew it
            var (c, t) = await Form(Web.Microsoft + "/token", stop, ("client_id", id), ("grant_type", "refresh_token"), ("refresh_token", r), ("scope", Scope));
            if (c == 400 && Text(t["error"]) == "invalid_grant") { SignOut(); throw new Trouble("again", "Please sign in again", "Microsoft ends a sign-in after a while or when the password changes."); }
            if (c != 200) throw Busy("Microsoft", c); return await Minecraft(t, stop);
        }
        catch (Trouble e) when (e.Kind == "notowned") { SignOut(); throw; }
    }

    /// Whose sign-in that was, for "please sign in again".
    static Player Earlier(JsonObject a)
    {
        string name = Text(a?["name"]), own = Text(a?["id"]); return own != null && Good(name) ? new Player(name, own) : null;
    }

    /// The sign-in the Minecraft Launcher gave to our version. Mojang's services say whether it is good and whose it is; that must fit what was handed over.
    public static async Task<Player> Accept(Handed h, CancellationToken stop)
    {
        var none = new Trouble("refused", "Minecraft did not accept the sign-in", "Press Sign in and then Play in the Minecraft Launcher once more.");
        if (!Good(h.Name) || !Guid.TryParse(h.Id, out var id) || h.Token.Length is < 5 or > 16384 || h.Token.Any(c => c is <= ' ' or > '~')) throw none;
        long now = DateTimeOffset.UtcNow.ToUnixTimeSeconds(), ends = Ends(h.Token) ?? now + 86400; if (ends < now + 60) throw new Trouble("late", "This sign-in has run out", "Press Sign in and then Play in the Minecraft Launcher once more.");
        try { return await Check(h.Token, stop, (Math.Min(ends - now, 7 * 86400), null), (h.Name, id)) with { Until = DateTimeOffset.FromUnixTimeSeconds(ends).UtcDateTime }; } catch (Trouble e) when (e.Kind == "pass") { throw none; }
    }
    /// The end time inside the token, when it is a JWT.
    static long? Ends(string token)
    {
        var p = token.Split('.'); if (p.Length != 3) return null; var b = p[1].Replace('-', '+').Replace('_', '/');
        try { return JsonNode.Parse(Convert.FromBase64String(b.PadRight((b.Length + 3) / 4 * 4, '='))) is JsonObject o && Number(o["exp"], 0) is > 0 and var e ? e : null; } catch (Exception x) when (x is FormatException or JsonException) { return null; }
    }

    static async Task<Player> Minecraft(JsonObject ms, CancellationToken stop)
    {
        var (c, r) = await Post(Web.Xbox, new JsonObject { ["Properties"] = new JsonObject { ["AuthMethod"] = "RPS", ["SiteName"] = "user.auth.xboxlive.com", ["RpsTicket"] = "d=" + Text(ms["access_token"]) }, ["RelyingParty"] = "http://auth.xboxlive.com", ["TokenType"] = "JWT" }, stop);
        if (c != 200) throw Busy("Xbox", c);
        (c, r) = await Post(Web.Xsts, new JsonObject { ["Properties"] = new JsonObject { ["SandboxId"] = "RETAIL", ["UserTokens"] = new JsonArray(Text(r["Token"])) }, ["RelyingParty"] = "rp://api.minecraftservices.com/", ["TokenType"] = "JWT" }, stop);
        if (c != 200) throw Number(r["XErr"], 0) switch
        {
            2148916233 => new Trouble("noxbox", "No Xbox profile yet", "Minecraft needs a free Xbox profile, and this Microsoft account has none. Make one, then sign in again.", "Make an Xbox profile", "https://www.xbox.com"),
            2148916235 => new Trouble("country", "Xbox is not available there", "Xbox Live does not work in the country of this account."),
            2148916236 or 2148916237 => new Trouble("age", "Microsoft wants to check your age", "Do the age check on the Xbox page once, then sign in again.", "Open Xbox", "https://www.xbox.com"),
            2148916238 => new Trouble("child", "This is a child account", "An adult has to add it to a Microsoft family first. After that you can sign in here.", "Open Microsoft Family", "https://family.microsoft.com"),
            2148916227 => new Trouble("banned", "Xbox has locked this account", "The Xbox page tells you why.", "Open Xbox", "https://enforcement.xbox.com"),
            _ => Busy("Xbox", c)
        };
        var hash = Text(r["DisplayClaims"]?["xui"]?[0]?["uhs"]); JsonObject m;
        (c, m) = await Post(Web.Services + "/authentication/login_with_xbox", new JsonObject { ["identityToken"] = $"XBL3.0 x={hash};{Text(r["Token"])}" }, stop);
        if (c == 403) throw new Trouble("notapproved", "Mojang has not approved this app yet", "Your Microsoft sign-in worked. Mojang has to allow the app id once before Minecraft accepts it, which can take some days.", "Ask Mojang to approve it", "https://aka.ms/mce-reviewappid");
        if (c != 200 || Text(m["access_token"]) is not { } pass) throw Busy("Minecraft", c);
        return await Check(pass, stop, (Number(m["expires_in"], 86400), Text(ms["refresh_token"]))) with { Renews = true };
    }

    static bool Good(string name) => Regex.IsMatch(name ?? "", "^[A-Za-z0-9_]{1,16}$");                // it goes on a command line
    /// Does the account own Minecraft Java, and who is it. Saves the sign-in only when it does.
    static async Task<Player> Check(string pass, CancellationToken stop, (long Seconds, string Refresh)? fresh, (string Name, Guid Id)? same = null)
    {
        var (c, e) = await Call(Web.Services + "/entitlements/license?requestId=" + Guid.NewGuid(), null, pass, stop);
        if (c == 401) throw new Trouble("pass", "Please sign in again", "The sign-in is no longer good."); if (c != 200) throw Busy("Minecraft", c);
        if (e["items"] is not JsonArray items || !items.Any(i => Text(i?["name"]) == "game_minecraft"))
            throw new Trouble("notowned", "No Minecraft: Java Edition on this account", "MCUnreal can only be played with an account that owns Minecraft: Java Edition. Do you perhaps have it on another account?", "About Minecraft: Java Edition", "https://www.minecraft.net");
        JsonObject p; (c, p) = await Call(Web.Services + "/minecraft/profile", null, pass, stop);
        if (c == 404) throw new Trouble("noprofile", "No player name yet", "This account owns Minecraft, but it has no player name. Choose one on minecraft.net, then sign in again.", "Open minecraft.net", "https://www.minecraft.net");
        string name = Text(p["name"]), id = Text(p["id"]); if (c != 200 || !Good(name) || !Guid.TryParse(id, out var guid)) throw Busy("Minecraft", c);
        if (same is { } s && (s.Id != guid || !string.Equals(s.Name, name, StringComparison.Ordinal))) throw new Trouble("mismatch", "Name and sign-in do not fit together", "The Minecraft Launcher named another player than Mojang does. Nothing was kept. Please sign in again.");
        if (fresh is { } f)
        {
            Sealed.Save(Paths.Account, new JsonObject { ["name"] = name, ["id"] = id, ["accessToken"] = pass, ["expires"] = DateTimeOffset.UtcNow.ToUnixTimeSeconds() + f.Seconds });  // what MCAccount.cpp reads
            if (f.Refresh != null) Sealed.Save(Paths.Refresh, new JsonObject { ["refresh"] = f.Refresh }); else if (File.Exists(Paths.Refresh)) File.Delete(Paths.Refresh);
        }
        try
        {
            var skin = (p["skins"] as JsonArray)?.FirstOrDefault(s => Text(s?["state"]) == "ACTIVE"); if (skin == null && fresh != null) File.Delete(SkinFile);
            if (Text(skin?["url"]) is { } url) { using var time = CancellationTokenSource.CreateLinkedTokenSource(stop); time.CancelAfter(8000); var b = await Web.Http.GetByteArrayAsync(Web.Allowed(url), time.Token); if (b.Length < 200_000) Paths.Write(SkinFile, b); }
        }
        catch (Exception x) when (x is HttpRequestException or IOException or OperationCanceledException or Trouble && !stop.IsCancellationRequested) { }            // the head is only decoration
        return new Player(name, id);
    }
    public static string SkinFile => Path.Combine(Paths.Data, "account", "skin.png");
    public static void SignOut() { foreach (var f in new[] { Paths.Account, Paths.Refresh, Paths.Owner, SkinFile }) try { File.Delete(f); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } }
}
