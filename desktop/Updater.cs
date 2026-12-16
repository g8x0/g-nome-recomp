using System.Diagnostics;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text.Json;
using Companion.Launcher.Updates;

/// <summary>Updates GNome.exe in place. Players keep one file where they put it, with GNome Data beside it, so
/// the new version replaces the old one in that same spot (Companion's updater installs side by side in new
/// version folders instead). The check reads the latest GitHub release of this repository; the download is
/// accepted only when its SHA-256 matches the digest GitHub publishes for that asset. The running exe is
/// renamed to GNome.exe.old (Windows allows renaming a running program), the new one takes its name, and it
/// is started; GNome.exe.old is removed on the next start. Nothing in GNome Data is touched.
/// GNOME_UPDATE_FEED (tests): a file path or URL returning the same JSON as the GitHub "latest release" API.</summary>
internal static class Updater
{
    internal const string Repository = "rages4calm/g-nome-recomp";
    private const string Asset = "GNome.exe";
    private const long MaxBytes = 400L << 20;
    internal sealed record Release(SemanticVersion Version, string Tag, string Page, Uri Download, long Size, string Sha256, string Notes);

    private static string? Exe => Environment.ProcessPath;
    private static string StateFile => Path.Combine(GameAdapter.UserRoot, "updates.json");
    private sealed record State(string? Skipped, bool Off);

    /// <summary>Only the downloaded single-file build updates itself; a developer checkout never does, and neither does a
    /// copy RecompLauncher installed (it brings every release itself, and a self-update would replace files under it).</summary>
    internal static bool Applies => typeof(Updater).Assembly.GetManifestResourceInfo("GNome.bundle-manifest.json") is not null
        && Exe is { } exe && Path.GetFileName(exe).EndsWith(".exe", StringComparison.OrdinalIgnoreCase) && !ManagedByRecompLauncher;

    internal static bool ManagedByRecompLauncher => Exe is { } exe && Path.GetDirectoryName(exe) is string folder && UpdateEnvironment.IsManagedByRecompLauncher(folder);

    internal static SemanticVersion Current => SemanticVersion.Parse(ReleaseInfo.Version);

    /// <summary>The newest release, or null when there is none newer (or it can't be read: never an error at start-up).</summary>
    internal static async Task<Release?> CheckAsync(CancellationToken cancel)
    {
        var feed = Environment.GetEnvironmentVariable("GNOME_UPDATE_FEED");
        string json;
        if (feed is { Length: > 0 } && File.Exists(feed)) json = await File.ReadAllTextAsync(feed, cancel);
        else
        {
            using var http = Client(TimeSpan.FromSeconds(15));
            using var request = new HttpRequestMessage(HttpMethod.Get, feed is { Length: > 0 } ? feed : $"https://api.github.com/repos/{Repository}/releases/latest");
            request.Headers.Accept.ParseAdd("application/vnd.github+json");
            using var response = await http.SendAsync(request, cancel);
            if (!response.IsSuccessStatusCode) return null;
            json = await response.Content.ReadAsStringAsync(cancel);
        }
        using var document = JsonDocument.Parse(json);
        var root = document.RootElement;
        var tag = root.GetProperty("tag_name").GetString() ?? "";
        if (!SemanticVersion.TryParse(tag.TrimStart('v', 'V'), out var version) || version.CompareTo(Current) <= 0) return null;
        foreach (var asset in root.GetProperty("assets").EnumerateArray())
        {
            if (asset.GetProperty("name").GetString() != Asset) continue;
            var digest = asset.TryGetProperty("digest", out var d) ? d.GetString() ?? "" : "";
            if (!digest.StartsWith("sha256:", StringComparison.Ordinal)) return null;   /* no published checksum: never install it */
            var url = new Uri(asset.GetProperty("browser_download_url").GetString()!);
            if (url.Scheme != Uri.UriSchemeHttps && !url.IsFile) return null;
            return new(version, tag, root.TryGetProperty("html_url", out var page) ? page.GetString() ?? "" : "", url,
                asset.GetProperty("size").GetInt64(), digest[7..].ToLowerInvariant(), root.TryGetProperty("body", out var body) ? body.GetString() ?? "" : "");
        }
        return null;
    }

