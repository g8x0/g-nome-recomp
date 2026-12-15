using System.Net;
using System.Net.Http.Json;
using System.Text.Json.Serialization;

/// <summary>Tools > Browse public games: the relay's public game list (relay/src/index.js, GET /lobby), refreshed
/// every 5 s. Hosts put a game there with Multiplayer > List my game publicly (the game itself sends the details
/// over its relay connection, native/online.c + native/gamelist.c). The list never holds an address or a code:
/// Join asks the relay for the game's code (POST /lobby/&lt;id&gt;/join, with the password if the host set one), then
/// starts G-Nome joining that code, exactly like Multiplayer > Online play > Join with the code typed in.
/// A game from another G-Nome version can't be joined (the two copies would disagree), so Join is blocked.</summary>
internal static class Lobby
{
    internal sealed record Game(
        [property: JsonPropertyName("id")] string Id, [property: JsonPropertyName("name")] string Name,
        [property: JsonPropertyName("map")] string Map, [property: JsonPropertyName("mode")] string Mode,
        [property: JsonPropertyName("state")] string State, [property: JsonPropertyName("players")] int Players,
        [property: JsonPropertyName("max")] int Max, [property: JsonPropertyName("version")] string Version,
        [property: JsonPropertyName("password")] bool Password, [property: JsonPropertyName("age")] int Age);
    private sealed record ListAnswer([property: JsonPropertyName("games")] Game[]? Games, [property: JsonPropertyName("error")] string? Error);
    private sealed record JoinAnswer([property: JsonPropertyName("code")] string? Code, [property: JsonPropertyName("error")] string? Error);

    /// <summary>The relay's web address (Online.Relay is its WebSocket address).</summary>
    internal static string Base
    {
        get
        {
            var r = Online.Relay.TrimEnd('/');
            if (r.StartsWith("wss://", StringComparison.OrdinalIgnoreCase)) return "https://" + r[6..];
            if (r.StartsWith("ws://", StringComparison.OrdinalIgnoreCase)) return "http://" + r[5..];
            return r;
        }
    }

    private static readonly HttpClient Http = MakeClient();
    private static HttpClient MakeClient()
    {
        var http = new HttpClient { Timeout = TimeSpan.FromSeconds(8) };
        http.DefaultRequestHeaders.UserAgent.ParseAdd("GNome-launcher/" + ReleaseInfo.Version);
        return http;
    }

    internal static string ModeName(string mode) => mode switch
    {
        "deathmatch" => "Deathmatch", "team" => "Team deathmatch", "coop" => "Co-op", "koth" => "King of the Hill", _ => "",
    };

    /// <summary>The version the game itself sends with its listing (GNOME_VERSION): the launcher's own.</summary>
    internal static string MyVersion => ReleaseInfo.Version;

    internal static async Task<IReadOnlyList<Game>> ListAsync(CancellationToken cancel = default)
    {
        using var answer = await Http.GetAsync(Base + "/lobby", cancel);
        if (answer.StatusCode == System.Net.HttpStatusCode.NotFound)   /* a relay from before the public list */
            throw new HttpRequestException("The public game list isn't switched on yet. Online play by code works as before: Tools > Online game code.");
        var body = await answer.Content.ReadFromJsonAsync<ListAnswer>(cancel);
        if (!answer.IsSuccessStatusCode || body?.Games is null)
            throw new HttpRequestException(body?.Error ?? $"the relay answered {(int)answer.StatusCode}");
        return body.Games;
    }

    /// <summary>The game's code, or throws with the relay's reason (wrong password, gone, too many tries).</summary>
    internal static async Task<string> CodeAsync(Game game, string password, CancellationToken cancel = default)
    {
        using var answer = await Http.PostAsJsonAsync($"{Base}/lobby/{game.Id}/join", new { password }, cancel);
        JoinAnswer? body = null;
        try { body = await answer.Content.ReadFromJsonAsync<JoinAnswer>(cancel); } catch (System.Text.Json.JsonException) { }
        if (answer.IsSuccessStatusCode && body?.Code is { Length: >= 6 } code) return code;
        throw new HttpRequestException(body?.Error ?? $"the relay answered {(int)answer.StatusCode}", null, answer.StatusCode);
    }

    /// <summary>Starts G-Nome joining <paramref name="code"/>, with the player's other settings as saved.</summary>
    internal static void Launch(IReadOnlyDictionary<string, System.Text.Json.JsonElement> values, string code) =>
        Companion.Launcher.Core.ProcessGameRuntime.Start(Plan(values, code)).Dispose();   /* the game keeps running; the launcher doesn't wait */

