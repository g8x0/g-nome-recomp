using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Windows.Forms;

/// <summary>Map mods (native/mapmod.c, tools/map-editor). Everything lives in GNome Data\Maps; the game's own files are
/// never changed, so every shipped map can always come back:
/// - a changed shipped map is a file &lt;table&gt;[ name].table (the editor saves Maps\Replace\..., the Mod browser
///   installs into Maps\&lt;mod&gt;). Off = renamed to .table.off (the game reads only .table). Restore original = the
///   file is moved into Maps\Backups\&lt;table&gt;\, the editor's version history, so it can be brought back there.
/// - a new network map is a folder with map.json + map.table. Off = a file named "disabled" in it (as for script
///   mods). The game skips Maps\Backups.
/// This window lists both, turns each on or off, and restores one or every shipped map.</summary>
internal sealed class MapModsForm : Form
{
    internal static string MapsRoot => Path.Combine(GameAdapter.UserRoot, "Maps");
    internal const string Guide = "https://github.com/rages4calm/g-nome-recomp/blob/main/MAPS.md";

    /// <summary>The game's maps by placement table (FORMATS.md in tools/map-editor: each mission's start script).</summary>
    internal static readonly IReadOnlyDictionary<int, string> Shipped = new Dictionary<int, string>
    {
        [8731] = "Pre-Briefing", [8743] = "1-1 Renegade Mercs", [8767] = "1-2 Drawbridge", [8796] = "1-3 Convoy",
        [8813] = "1-4 LATLON", [8834] = "1-5 Rescue!", [8869] = "2-1 Dropship Rendezvous", [8894] = "2-2 River Race",
        [8922] = "2-3 Canyon Maze", [8947] = "2-4 Egger", [8976] = "2-5 The Citadel Approach", [8997] = "2-6 Battle in the Clouds",
        [9035] = "3-1 Scorp Crossing", [9064] = "3-2 CommArray at Ur-Kinsk", [9090] = "3-3 Raid on Ur-Ulit", [9119] = "3-4 Ur-Alr",
        [9140] = "3-5 Ion-Strike", [9159] = "4-1 Captured!", [9171] = "4-2 Scorp Defense", [9202] = "4-3 War Zone",
        [9219] = "4-4 General Delivery", [9235] = "4-5 Sheridan's Lair", [9262] = "4-6 Mano-a-Mano",
        [9378] = "Hell on Ice (network)", [9389] = "Desert Fury (network)", [9411] = "Fields of Fire (network)", [9423] = "Fog of War (network)",
        [9365] = "Last Defense (network)", [9400] = "RedHot Bottleneck (network)", [9436] = "King of the Hill (network)",
    };

    internal enum Kind { Changed, NewMap }
    internal sealed record MapMod(Kind Kind, string Name, string Path, int Table, bool On, string Where);

    static bool IsBackups(string dir) => dir.Split(System.IO.Path.DirectorySeparatorChar).Any(p => p.Equals("Backups", StringComparison.OrdinalIgnoreCase));

    static int TableOf(string file)
    {
        var name = System.IO.Path.GetFileName(file);
        int n = 0; while (n < name.Length && n < 6 && char.IsAsciiDigit(name[n])) n++;
        return n > 0 && (n == name.Length || !char.IsAsciiDigit(name[n])) && int.TryParse(name[..n], out var id) ? id : -1;
    }

