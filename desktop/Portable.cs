/// <summary>The downloaded GNome.exe keeps everything (game files from the disc, saves, settings, logs) in a
/// "GNome Data" folder beside itself. Falls back to %LOCALAPPDATA%\GNomeStatic when that folder can't be written
/// (Program Files, a read-only share). The developer checkout and GNOME_USER_DATA are left alone.
/// Installed by RecompLauncher, everything goes in its data folder instead (RECOMPLAUNCHER_DATA, {install}\recompdata),
/// the one folder it backs up and keeps through updates; also when GNome.exe is started by hand in that install.</summary>
internal static class Portable
{
    internal const string FolderName = "GNome Data";

    internal static void Apply()
    {
        if (Environment.GetEnvironmentVariable("GNOME_USER_DATA") is not null) return;
        if (typeof(Portable).Assembly.GetManifestResourceInfo("GNome.bundle-manifest.json") is null) return;
        if (Path.GetDirectoryName(Environment.ProcessPath) is not string beside) return;
        if (RecompLauncherData(beside) is string managed) { UseRecompLauncherData(managed); return; }
        var folder = Path.Combine(beside, FolderName);
        var fresh = !Directory.Exists(folder);
        try
        {
            Directory.CreateDirectory(folder);
            var probe = Path.Combine(folder, ".write-test");
            File.WriteAllText(probe, "");
            File.Delete(probe);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return; }
        Environment.SetEnvironmentVariable("GNOME_USER_DATA", folder);   /* the game, and every helper process, inherit it */
        if (fresh) CopyOld(folder);
    }

    /// <summary>RecompLauncher's data folder for this install, or null when RecompLauncher doesn't manage it.</summary>
    internal static string? RecompLauncherData(string install)
    {
        if (Environment.GetEnvironmentVariable("RECOMPLAUNCHER_DATA") is { Length: > 0 } given) return Path.GetFullPath(given);
        return Companion.Launcher.Updates.UpdateEnvironment.IsManagedByRecompLauncher(install) ? Path.Combine(install, "recompdata") : null;
    }

    /// <summary>The unpacked game runtime is a cache (RecompLauncher leaves cache\ out of save backups); photo-mode
    /// pictures go to Screenshots in the data folder, not Pictures\G-Nome, which is outside the install.</summary>
    private static void UseRecompLauncherData(string data)
    {
        Directory.CreateDirectory(data);
        Environment.SetEnvironmentVariable("GNOME_USER_DATA", data);
        if (Environment.GetEnvironmentVariable("GNOME_CACHE_ROOT") is null)
            Environment.SetEnvironmentVariable("GNOME_CACHE_ROOT", Path.Combine(data, "cache", "Runtime"));
        if (Environment.GetEnvironmentVariable("GNOME_SHOT_DIR") is null)
            Environment.SetEnvironmentVariable("GNOME_SHOT_DIR", Path.Combine(data, "Screenshots"));
    }

    /// <summary>Someone who ran the first beta has everything in %LOCALAPPDATA%\GNomeStatic: copy it (never move it) so they
    /// don't have to set up from the disc again. Only the disc setup, saves and settings: logs and the unpacked runtime stay behind.</summary>
    private static void CopyOld(string folder)
    {
        var old = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "GNomeStatic");
        if (!Directory.Exists(old)) return;
        try
        {
            foreach (var name in new[] { "Game", "Saves", "Settings" })
                if (Directory.Exists(Path.Combine(old, name))) Copy(Path.Combine(old, name), Path.Combine(folder, name));
            foreach (var file in Directory.EnumerateFiles(old, "notice-*.txt")) File.Copy(file, Path.Combine(folder, Path.GetFileName(file)), false);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }

    private static void Copy(string from, string to)
    {
        Directory.CreateDirectory(to);
        foreach (var file in Directory.EnumerateFiles(from)) File.Copy(file, Path.Combine(to, Path.GetFileName(file)), false);
        foreach (var directory in Directory.EnumerateDirectories(from)) Copy(directory, Path.Combine(to, Path.GetFileName(directory)));
    }
}
