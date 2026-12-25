using System.Buffers.Binary;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Companion.Launcher.Core;
using Microsoft.Win32.SafeHandles;

/// <summary>
/// First-run setup for the public download, which carries no game files: it reads the player's own G-Nome CD
/// (a BIN/CUE dump in one file or one file per track, a CD drive, a mounted image, or a folder copied from the disc),
/// checks every file against the SHA-256 list the release was built from (Setup/expected.json), extracts the CD
/// music to WAV, rebases the game's modules to the addresses the recompiled code was made for, and installs the
/// result in &lt;user data&gt;\Game. Same steps as tools/inspect_disc.py, tools/extract_music.py and pcrecomp's
/// tools/pe/rebase.py, which made the developer build.
/// </summary>
internal static class DiscSetup
{
    internal sealed record ExpectedTrack(string Sha256, long Sectors);
    internal sealed record ExpectedModule(string Base, string Sha256);
    internal sealed record Expected(string Id, Dictionary<string, string> Data, Dictionary<string, ExpectedTrack> Music, Dictionary<string, ExpectedModule> Modules);
    internal sealed record Stamp(string Expected, string Source, int MusicTracks, int MusicMismatches, int DataMismatches, DateTime Installed);

    internal static string GameRoot => Path.Combine(GameAdapter.UserRoot, "Game");
    private static readonly JsonSerializerOptions Json = new() { PropertyNameCaseInsensitive = true, WriteIndented = true };

    internal static Expected Load(string path) =>
        JsonSerializer.Deserialize<Expected>(File.ReadAllText(path), Json) ?? throw new InvalidDataException("The setup list is missing.");

    internal static Stamp? Installed(Expected expected)
    {
        try
        {
            var stamp = JsonSerializer.Deserialize<Stamp>(File.ReadAllText(Path.Combine(GameRoot, "setup.json")), Json);
            if (stamp is null || stamp.Expected != expected.Id) return null;
            if (!File.Exists(Path.Combine(GameRoot, "Data", "G-NOME.EXE")) || !File.Exists(Path.Combine(GameRoot, "Maps", "host-shims.dll"))) return null;
            return stamp;
        }
        catch (Exception error) when (error is IOException or JsonException or UnauthorizedAccessException) { return null; }
    }

