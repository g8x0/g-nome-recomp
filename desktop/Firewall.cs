using System.Diagnostics;

/// <summary>Hosting over a network needs Windows Firewall to let the multiplayer port in. The game's runtime is
/// unpacked to a new folder for every version (GNome Data\Runtime\&lt;id&gt;), and Windows ties its "Allow" prompt to a
/// program's exact path: after each update the permission is gone, the new prompt can sit hidden behind a
/// fullscreen game, and dismissing it saves a block rule. So the launcher adds rules for the PORT instead (TCP and
/// UDP, every network type), which survive updates, and removes inbound block rules Windows saved for G-Nome's own
/// runtimes (a block rule wins over any allow). Needs administrator rights once: the launcher runs itself elevated
/// with --firewall &lt;port&gt;. Only rules named "G-Nome multiplayer" or whose program is under GNome Data\Runtime are touched.</summary>
internal static class Firewall
{
    private const string RuleName = "G-Nome multiplayer";
    private const int In = 1, Allow = 1, Block = 0, Tcp = 6, Udp = 17, AllProfiles = 0x7FFFFFFF;

    /// <summary>From the launcher: ask for elevation and run the change. Returns what to tell the player.</summary>
    internal static string Request(int port)
    {
        try
        {
            var self = Environment.ProcessPath ?? throw new InvalidOperationException("The launcher's path is unknown.");
            using var process = Process.Start(new ProcessStartInfo(self, $"--firewall {port}") { UseShellExecute = true, Verb = "runas" })
                ?? throw new InvalidOperationException("Windows did not start the change.");
            process.WaitForExit();
            return process.ExitCode switch
            {
                0 => $"Done. Windows Firewall now lets G-Nome multiplayer in on port {port} (TCP and UDP) on every network type, and keeps doing so after updates.\n\nHosting over the internet also needs port {port}, TCP and UDP, forwarded on the router to this PC, or a VPN such as Tailscale.",
                _ => "Windows Firewall could not be changed (code " + process.ExitCode + ").",
            };
        }
        catch (System.ComponentModel.Win32Exception error) when (error.NativeErrorCode == 1223)
        {
            return "Nothing was changed: Windows needs administrator permission for this.";
        }
        catch (Exception error) when (error is System.ComponentModel.Win32Exception or InvalidOperationException)
        {
            return "Windows Firewall could not be changed: " + error.Message;
        }
    }

    /// <summary>Elevated: replace G-Nome's port rules, remove inbound block rules for G-Nome's runtimes. 0 on success.</summary>
    internal static int Apply(int port)
    {
        if (port < 1024 || port > 65535) return 2;
        try
        {
            dynamic policy = Activator.CreateInstance(Type.GetTypeFromProgID("HNetCfg.FwPolicy2")!)!;
            var runtimes = Path.GetFullPath(Path.Combine(GameAdapter.UserRoot, "Runtime")) + Path.DirectorySeparatorChar;
            var remove = new List<string>();
            foreach (dynamic rule in policy.Rules)
            {
                string name = rule.Name ?? "", app = rule.ApplicationName ?? "";
                bool ours = name.StartsWith(RuleName, StringComparison.OrdinalIgnoreCase);
                bool blockedRuntime = rule.Direction == In && rule.Action == Block && app.Length > 0 &&
                    Path.GetFullPath(app).StartsWith(runtimes, StringComparison.OrdinalIgnoreCase);
                if (ours || blockedRuntime) remove.Add(name);
            }
            foreach (var name in remove.Distinct()) policy.Rules.Remove(name);
            foreach (var (protocol, label) in new[] { (Tcp, "TCP"), (Udp, "UDP") })
            {
                dynamic rule = Activator.CreateInstance(Type.GetTypeFromProgID("HNetCfg.FWRule")!)!;
                rule.Name = $"{RuleName} ({label} {port})";
                rule.Description = "Lets other players reach a G-Nome game hosted on this PC. Added by the G-Nome launcher (Tools).";
                rule.Grouping = "G-Nome";
                rule.Protocol = protocol;
                rule.LocalPorts = port.ToString();
                rule.Direction = In;
                rule.Action = Allow;
                rule.Profiles = AllProfiles;
                rule.Enabled = true;
                policy.Rules.Add(rule);
            }
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error.Message);
            return 1;
        }
    }

    /// <summary>For the Multiplayer status line: are G-Nome's port rules there for this port?</summary>
    internal static bool Allowed(int port)
    {
        try
        {
            dynamic policy = Activator.CreateInstance(Type.GetTypeFromProgID("HNetCfg.FwPolicy2")!)!;
            int found = 0;
            foreach (dynamic rule in policy.Rules)
                if (((string?)rule.Name ?? "").StartsWith(RuleName, StringComparison.OrdinalIgnoreCase) && rule.Enabled && rule.Action == Allow &&
                    (string?)rule.LocalPorts == port.ToString()) found++;
            return found >= 2;
        }
        catch (Exception) { return false; }
    }
}
