/// <summary>The version testers see, and the one-time notice shown when they first open it.</summary>
internal static class ReleaseInfo
{
    internal const string Version = "0.1.10-beta";

    internal const string Notice =
        "Welcome to the G-Nome beta!\n\n" +
        "1. Next, it asks for your G-Nome CD (or a dump of it). That's a one-time step.\n" +
        "2. Then press Play.\n" +
        "3. Something broke? Tools > \"Make a bug report\", then attach the zip to a GitHub issue.\n\n" +
        "Hosting multiplayer? Tools > \"Allow multiplayer through Windows Firewall\" once, then Tools > \"What do I tell players?\".";

    /// <summary>Shows <see cref="Notice"/> once per version. Not during smoke tests or other automated runs.</summary>
    private static string Flag => Path.Combine(GameAdapter.UserRoot, "notice-" + Version + ".txt");
    internal static bool NoticeDue() => !File.Exists(Flag);

    internal static void ShowOnce()
    {
        try
        {
            var flag = Flag;
            if (File.Exists(flag)) return;
            MessageBox.Show(Notice, "G-Nome " + Version, MessageBoxButtons.OK, MessageBoxIcon.Information);
            Directory.CreateDirectory(GameAdapter.UserRoot);
            File.WriteAllText(flag, DateTime.Now.ToString("u"));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }
}
