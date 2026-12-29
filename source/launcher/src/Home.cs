// Home.cs: installs MCUnreal into the folder the player chose, without administrator rights, and takes it away again. The downloaded program and the installed one are the same file.
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Microsoft.Win32;
namespace MCUnrealLauncher;

static class Home
{
    public const string Exe = "MCUnreal Launcher.exe"; public const double Need = 3.0; const string Key = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\MCUnreal"; static bool Plain(string p) => p.All(c => c is >= ' ' and < (char)127 and not '%' and not '!' and not '^');
    public static string Default { get { var d = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", "MCUnreal"); return Paths.InstallTo ?? (Plain(d) ? d : Path.Combine(Path.GetPathRoot(Environment.SystemDirectory), "MCUnreal")); } }
    /// The folder that would really be used: a folder with other things in it gets one of our own inside.
    public static string Fit(string chosen)
    {
        var d = Path.GetFullPath(chosen); if (File.Exists(Path.Combine(d, Paths.Mark)) || Path.GetFileName(d).Equals("MCUnreal", StringComparison.OrdinalIgnoreCase)) return d; bool empty = true; try { empty = !Directory.Exists(d) || !Directory.EnumerateFileSystemEntries(d).Any(); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return empty && Path.GetPathRoot(d) != d ? d : Path.Combine(d, "MCUnreal");
    }
    /// Why this folder does not work, or null; and what to say below it when it does.
    public static (string Problem, string Note) Judge(string dir)
    {
        if (!Plain(dir)) return ("Please choose a folder with plain letters only (a to z). Minecraft's Java stumbles over others.", ""); if (dir.Length > 120) return ("This path is too long for Windows. Choose a shorter one.", ""); if (dir.StartsWith(@"\\")) return ("Choose a folder on this PC, not on the network.", ""); if (dir.Split('\\').Contains(".minecraft", StringComparer.OrdinalIgnoreCase)) return ("That is the folder of Minecraft: Java Edition. MCUnreal needs a folder of its own.", "");
        if (dir.StartsWith(Environment.GetFolderPath(Environment.SpecialFolder.Windows) + "\\", StringComparison.OrdinalIgnoreCase)) return ("That is Windows' own folder. Choose another one.", "");
        try
        {
            var drive = new DriveInfo(Path.GetPathRoot(dir)); if (!drive.IsReady) return ("This drive is not ready.", ""); if (drive.DriveType == DriveType.CDRom) return ("This drive cannot be written to.", ""); double free = drive.AvailableFreeSpace / 1e9, need = File.Exists(Path.Combine(dir, Paths.Mark)) ? 1.5 : Need; if (free < need) return ($"Not enough space: {need:0.0} GB are needed, {free:0.0} GB are free on {drive.Name}", "");
            var up = dir; while (up != null && !Directory.Exists(up)) up = Path.GetDirectoryName(up); if (up == null) return ("This folder cannot be made.", ""); var probe = Path.Combine(up, ".mcunreal" + Environment.ProcessId); File.WriteAllText(probe, ""); File.Delete(probe);
            return (null, $"A folder of its own, not your Minecraft folder. Needs 1.2 GB, {free:0} GB are free on {drive.Name}");
        }
        catch (UnauthorizedAccessException) { return ("Windows does not let programs write there. Choose a folder of your own.", ""); } catch (Exception e) when (e is IOException or ArgumentException or NotSupportedException) { return ("This folder cannot be used.", ""); }
    }

    /// Copies the launcher there and leaves the marks. The game itself comes after the sign-in. Returns the launcher to start.
    public static string Install(string dir, bool desktop)
    {
        Directory.CreateDirectory(dir); var me = Environment.ProcessPath; var to = Path.Combine(dir, Exe); if (File.Exists(to)) Aside(to); File.Copy(me, to, true);
        var dll = Path.ChangeExtension(me, ".dll"); if (File.Exists(dll)) foreach (var f in Directory.GetFiles(Path.GetDirectoryName(me), Path.GetFileNameWithoutExtension(me) + ".*").Where(f => f != me)) File.Copy(f, Path.Combine(dir, Path.GetFileName(f)), true);      // a build for tests is not one file
        var mark = Path.Combine(dir, Paths.Mark); if (!File.Exists(mark)) Paths.Write(mark, JsonSerializer.SerializeToUtf8Bytes(new JsonObject { ["about"] = "MCUnreal lives in this folder. Without this file its launcher takes itself for the installer.", ["installed"] = DateTime.UtcNow.ToString("yyyy-MM-dd") }, new JsonSerializerOptions { WriteIndented = true }));
        foreach (var d in new[] { @"mcunreal\Saved", "launcher" }) Directory.CreateDirectory(Path.Combine(dir, d));
        Link(Path.Combine(Menu, "MCUnreal.lnk"), to, dir); if (desktop) Link(Path.Combine(Desktop, "MCUnreal.lnk"), to, dir);
        if (Paths.Test == null) using (var k = Registry.CurrentUser.CreateSubKey(Key)) { k.SetValue("DisplayName", "MCUnreal"); k.SetValue("DisplayIcon", to); k.SetValue("DisplayVersion", Program.Version); k.SetValue("Publisher", "MCUnreal"); k.SetValue("InstallLocation", dir); k.SetValue("UninstallString", $"\"{to}\" --uninstall"); k.SetValue("URLInfoAbout", "https://mcunreal.sommnas.org"); k.SetValue("NoModify", 1); k.SetValue("NoRepair", 1); k.SetValue("EstimatedSize", 1_200_000); }
        return to;
    }
    static string Menu => Paths.Test != null ? Path.Combine(Paths.Data, "menu") : Environment.GetFolderPath(Environment.SpecialFolder.Programs);
    static string Desktop => Paths.Test != null ? Path.Combine(Paths.Data, "desktop") : Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
    static void Link(string file, string to, string dir)
    {
        try { Directory.CreateDirectory(Path.GetDirectoryName(file)); dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell")); dynamic l = shell.CreateShortcut(file); l.TargetPath = to; l.WorkingDirectory = dir; l.Description = "MCUnreal"; l.IconLocation = to + ",0"; l.Save(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.Runtime.InteropServices.COMException or ArgumentNullException) { }                    // without a shortcut it still works
    }
    /// A running program cannot be overwritten, but renamed. The old one goes at the next start.
    public static void Aside(string exe) { var old = exe + ".old"; try { File.Delete(old); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { old = exe + "." + Environment.TickCount64 + ".old"; } File.Move(exe, old); }
    public static void Sweep() { if (Paths.Installed) foreach (var f in Directory.GetFiles(Paths.Project, "*.old")) try { File.Delete(f); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } }

    /// Only what Install, the downloads and the setup have made goes; nothing else in the folder is touched. The worlds, settings and screenshots lie in mcunreal/Saved.
    public static void Remove(bool keepWorlds)
    {
        if (!Paths.Installed) throw new InvalidOperationException("not installed"); var p = Paths.Project; void Gone(string d) { if (Directory.Exists(d)) Directory.Delete(d, true); }
        foreach (var d in new[] { @"mcunreal\Game", @"mcunreal\Game.new", @"mcunreal\Content", "mc264-data", "launcher" }) Gone(Path.Combine(p, d)); if (!keepWorlds) Gone(Path.Combine(p, "mcunreal"));
        foreach (var l in new[] { Menu, Desktop }) { var f = Path.Combine(l, "MCUnreal.lnk"); if (File.Exists(f)) File.Delete(f); } if (Paths.Test == null) Registry.CurrentUser.DeleteSubKeyTree(Key, false);
        File.Delete(Path.Combine(p, Paths.Mark)); var me = Environment.ProcessPath; if (!me.StartsWith(p + "\\", StringComparison.OrdinalIgnoreCase)) return;
        // this program is still running: a short command waits until it has ended, takes the file and then the folder, if nothing is left in it
        Process.Start(new ProcessStartInfo("cmd.exe", $"/d /c \"for /l %i in (1,1,20) do (if exist \"{me}\" (ping -n 2 127.0.0.1 >nul & del /q \"{Path.ChangeExtension(me, null)}.*\")) & rd \"{p}\"\"") { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Path.GetTempPath() })?.Dispose();
    }
}