    /// <summary>Verify and install from <paramref name="source"/>. Throws InvalidDataException with a player-facing message when the disc is not the right one.</summary>
    internal static Stamp Install(IDiscSource source, Expected expected, string shims, IProgress<OperationProgress>? progress, CancellationToken cancel)
    {
        var partial = GameRoot + ".partial";
        if (Directory.Exists(partial)) Directory.Delete(partial, true);
        var data = Directory.CreateDirectory(Path.Combine(partial, "Data")).FullName;
        var maps = Directory.CreateDirectory(Path.Combine(partial, "Maps")).FullName;
        var available = new HashSet<string>(source.GameFiles(), StringComparer.OrdinalIgnoreCase);
        var wanted = expected.Data.Keys.Where(n => !IsMusicName(n) && !Dead.Contains(n)).ToArray();
        var missing = wanted.Where(n => !available.Contains(n)).ToArray();
        if (missing.Length > 0)
            throw new InvalidDataException($"This doesn't look like the G-Nome CD: {missing.Length} of its files are missing (for example {missing[0]}). Choose the G-Nome disc itself, or its .cue file.");
        int dataMismatches = 0, done = 0;
        foreach (var name in wanted)
        {
            cancel.ThrowIfCancellationRequested();
            progress?.Report(new($"Copying game files from {source.Describe}… {name}", 0.6 * done++ / wanted.Length));
            string hash;
            using (var output = new FileStream(Path.Combine(data, name), FileMode.Create, FileAccess.Write))
            using (var hashing = new HashingStream(output))
            {
                source.CopyGameFile(name, hashing);
                hash = hashing.Hex();
            }
            if (hash == expected.Data[name]) continue;
            if (expected.Modules.ContainsKey(name))
                throw new InvalidDataException($"Your disc's {name} is a different version from the one this build of G-Nome was made from, so it can't run it. This build needs the original 1997 US English CD.");
            dataMismatches++;
        }
        int tracks = 0, musicMismatches = 0;
        var audio = source.AudioTracks();
        foreach (var (key, track) in expected.Music.OrderBy(m => m.Key, StringComparer.Ordinal))
        {
            var number = int.Parse(key);
            if (!audio.Contains(number)) continue;
            cancel.ThrowIfCancellationRequested();
            progress?.Report(new($"Extracting the CD music… track {number} of {expected.Music.Count + 1}", 0.6 + 0.35 * tracks / expected.Music.Count));
            var path = Path.Combine(data, $"TRACK{number:00}.WAV");
            using (var output = new FileStream(path, FileMode.Create, FileAccess.ReadWrite))
            {
                output.Write(new byte[44]);
                string hash;
                using (var hashing = new HashingStream(output, leaveOpen: true))
                {
                    source.CopyAudio(number, hashing);
                    hash = hashing.Hex();
                }
                WriteWaveHeader(output, output.Length - 44);
                if (hash != track.Sha256) musicMismatches++;
            }
            tracks++;
        }
        try   /* the installer's key art, for the launcher (DiscLibrary); optional */
        {
            var extras = Directory.CreateDirectory(Path.Combine(partial, "Extras")).FullName;
            using var art = new FileStream(Path.Combine(extras, DiscLibrary.KeyArt), FileMode.Create, FileAccess.Write);
            if (!source.TryCopyRootFile(DiscLibrary.KeyArt, art)) { art.Dispose(); File.Delete(Path.Combine(extras, DiscLibrary.KeyArt)); }
        }
        catch (IOException) { }
        progress?.Report(new("Preparing the game modules…", 0.96));
        foreach (var (name, module) in expected.Modules)
        {
            var rebased = Rebase(File.ReadAllBytes(Path.Combine(data, name)), Convert.ToUInt32(module.Base, 16));
            if (Convert.ToHexString(SHA256.HashData(rebased)).ToLowerInvariant() != module.Sha256)
                throw new InvalidDataException($"{name} could not be prepared for this build (its rebased copy does not match). Please report this with Tools > Make a bug report.");
            File.WriteAllBytes(Path.Combine(maps, name), rebased);
        }
        File.Copy(shims, Path.Combine(maps, "host-shims.dll"), true);
        var stamp = new Stamp(expected.Id, source.Describe, tracks, musicMismatches, dataMismatches, DateTime.UtcNow);
        File.WriteAllText(Path.Combine(partial, "setup.json"), JsonSerializer.Serialize(stamp, Json));
        /* The manual scans the player added (Tools > Add the manual scans) are not on the disc: keep them. */
        if (Directory.Exists(DiscLibrary.ScansFolder)) DiscLibrary.Copy(DiscLibrary.ScansFolder, Path.Combine(partial, "Scans"));
        if (Directory.Exists(GameRoot)) Directory.Delete(GameRoot, true);
        Directory.Move(partial, GameRoot);
        progress?.Report(new("Setup finished.", 1));
        return stamp;
    }

    /// <summary>The Mplayer.com client (closed 2001). Never installed: the game's menu no longer offers it either (native/main.c).</summary>
    internal static readonly HashSet<string> Dead = new(StringComparer.OrdinalIgnoreCase) { "MPN.DLL", "MPLAYNOW.EXE", "MPLAYNOW.INI" };

    internal static bool IsMusicName(string name) => name.StartsWith("TRACK", StringComparison.OrdinalIgnoreCase) && name.EndsWith(".WAV", StringComparison.OrdinalIgnoreCase) && name.Length == 11;

