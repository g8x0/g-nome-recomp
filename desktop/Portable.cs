/// <summary>The downloaded GNome.exe keeps everything (game files from the disc, saves, settings, logs) in a
/// "GNome Data" folder beside itself. Falls back to %LOCALAPPDATA%\GNomeStatic when that folder can't be written
/// (Program Files, a read-only share). The developer checkout and GNOME_USER_DATA are left alone.</summary>
internal static class Portable
{
    internal const string FolderName = "GNome Data";

    internal static void Apply()
    {
        if (Environment.GetEnvironmentVariable("GNOME_USER_DATA") is not null) return;
        if (typeof(Portable).Assembly.GetManifestResourceInfo("GNome.bundle-manifest.json") is null) return;
        if (Path.GetDirectoryName(Environment.ProcessPath) is not string beside) return;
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
