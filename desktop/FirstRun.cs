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