    private static void WriteWaveHeader(FileStream file, long pcm)
    {
        Span<byte> h = stackalloc byte[44];
        Encoding.ASCII.GetBytes("RIFF").CopyTo(h);
        BinaryPrimitives.WriteUInt32LittleEndian(h[4..], (uint)(36 + pcm));
        Encoding.ASCII.GetBytes("WAVEfmt ").CopyTo(h[8..]);
        BinaryPrimitives.WriteUInt32LittleEndian(h[16..], 16);
        BinaryPrimitives.WriteUInt16LittleEndian(h[20..], 1);
        BinaryPrimitives.WriteUInt16LittleEndian(h[22..], 2);
        BinaryPrimitives.WriteUInt32LittleEndian(h[24..], 44100);
        BinaryPrimitives.WriteUInt32LittleEndian(h[28..], 44100 * 4);
        BinaryPrimitives.WriteUInt16LittleEndian(h[32..], 4);
        BinaryPrimitives.WriteUInt16LittleEndian(h[34..], 16);
        Encoding.ASCII.GetBytes("data").CopyTo(h[36..]);
        BinaryPrimitives.WriteUInt32LittleEndian(h[40..], (uint)pcm);
        file.Position = 0; file.Write(h); file.Position = file.Length;
    }

    /// <summary>pcrecomp tools/pe/rebase.py: apply every HIGHLOW fixup for the new base, set ImageBase, bump TimeDateStamp, clear the bound-import entry.</summary>
    internal static byte[] Rebase(byte[] raw, uint newBase)
    {
        var d = (byte[])raw.Clone();
        int pe = BinaryPrimitives.ReadInt32LittleEndian(d.AsSpan(0x3C));
        int fileHeader = pe + 4, sections = BinaryPrimitives.ReadUInt16LittleEndian(d.AsSpan(fileHeader + 2));
        int optSize = BinaryPrimitives.ReadUInt16LittleEndian(d.AsSpan(fileHeader + 16)), opt = fileHeader + 20;
        uint linked = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(opt + 28)), delta = unchecked(newBase - linked);
        int dirCount = BinaryPrimitives.ReadInt32LittleEndian(d.AsSpan(opt + 92)), dirs = opt + 96, table = opt + optSize;
        int Offset(uint rva)
        {
            for (int i = 0; i < sections; i++)
            {
                int s = table + 40 * i;
                uint vsize = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(s + 8)), va = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(s + 12));
                uint rsize = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(s + 16)), ptr = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(s + 20));
                if (rva >= va && rva < va + Math.Max(vsize, rsize)) return checked((int)(rva - va + ptr));
            }
            return checked((int)rva);   /* in the headers */
        }
        if (delta != 0)
        {
            uint relRva = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(dirs + 40)), relSize = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(dirs + 44));
            if (relSize == 0) throw new InvalidDataException("A game module has no relocations.");
            int at = Offset(relRva), end = at + (int)relSize;
            while (at + 8 <= end)
            {
                uint page = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(at)), size = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(at + 4));
                if (size < 8) break;
                for (int e = at + 8; e < at + size; e += 2)
                {
                    ushort entry = BinaryPrimitives.ReadUInt16LittleEndian(d.AsSpan(e));
                    int type = entry >> 12;
                    if (type == 3)
                    {
                        int o = Offset(page + (uint)(entry & 0xFFF));
                        BinaryPrimitives.WriteUInt32LittleEndian(d.AsSpan(o), unchecked(BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(o)) + delta));
                    }
                    else if (type != 0) throw new InvalidDataException("A game module has an unexpected relocation type.");
                }
                at += (int)size;
            }
            BinaryPrimitives.WriteUInt32LittleEndian(d.AsSpan(opt + 28), newBase);
            BinaryPrimitives.WriteUInt32LittleEndian(d.AsSpan(fileHeader + 4), unchecked(BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(fileHeader + 4)) + 1));
        }
        if (dirCount > 11 && BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(dirs + 88)) != 0) d.AsSpan(dirs + 88, 8).Clear();
        return d;
    }

    /// <summary>Wraps a stream and computes SHA-256 of what is written through it.</summary>
    private sealed class HashingStream(Stream inner, bool leaveOpen = false) : Stream
    {
        private readonly IncrementalHash hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        private string? hex;
        public string Hex() => hex ??= Convert.ToHexString(hash.GetHashAndReset()).ToLowerInvariant();
        public override void Write(byte[] buffer, int offset, int count) { hash.AppendData(buffer, offset, count); inner.Write(buffer, offset, count); }
        public override void Write(ReadOnlySpan<byte> buffer) { hash.AppendData(buffer); inner.Write(buffer); }
        public override bool CanRead => false; public override bool CanSeek => false; public override bool CanWrite => true;
        public override long Length => throw new NotSupportedException(); public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
        public override void Flush() => inner.Flush();
        public override int Read(byte[] buffer, int offset, int count) => throw new NotSupportedException();
        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
        public override void SetLength(long value) => throw new NotSupportedException();
        protected override void Dispose(bool disposing) { if (disposing) { hash.Dispose(); if (!leaveOpen) inner.Dispose(); } base.Dispose(disposing); }
    }
}

