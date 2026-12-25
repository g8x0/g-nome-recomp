using System.Diagnostics;
using System.Text.Json;
using System.Text.RegularExpressions;
using Companion.Launcher.Core;
using Microsoft.Win32;

/// <summary>Invite links: Tools > Copy invite link gives the host https://carl-prewitt.com/gnome-join/#CODE to paste in
/// a chat. That page (tools/invite-page) has one button, g-nome://join/CODE, which Windows opens with GNome.exe --invite
/// "&lt;link&gt;"; G-Nome asks first, then starts joining that code, exactly like Online play > Join with the code typed in.
/// The code sits after the #, so browsers never send it to the website.
/// The g-nome link type is registered for this Windows user only (HKCU\Software\Classes\g-nome) by the downloaded
/// build each time it starts, so it follows GNome.exe when it is moved; Multiplayer > Open invite links turns it off.
/// A link can come from anyone: only an exact g-nome://join/CODE is accepted, and nothing starts without a yes.</summary>
internal static class Invite
{
    internal const string Flag = "--invite";
    internal const string Page = "https://carl-prewitt.com/gnome-join/";
    private const string Scheme = "g-nome";
    private const string Key = @"Software\Classes\" + Scheme;

    internal static string Link(string code) => Page + "#" + code;

    /// <summary>The code in g-nome://join/CODE (the relay's own rule for codes), or null for anything else.</summary>
    internal static string? Parse(string link)
    {
        var match = Regex.Match(link, @"\Ag-nome://join/([A-Z2-9]{6,12})/?\z", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        return match.Success ? match.Groups[1].Value.ToUpperInvariant() : null;
    }

    private static string Command(string exe) => $"\"{exe}\" {Flag} \"%1\"";

    /// <summary>Registers (or, turned off, removes) the link type for this copy. Never stops G-Nome from starting.</summary>
    internal static void Register()
    {
        if (typeof(Invite).Assembly.GetManifestResourceInfo("GNome.bundle-manifest.json") is null || Environment.ProcessPath is not string exe) return;   /* a developer checkout */
        try
        {
            var adapter = new GameAdapter();
            var values = adapter.ReadSettings(adapter.Profiles.Single()).Values;
            var on = !(values.TryGetValue("multiplayer.invite-links", out var v) && v.ToString().Equals("False", StringComparison.OrdinalIgnoreCase));
            using var now = Registry.CurrentUser.OpenSubKey(Key + @"\shell\open\command");
            var current = now?.GetValue(null) as string;
            if (on && current != Command(exe))
            {
                using var root = Registry.CurrentUser.CreateSubKey(Key);
                root.SetValue(null, "URL:G-Nome invite link"); root.SetValue("URL Protocol", "");
                using var icon = root.CreateSubKey("DefaultIcon"); icon.SetValue(null, $"\"{exe}\",0");
                using var command = root.CreateSubKey(@"shell\open\command"); command.SetValue(null, Command(exe));
            }
            else if (!on && current == Command(exe)) Registry.CurrentUser.DeleteSubKeyTree(Key, false);   /* another copy's stays */
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or System.Security.SecurityException or JsonException or InvalidDataException) { }
    }

    /// <summary>GNome.exe --invite "g-nome://join/CODE": a friend clicked Join on the invite page.</summary>
    internal static int Open(string link)
    {
        Application.SetHighDpiMode(HighDpiMode.PerMonitorV2); Application.EnableVisualStyles();
        if (Parse(link) is not string code)
        {
            MessageBox.Show("That isn't a G-Nome invite link. Ask your friend to copy it again: Tools > Copy invite link.", "G-Nome invite", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return 2;
        }
        var self = Environment.ProcessPath!;
        if (FirstRun.Needed())
        {
            Process.Start(self, "--first-run")?.WaitForExit();
            if (FirstRun.Needed()) return RecompLauncherSetup.NotSetUp;   /* they closed the disc setup */
        }
        var newer = Newer();
        var join = new TaskDialogCommandLinkButton("Join the game", "Starts G-Nome and connects through its relay.");
        var launcher = new TaskDialogCommandLinkButton(newer is null ? "Open the launcher instead" : "Update first", newer is null ? "To change your settings before you join. Click the invite again after." : "Opens the launcher, which offers the update. Click the invite again after.");
        var page = new TaskDialogPage
        {
            Caption = "G-Nome invite",
            Heading = "Join your friend's game?",
            Text = $"Game code: {code}\n\nWhen G-Nome opens, choose Network > Join > Internet TCP/IP, then pick the game in the list. Your friend has to be hosting already." +
                   (newer is null ? "" : $"\n\nG-Nome {newer} is out and you have {ReleaseInfo.Version}. Everyone in a game needs the same version."),
            Icon = newer is null ? TaskDialogIcon.Information : TaskDialogIcon.Warning,
            Buttons = { join, launcher, TaskDialogButton.Cancel },
            DefaultButton = newer is null ? join : launcher,
            AllowCancel = true,
        };
        var picked = TaskDialog.ShowDialog(page, TaskDialogStartupLocation.CenterScreen);
        if (picked == launcher) { Process.Start(self)?.Dispose(); return 0; }
        if (picked != join || GameRunning(null)) return 0;
        var adapter = new GameAdapter();
        Lobby.Launch(adapter.ReadSettings(adapter.Profiles.Single()).Values, code);
        return 0;
    }

    /// <summary>The newer release's version, if GitHub answers within a few seconds.</summary>
    private static string? Newer()
    {
        if (!Updater.Applies) return null;
        try
        {
            using var stop = new CancellationTokenSource(TimeSpan.FromSeconds(4));
            return Task.Run(() => Updater.CheckAsync(stop.Token)).GetAwaiter().GetResult()?.Version.ToString();
        }
        catch { return null; }
    }

    private static bool GameRunning(IWin32Window? owner)
    {
        if (Process.GetProcessesByName("GNomeNative").Length == 0) return false;
        MessageBox.Show(owner, "G-Nome is already running. Close the game first, then try again.", "G-Nome", MessageBoxButtons.OK, MessageBoxIcon.Information);
        return true;
    }

    /// <summary>Tools > Copy invite link.</summary>
    internal static void ShowLink(IWin32Window? owner, IReadOnlyDictionary<string, JsonElement> values, bool test = false)
    {
        string Value(string id) => values.TryGetValue(id, out var v) ? v.ToString() : "";
        var hosting = Value("multiplayer.online") == "host";
        /* The code the game will host with: a code typed in the settings counts only while they say Host (otherwise it is a friend's). */
        var code = hosting ? Online.Mode("host", Value("multiplayer.online-code"))[5..] : Online.HostCode();
        var link = Link(code);
        var copied = true;
        if (!test) try { Clipboard.SetText(link); } catch (System.Runtime.InteropServices.ExternalException) { copied = false; }
        var host = new TaskDialogCommandLinkButton("Host now", "Starts G-Nome hosting an online game with this link's code. Then choose Network > Host > Internet TCP/IP.");
        var page = new TaskDialogPage
        {
            Caption = "Invite link",
            Heading = link,
            Text = (copied ? "Copied: paste it in Discord or any chat." : "Windows would not let G-Nome copy it, so type or copy it from here.") +
                   " Friends click it, press Join, and G-Nome opens already set to join you.\n\n" +
                   "The link stays the same every time you host. Anyone who has it can join while you're hosting; Tools > Online game code makes a new one.",
            Icon = TaskDialogIcon.Information,
            Buttons = { host, TaskDialogButton.Close },
            DefaultButton = TaskDialogButton.Close,
            AllowCancel = true,
        };
        var picked = owner is null ? TaskDialog.ShowDialog(page) : TaskDialog.ShowDialog(owner, page);
        if (picked == host && !GameRunning(owner)) ProcessGameRuntime.Start(HostPlan(values, code)).Dispose();
    }

    internal static LaunchPlan HostPlan(IReadOnlyDictionary<string, JsonElement> values, string code)
    {
        var adapter = new GameAdapter();
        var settings = new Dictionary<string, JsonElement>(values) { ["multiplayer.online"] = OptionValue.From("host"), ["multiplayer.online-code"] = OptionValue.From(code) };
        return adapter.BuildLaunchPlan(adapter.Profiles.Single(), settings, false);
    }

    /// <summary>--invite-test: what each link would do, no windows and no game.</summary>
    internal static int Test()
    {
        var adapter = new GameAdapter(); var values = adapter.ReadSettings(adapter.Profiles.Single()).Values;
        var failed = 0;
        void Check(string link, string? expected) { var got = Parse(link); var ok = got == expected; if (!ok) failed++; Console.WriteLine($"{(ok ? "ok  " : "FAIL")} {link.Replace("\n", "\\n")} -> {got ?? "refused"}"); }
        Check("g-nome://join/K7Q2MX", "K7Q2MX"); Check("g-nome://join/k7q2mx/", "K7Q2MX"); Check("G-NOME://JOIN/K7Q2MX", "K7Q2MX");
        foreach (var bad in new[] { "", "g-nome://join/", "g-nome://join/K7Q2", "g-nome://join/K7Q2MXK7Q2MXK", "g-nome://join/K7Q2MX\n", "g-nome://join/K7Q2MX --setup-from x", "g-nome://join/K7Q2MX\" --firewall 1",
                                    "g-nome://host/K7Q2MX", "g-nome://join/../../x", "https://carl-prewitt.com/gnome-join/#K7Q2MX", "g-nome://join/K7Q2MX?x=1", "g-nome://join/K7Q2M%58" }) Check(bad, null);
        var join = Lobby.Plan(values, "K7Q2MX").Environment!; var host = HostPlan(values, "K7Q2MX").Environment!;
        Console.WriteLine($"join: GNOME_ONLINE={join["GNOME_ONLINE"]}  host: GNOME_ONLINE={host["GNOME_ONLINE"]}");
        if (join["GNOME_ONLINE"] != "join:K7Q2MX" || host["GNOME_ONLINE"] != "host:K7Q2MX") failed++;
        foreach (var typed in new[] { "K7Q2MX", "k7q 2mx", "GNOME01", "raid-2010", "DARKSHADOWRAGE" })   /* a code typed by the host must work on the relay and in the link */
        {
            var code = Online.Mode("host", typed)[5..];
            var ok = Parse("g-nome://join/" + code) == code && Online.Mode("join", typed) == "join:" + code; if (!ok) failed++;
            Console.WriteLine($"{(ok ? "ok  " : "FAIL")} typed \"{typed}\" -> hosted as {code}");
        }
        Console.WriteLine(failed == 0 ? "invite links: ok" : $"invite links: {failed} failed");
        return failed == 0 ? 0 : 1;
    }
}