    internal static Companion.Launcher.Core.LaunchPlan Plan(IReadOnlyDictionary<string, System.Text.Json.JsonElement> values, string code)
    {
        var adapter = new GameAdapter();
        var settings = new Dictionary<string, System.Text.Json.JsonElement>(values)
        {
            ["multiplayer.online"] = Companion.Launcher.Core.OptionValue.From("join"),
            ["multiplayer.online-code"] = Companion.Launcher.Core.OptionValue.From(code),
        };
        return adapter.BuildLaunchPlan(adapter.Profiles.Single(), settings, false);
    }

    internal static Task ShowAsync(IWin32Window? owner, IReadOnlyDictionary<string, System.Text.Json.JsonElement> values, string? screenshot = null)
    {
        using var form = new BrowserForm(values, screenshot);
        if (owner is null) form.ShowDialog(); else form.ShowDialog(owner);
        return Task.CompletedTask;
    }

    private sealed class BrowserForm : Form
    {
        private readonly ListView list = new() { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true, MultiSelect = false, HideSelection = false };
        private readonly Label status = new() { Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleLeft, AutoEllipsis = true };
        private readonly Button join = new() { Text = "Join", AutoSize = true, Enabled = false };
        private readonly Button refresh = new() { Text = "Refresh", AutoSize = true };
        private readonly Button close = new() { Text = "Close", AutoSize = true, DialogResult = DialogResult.Cancel };
        private readonly System.Windows.Forms.Timer timer = new() { Interval = 5000 };
        private readonly IReadOnlyDictionary<string, System.Text.Json.JsonElement> values;
        private readonly string? screenshot;
        private IReadOnlyList<Game> games = Array.Empty<Game>();
        private bool busy;

