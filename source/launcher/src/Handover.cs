// Handover.cs: brings the sign-in from the bridge to the launcher's window. The bridge starts "MCUnrealLauncher.exe --from-minecraft" and writes into its
// standard input; that short run passes it on through a pipe only this Windows user can open, to the open window or to a new one.
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace MCUnrealLauncher;

record Handed(string Name, string Id, string Token, string Java = null) { public override string ToString() => "a sign-in"; }       // never prints the token

static class Handover
{
    const int Most = 32768; static string Pipe => "MCUnrealLauncher-" + Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(Environment.UserName + "|" + Paths.Data.ToLowerInvariant())))[..24];
    [DllImport("user32.dll")] static extern bool AllowSetForegroundWindow(int id);

    /// The short run. 0 = taken, 4 = a game is running, 1 = did not work.
    public static async Task<int> Deliver()
    {
        var all = new byte[Most]; int n = 0;
        try
        {
            using var time = new CancellationTokenSource(10_000); await using var i = Console.OpenStandardInput(); int k; while (n < Most && (k = await i.ReadAsync(all.AsMemory(n), time.Token)) > 0) n += k; if (n == 0 || n == Most) return 1;
            for (int t = 0; t < 2; ++t)
            {
                await using var p = new NamedPipeClientStream(".", Pipe, PipeDirection.InOut, PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
                try { await p.ConnectAsync(t == 0 ? 400 : 30_000); } catch (TimeoutException) { if (t == 0) { OpenWindow(); continue; } return 1; }
                AllowSetForegroundWindow(-1); await p.WriteAsync(BitConverter.GetBytes(n)); await p.WriteAsync(all.AsMemory(0, n)); var r = new byte[1]; using var wait = new CancellationTokenSource(15_000); return await p.ReadAsync(r, wait.Token) == 1 ? r[0] : 1;
            }
            return 1;
        }
        catch (Exception e) when (e is IOException or OperationCanceledException or UnauthorizedAccessException or System.ComponentModel.Win32Exception) { return 1; }
        finally { CryptographicOperations.ZeroMemory(all); }
    }
    /// Through the Windows Explorer, so that the window, and later the game, do not run as a part of the Minecraft Launcher's app package.
    static void OpenWindow()
    {
        if (Paths.Test == null) { Process.Start(new ProcessStartInfo("explorer.exe", $"\"{Environment.ProcessPath}\"") { UseShellExecute = false })?.Dispose(); return; }
        var s = new ProcessStartInfo(Environment.ProcessPath) { UseShellExecute = false }; foreach (var a in Environment.GetCommandLineArgs().Skip(1).Where(a => a != "--from-minecraft")) s.ArgumentList.Add(a); Process.Start(s)?.Dispose();
    }

    /// The window's side: waits for sign-ins as long as the launcher is open.
    public static async Task Listen(Func<Handed, bool> take, CancellationToken stop)
    {
        while (!stop.IsCancellationRequested)
            try
            {
                await using var p = new NamedPipeServerStream(Pipe, PipeDirection.InOut, 1, PipeTransmissionMode.Byte, PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly); await p.WaitForConnectionAsync(stop);
                using var time = CancellationTokenSource.CreateLinkedTokenSource(stop); time.CancelAfter(5000); var head = new byte[4]; await p.ReadExactlyAsync(head, time.Token); int n = BitConverter.ToInt32(head); if (n is <= 0 or > Most) continue;
                var b = new byte[n]; await p.ReadExactlyAsync(b, time.Token); Handed h = null; try { var o = JsonNode.Parse(b); h = new Handed((string)o["name"], (string)o["id"], (string)o["token"], (string)o["java"]); } catch (Exception e) when (e is JsonException or InvalidOperationException) { } finally { CryptographicOperations.ZeroMemory(b); }
                bool ok = h?.Token != null && take(h); await p.WriteAsync(new[] { (byte)(ok ? 0 : h == null ? 1 : 4) }, time.Token); await p.FlushAsync(time.Token);
            }
            catch (OperationCanceledException) { }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { try { await Task.Delay(300, stop); } catch (OperationCanceledException) { } }
    }
}
