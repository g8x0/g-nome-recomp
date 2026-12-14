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

    internal static string Clean(string code) => new string(code.ToUpperInvariant().Where(c => Alphabet.Contains(c) || c is 'I' or 'L' or 'O' or '0' or '1').ToArray());

    internal static string HostCode(bool renew = false)
    {
        if (!renew && File.Exists(CodeFile) && Clean(File.ReadAllText(CodeFile)) is { Length: >= 6 } kept) return kept;
        var code = new string(Enumerable.Range(0, 6).Select(_ => Alphabet[RandomNumberGenerator.GetInt32(Alphabet.Length)]).ToArray());
        Directory.CreateDirectory(Path.GetDirectoryName(CodeFile)!);
        File.WriteAllText(CodeFile, code);
        return code;
    }

    internal static void ShowCode(IWin32Window? owner)
    {
        var code = HostCode();
        for (;;)
        {
            try { Clipboard.SetText(code); } catch (System.Runtime.InteropServices.ExternalException) { }
            var answer = MessageBox.Show(owner,
                $"Your online game code:  {code}\n\nCopied to the clipboard. Send it to the friends joining.\n\n" +
                "To host: Multiplayer > Online play > Host an online game, press Play, then in the game Network > Host > Internet TCP/IP, and wait in the lobby.\n" +
                "Friends: Multiplayer > Online play > Join an online game, type this code in Online game code, press Play, then Network > Join > Internet TCP/IP.\n\n" +
                "The code stays the same each time you host. Make a new one (for example if someone you don't want keeps joining)?",
                "Online game code", MessageBoxButtons.YesNo, MessageBoxIcon.Information);
            if (answer != DialogResult.Yes) return;
            code = HostCode(renew: true);
        }
    }
}