    /// <summary>Download, verify, swap and restart. Throws with a player-facing message; the installed exe is left as it was on any failure.</summary>
    internal static async Task InstallAsync(Release release, IProgress<Companion.Launcher.Core.OperationProgress>? progress, CancellationToken cancel)
    {
        var exe = Exe ?? throw new InvalidOperationException("G-Nome can't tell where it is running from.");
        if (ManagedByRecompLauncher) throw new InvalidOperationException("RecompLauncher manages this copy. Update G-Nome from RecompLauncher instead.");
        var download = exe + ".download";
        var old = exe + ".old";
        if (release.Size <= 0 || release.Size > MaxBytes) throw new InvalidDataException("That update is not the size a G-Nome download should be.");
        try
        {
            await using (var output = new FileStream(download, FileMode.Create, FileAccess.Write, FileShare.None))
            using (var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256))
            {
                Stream input;
                HttpClient? http = null; HttpResponseMessage? response = null;
                if (release.Download.IsFile) input = File.OpenRead(release.Download.LocalPath);
                else
                {
                    http = Client(TimeSpan.FromMinutes(30));
                    response = await http.GetAsync(release.Download, HttpCompletionOption.ResponseHeadersRead, cancel);
                    response.EnsureSuccessStatusCode();
                    input = await response.Content.ReadAsStreamAsync(cancel);
                }
                try
                {
                    var buffer = new byte[1 << 16]; long total = 0; int read;
                    while ((read = await input.ReadAsync(buffer, cancel)) > 0)
                    {
                        total += read;
                        if (total > release.Size) throw new InvalidDataException("The download is larger than GitHub says it should be.");
                        sha.AppendData(buffer, 0, read);
                        await output.WriteAsync(buffer.AsMemory(0, read), cancel);
                        progress?.Report(new($"Downloading G-Nome {release.Version}… {total >> 20} of {release.Size >> 20} MB", 0.95 * total / release.Size));
                    }
                    if (total != release.Size) throw new InvalidDataException("The download stopped before it finished. Try again.");
                }
                finally { input.Dispose(); response?.Dispose(); http?.Dispose(); }
                if (Convert.ToHexString(sha.GetHashAndReset()).ToLowerInvariant() != release.Sha256)
                    throw new InvalidDataException("The download doesn't match the checksum GitHub published for it, so it was not installed.");
            }
            progress?.Report(new("Installing…", 0.97));
            if (File.Exists(old)) File.Delete(old);
            File.Move(exe, old);
            try { File.Move(download, exe); }
            catch { File.Move(old, exe); throw; }
        }
        catch (UnauthorizedAccessException)
        {
            TryDelete(download);
            throw new InvalidOperationException($"G-Nome can't write to {Path.GetDirectoryName(exe)}. Download the new version from the releases page instead, or move G-Nome to a folder you own.");
        }
        catch { TryDelete(download); throw; }
        Process.Start(new ProcessStartInfo(exe) { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(exe)! })?.Dispose();
        Environment.Exit(0);
    }

    /// <summary>At start: remove the previous version's exe once it has exited.</summary>
    internal static void CleanUp()
    {
        if (Exe is not { } exe || !File.Exists(exe + ".old")) return;
        Task.Run(async () =>
        {
            for (int i = 0; i < 40 && File.Exists(exe + ".old"); i++)
            {
                try { File.Delete(exe + ".old"); } catch (IOException) { await Task.Delay(250); } catch (UnauthorizedAccessException) { await Task.Delay(250); }
            }
        });
    }

    /// <summary>Launcher start-up: check quietly in the background, then offer the update once the launcher is up.</summary>
    internal static void OfferAtStart()
    {
        if (!Applies || Read().Off) return;
        var check = Task.Run(async () => { try { return await CheckAsync(CancellationToken.None); } catch { return null; } });
        void Idle(object? sender, EventArgs e)
        {
            if (!check.IsCompleted || Application.OpenForms.Count == 0) return;
            Application.Idle -= Idle;
            var release = check.Result;
            if (release is null || Read().Skipped == release.Version.ToString()) return;
            Prompt(Application.OpenForms[0], release, manual: false);
        }
        Application.Idle += Idle;
    }

    /// <summary>Tools > Check for updates.</summary>
    internal static async Task CheckNowAsync(object? owner, IProgress<Companion.Launcher.Core.OperationProgress>? progress)
    {
        var window = owner as IWin32Window;
        if (ManagedByRecompLauncher) { MessageBox.Show(window, UpdateService.RecompLauncherNote, "Updates", MessageBoxButtons.OK, MessageBoxIcon.Information); return; }
        if (!Applies) { MessageBox.Show(window, "This copy of G-Nome was built from source, so it doesn't update itself.", "Updates"); return; }
        progress?.Report(new("Checking GitHub for a newer G-Nome…", 0.1));
        Release? release;
        try { release = await CheckAsync(CancellationToken.None); }
        catch (Exception error) when (error is HttpRequestException or TaskCanceledException or JsonException or IOException or KeyNotFoundException)
        { MessageBox.Show(window, "Couldn't reach GitHub to check for updates. Check your internet connection and try again.", "Updates"); return; }
        if (release is null) { MessageBox.Show(window, $"You have the latest G-Nome ({ReleaseInfo.Version}).", "Updates", MessageBoxButtons.OK, MessageBoxIcon.Information); return; }
        Prompt(window, release, manual: true, progress);
    }

    private static void Prompt(IWin32Window? window, Release release, bool manual, IProgress<Companion.Launcher.Core.OperationProgress>? progress = null)
    {
        var text = $"G-Nome {release.Version} is out (you have {ReleaseInfo.Version}).\n\nUpdate now? It downloads about {Math.Max(1, release.Size >> 20)} MB, replaces GNome.exe where it is, and restarts. Your game files, saves and settings in GNome Data stay as they are."
            + (manual ? "" : "\n\nNo: ask again next time.  Cancel: skip this version.");
        var answer = MessageBox.Show(window, text, "G-Nome update", manual ? MessageBoxButtons.YesNo : MessageBoxButtons.YesNoCancel, MessageBoxIcon.Information);
        if (answer == DialogResult.Cancel) { Write(Read() with { Skipped = release.Version.ToString() }); return; }
        if (answer != DialogResult.Yes) return;
        if (System.Diagnostics.Process.GetProcessesByName("GNomeNative").Length > 0)
        { MessageBox.Show(window, "Close the game first, then update.", "G-Nome update"); return; }
        var form = new Form { Text = "Updating G-Nome", Width = 520, Height = 140, FormBorderStyle = FormBorderStyle.FixedDialog, StartPosition = FormStartPosition.CenterParent, MaximizeBox = false, MinimizeBox = false, ControlBox = false, Icon = AppIcon.Get() };
        var label = new Label { Dock = DockStyle.Top, Height = 40, Padding = new Padding(12, 12, 12, 0), Text = "Starting the download…" };
        var bar = new ProgressBar { Dock = DockStyle.Top, Height = 22, Maximum = 1000 };
        form.Controls.Add(bar); form.Controls.Add(label);
        var report = new Progress<Companion.Launcher.Core.OperationProgress>(p => { label.Text = p.Detail; bar.Value = (int)Math.Clamp((p.Fraction ?? 0) * 1000, 0, 1000); progress?.Report(p); });
        form.Shown += async (_, _) =>
        {
            try { await InstallAsync(release, report, CancellationToken.None); }
            catch (Exception error) when (error is HttpRequestException or TaskCanceledException or IOException or InvalidDataException or InvalidOperationException)
            {
                form.Close();
                MessageBox.Show(window, error.Message + "\n\nNothing was changed. You can also get it from the releases page.", "Update not installed", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
        };
        form.ShowDialog(window);
    }

    private static HttpClient Client(TimeSpan timeout)
    {
        var http = new HttpClient { Timeout = timeout };
        http.DefaultRequestHeaders.UserAgent.Add(new ProductInfoHeaderValue("G-Nome-Updater", ReleaseInfo.Version));
        return http;
    }

    private static State Read()
    {
        try { return JsonSerializer.Deserialize<State>(File.ReadAllText(StateFile)) ?? new(null, false); }
        catch (Exception error) when (error is IOException or JsonException or UnauthorizedAccessException) { return new(null, false); }
    }
    private static void Write(State state)
    {
        try { Directory.CreateDirectory(GameAdapter.UserRoot); File.WriteAllText(StateFile, JsonSerializer.Serialize(state)); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }
    private static void TryDelete(string path) { try { File.Delete(path); } catch (IOException) { } catch (UnauthorizedAccessException) { } }

    /// <summary>Tests: check against a feed and install without dialogs. Exit 0 = updated (the new exe was started), 3 = nothing newer.</summary>
    internal static int Test(IProgress<Companion.Launcher.Core.OperationProgress> progress)
    {
        var release = CheckAsync(CancellationToken.None).GetAwaiter().GetResult();
        if (release is null) { Console.WriteLine("no newer release"); return 3; }
        Console.WriteLine($"installing {release.Version} from {release.Download}");
        InstallAsync(release, progress, CancellationToken.None).GetAwaiter().GetResult();
        return 0;
    }
}
