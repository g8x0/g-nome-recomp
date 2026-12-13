using System.Diagnostics;
using System.Drawing.Imaging;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

/// <summary>
/// Tools > "Make a bug report": one zip on the Desktop with everything a developer needs, so a tester
/// only has to attach one file. Contents:
/// report.txt (build, Windows, CPU, memory, GPUs and drivers, screens, the launcher settings),
/// Logs/ (the newest runtime logs, crash notes and dumps, a snapshot of a frozen game),
/// Diagnostics/ (the playtest recorder's newest session and its bug marks, screenshots as PNG),
/// Settings/ (the game's INI files and the launcher's settings) and Saves/ (the save games, a few hundred bytes each).
/// The Windows user name is replaced in every text file. Nothing is sent anywhere: the player attaches the zip themselves.
/// </summary>
internal static class BugReport
{
    internal const string IssuesUrl = "https://github.com/rages4calm/g-nome-recomp/issues/new/choose";
    private const long MaxDiagnosticsBytes = 15L << 20;
    private static readonly string[] TextExtensions = { ".txt", ".log", ".ini", ".json", ".md", ".csv" };

    internal static string LogsFolder => Path.Combine(GameAdapter.UserRoot, "Logs");

    /// <summary>Keeps the Logs folder from growing forever: the newest 30 runtime logs and 10 crashes.</summary>
    internal static void Prune()
    {
        try
        {
            if (!Directory.Exists(LogsFolder)) return;
            static void Keep(IEnumerable<FileInfo> files, int count)
            {
                foreach (var old in files.OrderByDescending(f => f.LastWriteTimeUtc).Skip(count))
                    try { old.Delete(); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            }
            var logs = new DirectoryInfo(LogsFolder);
            Keep(logs.EnumerateFiles("runtime-*.log"), 30);
            Keep(logs.EnumerateFiles("crash-*.dmp").Concat(logs.EnumerateFiles("hang-*.dmp")), 10);
            Keep(logs.EnumerateFiles("crash-*.txt"), 20);
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }

    internal static async Task MakeAsync(IReadOnlyDictionary<string, JsonElement> values, object? owner, IProgress<Companion.Launcher.Core.OperationProgress>? progress)
    {
        var window = owner as IWin32Window;
        var running = Process.GetProcessesByName("GNomeNative");
        var snapshot = false;
        if (running.Length > 0)
            snapshot = MessageBox.Show(window, "G-Nome is still running.\n\nIf it is frozen or stuck, choose Yes: the report then includes a snapshot of the game as it is right now, which shows where it got stuck. The game keeps running.\n\nInclude a snapshot?",
                "Make a bug report", MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes;
        progress?.Report(new("Collecting logs and settings…"));
        var desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        if (!Directory.Exists(desktop)) desktop = GameAdapter.UserRoot;
        var target = Path.Combine(desktop, $"G-Nome bug report {DateTime.Now:yyyy-MM-dd HHmm}.zip");
        await Task.Run(() => Build(target, values, snapshot ? running : Array.Empty<Process>()));
        foreach (var p in running) p.Dispose();
        progress?.Report(new("Report saved."));
        var size = new FileInfo(target).Length;
        var tooBig = size > 24L << 20;
        var answer = MessageBox.Show(window,
            $"Saved to your Desktop:\n{Path.GetFileName(target)} ({size / 1024.0 / 1024.0:0.0} MB)\n\n" +
            (tooBig ? "It is bigger than GitHub's 25 MB limit for attachments, so share it through a cloud drive link (OneDrive, Google Drive, Dropbox) instead.\n\n"
                    : "Attach it to a new issue on the G-Nome GitHub page (drag the file into the text box), or send it to the developer.\n\n") +
            "Open the GitHub issue page now?",
            "Make a bug report", MessageBoxButtons.YesNo, MessageBoxIcon.Information);
        Process.Start(new ProcessStartInfo("explorer.exe", $"/select,\"{target}\"") { UseShellExecute = true })?.Dispose();
        if (answer == DialogResult.Yes) Process.Start(new ProcessStartInfo(IssuesUrl) { UseShellExecute = true })?.Dispose();
    }

    /// <summary>Tests: the zip alone, no dialogs and no snapshot.</summary>
    internal static void BuildForTest(string target, IReadOnlyDictionary<string, JsonElement> values) => Build(target, values, Array.Empty<Process>());

    private static void Build(string target, IReadOnlyDictionary<string, JsonElement> values, Process[] snapshot)
    {
        var root = GameAdapter.UserRoot;
        Directory.CreateDirectory(LogsFolder);
        foreach (var p in snapshot)
            try { Snapshot(p, Path.Combine(LogsFolder, $"hang-{DateTime.Now:yyyyMMdd-HHmmss}-{p.Id}.dmp")); } catch (Exception error) when (error is IOException or InvalidOperationException or System.ComponentModel.Win32Exception) { }
        var temp = target + ".partial";
        using (var zip = ZipFile.Open(temp, ZipArchiveMode.Create))
        {
            Text(zip, "report.txt", Summary(values));
            var logs = Files(LogsFolder, "runtime-*.log").Take(8)
                .Concat(Files(LogsFolder, "crash-*.txt").Take(5))
                .Concat(Files(LogsFolder, "crash-*.dmp").Take(3))
                .Concat(Files(LogsFolder, "hang-*.dmp").Take(3));
            foreach (var file in logs) Add(zip, file, "Logs/" + file.Name);
            AddDiagnostics(zip, Path.Combine(root, "Diagnostics"));
            foreach (var file in Files(Path.Combine(root, "Settings"), "*.*")) Add(zip, file, "Settings/" + file.Name);
            foreach (var file in Files(Path.Combine(root, "Companion"), "*.json", SearchOption.AllDirectories))
                Add(zip, file, "Settings/Companion/" + Path.GetRelativePath(Path.Combine(root, "Companion"), file.FullName).Replace('\\', '/'));
            var saves = SaveFolder(values);
            foreach (var file in Files(saves, "*.SAV")) Add(zip, file, "Saves/" + file.Name);
            if (File.Exists(Path.Combine(saves, "7THLEVEL.INI"))) Add(zip, new FileInfo(Path.Combine(saves, "7THLEVEL.INI")), "Saves/7THLEVEL.INI");
        }
        File.Move(temp, target, true);
    }

    private static string SaveFolder(IReadOnlyDictionary<string, JsonElement> values)
    {
        var custom = values.TryGetValue("saves.folder", out var v) && v.ValueKind == JsonValueKind.String ? v.GetString()?.Trim().Trim('"') : null;
        if (!string.IsNullOrEmpty(custom))
        {
            var expanded = Environment.ExpandEnvironmentVariables(custom);
            if (Path.IsPathFullyQualified(expanded) && Directory.Exists(expanded)) return expanded;
        }
        return Path.Combine(GameAdapter.UserRoot, "Saves");
    }

    private static IEnumerable<FileInfo> Files(string folder, string pattern, SearchOption option = SearchOption.TopDirectoryOnly)
    {
        if (!Directory.Exists(folder)) return Array.Empty<FileInfo>();
        try { return new DirectoryInfo(folder).EnumerateFiles(pattern, option).OrderByDescending(f => f.LastWriteTimeUtc).ToArray(); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return Array.Empty<FileInfo>(); }
    }

    /// <summary>The recorder's newest session (all four of its files) and the newest bug marks, up to 15 MB. Screenshots become PNGs; motion clips are left out.</summary>
    private static void AddDiagnostics(ZipArchive zip, string folder)
    {
        var newest = Files(folder, "session-*.txt").FirstOrDefault();
        if (newest is null) return;
        var stamp = newest.Name["session-".Length..^4];
        foreach (var kind in new[] { "session", "inputs", "polls", "hashes" })
        {
            var file = new FileInfo(Path.Combine(folder, $"{kind}-{stamp}.txt"));
            if (file.Exists) Add(zip, file, "Diagnostics/" + file.Name);
        }
        long used = 0;
        foreach (var mark in Files(folder, "mark-*.*").Where(f => f.LastWriteTimeUtc > DateTime.UtcNow.AddDays(-3)))
        {
            if (used > MaxDiagnosticsBytes) break;
            if (mark.Extension.Equals(".bmp", StringComparison.OrdinalIgnoreCase))
            {
                try
                {
                    using var image = Image.FromFile(mark.FullName);
                    var entry = zip.CreateEntry("Diagnostics/" + Path.ChangeExtension(mark.Name, ".png"), CompressionLevel.NoCompression);
                    using var stream = entry.Open();
                    using var png = new MemoryStream();
                    image.Save(png, ImageFormat.Png);
                    used += png.Length; png.Position = 0; png.CopyTo(stream);
                }
                catch (Exception error) when (error is IOException or OutOfMemoryException or ArgumentException) { }
            }
            else { Add(zip, mark, "Diagnostics/" + mark.Name); used += mark.Length; }
        }
    }

    private static void Add(ZipArchive zip, FileInfo file, string name)
    {
        try
        {
            using var input = new FileStream(file.FullName, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            if (TextExtensions.Contains(file.Extension.ToLowerInvariant()) && file.Length < 64L << 20)
            {
                using var reader = new StreamReader(input, Encoding.UTF8, true);
                Text(zip, name, reader.ReadToEnd());
                return;
            }
            var entry = zip.CreateEntry(name, CompressionLevel.Optimal);
            using var output = entry.Open();
            input.CopyTo(output);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Text(zip, name + ".unreadable.txt", error.Message); }
    }

    private static void Text(ZipArchive zip, string name, string text)
    {
        var entry = zip.CreateEntry(name, CompressionLevel.Optimal);
        using var writer = new StreamWriter(entry.Open(), new UTF8Encoding(false));
        writer.Write(Scrub(text));
    }

    /// <summary>The user's profile folder and name become placeholders, so a report does not carry who sent it.</summary>
    private static string Scrub(string text)
    {
        var profile = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        if (profile.Length > 3) text = text.Replace(profile, "%USERPROFILE%", StringComparison.OrdinalIgnoreCase).Replace(profile.Replace('\\', '/'), "%USERPROFILE%", StringComparison.OrdinalIgnoreCase);
        var user = Environment.UserName;
        if (user.Length >= 3) text = text.Replace(user, "<user>", StringComparison.OrdinalIgnoreCase);
        var machine = Environment.MachineName;
        if (machine.Length >= 3) text = text.Replace(machine, "<pc>", StringComparison.OrdinalIgnoreCase);
        return text;
    }

    private static string Summary(IReadOnlyDictionary<string, JsonElement> values)
    {
        var s = new StringBuilder();
        s.AppendLine($"G-Nome bug report, {DateTime.Now:yyyy-MM-dd HH:mm} (UTC{DateTimeOffset.Now:zzz})");
        s.AppendLine();
        s.AppendLine("[Build]");
        s.AppendLine($"version: {ReleaseInfo.Version}");
        try
        {
            var install = GameInstallation.Current;
            s.AppendLine($"bundle: {install.BundleId ?? "developer checkout"}");
            s.AppendLine($"runtime: {Path.GetFileName(install.Runtime)} {Md5(install.Runtime)} ({File.GetLastWriteTime(install.Runtime):yyyy-MM-dd HH:mm})");
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException) { s.AppendLine("runtime: unavailable, " + error.Message); }
        s.AppendLine($"launcher: {Environment.ProcessPath} ({typeof(BugReport).Assembly.GetName().Version})");
        s.AppendLine();
        s.AppendLine("[System]");
        s.AppendLine($"windows: {Windows11(Registry("SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductName"))} {Registry("SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "DisplayVersion")} (build {Environment.OSVersion.Version.Build}.{Registry("SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "UBR")}), {(Environment.Is64BitOperatingSystem ? "64" : "32")}-bit");
        s.AppendLine($"cpu: {Registry("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString")?.Trim()} ({Environment.ProcessorCount} threads)");
        s.AppendLine($"memory: {GC.GetGCMemoryInfo().TotalAvailableMemoryBytes / 1024.0 / 1024 / 1024:0.0} GB");
        foreach (var gpu in Gpus()) s.AppendLine("gpu: " + gpu);
        foreach (var screen in Screen.AllScreens) s.AppendLine($"screen: {screen.Bounds.Width}x{screen.Bounds.Height} at {screen.Bounds.X},{screen.Bounds.Y}, scale {Scale(screen)}%, {screen.BitsPerPixel}-bit{(screen.Primary ? " (primary)" : "")}");
        s.AppendLine($"game running now: {(Process.GetProcessesByName("GNomeNative").Length > 0 ? "yes" : "no")}");
        s.AppendLine();
        var setup = Path.Combine(DiscSetup.GameRoot, "setup.json");
        if (File.Exists(setup)) { s.AppendLine(); s.AppendLine("[Disc setup]"); s.AppendLine(File.ReadAllText(setup).Trim()); }
        s.AppendLine();
        s.AppendLine("[Launcher settings]");
        foreach (var (key, value) in values.OrderBy(v => v.Key, StringComparer.Ordinal)) s.AppendLine($"{key} = {value}");
        s.AppendLine();
        s.AppendLine("[Files]");
        s.AppendLine("Logs/runtime-*.log: one per game run, newest first. Crash notes and dumps are crash-*.txt/.dmp; hang-*.dmp is a snapshot of a frozen game.");
        s.AppendLine("Diagnostics/: the playtest recorder (Diagnostics > Playtest recorder), when it was on.");
        return s.ToString();
    }

    private static IEnumerable<string> Gpus()
    {
        var list = new List<string>();
        try
        {
            using var cls = Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}");
            if (cls is null) return list;
            foreach (var sub in cls.GetSubKeyNames().Where(n => n.Length == 4 && n.All(char.IsDigit)))
            {
                using var key = cls.OpenSubKey(sub);
                if (key?.GetValue("DriverDesc") is string name)
                    list.Add($"{name}, driver {key.GetValue("DriverVersion")} ({key.GetValue("DriverDate")})");
            }
        }
        catch (Exception error) when (error is System.Security.SecurityException or UnauthorizedAccessException or IOException) { }
        return list.Distinct();
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")] private static extern IntPtr MonitorFromPoint(Point point, uint flags);
    [System.Runtime.InteropServices.DllImport("shcore.dll")] private static extern int GetDpiForMonitor(IntPtr monitor, int type, out uint x, out uint y);
    /// <summary>The screen's Windows display scale (100, 125, 150...), or "?" when Windows won't say.</summary>
    private static string Scale(Screen screen)
    {
        try
        {
            var centre = new Point(screen.Bounds.X + screen.Bounds.Width / 2, screen.Bounds.Y + screen.Bounds.Height / 2);
            return GetDpiForMonitor(MonitorFromPoint(centre, 2), 0, out var dpi, out _) == 0 ? (dpi * 100 / 96).ToString() : "?";
        }
        catch (Exception error) when (error is DllNotFoundException or EntryPointNotFoundException) { return "?"; }
    }

    /// <summary>Windows 11 still says "Windows 10" in ProductName; build 22000 and later is 11.</summary>
    private static string? Windows11(string? name) =>
        name is not null && Environment.OSVersion.Version.Build >= 22000 ? name.Replace("Windows 10", "Windows 11") : name;

    private static string? Registry(string path, string name)
    {
        try { using var key = Microsoft.Win32.Registry.LocalMachine.OpenSubKey(path); return key?.GetValue(name)?.ToString(); }
        catch (Exception error) when (error is System.Security.SecurityException or UnauthorizedAccessException or IOException) { return null; }
    }

    private static string Md5(string path)
    {
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        return Convert.ToHexString(MD5.HashData(stream)).ToLowerInvariant();
    }

    [DllImport("dbghelp.dll", SetLastError = true)]
    private static extern bool MiniDumpWriteDump(IntPtr process, int processId, Microsoft.Win32.SafeHandles.SafeFileHandle file, int type, IntPtr exception, IntPtr user, IntPtr callback);

    /// <summary>A small dump of a running (frozen) game: every thread's stack. The game is not stopped.</summary>
    private static void Snapshot(Process game, string path)
    {
        using var file = new FileStream(path, FileMode.Create, FileAccess.Write, FileShare.None);
        const int type = 0x1000 | 0x20000 | 0x4;   /* MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpWithHandleData */
        if (!MiniDumpWriteDump(game.Handle, game.Id, file.SafeFileHandle, type, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero))
            throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
    }
}
