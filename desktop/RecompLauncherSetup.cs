using Companion.Launcher.Core;

/// <summary>RecompLauncher's windowless setup step (recomplauncher.json "prepare"): GNome.exe --recomplauncher-prepare
/// --rom=&lt;the player's .cue&gt;. The same disc setup as the launcher's Game setup page, with progress printed as lines
/// instead of a window. When the game files are already copied from the disc and current, it prints
/// "progress 1 Already built" without needing the disc. The protocol itself is Companion's RecompLauncherPrepare.</summary>
internal sealed class RecompLauncherSetup : IRecompLauncherGame
{
    /// <summary>Play (GNome.exe --no-launcher) before setup: recomplauncher.json's exit_codes tells the player to press Set Up.</summary>
    internal const int NotSetUp = 3;

    private static DiscSetup.Expected Expected(GameInstallation installation) =>
        DiscSetup.Load(Path.Combine(installation.SetupFolder, "expected.json"));

    /// <summary>True when Play can start the game: the disc's files are copied for this release (a release with a new
    /// file list sets up again). A build that carries the game itself (never the public download) is always ready.</summary>
    internal static bool Ready()
    {
        var installation = GameInstallation.Current;
        return !installation.NeedsDisc || DiscSetup.Installed(Expected(installation)) is not null;
    }

    public bool IsPrepared() => Ready();

    public void ValidateInput(string inputId, string path)
    {
        if (inputId != "game") throw new InvalidDataException("G-Nome only asks for its CD.");
        var expected = Expected(GameInstallation.Current);
        using var source = CueSource.Open(path);
        var available = new HashSet<string>(source.GameFiles(), StringComparer.OrdinalIgnoreCase);
        var missing = expected.Data.Keys.Where(n => !DiscSetup.IsMusicName(n) && !DiscSetup.Dead.Contains(n) && !available.Contains(n)).ToArray();
        if (missing.Length > 0)
            throw new InvalidDataException($"That isn't the G-Nome CD: {missing.Length} of its files are missing, for example {missing[0]}. Choose the .cue file of your G-Nome CD dump.");
    }

    public Task PrepareAsync(IReadOnlyDictionary<string, string> inputs, IProgress<OperationProgress> progress, CancellationToken cancellationToken) => Task.Run(() =>
    {
        var installation = GameInstallation.Current;   /* unpacks the game's runtime into the cache on first use */
        var expected = Expected(installation);
        var disc = inputs["game"];
        if (DiscSetup.Installed(expected) is null)
        {
            using var source = CueSource.Open(disc);
            var stamp = DiscSetup.Install(source, expected, Path.Combine(installation.SetupFolder, "host-shims.dll"), progress, cancellationToken);
            if (stamp.MusicTracks == 0) progress.Report(new("No CD music on that copy: the game plays without its soundtrack. A .cue dump with its audio tracks has it.", 0.97));
        }
        progress.Report(new("Copying the box art and manual pages from your disc", 0.98));
        if (FirstRun.FetchArt(disc) is string failed) progress.Report(new("No box art: " + failed, 0.99));
        DiscLibrary.Ensure();
    }, cancellationToken);
}
