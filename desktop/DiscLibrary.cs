using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;

/// <summary>The launcher's Manual page and background for the public download, made on the player's PC from
/// their own disc: the game's README.TXT (installed with the game data) set as readable pages, and the
/// 1997 installer's key art (G-INSTAL.BMP from the disc root, copied by DiscSetup). Nothing here ships
/// in the download. Built into &lt;Game&gt;\Library once, and again when the sources or this generator change.</summary>
internal static class DiscLibrary
{
    private const int Version = 1;
    internal const string KeyArt = "G-INSTAL.BMP";
    internal static string Folder => Path.Combine(DiscSetup.GameRoot, "Library");

    /// <summary>Make sure the library is current; returns its folder (empty of documents if nothing could be made).</summary>
    internal static string Ensure()
    {
        var folder = Folder;
        try
        {
            var readme = Path.Combine(DiscSetup.GameRoot, "Data", "README.TXT");
            var art = Path.Combine(DiscSetup.GameRoot, "Extras", KeyArt);
            var scansIndex = Path.Combine(ScansFolder, "scans.json");
            var stamp = $"{Version}|{Stamp(readme)}|{Stamp(art)}|{Stamp(scansIndex)}";
            var stampFile = Path.Combine(folder, "made-from.txt");
            if (File.Exists(stampFile) && File.ReadAllText(stampFile) == stamp) return folder;
            if (!File.Exists(readme) && !File.Exists(art) && !File.Exists(scansIndex)) return folder;
            var partial = folder + ".partial";
            if (Directory.Exists(partial)) Directory.Delete(partial, true);
            Directory.CreateDirectory(partial);
            var documents = new List<object>();
            if (File.Exists(scansIndex))
            {
                Copy(ScansFolder, Path.Combine(partial, "scans"));
                foreach (var d in JsonSerializer.Deserialize<ScanDocument[]>(File.ReadAllText(scansIndex)) ?? Array.Empty<ScanDocument>())
                    documents.Add(new { id = d.Id, title = d.Title, description = d.Description, pages = d.Pages.Select(p => "scans/" + p).ToArray() });
            }
            if (File.Exists(readme))
            {
                var pages = ReadmePages(readme, Path.Combine(partial, "readme"));
                documents.Add(new { id = "readme", title = "Read me (from your CD)",
                    description = "7th Level's own notes from the G-Nome disc: starting a game, network play, keyboard functions and troubleshooting. Some 1997 advice (DirectX, Windows 95 setup, serial cables) no longer applies.",
                    pages = pages.Select(p => "readme/" + p).ToArray() });
            }
            if (File.Exists(art))
            {
                using var image = LoadArt(art);
                Directory.CreateDirectory(Path.Combine(partial, "art"));
                SaveJpeg(image, Path.Combine(partial, "art", "key-art.jpg"), 92);
                SaveJpeg(image, Path.Combine(partial, "background.jpg"), 88);
                documents.Add(new { id = "art", title = "Key art (from your CD)", description = "The picture from the 1997 installer.", pages = new[] { "art/key-art.jpg" } });
            }
            File.WriteAllText(Path.Combine(partial, "library.json"), JsonSerializer.Serialize(new { format = 1, documents }, new JsonSerializerOptions { WriteIndented = true }));
            File.WriteAllText(Path.Combine(partial, "made-from.txt"), stamp);
            if (Directory.Exists(folder)) Directory.Delete(folder, true);
            Directory.Move(partial, folder);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException or ExternalException)
        {
            /* The launcher works without its Manual page; never block it over one. */
        }
        return folder;
    }

