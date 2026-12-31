// Stands in for Unreal in the tests: no window, writes down how it was called, waits a moment and ends with the code it was told.
File.WriteAllText(Path.Combine(Environment.CurrentDirectory, "standin_called.txt"), Environment.CommandLine); Thread.Sleep(700);
if (Environment.GetEnvironmentVariable("STANDIN_LOG") is { } log) { var to = args.First(a => a.StartsWith("-abslog="))[8..].Trim('"'); Directory.CreateDirectory(Path.GetDirectoryName(to)!); File.WriteAllText(to, File.ReadAllText(log)); }        // a crash: Unreal leaves it in its log
if (Environment.GetEnvironmentVariable("STANDIN_AGAIN") is { } again && again.Split('\n') is [var file, var text]) { if (!Environment.CommandLine.Contains("-mcorder=")) File.WriteAllText(file, text); File.AppendAllText(file + ".calls", Environment.CommandLine + "\n"); }        // a server with other numbers: once more, please
return int.Parse(Environment.GetEnvironmentVariable("STANDIN_EXIT") ?? "0");