    internal static List<MapMod> Find()
    {
        var list = new List<MapMod>();
        if (!Directory.Exists(MapsRoot)) return list;
        foreach (var dir in Directory.EnumerateDirectories(MapsRoot, "*", SearchOption.AllDirectories).Prepend(MapsRoot))
        {
            var rel = System.IO.Path.GetRelativePath(MapsRoot, dir);
            if (IsBackups(rel)) continue;
            var json = System.IO.Path.Combine(dir, "map.json");
            if (File.Exists(json))
            {
                string name = System.IO.Path.GetFileName(dir), about = "";
                try
                {
                    using var doc = JsonDocument.Parse(File.ReadAllText(json));
                    if (doc.RootElement.TryGetProperty("name", out var n) && n.ValueKind == JsonValueKind.String) name = n.GetString()!;
                    if (doc.RootElement.TryGetProperty("base", out var b) && b.TryGetInt32(out var bm)) about = bm switch
                    { 43 => "Hell on Ice", 80 => "Desert Fury", 45 => "Fields of Fire", 46 => "Fog of War", 41 => "Last Defense", 44 => "RedHot Bottleneck", 47 => "King of the Hill", _ => "" };
                }
                catch (Exception error) when (error is JsonException or IOException) { about = "map.json can't be read"; }
                list.Add(new MapMod(Kind.NewMap, name, dir, 0, !File.Exists(System.IO.Path.Combine(dir, "disabled")), about.Length > 0 ? "new map, rules of " + about : "new map"));
                continue;
            }
            bool folderOff = File.Exists(System.IO.Path.Combine(dir, "disabled"));
            foreach (var file in Directory.EnumerateFiles(dir).Where(f => f.EndsWith(".table", StringComparison.OrdinalIgnoreCase) || f.EndsWith(".table.off", StringComparison.OrdinalIgnoreCase)))
            {
                var table = TableOf(file);
                if (table < 0) continue;
                var name = Shipped.TryGetValue(table, out var n) ? n : $"Table {table}";
                list.Add(new MapMod(Kind.Changed, name, file, table, !folderOff && file.EndsWith(".table", StringComparison.OrdinalIgnoreCase),
                    rel == "." ? "Maps" : "Maps\\" + rel));
            }
        }
        return list.OrderBy(m => m.Kind).ThenBy(m => m.Name, StringComparer.OrdinalIgnoreCase).ToList();
    }

    internal static void SetOn(MapMod mod, bool on)
    {
        if (mod.Kind == Kind.NewMap)
        {
            var flag = System.IO.Path.Combine(mod.Path, "disabled");
            if (on) { if (File.Exists(flag)) File.Delete(flag); }
            else File.WriteAllText(flag, "G-Nome skips this map while this file is here (launcher: Tools > Map mods).\r\n");
            return;
        }
        var folderFlag = System.IO.Path.Combine(System.IO.Path.GetDirectoryName(mod.Path)!, "disabled");
        if (on && File.Exists(folderFlag)) File.Delete(folderFlag);
        var isOn = mod.Path.EndsWith(".table", StringComparison.OrdinalIgnoreCase);
        if (on && !isOn) File.Move(mod.Path, mod.Path[..^4]);
        else if (!on && isOn) File.Move(mod.Path, mod.Path + ".off");
    }

    /// <summary>The shipped map comes back: the change is moved into the editor's history (Maps\Backups\&lt;table&gt;),
    /// never deleted. The last 20 versions are kept there, as the editor keeps them.</summary>
    internal static string Restore(MapMod mod)
    {
        if (mod.Kind != Kind.Changed) throw new InvalidOperationException("Only a changed shipped map can be restored.");
        var keep = System.IO.Path.Combine(MapsRoot, "Backups", mod.Table.ToString());
        Directory.CreateDirectory(keep);
        var to = System.IO.Path.Combine(keep, $"{DateTime.Now:yyyy-MM-dd HHmmss} restored in the launcher.table");
        for (int k = 2; File.Exists(to); k++) to = System.IO.Path.Combine(keep, $"{DateTime.Now:yyyy-MM-dd HHmmss} restored in the launcher ({k}).table");
        File.Move(mod.Path, to);
        foreach (var old in Directory.GetFiles(keep, "*.table").OrderByDescending(f => System.IO.Path.GetFileName(f), StringComparer.Ordinal).Skip(20)) File.Delete(old);
        return to;
    }

    private readonly ListView list = new() { Dock = DockStyle.Fill, View = View.Details, CheckBoxes = true, FullRowSelect = true, HideSelection = false, MultiSelect = false };
    private readonly Label info = new() { Dock = DockStyle.Top, Height = 70, Padding = new Padding(0, 0, 0, 8) };
    private readonly Button restore = new() { Text = "Restore original", AutoSize = true, Enabled = false };
    private readonly Button restoreAll = new() { Text = "Restore all original maps", AutoSize = true };
    private List<MapMod> found = new();
    private bool loading;