    internal static string ScansFolder => Path.Combine(DiscSetup.GameRoot, "Scans");
    private sealed record ScanDocument(string Id, string Title, string Description, string[] Pages);
    /// <summary>The 1997 printed manual, reference card and box, as in the scans the owner collected
    /// ("G-Nome Manual &amp; Box Scans &amp; Ref Sheet"): file names inside that archive, in reading order.</summary>
    private static readonly (string Id, string Title, string Description, string[] Files)[] ScanLayout =
    {
        ("manual", "Game manual", "The printed manual from the 1997 box, scanned as two-page spreads",
            new[] { "Manual/Manual Front.png", "Manual/Table of Contents.png" }.Concat(Enumerable.Range(1, 32).Select(i => $"Manual/Pages {i * 2} & {i * 2 + 1}.png")).Append("Manual/Manual Back.png").ToArray()),
        ("reference", "HAWC control reference", "The keyboard reference card from the box", new[] { "Ref Sheet Front.png", "Ref Sheet Back.png" }),
        ("box", "Box art", "Front and back of the retail box", new[] { "Box Front.png", "Box Back.png" }),
    };

    /// <summary>Add scans the player already has (the zip, or a picture inside its extracted folder) to Manual &amp; extras.
    /// Copied into GNome Data only; nothing is uploaded. Returns how many pages were added.</summary>
    internal static int ImportScans(string chosen, IProgress<Companion.Launcher.Core.OperationProgress>? progress)
    {
        string? temporary = null;
        try
        {
            string root;
            if (chosen.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
            {
                temporary = Path.Combine(Path.GetTempPath(), "GNome-scans-" + Guid.NewGuid().ToString("N"));
                progress?.Report(new("Unpacking the scans…", 0.05));
                System.IO.Compression.ZipFile.ExtractToDirectory(chosen, temporary);   /* refuses entries that would leave the folder */
                root = temporary;
            }
            else root = File.Exists(chosen) ? Path.GetDirectoryName(chosen)! : chosen;
            /* The archive's top folder: the one with Manual\Manual Front.png, here or up to two levels away. */
            var front = Directory.EnumerateFiles(root, "Manual Front.png", SearchOption.AllDirectories).FirstOrDefault()
                ?? (Directory.GetParent(root)?.FullName is { } up ? Directory.EnumerateFiles(Directory.GetParent(up)?.FullName ?? up, "Manual Front.png", SearchOption.AllDirectories).FirstOrDefault() : null)
                ?? throw new InvalidDataException("That doesn't look like the G-Nome manual scans: there is no \"Manual Front.png\" in it.");
            var top = Directory.GetParent(Path.GetDirectoryName(front)!)!.FullName;
            var partial = ScansFolder + ".partial";
            if (Directory.Exists(partial)) Directory.Delete(partial, true);
            Directory.CreateDirectory(partial);
            var documents = new List<ScanDocument>();
            int total = ScanLayout.Sum(d => d.Files.Length), done = 0, added = 0;
            foreach (var (id, title, description, files) in ScanLayout)
            {
                var pages = new List<string>();
                Directory.CreateDirectory(Path.Combine(partial, id));
                foreach (var file in files)
                {
                    progress?.Report(new($"Adding {title.ToLowerInvariant()}… {Path.GetFileNameWithoutExtension(file)}", 0.1 + 0.85 * done++ / total));
                    var source = Path.Combine(top, file.Replace('/', Path.DirectorySeparatorChar));
                    if (!File.Exists(source)) continue;
                    var name = $"{id}/{pages.Count + 1:00}.jpg";
                    using (var image = Image.FromFile(source)) SaveJpeg(image, Path.Combine(partial, name.Replace('/', Path.DirectorySeparatorChar)), 88);
                    pages.Add(name); added++;
                }
                if (pages.Count > 0) documents.Add(new(id, title, description, pages.ToArray()));
            }
            if (added == 0) throw new InvalidDataException("No pages of the manual scans were found there.");
            File.WriteAllText(Path.Combine(partial, "scans.json"), JsonSerializer.Serialize(documents));
            if (Directory.Exists(ScansFolder)) Directory.Delete(ScansFolder, true);
            Directory.Move(partial, ScansFolder);
            Ensure();
            progress?.Report(new("Done.", 1));
            return added;
        }
        finally { if (temporary is not null) try { Directory.Delete(temporary, true); } catch (IOException) { } }
    }

    internal static void Copy(string from, string to)
    {
        foreach (var directory in Directory.EnumerateDirectories(from, "*", SearchOption.AllDirectories)) Directory.CreateDirectory(Path.Combine(to, Path.GetRelativePath(from, directory)));
        Directory.CreateDirectory(to);
        foreach (var file in Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories)) File.Copy(file, Path.Combine(to, Path.GetRelativePath(from, file)), true);
    }