/// <summary>Where the game files come from.</summary>
internal interface IDiscSource : IDisposable
{
    string Describe { get; }
    /// <summary>File names in the disc's G-NOME folder.</summary>
    IReadOnlyCollection<string> GameFiles();
    void CopyGameFile(string name, Stream output);
    /// <summary>A file in the disc's root folder, if this source has one by that name.</summary>
    bool TryCopyRootFile(string name, Stream output);
    /// <summary>CD audio track numbers this source can supply.</summary>
    IReadOnlySet<int> AudioTracks();
    /// <summary>The track's 16-bit stereo 44.1 kHz PCM, without its pregap.</summary>
    void CopyAudio(int track, Stream output);
}

/// <summary>A CUE sheet with one BIN for the whole disc, or one file per track (Redump style).</summary>
internal sealed class CueSource : IDiscSource
{
    private sealed record Track(int Number, string File, string Mode, long? Index0, long Index1)
    {
        public bool Audio => Mode == "AUDIO";
        public int SectorSize => Mode.EndsWith("/2048", StringComparison.Ordinal) ? 2048 : 2352;
        public int DataOffset => Mode.StartsWith("MODE2", StringComparison.Ordinal) && SectorSize == 2352 ? 24 : SectorSize == 2352 ? 16 : 0;
    }
    private readonly List<Track> tracks = new();
    private readonly Dictionary<string, FileStream> files = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, (long Lba, long Size)> gameFiles = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, (long Lba, long Size)> rootFiles = new(StringComparer.OrdinalIgnoreCase);
    private readonly Track data;
    public string Describe { get; }