    public MapModsForm()
    {
        ModTheme.Use(this);
        Text = "Map mods";
        Size = new Size(780, 460);
        MinimumSize = new Size(560, 320);
        StartPosition = FormStartPosition.CenterParent;
        Padding = new Padding(12);
        info.Text = "Maps you changed in the map editor or got from the Mod browser. The game's own maps are never changed: " +
                    "Restore original brings one back as it shipped (your version stays in the editor's History). " +
                    "Ticked = used when the game starts. In a network game everyone needs the same map mods.";
        list.Columns.Add("Map", 250); list.Columns.Add("What", 170); list.Columns.Add("Where", 250);
        var buttons = new FlowLayoutPanel { Dock = DockStyle.Bottom, Height = 42, FlowDirection = FlowDirection.RightToLeft, Padding = new Padding(0, 8, 0, 0) };
        var close = new Button { Text = "Close", AutoSize = true, DialogResult = DialogResult.OK };
        var open = new Button { Text = "Open the Maps folder", AutoSize = true };
        var guide = new Button { Text = "How to make maps", AutoSize = true };
        open.Click += (_, _) => { Directory.CreateDirectory(MapsRoot); System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(MapsRoot) { UseShellExecute = true })?.Dispose(); };
        guide.Click += (_, _) => System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(Guide) { UseShellExecute = true })?.Dispose();
        restore.Click += (_, _) => RestoreSelected();
        restoreAll.Click += (_, _) => RestoreAll();
        buttons.Controls.AddRange(new Control[] { close, open, guide, restoreAll, restore });
        list.SelectedIndexChanged += (_, _) => restore.Enabled = Selected()?.Kind == Kind.Changed;
        list.ItemCheck += (_, e) =>
        {
            if (e.Index >= found.Count) { e.NewValue = e.CurrentValue; return; }   /* the "no map mods yet" line */
            if (loading || e.Index < 0 || e.Index >= found.Count) return;
            try { SetOn(found[e.Index], e.NewValue == CheckState.Checked); BeginInvoke(Reload); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException)
            {
                MessageBox.Show(this, error.Message, "Map mods", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                e.NewValue = e.CurrentValue;
            }
        };
        Controls.Add(list);
        Controls.Add(buttons);
        Controls.Add(info);
        AcceptButton = close;
        Reload();
    }

    MapMod? Selected() => list.SelectedIndices.Count == 1 && list.SelectedIndices[0] < found.Count ? found[list.SelectedIndices[0]] : null;

    void RestoreSelected()
    {
        if (Selected() is not { Kind: Kind.Changed } mod) return;
        if (MessageBox.Show(this, $"Put {mod.Name} back exactly as the game ships it?\n\nYour changes ({System.IO.Path.GetFileName(mod.Path)}) are moved to the map editor's History, where \"Revert to this version\" brings them back.",
                "Restore original", MessageBoxButtons.OKCancel, MessageBoxIcon.Question) != DialogResult.OK) return;
        Try(() => Restore(mod));
        Reload();
    }

    void RestoreAll()
    {
        var changed = found.Where(m => m.Kind == Kind.Changed).ToList();
        if (changed.Count == 0) { MessageBox.Show(this, "Every map is already as the game ships it.", "Restore all original maps"); return; }
        if (MessageBox.Show(this, $"Put all {changed.Count} changed map(s) back as the game ships them?\n\n{string.Join("\n", changed.Select(m => "  " + m.Name).Take(15))}{(changed.Count > 15 ? "\n  ..." : "")}\n\n" +
                "Your versions are moved to the map editor's History. New maps you made are not touched (untick them to turn them off).",
                "Restore all original maps", MessageBoxButtons.OKCancel, MessageBoxIcon.Question) != DialogResult.OK) return;
        foreach (var mod in changed) Try(() => Restore(mod));
        Reload();
    }

    void Try(Action act)
    {
        try { act(); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { MessageBox.Show(this, error.Message, "Map mods", MessageBoxButtons.OK, MessageBoxIcon.Warning); }
    }

    private void Reload()
    {
        loading = true;
        list.BeginUpdate();
        list.Items.Clear();
        found = Find();
        foreach (var mod in found)
            list.Items.Add(new ListViewItem(new[] { mod.Name, mod.Kind == Kind.Changed ? "changed by you" : mod.Where, mod.Kind == Kind.Changed ? mod.Where : System.IO.Path.GetRelativePath(MapsRoot, mod.Path) })
                { Checked = mod.On, ToolTipText = mod.Path });
        if (found.Count == 0) list.Items.Add(new ListViewItem(new[] { "No map mods yet: every map is as the game ships it.", "", "" }) { ForeColor = ModTheme.Muted });
        restoreAll.Enabled = found.Any(m => m.Kind == Kind.Changed);
        restore.Enabled = Selected()?.Kind == Kind.Changed;
        list.EndUpdate();
        loading = false;
    }
}
