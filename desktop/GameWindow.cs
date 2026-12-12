using System.Diagnostics;
using System.Text.Json;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

internal sealed class GameWindow : Form
{
    readonly WebView2 view = new() { Dock = DockStyle.Fill };
    readonly ToolStrip bar = new() { GripStyle = ToolStripGripStyle.Hidden, Dock = DockStyle.Top };
    readonly string[] args;
    bool full;
    Rectangle bounds;
    FormWindowState previous;
    bool flushed;

    string? Arg(string name) { var i = Array.IndexOf(args, name); return i >= 0 && i + 1 < args.Length ? args[i + 1] : null; }
    public GameWindow(string[] args)
    {
        this.args = args;
        Text = "G-Nome";
        ClientSize = new Size(1120, 870);
        MinimumSize = new Size(660, 540);
        StartPosition = FormStartPosition.CenterScreen;
        BackColor = Color.Black;
        Add("Fullscreen (F11)", (_, _) => ToggleFull());
        Add("Settings (F10)", async (_, _) => await ToggleSettings());
        Add("Original", async (_, _) => await Preset("original"));
        Add("Enhanced", async (_, _) => await Preset("enhanced"));
        Add("Save folder", (_, _) => Process.Start(new ProcessStartInfo(GameAdapter.UserRoot) { UseShellExecute = true }));
        Controls.Add(view);
        Controls.Add(bar);
        Shown += async (_, _) => await Boot();
        FormClosing += async (_, e) => {
            if (flushed || view.CoreWebView2 is null) return;
            e.Cancel = true;
            try { await view.ExecuteScriptAsync("window.gnomeBackup?.()"); } catch { }
            await Task.Delay(200);
            flushed = true;
            Close();
        };
    }
    void Add(string text, EventHandler action) { var b = new ToolStripButton(text); b.Click += action; bar.Items.Add(b); }
    async Task ToggleSettings() => await view.ExecuteScriptAsync("document.body.classList.toggle('desktop-settings'); window.dispatchEvent(new Event('resize'));");
    async Task Preset(string mode) => await view.ExecuteScriptAsync($"window.gnomePreset?.({JsonSerializer.Serialize(mode)});");
    void ToggleFull()
    {
        if (!full) {
            bounds = Bounds; previous = WindowState;
            WindowState = FormWindowState.Normal;
            FormBorderStyle = FormBorderStyle.None;
            Bounds = Screen.FromControl(this).Bounds;
            bar.Visible = false;
        } else {
            FormBorderStyle = FormBorderStyle.Sizable;
            Bounds = bounds; WindowState = previous;
            bar.Visible = true;
        }
        full = !full;
    }
    async Task Boot()
    {
        try {
            var root = GameAdapter.Root;
            var player = Path.Combine(root, ".local", "player");
            var game = Path.Combine(root, ".local", "disc", "G-NOME");
            if (!File.Exists(Path.Combine(player, "index.html")) || !File.Exists(Path.Combine(game, "G-NOME.BIN")))
                throw new IOException("Run Setup.cmd first. The supplied G-Nome disc dump must be in the project folder.");
            Directory.CreateDirectory(GameAdapter.UserRoot);
            var options = new CoreWebView2EnvironmentOptions("--autoplay-policy=no-user-gesture-required");
            var env = await CoreWebView2Environment.CreateAsync(null, Path.Combine(GameAdapter.UserRoot, "WebView2"), options);
            await view.EnsureCoreWebView2Async(env);
            var core = view.CoreWebView2;
            core.Settings.AreDefaultContextMenusEnabled = false;
            core.Settings.AreBrowserAcceleratorKeysEnabled = false;
            core.Settings.IsStatusBarEnabled = false;
            core.SetVirtualHostNameToFolderMapping("gnome.local", player, CoreWebView2HostResourceAccessKind.DenyCors);
            core.SetVirtualHostNameToFolderMapping("gnome-data.local", game, CoreWebView2HostResourceAccessKind.Allow);
            core.NavigationStarting += (_, e) => { if (!e.Uri.StartsWith("https://gnome.local/", StringComparison.Ordinal)) e.Cancel = true; };
            core.NewWindowRequested += (_, e) => e.Handled = true;
            core.WebMessageReceived += (_, e) => {
                if (!e.Source.StartsWith("https://gnome.local/", StringComparison.Ordinal)) return;
                try {
                    var json = e.TryGetWebMessageAsString();
                    if (json.Length > 8_000_000) return;
                    using var doc = JsonDocument.Parse(json);
                    var kind = doc.RootElement.GetProperty("kind").GetString();
                    if (kind == "fullscreen") { ToggleFull(); return; }
                    if (kind == "settings") { _ = ToggleSettings(); return; }
                    if (kind != "backup") return;
                    var data = doc.RootElement.GetProperty("data").GetRawText();
                    var path = Path.Combine(GameAdapter.UserRoot, "saves-and-settings.json");
                    File.WriteAllText(path + ".tmp", data);
                    if (File.Exists(path)) File.Copy(path, path + ".previous", true);
                    File.Move(path + ".tmp", path, true);
                } catch (Exception ex) { File.AppendAllText(Path.Combine(GameAdapter.UserRoot, "backup-error.log"), ex.Message + "\n"); }
            };
            var backup = Path.Combine(GameAdapter.UserRoot, "saves-and-settings.json");
            var saved = File.Exists(backup) ? File.ReadAllText(backup) : "{}";
            using var valid = JsonDocument.Parse(saved);
            var config = JsonSerializer.Serialize(new { preset = Arg("--preset"), mute = args.Contains("--mute"), testMission = Arg("--mission"), files = Directory.GetFiles(game).Select(Path.GetFileName).ToArray(), saved = valid.RootElement });
            var script = File.ReadAllText(Path.Combine(root, "desktop", "bridge.js"));
            await core.AddScriptToExecuteOnDocumentCreatedAsync("window.GNOME_DESKTOP=" + config + ";\n" + script);
            if (args.Contains("--fullscreen")) ToggleFull();
            if (args.Contains("--mute")) core.IsMuted = true;
            if (Arg("--test-output") is string output) {
                Directory.CreateDirectory(output);
                core.NavigationCompleted += async (_, e) => {
                    try {
                        await Task.Delay(16000);
                        var state = await Inspect();
                        File.WriteAllText(Path.Combine(output, "desktop-state.json"), state);
                        await Capture(Path.Combine(output, "desktop.png"));
                        await core.ExecuteScriptAsync("window.gnomePreset('original')");
                        await Task.Delay(500);
                        var original = await Inspect();
                        await core.ExecuteScriptAsync("window.gnomePreset('enhanced')");
                        await Task.Delay(500);
                        var enhanced = await Inspect();
                        await core.ExecuteScriptAsync("document.dispatchEvent(new KeyboardEvent('keydown',{code:'F11'}))");
                        await Task.Delay(200);
                        var fullscreenPassed = full && !bar.Visible && FormBorderStyle == FormBorderStyle.None;
                        await core.ExecuteScriptAsync("document.dispatchEvent(new KeyboardEvent('keydown',{code:'F11'}))");
                        await Task.Delay(200);
                        var windowedPassed = !full && bar.Visible && FormBorderStyle == FormBorderStyle.Sizable;
                        await core.ExecuteScriptAsync("document.dispatchEvent(new KeyboardEvent('keydown',{code:'F10'}))");
                        await Task.Delay(200);
                        var settings = await core.ExecuteScriptAsync("document.body.classList.contains('desktop-settings')");
                        await Capture(Path.Combine(output, "settings.png"));
                        await core.ExecuteScriptAsync("localStorage.setItem('g-nome.integration','persistence-check');window.gnomeBackup()");
                        File.WriteAllText(Path.Combine(output, "integration.json"), JsonSerializer.Serialize(new { fullscreenPassed, windowedPassed, settings = settings == "true", original = JsonSerializer.Deserialize<JsonElement>(original), enhanced = JsonSerializer.Deserialize<JsonElement>(enhanced) }, new JsonSerializerOptions { WriteIndented = true }));
                        await core.ExecuteScriptAsync("window.gnomeBackup?.()");
                    } catch (Exception ex) { File.WriteAllText(Path.Combine(output, "error.txt"), ex.ToString()); }
                    finally { flushed = true; Close(); }
                };
            }
            core.Navigate("https://gnome.local/index.html?game=https%3A%2F%2Fgnome-data.local%2F");
        } catch (Exception ex) {
            Directory.CreateDirectory(GameAdapter.UserRoot);
            File.WriteAllText(Path.Combine(GameAdapter.UserRoot, "desktop-error.log"), ex.ToString());
            if (Arg("--test-output") is string output) { Directory.CreateDirectory(output); File.WriteAllText(Path.Combine(output, "error.txt"), ex.ToString()); Close(); }
            else { MessageBox.Show(this, ex.Message, "G-Nome could not start"); flushed = true; Close(); }
        }
    }
    async Task<string> Inspect()
    {
        var raw = await view.CoreWebView2.ExecuteScriptAsync("JSON.stringify(window.gnomeInspect?.())");
        return JsonSerializer.Deserialize<string>(raw) ?? "{}";
    }
    async Task Capture(string path)
    {
        using var img = File.Create(path);
        await view.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, img);
    }
}