    private static string Stamp(string path) => File.Exists(path) ? $"{new FileInfo(path).Length}:{File.GetLastWriteTimeUtc(path).Ticks}" : "-";

    /// <summary>The key art without its letterbox bars.</summary>
    private static Bitmap LoadArt(string path)
    {
        using var source = new Bitmap(path);
        int top = 0, bottom = source.Height - 1;
        bool Black(int y) { for (int x = 0; x < source.Width; x += 8) { var c = source.GetPixel(x, y); if (c.R + c.G + c.B > 30) return false; } return true; }
        while (top < bottom && Black(top)) top++;
        while (bottom > top && Black(bottom)) bottom--;
        if (bottom - top < source.Height / 3) { top = 0; bottom = source.Height - 1; }
        return source.Clone(new Rectangle(0, top, source.Width, bottom - top + 1), PixelFormat.Format24bppRgb);
    }

    /// <summary>README.TXT as paper pages: monospaced, as it was written, tabs expanded, about 56 lines a page.</summary>
    private static List<string> ReadmePages(string path, string folder)
    {
        Directory.CreateDirectory(folder);
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        var lines = File.ReadAllText(path, Encoding.GetEncoding(1252)).Replace("\r\n", "\n").Replace('\r', '\n').Split('\n').Select(Expand).ToList();
        while (lines.Count > 0 && lines[^1].Trim().Length == 0) lines.RemoveAt(lines.Count - 1);
        const int perPage = 56, width = 1240, height = 1754, margin = 96, lineHeight = 27;
        var names = new List<string>();
        using var font = new Font("Consolas", 15.5f, FontStyle.Regular, GraphicsUnit.Pixel);
        using var heading = new Font("Consolas", 15.5f, FontStyle.Bold, GraphicsUnit.Pixel);
        using var small = new Font("Segoe UI", 13f, FontStyle.Regular, GraphicsUnit.Pixel);
        using var ink = new SolidBrush(Color.FromArgb(0x22, 0x20, 0x1C));
        using var faint = new SolidBrush(Color.FromArgb(0x8A, 0x86, 0x7C));
        var pageCount = (lines.Count + perPage - 1) / perPage;
        for (int page = 0; page < pageCount; page++)
        {
            using var bitmap = new Bitmap(width, height, PixelFormat.Format24bppRgb);
            using (var g = Graphics.FromImage(bitmap))
            {
                g.Clear(Color.FromArgb(0xF4, 0xF1, 0xE8));
                g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                for (int i = 0; i < perPage && page * perPage + i < lines.Count; i++)
                {
                    var line = lines[page * perPage + i];
                    var isHeading = line.Trim().Length > 6 && line.Trim() == line.Trim().ToUpperInvariant() && line.Any(char.IsLetter);
                    g.DrawString(line, isHeading ? heading : font, ink, margin, margin + i * lineHeight * 1.0f);
                }
                var footer = $"G-NOME README.TXT, from your disc  ·  page {page + 1} of {pageCount}";
                var size = g.MeasureString(footer, small);
                g.DrawString(footer, small, faint, (width - size.Width) / 2, height - margin / 1.6f);
            }
            var name = $"{page + 1:00}.jpg";
            SaveJpeg(bitmap, Path.Combine(folder, name), 90);
            names.Add(name);
        }
        return names;
    }

    private static string Expand(string line)
    {
        var text = new StringBuilder();
        foreach (var c in line)
            if (c == '\t') do text.Append(' '); while (text.Length % 8 != 0);
            else if (c >= ' ') text.Append(c);
        return text.ToString().TrimEnd();
    }

    private static void SaveJpeg(Image image, string path, long quality)
    {
        var codec = ImageCodecInfo.GetImageEncoders().First(c => c.FormatID == ImageFormat.Jpeg.Guid);
        using var parameters = new EncoderParameters(1);
        parameters.Param[0] = new EncoderParameter(System.Drawing.Imaging.Encoder.Quality, quality);
        image.Save(path, codec, parameters);
    }
}
