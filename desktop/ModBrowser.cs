using System.IO.Compression;
using System.Net;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;

/// <summary>Mods > Mod browser: community texture packs, models, model mods, 2D art, movies, maps and script mods
/// (and, later, missions) listed by a JSON index (format: mods/index.schema.json in the repo; default: mods/index.json
/// on GitHub, GNOME_MOD_INDEX for tests). Each entry points at one zip, usually a GitHub release asset, with its
/// SHA-256. Install downloads it (resuming a broken download), checks the SHA-256 and size, and unpacks it into
/// the folder the game reads for that kind, in a folder of its own named after the mod. Every installed file is
/// recorded in GNome Data\Mods\installed.json, so Update replaces exactly those files and Remove deletes them,
/// never anything else. A failed or cancelled install leaves the installed version as it was.
/// Addresses: https anywhere; http only to this PC (tests); file:// and relative paths (resolved against the
/// index). GNOME_MOD_INDEX overrides the index for tests.</summary>
internal static class ModBrowser
{
    internal const string DefaultIndex = "https://raw.githubusercontent.com/rages4calm/g-nome-recomp/main/mods/index.json";
    static string ModsFolder => Path.Combine(GameAdapter.UserRoot, "Mods");
    static string InstalledFile => Path.Combine(ModsFolder, "installed.json");
    static string Downloads => Path.Combine(ModsFolder, "Downloads");

    internal sealed record ModFile(string Url, string Sha256, long Size = 0);
    internal sealed record ModEntry(string Id, string Name, string Kind, string Version, ModFile Download,
        string? Author = null, string? Description = null, string? Page = null, [property: JsonPropertyName("min_gnome")] string? MinGNome = null);
    internal sealed record ModIndex(int Format, ModEntry[] Mods, string? Title = null);
    internal sealed record InstalledMod(string Id, string Name, string Kind, string Version, string Sha256, string[] Files, DateTime Installed);

    static readonly JsonSerializerOptions Json = new() { PropertyNameCaseInsensitive = true, WriteIndented = true, DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull };

