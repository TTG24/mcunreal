// Stands in for Mojang's installer: after a moment the stand-in for the Minecraft Launcher "is installed" in the made-up Minecraft folder.
using System.IO; using System.Threading;
static class P { static void Main(string[] a) { File.AppendAllText(Path.Combine(a[0], "test_log.txt"), "installer ran\n"); Thread.Sleep(2500); File.Copy(Path.Combine(a[0], "test_gives.txt"), Path.Combine(a[0], "test_official.txt")); } }
