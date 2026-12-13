/// <summary>"Where is your G-Nome disc?": offers any drive that holds the G-Nome CD (real or mounted), a disc image file, or a folder.</summary>
internal static class DiscPicker
{
    internal static string? Ask(IWin32Window? owner)
    {
        using var form = new Form
        {
            Text = "Set up G-Nome from your disc", FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false, MinimizeBox = false,
            StartPosition = owner is null ? FormStartPosition.CenterScreen : FormStartPosition.CenterParent, AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink, Padding = new Padding(16), Font = new Font("Segoe UI", 10f), Icon = AppIcon.Get(),
        };
        var layout = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, AutoSize = true, WrapContents = false, Dock = DockStyle.Fill };
        form.Controls.Add(layout);
        void Note(string text, bool bold = false) => layout.Controls.Add(new Label
        {
            Text = text, AutoSize = true, MaximumSize = new Size(520, 0), Margin = new Padding(0, 0, 0, 10),
            Font = bold ? new Font("Segoe UI", 11f, FontStyle.Bold) : form.Font,
        });
        string? chosen = null;
        void Option(string text, Func<string?> pick)
        {
            var button = new Button { Text = text, AutoSize = true, MinimumSize = new Size(520, 38), TextAlign = ContentAlignment.MiddleLeft, Margin = new Padding(0, 0, 0, 8) };
            button.Click += (_, _) => { var path = pick(); if (path is not null) { chosen = path; form.DialogResult = DialogResult.OK; } };
            layout.Controls.Add(button);
        }
        Note("Where is your G-Nome CD?", true);
        Note("Pick your CD drive or your disc image. It gets copied once, then you can put the disc away.");
        foreach (var drive in DriveInfo.GetDrives())
        {
            try
            {
                if (drive.IsReady && File.Exists(Path.Combine(drive.RootDirectory.FullName, "G-NOME", "G-NOME.EXE")))
                {
                    var root = drive.RootDirectory.FullName;
                    var kind = drive.DriveType == DriveType.CDRom ? "the G-Nome CD" : "G-Nome files";
                    Option($"Use drive {root[..2]} ({kind} found{(string.IsNullOrWhiteSpace(drive.VolumeLabel) ? "" : ", " + drive.VolumeLabel)})", () => root);
                }
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
        Option("My disc image file (.cue, .bin or .iso)…", () =>
        {
            using var dialog = new OpenFileDialog { Title = "Choose your G-Nome disc image", Filter = "Disc images (*.cue;*.bin;*.img;*.iso)|*.cue;*.bin;*.img;*.iso|All files (*.*)|*.*" };
            return dialog.ShowDialog(form) == DialogResult.OK ? dialog.FileName : null;
        });
        Option("A folder I copied from the CD…", () =>
        {
            using var dialog = new FolderBrowserDialog { Description = "Choose the folder that holds the CD's G-NOME folder", UseDescriptionForTitle = true };
            return dialog.ShowDialog(form) == DialogResult.OK ? dialog.SelectedPath : null;
        });
        Note("For music, use the real CD or a .cue dump. A plain .iso works but has no music.");
        var cancel = new Button { Text = "Cancel", AutoSize = true, DialogResult = DialogResult.Cancel };
        layout.Controls.Add(cancel);
        form.CancelButton = cancel;
        return form.ShowDialog(owner) == DialogResult.OK ? chosen : null;
    }
}
