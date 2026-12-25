using System.Security.Cryptography;

/// <summary>Online play through G-Nome's relay (relay/ in the repo, a Cloudflare Worker): the game's
/// native/online.c carries DirectPlay over one WebSocket per PC, so nobody forwards ports or runs a VPN.
/// The host's code is made once and kept in GNome Data, so friends can reuse it; Tools > Online game code
/// shows it, copies it and can replace it.</summary>
internal static class Online
{
    /// <summary>The relay. GNOME_ONLINE_RELAY overrides it (tests run one locally with wrangler dev).</summary>
    internal static string Relay => Environment.GetEnvironmentVariable("GNOME_ONLINE_RELAY") is { Length: > 0 } r ? r : "wss://g-nome-relay.gnome-play.workers.dev";

    const string Alphabet = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";   /* no I, L, O, 0, 1: easy to read out */
    static string CodeFile => Path.Combine(GameAdapter.UserRoot, "Online", "host-code.txt");

    /// <summary>The setting for the game: "host:CODE", "join:CODE", or "" (off, or joining with no code yet).</summary>
    internal static string Mode(string mode, string typed)
    {
        var code = Clean(typed);
        if (mode == "host") return "host:" + (code.Length >= 6 ? code : HostCode());
        if (mode == "join" && code.Length >= 6) return "join:" + code;
        return "";
    }

    /// <summary>A typed code as the relay takes it: 6 to 12 of A-Z and 2-9 (relay/src/index.js). 0 and 1 become the letters they look like,
    /// for the host and the friends alike.</summary>
    internal static string Clean(string code) => new string(code.ToUpperInvariant().Replace('0', 'O').Replace('1', 'I').Where(c => c is >= 'A' and <= 'Z' or >= '2' and <= '9').Take(12).ToArray());

    internal static string HostCode(bool renew = false)
    {
        if (!renew && File.Exists(CodeFile) && Clean(File.ReadAllText(CodeFile)) is { Length: >= 6 } kept) return kept;
        var code = new string(Enumerable.Range(0, 6).Select(_ => Alphabet[RandomNumberGenerator.GetInt32(Alphabet.Length)]).ToArray());
        Directory.CreateDirectory(Path.GetDirectoryName(CodeFile)!);
        File.WriteAllText(CodeFile, code);
        return code;
    }

    /// <summary>Shows the code the game hosts with, and returns it: the one typed in the settings (<paramref name="typed"/>,
    /// perhaps a friend's from an earlier join), or this PC's own when that is empty.</summary>
    internal static string ShowCode(IWin32Window? owner, string typed, bool test = false)
    {
        var code = Mode("host", typed)["host:".Length..];
        var own = Clean(typed).Length < 6;
        for (;;)
        {
            if (!test) try { Clipboard.SetText(code); } catch (System.Runtime.InteropServices.ExternalException) { }
            // A task dialog shows its custom buttons either all as push buttons or all as command links
            // ("Cannot show both custom buttons and command links"): Close is a standard button.
            var done = TaskDialogButton.Close;
            var renew = new TaskDialogCommandLinkButton("Make a new code", "Only if someone you don't want keeps joining. Friends will need the new one.");
            var page = new TaskDialogPage
            {
                Caption = "Online game code",
                Heading = "Your online game code:  " + code,
                Text = "Copied to the clipboard: send it to the friends joining. " +
                       (own ? "It stays the same every time you host.\n\n" : "It is the one typed in Multiplayer > Online game code: empty that box to host with your own code.\n\n") +
                       "Host: Multiplayer > Online play > Host an online game, press Play, then in the game Network > Host > Internet TCP/IP.\n" +
                       "Friends: Join an online game, type this code in Online game code, press Play, then Network > Join > Internet TCP/IP.",
                Icon = TaskDialogIcon.Information,
                Buttons = { done },
                DefaultButton = done,
                AllowCancel = true,
            };
            if (own) page.Buttons.Add(renew);
            if (test) page.Created += (_, _) => done.PerformClick();   // --online-code-test: opens and closes by itself
            var picked = owner is null ? TaskDialog.ShowDialog(page) : TaskDialog.ShowDialog(owner, page);
            if (picked != renew) return code;
            code = HostCode(renew: true);
        }
    }
}
