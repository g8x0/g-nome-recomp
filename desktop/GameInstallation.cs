using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;

internal sealed record GameInstallation(string Runtime, string Data, string Maps, string WorkingDirectory, string? BundleId, bool NeedsDisc = false)
{
    /// <summary>The public download (NeedsDisc): Setup/expected.json, the disc's SHA-256 list, and Setup/host-shims.dll, both from the bundle.</summary>
    internal string SetupFolder => Path.Combine(WorkingDirectory, "Setup");
    private sealed record PayloadFile(string Path, long Size, string Sha256);
    private sealed record PayloadManifest(int Format, string Id, string Native, string Data, string Maps, PayloadFile[] Files, bool External = false);
    private static readonly Lazy<GameInstallation> Installation = new(Resolve);
    internal static GameInstallation Current => Installation.Value;
    /// <summary>Manual and box scans: Library/ in the bundle, .local/assets/library in a checkout (tools/prepare_manual.py);
    /// for the public download, pages made from the player's own disc (DiscLibrary).</summary>
    internal string Library => NeedsDisc ? DiscLibrary.Ensure() : BundleId is null ? Path.Combine(WorkingDirectory, ".local", "assets", "library") : Path.Combine(WorkingDirectory, "Library");
    private static readonly JsonSerializerOptions JsonOptions = new() { PropertyNameCaseInsensitive = true };

    private static GameInstallation Resolve()
    {
        using var resource = typeof(GameInstallation).Assembly.GetManifestResourceStream("GNome.bundle-manifest.json");
        if (resource is not null)
        {
            var manifest = JsonSerializer.Deserialize<PayloadManifest>(resource, JsonOptions)
                ?? throw new InvalidDataException("The bundled game manifest is missing.");
            if (manifest.Format != 1 || manifest.Id.Length != 24 || manifest.Id.Any(c => !char.IsAsciiHexDigit(c)))
                throw new InvalidDataException("The bundled game manifest is invalid.");
            var cache = Environment.GetEnvironmentVariable("GNOME_CACHE_ROOT") ??
                Path.Combine(GameAdapter.UserRoot, "Runtime");
            cache = Path.GetFullPath(cache); Directory.CreateDirectory(cache);
            using var gate = Lock(Path.Combine(cache, manifest.Id + ".lock"));
            var destination = Inside(cache, manifest.Id);
            if (!Valid(destination, manifest, false)) Extract(cache, destination, manifest);
            if (manifest.External)   /* the public download: game files come from the player's disc (DiscSetup) */
                return new(Inside(destination, manifest.Native), Path.Combine(DiscSetup.GameRoot, "Data"),
                    Path.Combine(DiscSetup.GameRoot, "Maps"), destination, manifest.Id, true);
            return new(Inside(destination, manifest.Native), Inside(destination, manifest.Data),
                Inside(destination, manifest.Maps), destination, manifest.Id);
        }
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
            if (File.Exists(Path.Combine(directory.FullName, "CMakeLists.txt")) && Directory.Exists(Path.Combine(directory.FullName, "native")))
                return new(Path.Combine(directory.FullName, "build", "native-ninja", "GNomeNative.exe"),
                    Path.Combine(directory.FullName, ".local", "native-original"), Path.Combine(directory.FullName, ".local", "rebased"), directory.FullName, null);
        throw new DirectoryNotFoundException("This build is missing its bundled game. Download the complete G-Nome build.");
    }

    private static FileStream Lock(string path)
    {
        var deadline = DateTime.UtcNow.AddMinutes(2);
        while (true)
        {
            try { return new FileStream(path, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None); }
            catch (IOException error) when ((error.HResult & 0xFFFF) is 32 or 33 && DateTime.UtcNow < deadline) { Thread.Sleep(100); }
        }
    }

    private static string Inside(string root, string relative)
    {
        if (Path.IsPathRooted(relative)) throw new InvalidDataException("A game bundle path is absolute.");
        var prefix = Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar;
        var path = Path.GetFullPath(Path.Combine(prefix, relative.Replace('/', Path.DirectorySeparatorChar)));
        if (!path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("A game bundle path leaves its cache.");
        return path;
    }

    private static bool Valid(string directory, PayloadManifest manifest, bool allHashes)
    {
        if (!File.Exists(Path.Combine(directory, "install.complete")) || File.ReadAllText(Path.Combine(directory, "install.complete")) != manifest.Id) return false;
        foreach (var entry in manifest.Files)
        {
            var path = Inside(directory, entry.Path); var file = new FileInfo(path);
            if (!file.Exists || file.Length != entry.Size) return false;
            if (allHashes || entry.Path.Equals(manifest.Native, StringComparison.OrdinalIgnoreCase))
            {
                using var input = File.OpenRead(path);
                if (!Convert.ToHexString(SHA256.HashData(input)).Equals(entry.Sha256, StringComparison.OrdinalIgnoreCase)) return false;
            }
        }
        return true;
    }

    private static void Extract(string cache, string destination, PayloadManifest manifest)
    {
        var staging = Inside(cache, manifest.Id + ".staging-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(staging);
        using var stream = typeof(GameInstallation).Assembly.GetManifestResourceStream("GNome.bundle.zip")
            ?? throw new InvalidDataException("The bundled game archive is missing.");
        using var zip = new ZipArchive(stream, ZipArchiveMode.Read);
        var expected = manifest.Files.ToDictionary(e => e.Path, StringComparer.OrdinalIgnoreCase);
        var buffer = new byte[128 * 1024];
        foreach (var entry in zip.Entries)
        {
            if (!expected.Remove(entry.FullName, out var file) || entry.Length != file.Size)
                throw new InvalidDataException("The bundled game archive doesn't match its manifest.");
            var path = Inside(staging, entry.FullName); Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            using var source = entry.Open(); using var output = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None);
            using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
            long length = 0; int count;
            while ((count = source.Read(buffer)) != 0) { output.Write(buffer, 0, count); hash.AppendData(buffer, 0, count); length += count; }
            if (length != file.Size || !Convert.ToHexString(hash.GetHashAndReset()).Equals(file.Sha256, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("A bundled game file failed verification: " + entry.FullName);
        }
        if (expected.Count != 0) throw new InvalidDataException("The bundled game archive is incomplete.");
        File.WriteAllText(Path.Combine(staging, "bundle-manifest.json"), JsonSerializer.Serialize(manifest));
        File.WriteAllText(Path.Combine(staging, "install.complete"), manifest.Id);
        // Both resolved move targets stay under the versioned runtime cache.
        if (Directory.Exists(destination)) Directory.Move(destination, Inside(cache, manifest.Id + ".previous-" + Guid.NewGuid().ToString("N")));
        Directory.Move(staging, destination);
    }

    internal static object Verify()
    {
        var current = Current;
        using var resource = typeof(GameInstallation).Assembly.GetManifestResourceStream("GNome.bundle-manifest.json");
        var manifest = resource is null ? null : JsonSerializer.Deserialize<PayloadManifest>(resource, JsonOptions);
        var valid = manifest is null ? File.Exists(current.Runtime) && Directory.Exists(current.Data) && Directory.Exists(current.Maps)
            : Valid(current.WorkingDirectory, manifest, true);
        if (!valid) throw new InvalidDataException("The game installation failed verification.");
        return new { passed = true, bundled = manifest is not null, bundleId = current.BundleId, files = manifest?.Files.Length,
            runtime = current.Runtime, data = current.Data, maps = current.Maps };
    }
}
