/// <summary>Command-line entry points for tests of the Mod browser (no dialogs; GNOME_USER_DATA
/// chooses the data folder):
///   --mod-list INDEX | --mod-install INDEX ID | --mod-remove ID
///   --map-list | --map-restore TABLE|all | --map-set NAME on|off   Map mods (MapMods.cs) without the window
///   --dialog-shot mods|scripts|maps PNG [INDEX] render the Mod browser (selects the first mod), Script mods or Map mods to a PNG</summary>
internal static class ModTests
{
    static readonly string[] Switches = { "--mod-list", "--mod-install", "--mod-remove", "--dialog-shot", "--map-list", "--map-restore", "--map-set" };
    internal static bool IsTest(string[] args) => args.Length > 0 && Switches.Contains(args[0]);

    internal static int? Run(string[] args)
    {
        if (!IsTest(args)) return null;
        string Arg(int i) => i < args.Length ? args[i] : throw new ArgumentException("Missing argument for " + args[0]);
        switch (args[0])
        {
            case "--mod-list":
            {
                var (index, _) = ModBrowser.LoadIndexAsync(Arg(1), default).GetAwaiter().GetResult();
                var installed = ModBrowser.Installed();
                foreach (var m in index.Mods) Console.WriteLine($"{m.Id} {m.Kind} {m.Version} installed={(installed.TryGetValue(m.Id, out var i) ? i.Version : "-")}");
                return 0;
            }
            case "--mod-install":
            {
                var (index, uri) = ModBrowser.LoadIndexAsync(Arg(1), default).GetAwaiter().GetResult();
                var mod = index.Mods.FirstOrDefault(m => m.Id == Arg(2)) ?? throw new ArgumentException("no such mod " + Arg(2));
                try
                {
                    var done = ModBrowser.InstallAsync(mod, uri, new SyncProgress<(double Fraction, string Text)>(p => Console.WriteLine($"{p.Fraction:0.00} {p.Text}")), default).GetAwaiter().GetResult();
                    Console.WriteLine($"installed {done.Id} {done.Version}: " + string.Join(", ", done.Files));
                    return 0;
                }
                catch (InvalidDataException error) { Console.WriteLine("refused: " + error.Message); return 6; }
            }
            case "--map-list":
                foreach (var m in MapModsForm.Find()) Console.WriteLine($"{(m.On ? "on " : "off")} {m.Kind} {m.Name} | {m.Path}");
                return 0;
            case "--map-restore":
                foreach (var m in MapModsForm.Find().Where(m => m.Kind == MapModsForm.Kind.Changed && (Arg(1) == "all" || m.Table.ToString() == Arg(1))))
                    Console.WriteLine($"restored {m.Name}: {m.Path} -> {MapModsForm.Restore(m)}");
                return 0;
            case "--map-set":
                foreach (var m in MapModsForm.Find().Where(m => m.Name == Arg(1))) { MapModsForm.SetOn(m, Arg(2) == "on"); Console.WriteLine($"{m.Name} {Arg(2)}"); }
                return 0;
            case "--mod-remove":
                ModBrowser.Remove(Arg(1)); Console.WriteLine("removed " + Arg(1)); return 0;
            case "--dialog-shot":
            {
                Application.SetHighDpiMode(HighDpiMode.SystemAware); Application.EnableVisualStyles();
                var output = Arg(2);
                Form form = Arg(1) == "scripts" ? new ScriptModsForm() : Arg(1) == "maps" ? new MapModsForm() : new ModBrowserForm(ModBrowser.IndexUrl(args.Length > 3 ? args[3] : null));
                form.StartPosition = FormStartPosition.Manual; form.Location = new Point(-4000, -4000); form.ShowInTaskbar = false;
                form.Shown += async (_, _) =>
                {
                    await Task.Delay(2500);
                    if (form is ModBrowserForm)
                        foreach (var list in AllControls(form).OfType<ListView>()) if (list.Items.Count > 0) list.Items[0].Selected = true;
                    await Task.Delay(300);
                    using var shot = new Bitmap(form.Width, form.Height);
                    form.DrawToBitmap(shot, new Rectangle(Point.Empty, form.Size));
                    shot.Save(output, System.Drawing.Imaging.ImageFormat.Png);
                    form.Close();
                };
                Application.Run(form);
                Console.WriteLine("shot " + output);
                return 0;
            }
        }
        return null;
    }

    static IEnumerable<Control> AllControls(Control c) => c.Controls.Cast<Control>().SelectMany(x => AllControls(x).Prepend(x));

    /// <summary>Progress that reports on the calling thread (Progress&lt;T&gt; posts to the thread pool, out of order in a console).</summary>
    sealed class SyncProgress<T>(Action<T> report) : IProgress<T> { public void Report(T value) => report(value); }
}