    public CueSource(string cue)
    {
        Describe = Path.GetFileName(cue);
        var folder = Path.GetDirectoryName(Path.GetFullPath(cue))!;
        string? file = null;
        foreach (var raw in File.ReadAllLines(cue))
        {
            var line = raw.Trim();
            if (line.StartsWith("FILE ", StringComparison.OrdinalIgnoreCase))
            {
                var q1 = line.IndexOf('"'); var q2 = line.LastIndexOf('"');
                var name = q1 >= 0 && q2 > q1 ? line[(q1 + 1)..q2] : line.Split(' ', StringSplitOptions.RemoveEmptyEntries)[1];
                file = Path.Combine(folder, name);
                if (!File.Exists(file)) throw new FileNotFoundException($"The .cue file names {name}, which is not in the same folder.");
                if (!files.ContainsKey(file)) files[file] = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16);
            }
            else if (line.StartsWith("TRACK ", StringComparison.OrdinalIgnoreCase) && file is not null)
            {
                var parts = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
                tracks.Add(new(int.Parse(parts[1]), file, parts[2].ToUpperInvariant(), null, -1));
            }
            else if (line.StartsWith("INDEX ", StringComparison.OrdinalIgnoreCase) && tracks.Count > 0)
            {
                var parts = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
                var msf = parts[2].Split(':').Select(int.Parse).ToArray();
                long sector = (msf[0] * 60L + msf[1]) * 75 + msf[2];
                var t = tracks[^1];
                tracks[^1] = int.Parse(parts[1]) == 0 ? t with { Index0 = sector } : int.Parse(parts[1]) == 1 ? t with { Index1 = sector } : t;
            }
        }
        data = tracks.FirstOrDefault(t => !t.Audio && t.Index1 >= 0) ?? throw new InvalidDataException("The .cue file has no data track.");
        ReadDirectory();
    }

    /// <summary>A disc image with no .cue: one data track, 2048- or 2352-byte sectors, and no music.</summary>
    private CueSource(string image, bool single)
    {
        Describe = Path.GetFileName(image);
        var stream = new FileStream(image, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16);
        files[image] = stream;
        var sync = new byte[12]; stream.ReadExactly(sync);
        var raw = sync[0] == 0 && sync[11] == 0 && sync.AsSpan(1, 10).ToArray().All(b => b == 0xFF);
        tracks.Add(new(1, image, raw ? "MODE1/2352" : "MODE1/2048", null, 0));
        data = tracks[0];
        ReadDirectory();
    }

    /// <summary>Whatever the player picked: a folder or drive, a .cue, or an image file (its .cue is used when one sits beside it).</summary>
    internal static IDiscSource Open(string path)
    {
        if (Directory.Exists(path)) return new FolderSource(path);
        if (path.EndsWith(".cue", StringComparison.OrdinalIgnoreCase)) return new CueSource(path);
        var cue = Directory.EnumerateFiles(Path.GetDirectoryName(Path.GetFullPath(path))!, "*.cue")
            .FirstOrDefault(c => File.ReadAllText(c).Contains(Path.GetFileName(path), StringComparison.OrdinalIgnoreCase));
        return cue is not null ? new CueSource(cue) : new CueSource(path, true);
    }

    private byte[] Sector(long lba)
    {
        var stream = files[data.File];
        var buffer = new byte[data.SectorSize];
        stream.Position = (data.Index1 + lba) * data.SectorSize;
        if (stream.Read(buffer, 0, buffer.Length) != buffer.Length) throw new InvalidDataException("The disc image ends early. It may be incomplete.");
        return buffer.AsSpan(data.DataOffset, 2048).ToArray();
    }

    private void ReadDirectory()
    {
        var pvd = Sector(16);
        if (pvd[0] != 1 || Encoding.ASCII.GetString(pvd, 1, 5) != "CD001") throw new InvalidDataException("The disc image has no readable file system.");
        var (rootLba, rootSize) = (BinaryPrimitives.ReadUInt32LittleEndian(pvd.AsSpan(156 + 2)), BinaryPrimitives.ReadUInt32LittleEndian(pvd.AsSpan(156 + 10)));
        var root = Entries(rootLba, rootSize).ToList();
        foreach (var e in root.Where(e => !e.Directory)) rootFiles[e.Name] = (e.Lba, e.Size);
        var game = root.FirstOrDefault(e => e.Directory && e.Name.Equals("G-NOME", StringComparison.OrdinalIgnoreCase));
        if (game.Name is null) throw new InvalidDataException("This disc has no G-NOME folder, so it isn't the G-Nome CD.");
        foreach (var e in Entries(game.Lba, game.Size).Where(e => !e.Directory)) gameFiles[e.Name] = (e.Lba, e.Size);
    }

    private IEnumerable<(string Name, long Lba, long Size, bool Directory)> Entries(long lba, long size)
    {
        for (long s = 0; s * 2048 < size; s++)
        {
            var sector = Sector(lba + s);
            for (int at = 0; at < 2048 && sector[at] > 0;)
            {
                int length = sector[at], nameLength = sector[at + 32];
                var name = Encoding.ASCII.GetString(sector, at + 33, nameLength);
                if (nameLength > 1 || (name != "\0" && name != "\u0001"))
                {
                    var semi = name.IndexOf(';'); if (semi >= 0) name = name[..semi];
                    yield return (name.TrimEnd('.'), BinaryPrimitives.ReadUInt32LittleEndian(sector.AsSpan(at + 2)), BinaryPrimitives.ReadUInt32LittleEndian(sector.AsSpan(at + 10)), (sector[at + 25] & 2) != 0);
                }
                at += length;
            }
        }
    }

    public IReadOnlyCollection<string> GameFiles() => gameFiles.Keys;

    public bool TryCopyRootFile(string name, Stream output)
    {
        if (!rootFiles.TryGetValue(name, out var file)) return false;
        Copy(file.Lba, file.Size, output);
        return true;
    }

    public void CopyGameFile(string name, Stream output) { var (lba, size) = gameFiles[name]; Copy(lba, size, output); }

    private void Copy(long lba, long size, Stream output)
    {
        for (long left = size, s = lba; left > 0; s++)
        {
            var chunk = (int)Math.Min(2048, left);
            output.Write(Sector(s), 0, chunk);
            left -= chunk;
        }
    }

    public IReadOnlySet<int> AudioTracks() => tracks.Where(t => t.Audio && t.Index1 >= 0).Select(t => t.Number).ToHashSet();

    public void CopyAudio(int number, Stream output)
    {
        var i = tracks.FindIndex(t => t.Number == number);
        var t = tracks[i];
        var stream = files[t.File];
        long end = i + 1 < tracks.Count && tracks[i + 1].File == t.File ? tracks[i + 1].Index0 ?? tracks[i + 1].Index1 : stream.Length / 2352;
        stream.Position = t.Index1 * 2352;
        var buffer = new byte[2352 * 64];
        for (long left = (end - t.Index1) * 2352; left > 0;)
        {
            int got = stream.Read(buffer, 0, (int)Math.Min(buffer.Length, left));
            if (got <= 0) throw new InvalidDataException("An audio track ends early. The disc image may be incomplete.");
            output.Write(buffer, 0, got); left -= got;
        }
    }

    public void Dispose() { foreach (var f in files.Values) f.Dispose(); }
}

