using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Windows.Forms;



/// <summary>Script mods (native/scriptmod.c): GNome Data\Mods\&lt;mod&gt;\Scripts\&lt;id&gt;.gns replace the game's mission and
/// rule scripts. This window lists them and turns each mod on or off (a file named "disabled" in the mod folder, which
/// the game skips). Making one: tools/gnome_script.py (export, edit, install); see MODDING.md "Scripts".</summary>
internal sealed class ScriptModsForm : Form
{
    internal static string ModsRoot => Path.Combine(GameAdapter.UserRoot, "Mods");

    internal sealed record ScriptMod(string Name, string Folder, int[] Scripts, bool On);

    internal static List<ScriptMod> Find()
    {
        var list = new List<ScriptMod>();
        if (!Directory.Exists(ModsRoot)) return list;
        foreach (var folder in Directory.GetDirectories(ModsRoot).OrderBy(f => Path.GetFileName(f), StringComparer.OrdinalIgnoreCase))
        {
            var scripts = Path.Combine(folder, "Scripts");
            if (!Directory.Exists(scripts)) continue;
            var ids = Directory.GetFiles(scripts, "*.gns").Select(f => int.TryParse(Path.GetFileNameWithoutExtension(f), out var id) ? id : -1)
                .Where(id => id >= 0).OrderBy(id => id).ToArray();
            if (ids.Length == 0) continue;
            list.Add(new ScriptMod(Path.GetFileName(folder), folder, ids, !File.Exists(Path.Combine(folder, "disabled"))));
        }
        return list;
    }

    internal static void SetOn(ScriptMod mod, bool on)
    {
        var flag = Path.Combine(mod.Folder, "disabled");
        if (on) { if (File.Exists(flag)) File.Delete(flag); }
        else File.WriteAllText(flag, "G-Nome skips this script mod while this file is here (launcher: Mods > Script mods).\r\n");
    }

    private readonly CheckedListBox mods = new() { Dock = DockStyle.Fill, CheckOnClick = true, IntegralHeight = false };
    private readonly Label info = new() { Dock = DockStyle.Top, Height = 64, Padding = new Padding(0, 0, 0, 8) };
    private List<ScriptMod> found = new();
    private bool loading;

    public ScriptModsForm()
    {
        ModTheme.Use(this);
        Text = "Script mods";
        Size = new Size(620, 420);
        MinimumSize = new Size(480, 300);
        StartPosition = FormStartPosition.CenterParent;
        Padding = new Padding(12);
        info.Text = "Mission and rule mods: scripts in GNome Data\\Mods\\<mod>\\Scripts replace the game's own when the game starts. " +
                    "Ticked mods are on. Everyone in a network game needs the same script mods.";
        var buttons = new FlowLayoutPanel { Dock = DockStyle.Bottom, Height = 40, FlowDirection = FlowDirection.RightToLeft, Padding = new Padding(0, 8, 0, 0) };
        var close = new Button { Text = "Close", AutoSize = true, DialogResult = DialogResult.OK };
        var open = new Button { Text = "Open the Mods folder", AutoSize = true };
        var refresh = new Button { Text = "Refresh", AutoSize = true };
        open.Click += (_, _) =>
        {
            Directory.CreateDirectory(ModsRoot);
            System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(ModsRoot) { UseShellExecute = true })?.Dispose();
        };
        refresh.Click += (_, _) => Reload();
        buttons.Controls.AddRange(new Control[] { close, open, refresh });
        mods.ItemCheck += (_, e) =>
        {
            if (loading || e.Index < 0 || e.Index >= found.Count) return;
            try { SetOn(found[e.Index], e.NewValue == CheckState.Checked); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException)
            {
                MessageBox.Show(this, error.Message, "Script mods", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                e.NewValue = e.CurrentValue;
            }
        };
        Controls.Add(mods);
        Controls.Add(buttons);
        Controls.Add(info);
        AcceptButton = close;
        Reload();
    }

    private void Reload()
    {
        loading = true;
        mods.Items.Clear();
        found = Find();
        foreach (var mod in found)
            mods.Items.Add($"{mod.Name}  (scripts {string.Join(", ", mod.Scripts.Take(12))}{(mod.Scripts.Length > 12 ? ", ..." : "")})", mod.On);
        if (found.Count == 0) mods.Items.Add("No script mods installed yet. See the modding guide, Scripts.", false);
        mods.Enabled = found.Count > 0;
        loading = false;
    }
}