        internal BrowserForm(IReadOnlyDictionary<string, System.Text.Json.JsonElement> values, string? screenshot)
        {
            this.values = values; this.screenshot = screenshot;
            Text = "Public games"; StartPosition = FormStartPosition.CenterParent; MinimizeBox = false;
            ClientSize = new Size(860, 420); MinimumSize = new Size(640, 300); Font = SystemFonts.MessageBoxFont ?? Font;
            AcceptButton = join; CancelButton = close;
            foreach (var (title, width) in new[] { ("Game", 220), ("Map", 150), ("Mode", 120), ("Players", 64), ("Now", 90), ("Version", 150), ("Password", 70) })
                list.Columns.Add(title, width);
            var intro = new Label
            {
                Dock = DockStyle.Fill, AutoSize = true, Padding = new Padding(0, 0, 0, 6),
                Text = "Online games whose hosts chose Multiplayer > List my game publicly. Pick one and press Join: G-Nome starts and joins it through the relay " +
                       "(in the game: Network > Join > Internet TCP/IP, then pick the game). Updates every 5 seconds. Your G-Nome: v" + MyVersion + ".",
            };
            var buttons = new FlowLayoutPanel { Dock = DockStyle.Fill, FlowDirection = FlowDirection.RightToLeft, AutoSize = true, WrapContents = false };
            buttons.Controls.AddRange(new Control[] { close, join, refresh });
            var layout = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 2, RowCount = 3, Padding = new Padding(10) };
            layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100)); layout.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            layout.RowStyles.Add(new RowStyle(SizeType.AutoSize)); layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100)); layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            layout.Controls.Add(intro, 0, 0); layout.SetColumnSpan(intro, 2);
            layout.Controls.Add(list, 0, 1); layout.SetColumnSpan(list, 2);
            layout.Controls.Add(status, 0, 2); layout.Controls.Add(buttons, 1, 2);
            Controls.Add(layout);
            list.SelectedIndexChanged += (_, _) => UpdateJoin();
            list.ItemActivate += async (_, _) => await JoinAsync();
            join.Click += async (_, _) => await JoinAsync();
            refresh.Click += async (_, _) => await RefreshAsync();
            timer.Tick += async (_, _) => await RefreshAsync();
            Shown += async (_, _) => { await RefreshAsync(); timer.Start(); if (screenshot is not null) Snap(); };
            FormClosed += (_, _) => timer.Stop();
        }

        private Game? Selected => list.SelectedItems.Count == 1 ? list.SelectedItems[0].Tag as Game : null;

        private void UpdateJoin()
        {
            var g = Selected;
            join.Enabled = g is not null && g.Version == MyVersion && g.Players < g.Max && !busy;
            if (g is null) return;
            if (g.Version != MyVersion) status.Text = $"\"{g.Name}\" runs G-Nome v{g.Version}; you have v{MyVersion}. Both must have the same version (Tools > Check for updates).";
            else if (g.Players >= g.Max) status.Text = $"\"{g.Name}\" is full.";
        }

        private async Task RefreshAsync()
        {
            if (busy) return;
            try
            {
                games = await ListAsync();
                var keep = Selected?.Id;
                list.BeginUpdate(); list.Items.Clear();
                foreach (var g in games)
                {
                    var other = g.Version != MyVersion;
                    var item = new ListViewItem(new[] { g.Name, g.Map, ModeName(g.Mode), $"{g.Players}/{g.Max}", g.State == "playing" ? "In a match" : "In the lobby",
                                                        other ? "v" + g.Version + " (not yours)" : "v" + g.Version, g.Password ? "Yes" : "" }) { Tag = g };
                    if (other) item.ForeColor = SystemColors.GrayText;
                    list.Items.Add(item);
                    if (g.Id == keep) item.Selected = true;
                }
                list.EndUpdate();
                status.Text = games.Count == 0 ? "No public games right now. Host one: Multiplayer > Online play > Host, and List my game publicly."
                    : $"{games.Count} public game{(games.Count == 1 ? "" : "s")}. Updated {DateTime.Now:T}.";
                UpdateJoin();
            }
            catch (Exception error) when (error is HttpRequestException or TaskCanceledException or System.Text.Json.JsonException or NotSupportedException)
            {
                status.Text = "Could not reach the relay: " + error.Message;
            }
        }

        private async Task JoinAsync()
        {
            var g = Selected;
            if (g is null || busy || g.Version != MyVersion) { UpdateJoin(); return; }
            var password = "";
            if (g.Password && (password = AskPassword(g.Name)) is "") return;
            busy = true; join.Enabled = false; status.Text = $"Asking the relay for \"{g.Name}\"...";
            try
            {
                var code = await CodeAsync(g, password);
                Launch(values, code);
                status.Text = $"Starting G-Nome to join \"{g.Name}\". In the game: Network > Join > Internet TCP/IP.";
                MessageBox.Show(this, $"G-Nome is starting and will join \"{g.Name}\" through the relay.\n\nIn the game choose Network > Join > Internet TCP/IP, then pick the game in the list.",
                    "Join a public game", MessageBoxButtons.OK, MessageBoxIcon.Information);
                Close();
            }
            catch (HttpRequestException error)
            {
                status.Text = error.StatusCode == HttpStatusCode.Forbidden ? "Wrong password." : "Could not join: " + error.Message;
            }
            catch (Exception error) when (error is TaskCanceledException or IOException or InvalidOperationException or System.ComponentModel.Win32Exception)
            {
                status.Text = "Could not join: " + error.Message;
            }
            finally { busy = false; UpdateJoin(); }
        }

        private string AskPassword(string name)
        {
            using var ask = new Form { Text = "Password", FormBorderStyle = FormBorderStyle.FixedDialog, StartPosition = FormStartPosition.CenterParent, MinimizeBox = false, MaximizeBox = false, ClientSize = new Size(360, 120), Font = Font };
            var label = new Label { Text = $"\"{name}\" needs a password:", Left = 12, Top = 12, Width = 336 };
            var box = new TextBox { Left = 12, Top = 38, Width = 336, UseSystemPasswordChar = true, MaxLength = 64 };
            var ok = new Button { Text = "Join", Left = 192, Top = 78, Width = 75, DialogResult = DialogResult.OK };
            var cancel = new Button { Text = "Cancel", Left = 273, Top = 78, Width = 75, DialogResult = DialogResult.Cancel };
            ask.Controls.AddRange(new Control[] { label, box, ok, cancel }); ask.AcceptButton = ok; ask.CancelButton = cancel;
            return ask.ShowDialog(this) == DialogResult.OK ? box.Text : "";
        }

        private void Snap()   /* --lobby-ui-test: a picture of the dialog after its first refresh, then close */
        {
            var pick = int.TryParse(Environment.GetEnvironmentVariable("GNOME_LOBBY_TEST_SELECT"), out var n) ? n : 0;
            if (list.Items.Count > pick) list.Items[pick].Selected = true;
            UpdateJoin();
            using var bmp = new Bitmap(Width, Height);
            DrawToBitmap(bmp, new Rectangle(0, 0, Width, Height));
            bmp.Save(screenshot!, System.Drawing.Imaging.ImageFormat.Png);
            Console.WriteLine("lobby dialog: " + status.Text + " | Join " + (join.Enabled ? "enabled" : "disabled"));
            BeginInvoke(Close);
        }
    }
}