/// <summary>A drive (the real CD, or a mounted image) or a folder with the disc's G-NOME folder in it. CD music comes from the drive's
/// audio tracks when it is a real CD, or from TRACKnn.WAV files already in the folder.</summary>
internal sealed class FolderSource : IDiscSource
{
    private readonly string game;
    private readonly string? drive;
    private CdAudio? audio;
    public string Describe { get; }

    public FolderSource(string path)
    {
        path = Path.GetFullPath(path);
        game = File.Exists(Path.Combine(path, "G-NOME", "G-NOME.EXE")) ? Path.Combine(path, "G-NOME")
             : File.Exists(Path.Combine(path, "G-NOME.EXE")) ? path
             : throw new InvalidDataException("That place has no G-NOME folder, so it isn't the G-Nome CD.");
        var root = Path.GetPathRoot(path);
        if (root is { Length: 3 } && new DriveInfo(root).DriveType == DriveType.CDRom) drive = root[..2];
        Describe = drive is null ? path : $"drive {drive}";
    }

    public IReadOnlyCollection<string> GameFiles() => Directory.EnumerateFiles(game).Select(Path.GetFileName).OfType<string>().ToArray();

    public bool TryCopyRootFile(string name, Stream output)
    {
        var parent = Path.GetDirectoryName(game);
        var path = parent is null ? null : Path.Combine(parent, name);
        if (path is null || !File.Exists(path)) return false;
        using var input = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
        input.CopyTo(output);
        return true;
    }

    public void CopyGameFile(string name, Stream output)
    {
        using var input = new FileStream(Path.Combine(game, name), FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16);
        input.CopyTo(output);
    }

