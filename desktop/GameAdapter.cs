using System.Text.Json;
using Companion.Launcher.Core;

internal sealed class GameAdapter : JsonGameAdapterBase
{
    internal static string UserRoot => Environment.GetEnvironmentVariable("GNOME_USER_DATA") ??
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "GNomeStatic");
    private static readonly GameDefinition Game = new("g-nome-static", "G-Nome", 
        "Static recompilation with native Direct3D 11 presentation and original game logic.",
        new OptionDefinition[] {
            new("graphics.renderer", "Graphics", "3D renderer", OptionKind.Choice, OptionValue.From("original"),
                "Hardware 3D draws the world on your GPU at full resolution with filtered textures. Preview: mission 1 driving and combat tested; later missions are still being checked.",
                Choices: new[]{new ChoiceItem("original", "Original"),new ChoiceItem("hardware", "Hardware 3D (Preview)")}),
            new("graphics.texture-filter", "Graphics", "Texture filtering", OptionKind.Choice, OptionValue.From("4"),
                "Used by Hardware 3D. Anisotropic filtering keeps ground textures clearer at an angle.",
                Choices: new[]{new ChoiceItem("1", "Nearest"),new ChoiceItem("2", "Bilinear"),new ChoiceItem("3", "Trilinear"),new ChoiceItem("4", "Anisotropic 16x")}),
            new("graphics.msaa", "Graphics", "Edge smoothing", OptionKind.Choice, OptionValue.From("4"),
                "Used by Hardware 3D to smooth polygon edges. Higher settings use more GPU memory.",
                Choices: new[]{new ChoiceItem("1", "Off"),new ChoiceItem("2", "2x MSAA"),new ChoiceItem("4", "4x MSAA"),new ChoiceItem("8", "8x MSAA")}),
            new("graphics.perspective", "Graphics", "Perspective-correct textures", OptionKind.Boolean, OptionValue.From(true),
                "Used by Hardware 3D. Stops textures warping on mechs and terrain at high resolution. Off keeps the original 1997 affine look."),
            new("graphics.terrain-detail", "Graphics", "Terrain detail", OptionKind.Boolean, OptionValue.From(true),
                "Used by Hardware 3D. Adds fine sand grain to nearby ground so it stays crisp instead of blurring. Distant ground is unchanged."),
            new("graphics.texture-packs", "Graphics", "Texture packs", OptionKind.Boolean, OptionValue.From(true),
                "Used by Hardware 3D. Draws replacement textures from %LOCALAPPDATA%\\GNomeStatic\\Textures\\Replace (any folder inside it) instead of the originals. A file named after a texture, like 0605C8DADBE21096_128x128.png, replaces it at any size. The game's lighting still applies. Original renderer is never changed."),
            new("graphics.texture-export", "Graphics", "Export textures", OptionKind.Boolean, OptionValue.From(false),
                "Used by Hardware 3D. Saves every texture you see as a PNG in %LOCALAPPDATA%\\GNomeStatic\\Textures\\Export, named so a copy you edit can go straight into Replace. Transparent pixels are holes. Turn it off when you have what you need."),
            new("graphics.scale", "Graphics", "Output filter", OptionKind.Choice, OptionValue.From("sharp"),
                "GPU presentation filter. This changes the displayed picture, not the simulation speed.",
                Choices: new[]{new ChoiceItem("sharp", "Sharp bilinear"), new ChoiceItem("smooth", "Smooth"),new ChoiceItem("nearest", "Original pixels"),new ChoiceItem("integer", "Integer scale"),new ChoiceItem("crt", "CRT")}),
            new("display.fullscreen", "Display", "Start fullscreen", OptionKind.Boolean, OptionValue.From(false), "F11 switches fullscreen during play."),
            new("input.gamepad", "Controls", "Gamepad", OptionKind.Boolean, OptionValue.From(true),
                "Xbox-style controller. Left stick turns and sets throttle, right stick aims and twists the torso, RT/LT/RB/LB fire weapons 1-4, A is Space, B is Backspace, Start pauses."),
            new("input.gamepad-invert", "Controls", "Invert aim", OptionKind.Boolean, OptionValue.From(false),
                "Pushing the right stick up aims down, like a flight stick."),
            new("diagnostics.recorder", "Diagnostics", "Playtest recorder", OptionKind.Boolean, OptionValue.From(false),
                "Records inputs and memory hashes while you play. Ctrl+Shift+B marks a bug (screenshot and clip), Ctrl+Shift+N adds a note, Ctrl+Shift+M copies a report for the developer. Files go to %LOCALAPPDATA%\\GNomeStatic\\Diagnostics."),
            new("audio.mute", "Audio", "Mute all sound", OptionKind.Boolean, OptionValue.From(false), "Includes music, dialogue and movies."),
            new("audio.music-volume", "Audio", "Music volume", OptionKind.Integer, OptionValue.From(100), "Music level, separate from effects and dialogue.",Minimum:0,Maximum:100),
            new("display.vsync", "Display", "Vertical sync", OptionKind.Boolean, OptionValue.From(true), "Synchronize presentation to the display to reduce tearing."),
        }, Branding: new LauncherTheme("#15191C", "#252C30", "#D9B96E", "#F2F1EB", "#B5BEC2"));

    public GameAdapter() : base(Game, new[]{new ProfileDescriptor("original", "G-Nome (English CD)", "1997-en")},
        Path.Combine(UserRoot, "Companion")) { }

    private sealed record LibraryEntry(string Id, string Title, string Description, string[] Pages);
    private sealed record LibraryIndex(int Format, LibraryEntry[] Documents);

    /// <summary>The scanned manual, reference card and box, listed by library.json in the installation.</summary>
    public override IReadOnlyList<LibraryDocument> ReadLibrary(ProfileDescriptor profile)
    {
        var folder = Path.GetFullPath(GameInstallation.Current.Library);
        var index = Path.Combine(folder, "library.json");
        if (!File.Exists(index)) return Array.Empty<LibraryDocument>();
        var library = JsonSerializer.Deserialize<LibraryIndex>(File.ReadAllText(index), new JsonSerializerOptions { PropertyNameCaseInsensitive = true });
        if (library is null || library.Format != 1) return Array.Empty<LibraryDocument>();
        string Page(string relative)
        {
            var path = Path.GetFullPath(Path.Combine(folder, relative));
            return path.StartsWith(folder + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ? path : "";
        }
        return library.Documents.Select(document => new LibraryDocument(document.Id, document.Title, document.Description,
            document.Pages.Select(Page).Where(path => path.Length > 0).ToList())).ToList();
    }

    public override Readiness CheckReady(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var installation=GameInstallation.Current;
        var ready = File.Exists(Path.Combine(installation.Data,"G-NOME.BIN")) && File.Exists(installation.Runtime) &&
            File.Exists(Path.Combine(installation.Maps,"host-shims.dll")) && Enumerable.Range(2,19).All(n=>File.Exists(Path.Combine(installation.Data,$"TRACK{n:00}.WAV")));
        return new(ready, ready ? "Ready to play." : "The game files are incomplete. Download the complete build again.");
    }

    public override LaunchPlan BuildLaunchPlan(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values, bool resume)
    {
        string Value(string key) => (values.TryGetValue(key, out var v) ? v : Game.Options.Single(o => o.Id == key).DefaultValue).ToString();
        var installation=GameInstallation.Current;
        var args = new List<string>{"--game-dir",installation.Data,"--map-dir",installation.Maps,"--scale",Value("graphics.scale")};
        args.Add(Value("display.fullscreen").Equals("True",StringComparison.OrdinalIgnoreCase)?"--fullscreen":"--windowed");
        args.AddRange(new[]{"--vsync",Value("display.vsync").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"});
        args.AddRange(new[]{"--music-volume",Value("audio.music-volume")});
        return new(installation.Runtime, installation.WorkingDirectory, args,
            new Dictionary<string,string>{
                {"PCRECOMP_MUTE",Value("audio.mute").Equals("True",StringComparison.OrdinalIgnoreCase)||Environment.GetEnvironmentVariable("PCRECOMP_MUTE")=="1"?"1":"0"},
                {"GNOME_GPU3D",Value("graphics.renderer")=="hardware"?"1":"0"},
                {"GNOME_GPU3D_SKIP_SOFTWARE",Value("graphics.renderer")=="hardware"?"1":"0"},
                {"GNOME_GPU_FILTER",Value("graphics.texture-filter")},{"GNOME_GPU_MSAA",Value("graphics.msaa")},
                {"GNOME_GPU_PERSPECTIVE",Value("graphics.perspective").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_GPU_DETAIL",Value("graphics.terrain-detail").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_TEXTURE_PACKS",Value("graphics.texture-packs").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_TEXTURE_DUMP",Value("graphics.texture-export").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_GAMEPAD",Value("input.gamepad").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_DIAG",Value("diagnostics.recorder").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_GAMEPAD_INVERT",Value("input.gamepad-invert").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"}});
    }
}
