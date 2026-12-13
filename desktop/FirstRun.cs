using Companion.Launcher.Core;

/// <summary>The public download's first launch: straight to "where is your disc?", a progress bar, done.
/// Runs before the launcher window, so a new player never has to find the Game setup page.</summary>
internal static class FirstRun
{
    internal static bool Needed()
    {
        try
        {
            var installation = GameInstallation.Current;
            return installation.NeedsDisc && DiscSetup.Installed(DiscSetup.Load(Path.Combine(installation.SetupFolder, "expected.json"))) is null;
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or System.Text.Json.JsonException) { return false; }
    }

    /// <summary>Installed, but without the 1997 installer's key art (the launcher background and Key art page):
    /// setups before 0.1.2 did not copy it, and setup never runs again. Asked about once; Tools has it later.</summary>
    internal static bool ArtMissing()
    {
        try
        {
            return GameInstallation.Current.NeedsDisc && File.Exists(Path.Combine(DiscSetup.GameRoot, "setup.json"))
                && !File.Exists(ArtFile) && !File.Exists(Path.Combine(DiscSetup.GameRoot, "Extras", "key-art-asked.txt"));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return false; }
    }
    private static string ArtFile => Path.Combine(DiscSetup.GameRoot, "Extras", DiscLibrary.KeyArt);

    /// <summary>The key art from a disc, drive, image or folder: just that file, no reinstall. Null on success.</summary>
    internal static string? FetchArt(string choice)
    {
        try
        {
            using var source = CueSource.Open(choice);
            Directory.CreateDirectory(Path.GetDirectoryName(ArtFile)!);
            var part = ArtFile + ".partial";
            using (var output = new FileStream(part, FileMode.Create, FileAccess.Write))
                if (!source.TryCopyRootFile(DiscLibrary.KeyArt, output)) { output.Dispose(); File.Delete(part); return $"That disc has no {DiscLibrary.KeyArt}. Pick the G-Nome CD or the dump you installed from."; }
            File.Move(part, ArtFile, true);
            DiscLibrary.Ensure();
            return null;
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or System.ComponentModel.Win32Exception)
        {
            return error.Message;
        }
    }

    /// <summary>A drive holding the G-Nome CD needs no question; otherwise ask once (or every time, from Tools).</summary>
    internal static void ArtIfMissing(IWin32Window? owner, bool fromTools)
    {
        if (!fromTools && !ArtMissing()) return;
        foreach (var drive in DriveInfo.GetDrives())
        {
            try
            {
                var root = drive.RootDirectory.FullName;
                if (drive.IsReady && File.Exists(Path.Combine(root, DiscLibrary.KeyArt)) && File.Exists(Path.Combine(root, "G-NOME", "G-NOME.EXE")) && FetchArt(root) is null)
                {
                    if (fromTools) MessageBox.Show(owner, "Copied the artwork from your CD. Close and reopen the launcher to see the background.", "Launcher artwork", MessageBoxButtons.OK, MessageBoxIcon.Information);
                    return;
                }
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
        if (!fromTools)
        {
            var answer = MessageBox.Show(owner,
                "Your launcher is missing its background picture.\n\nIt comes from your G-Nome CD, and versions before 0.1.2 didn't copy it during setup. " +
                "Point to the CD or disc image you installed from and only that picture is copied: nothing is reinstalled.\n\nYou can also do this later: Tools > Get the artwork from your CD.",
                "Launcher artwork", MessageBoxButtons.OKCancel, MessageBoxIcon.Information);
            Directory.CreateDirectory(Path.GetDirectoryName(ArtFile)!);
            File.WriteAllText(Path.Combine(DiscSetup.GameRoot, "Extras", "key-art-asked.txt"), DateTime.Now.ToString("u"));
            if (answer != DialogResult.OK) return;
        }
        while (true)
        {
            var choice = DiscPicker.Ask(owner);
            if (choice is null) return;
            var error = FetchArt(choice);
            if (error is null) { MessageBox.Show(owner, fromTools ? "Done. Close and reopen the launcher to see the background." : "Done: the launcher has its artwork again.", "Launcher artwork", MessageBoxButtons.OK, MessageBoxIcon.Information); return; }
            MessageBox.Show(owner, error, "That didn't work", MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }

    internal static void SetUpIfNeeded()
    {
        if (!Needed()) return;
        var installation = GameInstallation.Current;
        var expected = DiscSetup.Load(Path.Combine(installation.SetupFolder, "expected.json"));
        while (true)
        {
            var choice = DiscPicker.Ask(null);
            if (choice is null) return;   /* the launcher still opens; Game setup is there for later */
            var error = Run(installation, expected, choice);
            if (error is null) return;
            MessageBox.Show(error, "That didn't work", MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }

    /// <summary>Installs with a small progress window. Returns null on success, or what to tell the player.</summary>
    internal static string? Run(GameInstallation installation, DiscSetup.Expected expected, string choice)
    {
        using var form = new Form
        {
            Text = "Setting up G-Nome", FormBorderStyle = FormBorderStyle.FixedDialog, ControlBox = false, Width = 520, Height = 150,
            StartPosition = FormStartPosition.CenterScreen, Font = new Font("Segoe UI", 10f), Icon = AppIcon.Get(),
        };
        var label = new Label { Text = "Reading your disc…", Left = 16, Top = 16, Width = 470, AutoEllipsis = true };
        var bar = new ProgressBar { Left = 16, Top = 48, Width = 470, Height = 18, Maximum = 1000 };
        form.Controls.Add(label); form.Controls.Add(bar);
        string? failure = null;
        DiscSetup.Stamp? stamp = null;
        form.Shown += async (_, _) =>
        {
            var progress = new Progress<OperationProgress>(p =>
            {
                label.Text = p.Detail;
                if (p.Fraction is double f) bar.Value = Math.Clamp((int)(f * 1000), 0, 1000);
            });
            try
            {
                stamp = await Task.Run(() =>
                {
                    using var source = CueSource.Open(choice);
                    return DiscSetup.Install(source, expected, Path.Combine(installation.SetupFolder, "host-shims.dll"), progress, CancellationToken.None);
                });
            }
            catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or System.ComponentModel.Win32Exception)
            {
                failure = error.Message;
            }
            form.Close();
        };
        form.ShowDialog();
        if (failure is not null) return failure;
        var music = stamp!.MusicTracks == 0 ? "\n\nNo CD music was found, so it will play without the soundtrack. Run Game setup again with the real CD (or a .cue dump) to add it." : "";
        MessageBox.Show("Done! G-Nome is ready. You can put the disc away." + music, "G-Nome is ready", MessageBoxButtons.OK, MessageBoxIcon.Information);
        return null;
    }
}