    public IReadOnlySet<int> AudioTracks()
    {
        if (drive is not null)
        {
            try { audio ??= new CdAudio(drive); return audio.Tracks.Keys.ToHashSet(); }
            catch (Exception error) when (error is IOException or System.ComponentModel.Win32Exception or UnauthorizedAccessException) { audio = null; }
        }
        return Enumerable.Range(2, 30).Where(n => File.Exists(Path.Combine(game, $"TRACK{n:00}.WAV"))).ToHashSet();
    }

    public void CopyAudio(int track, Stream output)
    {
        if (audio is not null) { audio.Copy(track, output); return; }
        using var input = new FileStream(Path.Combine(game, $"TRACK{track:00}.WAV"), FileMode.Open, FileAccess.Read);
        input.Position = 44;
        input.CopyTo(output);
    }

    public void Dispose() => audio?.Dispose();
}

/// <summary>Raw CD audio from a real drive (IOCTL_CDROM_READ_TOC and IOCTL_CDROM_RAW_READ). A mounted image has no audio tracks.</summary>
internal sealed class CdAudio : IDisposable
{
    private const uint ReadToc = 0x00024000, RawRead = 0x0002403E;
    private readonly SafeFileHandle device;
    /// <summary>Track number → (first sector, sector count), each ending 2 s before the next track, where the pregap starts.</summary>
    public Dictionary<int, (long Start, long Count)> Tracks { get; } = new();

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern SafeFileHandle CreateFile(string name, uint access, uint share, IntPtr security, uint creation, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool DeviceIoControl(SafeFileHandle device, uint code, byte[]? input, int inputSize, byte[] output, int outputSize, out int returned, IntPtr overlapped);

    public CdAudio(string drive)
    {
        device = CreateFile(@"\\.\" + drive, 0x80000000, 3, IntPtr.Zero, 3, 0, IntPtr.Zero);
        if (device.IsInvalid) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        var toc = new byte[804];
        if (!DeviceIoControl(device, ReadToc, null, 0, toc, toc.Length, out _, IntPtr.Zero)) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        int first = toc[2], last = toc[3];
        var starts = new List<(int Number, long Lba, bool Audio)>();
        for (int i = 0; i <= last - first + 1; i++)   /* the extra entry is the lead-out */
        {
            int at = 4 + 8 * i;
            long lba = (toc[at + 5] * 60L + toc[at + 6]) * 75 + toc[at + 7] - 150;
            starts.Add((toc[at + 2], lba, (toc[at + 1] & 0x04) == 0));
        }
        for (int i = 0; i + 1 < starts.Count; i++)
            if (starts[i].Audio)
            {
                long end = starts[i + 1].Lba - (i + 2 < starts.Count ? 150 : 0);
                Tracks[starts[i].Number] = (starts[i].Lba, end - starts[i].Lba);
            }
    }

    public void Copy(int track, Stream output)
    {
        var (start, count) = Tracks[track];
        const int chunk = 20;
        var buffer = new byte[2352 * chunk];
        for (long s = start; s < start + count; s += chunk)
        {
            int n = (int)Math.Min(chunk, start + count - s);
            var info = new byte[16];
            BinaryPrimitives.WriteInt64LittleEndian(info, s * 2048);
            BinaryPrimitives.WriteInt32LittleEndian(info.AsSpan(8), n);
            BinaryPrimitives.WriteInt32LittleEndian(info.AsSpan(12), 2);   /* CDDA */
            if (!DeviceIoControl(device, RawRead, info, info.Length, buffer, 2352 * n, out var got, IntPtr.Zero))
                throw new IOException($"The CD drive could not read music track {track} (error {Marshal.GetLastWin32Error()}). Clean the disc and try again, or use a BIN/CUE dump.");
            output.Write(buffer, 0, got);
        }
    }

    public void Dispose() => device.Dispose();
}
