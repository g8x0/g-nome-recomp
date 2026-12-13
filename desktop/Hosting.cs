using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;

/// <summary>Tools > What do I tell players? In 1997 DirectPlay's TCP/IP provider showed its own address box; here the
/// launcher's Multiplayer page replaces it, so the host needs to be told what to give out: the port, this PC's
/// address on the home network, and (only when the player asks, since it means one request to Cloudflare) the
/// internet address others see. The answer is copied to the clipboard.</summary>
internal static class Hosting
{
    internal static async Task ShowAsync(IWin32Window? owner, int port)
    {
        var lan = LanAddresses();
        var text = "Hosting G-Nome: Network > Host > Internet TCP/IP, then wait in the game's lobby.\n\n" +
                   $"Port: {port} (TCP and UDP). Every player uses the same port.\n\n" +
                   "On the same home network: players leave Host address empty, or type " + (lan.Count > 0 ? string.Join(" or ", lan) : "this PC's address") + ".\n\n" +
                   "Windows Firewall: " + (Firewall.Allowed(port) ? "allowed." : "not set up yet. Use Tools > Allow multiplayer through Windows Firewall.") + "\n\n" +
                   "Over the internet: players type your internet address in Multiplayer > Host address. Look it up now? This asks Cloudflare (cloudflare.com) which address your connection comes from.";
        var answer = MessageBox.Show(owner, text, "What do I tell players?", MessageBoxButtons.YesNo, MessageBoxIcon.Information);
        string copy = lan.Count > 0 ? lan[0] : "";
        if (answer == DialogResult.Yes)
        {
            var ip = await PublicAddressAsync();
            if (ip is null)
            {
                MessageBox.Show(owner, "Your internet address could not be found (no connection, or Cloudflare did not answer).", "What do I tell players?", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            copy = ip;
            var ipv6 = IPAddress.TryParse(ip, out var parsed) && parsed.AddressFamily == AddressFamily.InterNetworkV6;
            MessageBox.Show(owner,
                $"Your internet address: {ip}\nPort: {port} (TCP and UDP)\n\nCopied to the clipboard: send it to the players joining. They type it in the launcher, Multiplayer > Host address.\n\n" +
                $"For it to work, your router must forward port {port}, TCP and UDP, to this PC" + (lan.Count > 0 ? $" ({lan[0]})" : "") +
                ", or turn on Multiplayer > Open the port on my router when hosting. Some internet providers share one address between customers (CGNAT); then forwarding cannot work and a VPN such as Tailscale or ZeroTier is the way." +
                (ipv6 ? "\n\nThis is an IPv6 address: G-Nome multiplayer uses IPv4, so use a VPN, or ask your provider for an IPv4 address." : ""),
                "What do I tell players?", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
        if (copy.Length > 0) try { Clipboard.SetText(copy); } catch (System.Runtime.InteropServices.ExternalException) { }
    }

    /// <summary>IPv4 addresses of network adapters that are up and have a gateway (the home network), best first.</summary>
    internal static List<string> LanAddresses()
    {
        var found = new List<(string ip, int rank)>();
        try
        {
            foreach (var nic in NetworkInterface.GetAllNetworkInterfaces())
            {
                if (nic.OperationalStatus != OperationalStatus.Up || nic.NetworkInterfaceType is NetworkInterfaceType.Loopback or NetworkInterfaceType.Tunnel) continue;
                var props = nic.GetIPProperties();
                bool gateway = props.GatewayAddresses.Any(g => g.Address.AddressFamily == AddressFamily.InterNetwork && !g.Address.Equals(IPAddress.Any));
                foreach (var a in props.UnicastAddresses)
                    if (a.Address.AddressFamily == AddressFamily.InterNetwork && !IPAddress.IsLoopback(a.Address) && !a.Address.ToString().StartsWith("169.254."))
                        found.Add((a.Address.ToString(), gateway ? 0 : 1));
            }
        }
        catch (NetworkInformationException) { }
        return found.OrderBy(f => f.rank).Select(f => f.ip).Distinct().ToList();
    }

    /// <summary>The address Cloudflare sees this connection come from (its /cdn-cgi/trace, "ip=" line), IPv4 first.</summary>
    private static async Task<string?> PublicAddressAsync()
    {
        foreach (var url in new[] { "https://1.1.1.1/cdn-cgi/trace", "https://www.cloudflare.com/cdn-cgi/trace" })
        {
            try
            {
                using var http = new HttpClient { Timeout = TimeSpan.FromSeconds(6) };
                http.DefaultRequestHeaders.UserAgent.ParseAdd("GNome-launcher");
                var body = await http.GetStringAsync(url);
                var line = body.Split('\n').FirstOrDefault(l => l.StartsWith("ip="));
                if (line is not null && IPAddress.TryParse(line[3..].Trim(), out var ip)) return ip.ToString();
            }
            catch (Exception error) when (error is HttpRequestException or TaskCanceledException) { }
        }
        return null;
    }
}