    /// <summary>Where each kind goes, relative to GNome Data. Folder kinds get a folder named after the mod; movies
    /// go straight into Movies (the game finds them by file name). "pack" is laid out like GNome Data itself (the
    /// layout MODDING.md describes) and may only write into the folders below.</summary>
    internal static readonly Dictionary<string, string> Kinds = new(StringComparer.OrdinalIgnoreCase)
    {
        ["textures"] = @"Textures\Replace", ["models"] = @"Models\Replace", ["art"] = @"Art\Replace", ["movies"] = "Movies",
        ["missions"] = "Missions", ["maps"] = "Maps", ["scripts"] = "Mods", ["model-mods"] = @"Models\Mods", ["pack"] = "",
    };
    static readonly string[] PackRoots = { @"Textures\Replace\", @"Models\Replace\", @"Art\Replace\", @"Movies\", @"Missions\", @"Maps\", @"Mods\", @"Models\Mods\" };
    /// <summary>Kinds the game loads today. Missions install (so a mod can be ready for the release that reads
    /// them) but the browser says the game does not use them yet.</summary>
    internal static bool GameUses(string kind) => kind is not "missions";

    internal static string IndexUrl(string? setting) =>
        Environment.GetEnvironmentVariable("GNOME_MOD_INDEX") is { Length: > 0 } test ? test : string.IsNullOrWhiteSpace(setting) ? DefaultIndex : setting.Trim();

    static HttpClient Http()
    {
        var http = new HttpClient(new HttpClientHandler { AutomaticDecompression = DecompressionMethods.All }) { Timeout = TimeSpan.FromMinutes(30) };
        http.DefaultRequestHeaders.UserAgent.Add(new ProductInfoHeaderValue("G-Nome", ReleaseInfo.Version.Split('-')[0]));
        return http;
    }

    /// <summary>https anywhere, http to this PC only, file:// (and plain paths). Anything else is refused.</summary>
    internal static Uri Resolve(string address, Uri? relativeTo = null)
    {
        Uri uri;
        if (Uri.TryCreate(address, UriKind.Absolute, out var absolute) && absolute.Scheme is "http" or "https" or "file") uri = absolute;
        else if (relativeTo is not null && Uri.TryCreate(relativeTo, address, out var relative)) uri = relative;
        else if (Path.IsPathRooted(address)) uri = new Uri(Path.GetFullPath(address));
        else throw new InvalidDataException("Not a usable address: " + address);
        if (uri.Scheme == "https" || uri.Scheme == "file" || uri.Scheme == "http" && uri.IsLoopback) return uri;
        throw new InvalidDataException("Only https addresses are allowed (http only to this PC): " + uri);
    }

    internal static async Task<(ModIndex Index, Uri Source)> LoadIndexAsync(string address, CancellationToken cancel)
    {
        var uri = Resolve(address);
        string text;
        if (uri.IsFile) text = await File.ReadAllTextAsync(uri.LocalPath, cancel);
        else { using var http = Http(); text = await http.GetStringAsync(uri, cancel); }
        var index = JsonSerializer.Deserialize<ModIndex>(text, Json) ?? throw new InvalidDataException("The mod index is empty.");
        if (index.Format != 1) throw new InvalidDataException($"The mod index is format {index.Format}; this G-Nome reads format 1. Update G-Nome.");
        var ok = (index.Mods ?? Array.Empty<ModEntry>()).Where(m => Problem(m) is null).GroupBy(m => m.Id, StringComparer.OrdinalIgnoreCase).Select(g => g.First()).ToArray();
        return (index with { Mods = ok }, uri);
    }

    /// <summary>Why an index entry cannot be offered, or null when it is fine.</summary>
    internal static string? Problem(ModEntry m)
    {
        if (string.IsNullOrWhiteSpace(m.Id) || m.Id.Length > 64 || !m.Id.All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_' or '.') || m.Id.StartsWith('.')) return "bad id";
        if (string.IsNullOrWhiteSpace(m.Name) || string.IsNullOrWhiteSpace(m.Version)) return "no name or version";
        if (m.Kind is null || !Kinds.ContainsKey(m.Kind)) return "unknown kind " + m.Kind;
        if (m.Download is null || string.IsNullOrWhiteSpace(m.Download.Url) || m.Download.Sha256 is null || m.Download.Sha256.Length != 64 || !m.Download.Sha256.All(Uri.IsHexDigit)) return "no download or SHA-256";
        return null;
    }

    /// <summary>Whether this G-Nome is new enough for the entry (min_gnome like "0.1.23").</summary>
    internal static bool NewEnough(ModEntry m)
    {
        static Version? V(string? s) => s is null ? null : Version.TryParse(s.Split('-')[0], out var v) ? v : null;
        return V(m.MinGNome) is not { } need || V(ReleaseInfo.Version) is not { } have || have >= need;
    }

    internal static Dictionary<string, InstalledMod> Installed()
    {
        try
        {
            if (File.Exists(InstalledFile) && JsonSerializer.Deserialize<Dictionary<string, InstalledMod>>(File.ReadAllText(InstalledFile), Json) is { } d)
                return new Dictionary<string, InstalledMod>(d, StringComparer.OrdinalIgnoreCase);
        }
        catch (Exception error) when (error is IOException or JsonException or UnauthorizedAccessException) { }
        return new(StringComparer.OrdinalIgnoreCase);
    }

    static void Save(Dictionary<string, InstalledMod> installed)
    {
        Directory.CreateDirectory(ModsFolder);
        var temp = InstalledFile + ".tmp";
        File.WriteAllText(temp, JsonSerializer.Serialize(installed, Json));
        File.Move(temp, InstalledFile, overwrite: true);
    }

    /// <summary>Downloads (resuming a .part left by an earlier try), verifies and installs one mod; replaces an installed
    /// version only once the new one is verified and unpacked. Progress: 0..1 and a line of text.</summary>
    internal static async Task<InstalledMod> InstallAsync(ModEntry mod, Uri index, IProgress<(double Fraction, string Text)>? progress, CancellationToken cancel)
    {
        if (Problem(mod) is { } problem) throw new InvalidDataException(mod.Name + ": " + problem);
        if (!NewEnough(mod)) throw new InvalidDataException($"{mod.Name} needs G-Nome {mod.MinGNome} or newer.");
        var source = Resolve(mod.Download.Url, index);
        Directory.CreateDirectory(Downloads);
        var expected = mod.Download.Sha256.ToLowerInvariant();
        var zip = Path.Combine(Downloads, mod.Id + "-" + expected[..12] + ".zip");
        if (!File.Exists(zip) || await Sha256Async(zip, cancel) != expected)
        {
            var part = zip + ".part";
            await DownloadAsync(source, part, mod.Download.Size, progress, cancel);
            progress?.Report((1, "Checking the download..."));
            var actual = await Sha256Async(part, cancel);
            if (actual != expected)
            {
                File.Delete(part);
                throw new InvalidDataException($"{mod.Name}: the download is not the file the index lists (SHA-256 {actual[..12]}..., expected {expected[..12]}...). Nothing was installed.");
            }
            if (mod.Download.Size > 0 && new FileInfo(part).Length != mod.Download.Size) { File.Delete(part); throw new InvalidDataException(mod.Name + ": the download has the wrong size. Nothing was installed."); }
            File.Move(part, zip, overwrite: true);
        }
        cancel.ThrowIfCancellationRequested();
        progress?.Report((1, "Unpacking..."));
        string[] files;
        try { files = await Task.Run(() => Unpack(mod, zip, cancel), cancel); }
        catch (InvalidDataException) { File.Delete(zip); throw; }   /* a refused zip is not kept */
        var installed = Installed();
        var record = new InstalledMod(mod.Id, mod.Name, mod.Kind.ToLowerInvariant(), mod.Version, expected, files, DateTime.UtcNow);
        installed[mod.Id] = record;
        Save(installed);
        try { File.Delete(zip); } catch (IOException) { }
        return record;
    }

    static async Task DownloadAsync(Uri source, string part, long size, IProgress<(double, string)>? progress, CancellationToken cancel)
    {
        if (source.IsFile)
        {
            if (!File.Exists(source.LocalPath)) throw new FileNotFoundException("The mod's file is missing: " + source.LocalPath);
            File.Copy(source.LocalPath, part, true);
            return;
        }
        using var http = Http();
        long have = File.Exists(part) ? new FileInfo(part).Length : 0;
        using var request = new HttpRequestMessage(HttpMethod.Get, source);
        if (have > 0) request.Headers.Range = new RangeHeaderValue(have, null);
        using var response = await http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, cancel);
        if (response.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable) { File.Delete(part); throw new IOException("The download could not resume; try again."); }
        response.EnsureSuccessStatusCode();
        var resumed = have > 0 && response.StatusCode == HttpStatusCode.PartialContent;
        if (!resumed) have = 0;
        var total = response.Content.Headers.ContentLength is { } length ? length + have : size;
        await using var input = await response.Content.ReadAsStreamAsync(cancel);
        await using var output = new FileStream(part, resumed ? FileMode.Append : FileMode.Create, FileAccess.Write, FileShare.None);
        var buffer = new byte[1 << 16];
        long done = have; var last = DateTime.MinValue;
        for (int read; (read = await input.ReadAsync(buffer, cancel)) > 0;)
        {
            await output.WriteAsync(buffer.AsMemory(0, read), cancel);
            done += read;
            if (DateTime.UtcNow - last > TimeSpan.FromMilliseconds(200))
            {
                last = DateTime.UtcNow;
                progress?.Report((total > 0 ? (double)done / total : 0, $"Downloading: {done / 1048576.0:0.0} MB" + (total > 0 ? $" of {total / 1048576.0:0.0} MB" : "") + (resumed ? " (resumed)" : "")));
            }
        }
    }

    static async Task<string> Sha256Async(string file, CancellationToken cancel)
    {
        await using var stream = File.OpenRead(file);
        return Convert.ToHexString(await SHA256.HashDataAsync(stream, cancel)).ToLowerInvariant();
    }

    /// <summary>Unpacks into a staging folder first (so a bad zip changes nothing), then removes the old version's files
    /// and moves the new ones in. Returns the installed files, relative to GNome Data.</summary>
    static string[] Unpack(ModEntry mod, string zip, CancellationToken cancel)
    {
        var root = Path.GetFullPath(GameAdapter.UserRoot);
        var kind = mod.Kind.ToLowerInvariant();
        using var archive = ZipFile.OpenRead(zip);
        var entries = archive.Entries.Where(e => !e.FullName.EndsWith('/') && !e.FullName.EndsWith('\\')).ToList();
        if (entries.Count == 0) throw new InvalidDataException(mod.Name + ": the zip is empty.");
        string Clean(string name) => name.Replace('/', '\\').TrimStart('\\');
        /* One folder around everything (how most zips are made) is dropped, except in a pack, where the folders mean something. */
        var names = entries.Select(e => Clean(e.FullName)).ToList();
        var top = names[0].Contains('\\') ? names[0][..(names[0].IndexOf('\\') + 1)] : null;
        if (kind != "pack" && top is not null && names.All(n => n.StartsWith(top, StringComparison.OrdinalIgnoreCase))) names = names.Select(n => n[top.Length..]).ToList();
        if (kind == "pack" && top is not null && !PackRoots.Any(r => names.Any(n => n.StartsWith(r, StringComparison.OrdinalIgnoreCase))) && names.All(n => n.StartsWith(top, StringComparison.OrdinalIgnoreCase)))
            names = names.Select(n => n[top.Length..]).ToList();
        string Destination(string name) => kind switch
        {
            "pack" => PackRoots.Any(r => name.StartsWith(r, StringComparison.OrdinalIgnoreCase)) ? name
                : throw new InvalidDataException($"{mod.Name}: a pack may only hold Textures\\Replace, Models\\Replace, Models\\Mods, Art\\Replace, Movies, Maps and Mods folders ({name})."),
            "movies" => name.Contains('\\') ? throw new InvalidDataException(mod.Name + ": movies go straight into Movies, not in folders.") : Path.Combine("Movies", name),
            "scripts" => Path.Combine("Mods", mod.Id, name.Equals("Text.txt", StringComparison.OrdinalIgnoreCase) || name.StartsWith(@"Scripts\", StringComparison.OrdinalIgnoreCase)
                ? name : Path.Combine("Scripts", name)),   /* Mods\<mod>\Scripts\<id>.gns, and its words in Mods\<mod>\Text.txt */
            _ => Path.Combine(Kinds[kind], mod.Id, name),
        };
        var plan = entries.Zip(names, (entry, name) => (entry, relative: Destination(name))).Where(p => !p.relative.EndsWith(".DS_Store")).ToList();
        foreach (var (_, relative) in plan)   /* nothing may land outside GNome Data (zip slip) */
        {
            var full = Path.GetFullPath(Path.Combine(root, relative));
            if (!full.StartsWith(root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) || relative.Split('\\').Any(part => part is ".." or ""))
                throw new InvalidDataException($"{mod.Name}: the zip holds a path outside its folder ({relative}).");
        }
        var installed = Installed();
        var mine = installed.TryGetValue(mod.Id, out var previous) ? previous.Files.ToHashSet(StringComparer.OrdinalIgnoreCase) : new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var others = installed.Values.Where(m => !m.Id.Equals(mod.Id, StringComparison.OrdinalIgnoreCase)).SelectMany(m => m.Files).ToHashSet(StringComparer.OrdinalIgnoreCase);
        foreach (var (_, relative) in plan)
        {
            if (others.Contains(relative)) throw new InvalidDataException($"{mod.Name}: {relative} belongs to another installed mod. Remove that one first.");
            if (!mine.Contains(relative) && File.Exists(Path.Combine(root, relative))) throw new InvalidDataException($"{mod.Name}: {relative} is already there and is not from this mod; move it away first.");
        }
        var staging = Path.Combine(ModsFolder, "Staging", mod.Id);
        if (Directory.Exists(staging)) Directory.Delete(staging, true);
        foreach (var (entry, relative) in plan)
        {
            cancel.ThrowIfCancellationRequested();
            var file = Path.Combine(staging, relative);
            Directory.CreateDirectory(Path.GetDirectoryName(file)!);
            entry.ExtractToFile(file, true);
        }
        var off = mine.Where(f => File.Exists(Path.Combine(root, f + ".off")) && !File.Exists(Path.Combine(root, f))).ToHashSet(StringComparer.OrdinalIgnoreCase);   /* maps switched off in Map mods stay off */
        if (previous is not null) RemoveFiles(previous, update: true);
        foreach (var (_, relative) in plan)
        {
            var target = Path.Combine(root, off.Contains(relative) ? relative + ".off" : relative);
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            File.Move(Path.Combine(staging, relative), target, overwrite: true);
        }
        Directory.Delete(staging, true);
        if (!Directory.EnumerateFileSystemEntries(Path.GetDirectoryName(staging)!).Any()) Directory.Delete(Path.GetDirectoryName(staging)!);
        return plan.Select(p => p.relative).ToArray();
    }

    internal static void Remove(string id)
    {
        var installed = Installed();
        if (!installed.TryGetValue(id, out var mod)) return;
        RemoveFiles(mod, update: false);
        installed.Remove(id);
        Save(installed);
    }

    /// <summary>Deletes exactly the recorded files (a map switched off in Map mods is named .table.off), then folders left empty by that
    /// (up to, never including, the kind's folder). A folder's "disabled" file, which switches the mod off, survives only an update.</summary>
    static void RemoveFiles(InstalledMod mod, bool update)
    {
        var root = Path.GetFullPath(GameAdapter.UserRoot);
        var stop = new HashSet<string>(Kinds.Values.Where(v => v.Length > 0).Select(v => Path.Combine(root, v)).Append(root).Append(Path.Combine(root, "Textures")).Append(Path.Combine(root, "Models")).Append(Path.Combine(root, "Art")), StringComparer.OrdinalIgnoreCase);
        foreach (var relative in mod.Files)
        {
            var full = Path.GetFullPath(Path.Combine(root, relative));
            if (!full.StartsWith(root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)) continue;
            if (File.Exists(full)) File.Delete(full);
            if (full.EndsWith(".table", StringComparison.OrdinalIgnoreCase) && File.Exists(full + ".off")) File.Delete(full + ".off");
            for (var dir = Path.GetDirectoryName(full); dir is not null && !stop.Contains(dir) && Directory.Exists(dir); dir = Path.GetDirectoryName(dir))
            {
                var flag = Path.Combine(dir, "disabled");
                if (!update && File.Exists(flag) && Directory.EnumerateFileSystemEntries(dir).Count() == 1) File.Delete(flag);
                if (Directory.EnumerateFileSystemEntries(dir).Any()) break;
                Directory.Delete(dir);
            }
        }
    }
}

/// <summary>The Mod browser window: the index's mods with what is installed, Install / Update / Remove, progress and Cancel.</summary>
/// <summary>The launcher's dark look for the plain mod windows (Script mods, Map mods), matching the Mod browser.</summary>
internal static class ModTheme
{
    internal static readonly Color Back = ColorTranslator.FromHtml("#15191C"), Surface = ColorTranslator.FromHtml("#252C30"),
        Accent = ColorTranslator.FromHtml("#D9B96E"), Ink = ColorTranslator.FromHtml("#F2F1EB"), Muted = ColorTranslator.FromHtml("#B5BEC2");

    /// <summary>Call from the form's constructor: the colours are applied once every control exists.</summary>
    internal static void Use(Form form) => form.HandleCreated += (_, _) => Apply(form);

    static void Apply(Control c)
    {
        if (c is Form f) { f.BackColor = Back; f.ForeColor = Ink; f.Font = new Font("Segoe UI", 10f); }
        foreach (Control child in c.Controls)
        {
            switch (child)
            {
                case Button b:
                    b.FlatStyle = FlatStyle.Flat; b.FlatAppearance.BorderColor = Surface;
                    b.BackColor = b.DialogResult == DialogResult.OK ? Accent : Surface; b.ForeColor = b.DialogResult == DialogResult.OK ? Back : Ink;
                    b.Padding = new Padding(4, 1, 4, 1); break;
                case ListView or ListBox or TextBox: child.BackColor = Surface; child.ForeColor = Ink; break;
                case Label: child.ForeColor = Ink; child.BackColor = Color.Transparent; break;
                default: child.BackColor = Back; child.ForeColor = Ink; break;
            }
            Apply(child);
        }
    }
}

internal sealed class ModBrowserForm : Form
{
    static readonly Color Back = ColorTranslator.FromHtml("#15191C"), Surface = ColorTranslator.FromHtml("#252C30"),
        Accent = ColorTranslator.FromHtml("#D9B96E"), Ink = ColorTranslator.FromHtml("#F2F1EB"), Muted = ColorTranslator.FromHtml("#B5BEC2");

    readonly string address;
    readonly ListView list = new() { View = View.Details, FullRowSelect = true, MultiSelect = false, HideSelection = false, Dock = DockStyle.Fill, BorderStyle = BorderStyle.None };
    readonly Label details = new(), status = new(), source = new();
    readonly ProgressBar bar = new() { Dock = DockStyle.Fill };
    readonly Button install, remove, page, refresh, cancel, close;
    ModBrowser.ModEntry[] mods = Array.Empty<ModBrowser.ModEntry>();
    Uri? indexUri;
    CancellationTokenSource? running;

    internal ModBrowserForm(string indexAddress)
    {
        address = indexAddress;
        Text = "Mod browser";
        BackColor = Back; ForeColor = Ink; Font = new Font("Segoe UI", 10f);
        StartPosition = FormStartPosition.CenterParent; ClientSize = new Size(820, 560); MinimumSize = new Size(640, 420); ShowInTaskbar = false; Padding = new Padding(16);
        Button Btn(string text, bool primary = false)
        {
            var b = new Button { Text = text, AutoSize = true, Height = 34, FlatStyle = FlatStyle.Flat, BackColor = primary ? Accent : Surface, ForeColor = primary ? Back : Ink, Margin = new Padding(0, 0, 8, 0), Padding = new Padding(10, 2, 10, 2) };
            b.FlatAppearance.BorderColor = primary ? Accent : Muted; return b;
        }
        var layout = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 7 };
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 96));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 22));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        Controls.Add(layout);
        var title = new Label { Text = "Mod browser", AutoSize = true, ForeColor = Accent, Font = new Font("Segoe UI", 16f, FontStyle.Bold), Margin = new Padding(0, 0, 0, 4) };
        layout.Controls.Add(title);
        source.AutoSize = true; source.ForeColor = Muted; source.Font = new Font("Segoe UI", 9f); source.Margin = new Padding(0, 0, 0, 8);
        layout.Controls.Add(source);
        list.BackColor = Surface; list.ForeColor = Ink;
        list.Columns.Add("Mod", 300); list.Columns.Add("Kind", 90); list.Columns.Add("Version", 90); list.Columns.Add("Installed", 90); list.Columns.Add("By", 180);
        list.SelectedIndexChanged += (_, _) => ShowSelection();
        layout.Controls.Add(list);
        details.Dock = DockStyle.Fill; details.ForeColor = Ink; details.Padding = new Padding(0, 8, 0, 0);
        layout.Controls.Add(details);
        layout.Controls.Add(bar);
        status.AutoSize = true; status.ForeColor = Muted; status.MaximumSize = new Size(780, 0); status.Margin = new Padding(0, 4, 0, 6);
        layout.Controls.Add(status);
        var actions = new FlowLayoutPanel { AutoSize = true };
        install = Btn("Install", primary: true); install.Click += async (_, _) => await InstallAsync();
        remove = Btn("Remove"); remove.Click += (_, _) => Remove();
        page = Btn("Mod's page"); page.Click += (_, _) => { if (Selected()?.Page is { } p && Uri.TryCreate(p, UriKind.Absolute, out var u) && u.Scheme == "https") System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(u.AbsoluteUri) { UseShellExecute = true })?.Dispose(); };
        refresh = Btn("Refresh"); refresh.Click += async (_, _) => await LoadAsync();
        cancel = Btn("Cancel"); cancel.Enabled = false; cancel.Click += (_, _) => running?.Cancel();
        close = Btn("Close"); close.Click += (_, _) => Close();
        actions.Controls.AddRange(new Control[] { install, remove, page, refresh, cancel, close });
        layout.Controls.Add(actions);
        FormClosing += (_, e) => { if (running is not null) { e.Cancel = true; running.Cancel(); } };
        Shown += async (_, _) => await LoadAsync();
        ShowSelection();
    }

    ModBrowser.ModEntry? Selected() => list.SelectedIndices.Count == 1 ? mods[list.SelectedIndices[0]] : null;

    internal async Task LoadAsync()
    {
        source.Text = "Index: " + address;
        status.Text = "Reading the mod list...";
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(30));
            var (index, uri) = await ModBrowser.LoadIndexAsync(address, cts.Token);
            mods = index.Mods; indexUri = uri;
            status.Text = mods.Length == 0 ? "The index lists no mods yet." : $"{mods.Length} mods. Pick one to install, update or remove.";
            if (index.Title is { Length: > 0 } t) source.Text = t + "  (" + address + ")";
        }
        catch (Exception error) when (error is HttpRequestException or IOException or InvalidDataException or JsonException or OperationCanceledException or UnauthorizedAccessException)
        {
            mods = Array.Empty<ModBrowser.ModEntry>();
            status.Text = "Could not read the mod list: " + error.Message + (error is OperationCanceledException ? " (no answer in 30 s)" : "") + "\nInstalled mods still work. Check your connection and press Refresh.";
        }
        Fill();
    }

    void Fill()
    {
        var keep = Selected()?.Id;
        var installed = ModBrowser.Installed();
        list.BeginUpdate(); list.Items.Clear();
        foreach (var m in mods)
        {
            var have = installed.TryGetValue(m.Id, out var i) ? i.Version : "";
            var item = new ListViewItem(new[] { m.Name, m.Kind, m.Version, have.Length == 0 ? "" : have == m.Version ? "yes" : have + " -> " + m.Version, m.Author ?? "" });
            if (have.Length > 0) item.ForeColor = Accent;
            list.Items.Add(item);
            if (m.Id == keep) item.Selected = true;
        }
        list.EndUpdate();
        ShowSelection();
    }

    void ShowSelection()
    {
        var m = Selected();
        var installed = ModBrowser.Installed();
        var have = m is not null && installed.TryGetValue(m.Id, out var i) ? i : null;
        if (m is null) details.Text = mods.Length == 0 ? "" : "Pick a mod.";
        else
        {
            var notes = new List<string>();
            if (!ModBrowser.GameUses(m.Kind)) notes.Add("This G-Nome does not load " + m.Kind + " yet: installing keeps it ready for a later version.");
            if (!ModBrowser.NewEnough(m)) notes.Add($"Needs G-Nome {m.MinGNome} or newer (this is {ReleaseInfo.Version}). Tools > Check for updates.");
            if (m.Kind is "textures" or "models") notes.Add("Shows with Graphics > 3D renderer > Hardware 3D.");
            details.Text = (m.Description ?? "") + (m.Download.Size > 0 ? $"  ({m.Download.Size / 1048576.0:0.0} MB)" : "") + (notes.Count > 0 ? "\n" + string.Join(" ", notes) : "");
        }
        var idle = running is null;
        install.Enabled = idle && m is not null && ModBrowser.NewEnough(m) && (have is null || have.Version != m.Version || have.Sha256 != m.Download.Sha256.ToLowerInvariant());
        install.Text = have is null ? "Install" : have.Version != m?.Version || have.Sha256 != m?.Download.Sha256.ToLowerInvariant() ? "Update" : "Installed";
        remove.Enabled = idle && have is not null;
        page.Enabled = m?.Page is { Length: > 0 };
        refresh.Enabled = idle; cancel.Enabled = !idle;
    }

    async Task InstallAsync()
    {
        if (Selected() is not { } m || indexUri is null) return;
        running = new CancellationTokenSource();
        bar.Value = 0; ShowSelection();
        var progress = new Progress<(double Fraction, string Text)>(p => { bar.Value = (int)Math.Clamp(p.Fraction * 100, 0, 100); status.Text = p.Text; });
        try
        {
            var done = await ModBrowser.InstallAsync(m, indexUri, progress, running.Token);
            bar.Value = 100;
            status.Text = $"Installed {done.Name} {done.Version} ({done.Files.Length} files). " + (ModBrowser.GameUses(m.Kind) ? "The game picks it up, even while it runs." : "");
        }
        catch (OperationCanceledException) { status.Text = "Cancelled. Nothing changed; Install again carries on with the download."; }
        catch (Exception error) when (error is HttpRequestException or IOException or InvalidDataException or UnauthorizedAccessException) { status.Text = error.Message; }
        finally { running.Dispose(); running = null; Fill(); }
    }

    void Remove()
    {
        if (Selected() is not { } m) return;
        if (MessageBox.Show(this, $"Remove {m.Name}? Its files are deleted from GNome Data; nothing else is touched.", "Remove mod", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
        try { ModBrowser.Remove(m.Id); status.Text = "Removed " + m.Name + "."; }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { status.Text = error.Message; }
        Fill();
    }
}
