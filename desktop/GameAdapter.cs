using System.Text.Json;
using Companion.Launcher.Core;

internal sealed class GameAdapter : JsonGameAdapterBase, IGameTools, IGameDiagnostics, IGameVersion
{
    /// <summary>Shown at all times in the launcher (sidebar and title bar), updated or not.</summary>
    public string DisplayVersion => "v" + ReleaseInfo.Version;
    internal static string UserRoot => Environment.GetEnvironmentVariable("GNOME_USER_DATA") ??
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "GNomeStatic");
    private static readonly GameDefinition Game = new("g-nome-static", "G-Nome", 
        "Beta. The original 1997 game, natively recompiled for modern Windows. Something broken? Tools > Make a bug report.",
        new OptionDefinition[] {
            new("graphics.renderer", "Graphics", "3D renderer", OptionKind.Choice, OptionValue.From("original"),
                "Hardware 3D draws the world on your GPU at full resolution with filtered textures and smooth edges. Preview: every mission starts and plays, but it has had less testing than Original. If something looks wrong, try Original and report it.",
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
            new("graphics.shadows", "Graphics", "Sun shadows (Preview)", OptionKind.Boolean, OptionValue.From(false),
                "Hardware 3D only. Buildings, HAWCs, trees and ridges cast soft shadows from the sun on the ground. Uses more graphics card power."),
            new("graphics.hard-shadows", "Graphics", "The game's own shadows", OptionKind.Boolean, OptionValue.From(true),
                "Hardware 3D only. The black shadow shapes the 1997 game draws under HAWCs, vehicles and buildings. Turn them off with Sun shadows on to keep only the soft sun shadows."),
            new("graphics.glow", "Graphics", "Glow (Preview)", OptionKind.Boolean, OptionValue.From(false),
                "Hardware 3D only. Fire, shots, explosions and lights glow softly. The cockpit and HUD never glow."),
            new("graphics.fog", "Graphics", "Smooth fog (Preview)", OptionKind.Boolean, OptionValue.From(false),
                "Hardware 3D only. The game's own distance fog, worked out per pixel instead of per polygon, so it fades evenly. Same colour and distance as the 1997 game."),
            new("graphics.ambient-occlusion", "Graphics", "Contact shadows (Preview)", OptionKind.Boolean, OptionValue.From(false),
                "Hardware 3D only. Soft darkening where things meet the ground, so units and buildings sit in the world instead of floating on it."),
            new("graphics.texture-packs", "Mods", "Texture packs", OptionKind.Boolean, OptionValue.From(true),
                "Used by Hardware 3D. Draws replacement textures from Textures\\Replace in the GNome Data folder next to GNome.exe (any folder inside it) instead of the originals. A file named after a texture, like 0605C8DADBE21096_128x128.png, replaces it at any size. The game's lighting still applies. Original renderer is never changed."),
            new("graphics.movie-mods", "Mods", "Movie mods", OptionKind.Boolean, OptionValue.From(true),
                "Plays replacement movies from the Movies folder in GNome Data (Tools > Open the Movies folder) instead of the 1997 videos: for example an upscaled DREAM.mp4 replaces the intro. Any size or frame rate Windows can play. The game's own soundtrack and timing are kept."),
            new("graphics.texture-export", "Mods", "Export textures", OptionKind.Boolean, OptionValue.From(false),
                "Used by Hardware 3D. Saves every texture you see as a PNG in Textures\\Export in the GNome Data folder, named so a copy you edit can go straight into Replace. Transparent pixels are holes. Turn it off when you have what you need."),
            new("mods.model-packs", "Mods", "Model packs", OptionKind.Boolean, OptionValue.From(true),
                "Used by Hardware 3D. Draws replacement 3D models from Models\\Replace in the GNome Data folder instead of the originals: an .obj (with its .mtl and textures) named after a model, like A4C14B6CE2EFC9DE.obj. The game still moves, animates and lights the original; only its look changes. See the modding guide (Tools)."),
            new("mods.model-export", "Mods", "Export models", OptionKind.Boolean, OptionValue.From(false),
                "Used by Hardware 3D. Saves every 3D model you see to Models\\Export as .obj + .mtl + textures, ready for Blender, named so a replacement can go straight into Replace. In a mission, Ctrl+Shift+E saves everything in view as one scene, each part named, to find which model is which. Turn it off when you have what you need."),
            new("mods.art-packs", "Mods", "2D art packs", OptionKind.Boolean, OptionValue.From(true),
                "Either renderer. Draws replacement 2D art from Art\\Replace instead of the originals: menus, buttons, the cockpit, HUD panels and gauges, portraits. Any resolution, with soft edges. A picture wider than the original extends to the sides, so a 16:9 menu or cockpit fills a wide screen in true widescreen (Hardware 3D)."),
            new("mods.map-mods", "Mods", "Map mods", OptionKind.Boolean, OptionValue.From(true),
                "Either renderer. Plays missions with the layouts saved by the map editor (tools/map-editor) in Maps in the GNome Data folder: buildings, units and terrain pieces moved, turned, removed or added. Saving in the editor while a single-player mission runs moves things at once. Off plays every mission exactly as in 1997. In a network game every player needs the same map mods."),
            new("mods.model-mods", "Mods", "Model mods", OptionKind.Boolean, OptionValue.From(true),
                "Either renderer. Loads new 3D shapes, parts and textures for the game's own models from Models\\Mods in the GNome Data folder (any folder inside it), made with tools\\gnome_models.py from a glTF file you edited in Blender. The game treats them as its own: they animate, twist, take damage part by part and show in the LAB. See the modding guide (Tools)."),
            new("mods.script-mods", "Mods", "Script mods (missions and rules)", OptionKind.Boolean, OptionValue.From(true),
                "Either renderer. Runs mission and rule scripts from Mods\\<mod>\\Scripts in GNome Data instead of the game's own (made with tools/gnome_script.py; see the modding guide, Scripts). Off plays every mission exactly as in 1997. In a network game every player needs the same script mods."),
            new("mods.art-export", "Mods", "Export 2D art", OptionKind.Boolean, OptionValue.From(false),
                "Either renderer. Saves every 2D picture you see (menus, cockpit, HUD...) as a PNG in Art\\Export, with a list of where on the screen each was drawn (art.csv). Turn it off when you have what you need."),
            new("graphics.scale", "Graphics", "Output filter", OptionKind.Choice, OptionValue.From("sharp"),
                "GPU presentation filter. This changes the displayed picture, not the simulation speed.",
                Choices: new[]{new ChoiceItem("sharp", "Sharp bilinear"), new ChoiceItem("smooth", "Smooth"),new ChoiceItem("nearest", "Original pixels"),new ChoiceItem("integer", "Integer scale"),new ChoiceItem("crt", "CRT")}),
            new("graphics.view-distance", "Graphics", "Draw distance", OptionKind.Choice, OptionValue.From("100"),
                "Either renderer. How far you can see: the world's haze and the far edge both move out, so distant HAWCs, buildings and hills come into view sooner. Builds on the game's own Detail setting (in its Options menu). Players in a network game can each pick their own.",
                Choices: new[]{new ChoiceItem("100", "Original"),new ChoiceItem("150", "Far (1.5x)"),new ChoiceItem("200", "Very far (2x)"),new ChoiceItem("300", "Maximum (3x)")}),
            new("graphics.full-detail", "Graphics", "Full detail at any distance", OptionKind.Boolean, OptionValue.From(false),
                "Either renderer. Things far away keep their close-up models and keep animating, instead of switching to simpler ones (no more popping as a HAWC walks toward you)."),
            new("display.fullscreen", "Display", "Start fullscreen", OptionKind.Boolean, OptionValue.From(false), "F11 switches fullscreen during play."),
            new("input.mouselook", "Controls", "MechWarrior-style mouse and WASD", OptionKind.Boolean, OptionValue.From(false),
                "Like MechWarrior Online and MechWarrior 5. In a mission the mouse twists the torso and aims, W/S throttle, A/D turn, left and right mouse buttons fire weapons 1 and 2. What W, A and S did before moves to T (auto-tracking), G (auto-pilot) and N (next waypoint). Every other key stays the same. The pointer is held in the game while you play and let go in menus or when you switch windows."),
            new("input.mouse-sensitivity", "Controls", "Mouse sensitivity", OptionKind.Choice, OptionValue.From("10"),
                "How far the torso twists for the same mouse movement.",
                Choices: Enumerable.Range(1, 20).Select(n => new ChoiceItem(n.ToString(), n == 10 ? "10 (default)" : n.ToString())).ToArray()),
            new("input.mouse-invert", "Controls", "Invert mouse aim", OptionKind.Boolean, OptionValue.From(false),
                "Pushing the mouse forward aims down, like a flight stick."),
            new("input.gamepad", "Controls", "Gamepad", OptionKind.Boolean, OptionValue.From(true),
                "Xbox-style controller (Xbox, Elite, and others through Steam Input). Left stick: speed and turning. Right stick: twist the torso and aim the guns, smoothly with how far you push. Every button and trigger can be changed below."),
            new("input.gamepad-invert", "Controls", "Invert aim", OptionKind.Boolean, OptionValue.From(false),
                "Pushing the right stick up aims down, like a flight stick."),
            new("input.gamepad-throttle", "Controls", "Controller throttle", OptionKind.Choice, OptionValue.From("direct"),
                "Direct: the left stick is the speed, like MechWarrior 5 with throttle decay. Push to walk, let go to stop, pull back to reverse.\n\nHold: the left stick moves the throttle and it stays where you leave it, like classic MechWarrior.",
                Choices: new[]{new ChoiceItem("direct", "Direct (default)"),new ChoiceItem("hold", "Hold")}),
            new("input.gamepad-aim", "Controls", "Controller aim speed", OptionKind.Choice, OptionValue.From("10"),
                "How fast the right stick twists the torso and tilts the guns. Small stick movements stay fine either way.",
                Choices: Enumerable.Range(1, 20).Select(n => new ChoiceItem(n.ToString(), n == 10 ? "10 (default)" : n.ToString())).ToArray()),
            new("input.gamepad-deadzone", "Controls", "Stick dead zone", OptionKind.Choice, OptionValue.From("10"),
                "How far a stick moves before it does anything. Raise it if the mech creeps or turns on its own (a worn stick); lower it for a newer controller.",
                Choices: new[] { 4, 6, 8, 10, 12, 15, 20, 25, 30 }.Select(n => new ChoiceItem(n.ToString(), n == 10 ? "10% (default)" : n + "%")).ToArray()),
            new("input.photo-mode", "Controls", "Photo mode and spectator camera", OptionKind.Boolean, OptionValue.From(true),
                "F7 in a mission: photo mode. A single-player game freezes, the cockpit and HUD go away and you fly a free camera: mouse looks, W/S forward and back, A/D sideways, E/Q up and down, Shift 4x faster, Ctrl slower, Z/X zoom. F5 saves a full-resolution PNG to Pictures\\G-Nome. F7 or Esc goes back.\n\nF8 in a network game: spectator camera. Your game and the match go on as normal for everyone else while you watch with a free camera and a big scoreboard. Space follows the next player (the mouse orbits, W/S closer and further), Backspace goes back to the free camera, Tab hides or shows the scoreboard, F5 saves a picture, F8 or Esc goes back to your own view."),
            PadButton("rt", "Right trigger (RT)", "fire1"), PadButton("lt", "Left trigger (LT)", "fire2"),
            PadButton("rb", "Right bumper (RB)", "fire3"), PadButton("lb", "Left bumper (LB)", "fire4"),
            PadButton("a", "A button", "space"), PadButton("b", "B button", "backspace"),
            PadButton("x", "X button", "enter"), PadButton("y", "Y button", "a"),
            PadButton("start", "Start", "pause"), PadButton("back", "Back / View", "esc"),
            PadButton("up", "D-pad up", "f1"), PadButton("right", "D-pad right", "f2"),
            PadButton("down", "D-pad down", "f3"), PadButton("left", "D-pad left", "f4"),
            PadButton("ls", "Left stick click", "none"), PadButton("rs", "Right stick click", "none"),
            new("diagnostics.recorder", "Diagnostics", "Playtest recorder", OptionKind.Boolean, OptionValue.From(false),
                "Records inputs and memory hashes while you play. Ctrl+Shift+B marks a bug (screenshot and clip), Ctrl+Shift+N adds a note, Ctrl+Shift+E copies a report for the developer. Files go to Diagnostics in the GNome Data folder."),
            new("gameplay.smart-ai", "Gameplay", "Smarter AI in multiplayer", OptionKind.Boolean, OptionValue.From(true), "AI players steer around terrain, lead their shots and stay in sync for everyone. The host's setting decides. Off plays the 1997 AI."),
            new("gameplay.smart-allies", "Gameplay", "Smarter campaign partners", OptionKind.Boolean, OptionValue.From(true), "Your AI partners steer around terrain, aim better and follow your path. Enemies are unchanged."),
            new("gameplay.killcam", "Gameplay", "Kill-cam", OptionKind.Choice, OptionValue.From("killer"),
                "When your unit is destroyed, the last 8 seconds are replayed before the game goes on: from behind the unit that killed you, or from a camera circling yours. Space skips it. Single player only for now.",
                Choices: new[]{new ChoiceItem("killer", "Behind the killer"),new ChoiceItem("orbit", "Circle my unit"),new ChoiceItem("off", "Off")}),
            new("gameplay.pilot-health", "Gameplay", "Pilot health on screen", OptionKind.Boolean, OptionValue.From(true),
                "While you are on foot (after ejecting, or in a mission that starts on foot), shows HEALTH and a percentage at the right of the visor. Off hides it, as in 1997."),
            new("audio.mute", "Audio", "Mute all sound", OptionKind.Boolean, OptionValue.From(false), "Includes music, dialogue and movies."),
            new("audio.music-volume", "Audio", "Music volume", OptionKind.Integer, OptionValue.From(100), "Music level, separate from effects and dialogue.",Minimum:0,Maximum:100),
            new("display.vsync", "Display", "Vertical sync", OptionKind.Boolean, OptionValue.From(true), "Synchronize presentation to the display to reduce tearing."),
            new("display.aspect", "Display", "Wide screens", OptionKind.Choice, OptionValue.From("original"),
                "How G-Nome fills a screen wider than 4:3. Original: the 1997 picture with bars at the sides. Stretch: the picture is stretched to fill the screen. True widescreen: you see more of the world at the sides, with the cockpit and HUD in the middle as designed; needs Graphics > 3D renderer > Hardware 3D (with Original it shows bars). Menus stay 4:3 in true widescreen.",
                Choices: new[]{new ChoiceItem("original", "Original 4:3"),new ChoiceItem("stretch", "Stretch to fill"),new ChoiceItem("wide", "True widescreen (Hardware 3D)")}),
            new("display.frame-rate", "Display", "Frame rate", OptionKind.Choice, OptionValue.From("30"),
                "In 1997 G-Nome drew missions at 30 frames a second. Higher draws more often; the game itself runs at the same speed. Network games always use 30. With Vertical sync on, your display's refresh rate is the limit.",
                Choices: new[]{new ChoiceItem("30", "30 (original)"),new ChoiceItem("60", "60"),new ChoiceItem("120", "120")}),
            new("display.blur-borders", "Display", "Blurred borders", OptionKind.Boolean, OptionValue.From(false),
                "Fills the bars beside the 4:3 picture with a soft, darkened blur of the game, so they take on the scene's colours. Works with both 3D renderers; does nothing with Stretch to fill."),
            new("display.background-play", "Display", "Keep playing when you click away", OptionKind.Boolean, OptionValue.From(true),
                "The game keeps running, with sound, when you click another window or monitor. Off: it pauses and goes quiet until you click back, as in 1997."),
            new("saves.folder", "Saves", "Save folder", OptionKind.Text, OptionValue.From(""),
                "Where GAME > SAVE puts your save games. Leave empty for the default: Saves in the GNome Data folder next to GNome.exe. Paste a full path, like D:\\Games\\G-Nome Saves or a OneDrive or Dropbox folder, to keep them somewhere else; the folder is made if needed. Your campaign progress and the save names go with them, so the same folder works on another PC. Saves already in the default folder are copied over the first time, never moved or deleted. Other settings stay in the default place."),
            new("multiplayer.online", "Multiplayer", "Online play", OptionKind.Choice, OptionValue.From("off"),
                "Play with friends anywhere, by code, through G-Nome's free relay: no port forwarding and no VPN, and it works on Starlink and phone internet. Hosting: choose Host, press Play, then Network > Host > Internet TCP/IP; Tools > Online game code shows the code to give out, or turn on List my game publicly below. Joining: choose Join, type the host's code below, press Play, then Network > Join > Internet TCP/IP; or pick a listed game in Tools > Browse public games. Off: home network, or an address below.",
                Choices: new[]{new ChoiceItem("off", "Off (home network or an address)"),new ChoiceItem("host", "Host an online game"),new ChoiceItem("join", "Join an online game")}),
            new("multiplayer.online-code", "Multiplayer", "Online game code", OptionKind.Text, OptionValue.From(""),
                "Joining: the code the host gave you, such as K7Q2MX. Hosting: leave it empty to use your own code (Tools > Online game code shows it)."),
            new("multiplayer.invite-links", "Multiplayer", "Open invite links", OptionKind.Boolean, OptionValue.From(true),
                "When a friend sends you a G-Nome invite link, its Join button opens this copy of G-Nome, which asks before it joins. Off: links do nothing on this PC from the next time the launcher starts. Hosts get their link from Tools > Copy invite link."),
            new("multiplayer.list-public", "Multiplayer", "List my game publicly", OptionKind.Boolean, OptionValue.From(false),
                "When you host an online game, anyone can find it in Tools > Browse public games and join with one click, without asking you for the code. The list shows the name below, the map, the mode, how many are playing, your G-Nome version and whether a password is needed; never your address. Your game is on it only while you host (the lobby and the match)."),
            new("multiplayer.list-name", "Multiplayer", "Public game name", OptionKind.Text, OptionValue.From(""),
                "The name others see in the public list, up to 32 characters. Empty: \"G-Nome game\"."),
            new("multiplayer.list-password", "Multiplayer", "Public game password", OptionKind.Text, OptionValue.From(""),
                "Optional. With a password, players picking your game in the public list must type it before they get your code. Friends who already have your code can still join with it."),
            new("multiplayer.join-address", "Multiplayer", "Join a game at", OptionKind.Text, OptionValue.From(""),
                "Leave empty on a home network: NETWORK > JOIN finds games there by itself. Over the internet, type the host's address here: their Tailscale or ZeroTier address, or their public IP or a host name (such as a No-IP name) if they opened the port. Several can be separated by commas."),
            new("multiplayer.port", "Multiplayer", "Network port", OptionKind.Integer, OptionValue.From(47700),
                "TCP and UDP. Every player must use the same number. Change it only if another program already uses 47700.", Minimum: 1024, Maximum: 65535),
            new("multiplayer.upnp", "Multiplayer", "Open the port on my router when hosting", OptionKind.Boolean, OptionValue.From(false),
                "Asks your router (UPnP) to forward the port to this PC while you host, and closes it again when the game exits. Only needed to host over the internet without a VPN. Many routers have UPnP turned off; then use Tailscale or ZeroTier instead."),
            new("multiplayer.coop-campaign", "Multiplayer", "Co-op campaign (when I host)", OptionKind.Choice, OptionValue.From("0"),
                "Host a story mission for your friends instead of a multiplayer map. Pick the mission here, press Play, then Network > Host and pick any map: the game you host plays this campaign mission, with each friend in their own HAWC beside you. The host decides what the enemies do and when the mission is won or lost. Off hosts the multiplayer maps as usual. Joining needs nothing: the host's choice is used.",
                Choices: new[]{new ChoiceItem("0", "Off (multiplayer maps)"),new ChoiceItem("1", "1-1 Renegade Mercs"),new ChoiceItem("2", "1-2 Drawbridge"),new ChoiceItem("3", "1-3 Convoy"),new ChoiceItem("4", "1-4 LATLON"),new ChoiceItem("5", "1-5 Rescue!"),new ChoiceItem("6", "2-1 Dropship Rendezvous"),new ChoiceItem("7", "2-2 River Race"),new ChoiceItem("8", "2-3 Canyon Maze"),new ChoiceItem("9", "2-4 Egger"),new ChoiceItem("10", "2-5 The Citadel Approach"),new ChoiceItem("11", "2-6 Battle in the Clouds"),new ChoiceItem("12", "3-1 Scorp Crossing"),new ChoiceItem("13", "3-2 CommArray at Ur-Kinsk"),new ChoiceItem("14", "3-3 Raid on Ur-Ulit"),new ChoiceItem("15", "3-4 Ur-Alr"),new ChoiceItem("16", "3-5 Ion-Strike"),new ChoiceItem("17", "4-1 Captured!"),new ChoiceItem("18", "4-2 Scorp Defense"),new ChoiceItem("19", "4-3 War Zone"),new ChoiceItem("20", "4-4 General Delivery"),new ChoiceItem("21", "4-5 Sheridan's Lair"),new ChoiceItem("22", "4-6 Mano-a-Mano")}),
        }, HasSetup: NeedsDisc(), Branding: new LauncherTheme("#15191C", "#252C30", "#D9B96E", "#F2F1EB", "#B5BEC2",
            BackgroundImage: BackgroundPicture(), BackgroundOpacity: 0.14));

    /// <summary>Controller buttons: any button or trigger to any of these (native/gamepad.c reads GNOME_PAD_MAP).
    /// Named by what they do where that is confirmed (fire mounts, throttle, pause, the exit prompt); otherwise by the key.</summary>
    private static ChoiceItem[] PadActions => new ChoiceItem[]   /* a property: the option list above is built first */
    {
        new("fire1", "Fire weapon 1"), new("fire2", "Fire weapon 2"), new("fire3", "Fire weapon 3"), new("fire4", "Fire weapon 4"),
        new("throttle-up", "Throttle up (+)"), new("throttle-down", "Throttle down (-)"),
        new("twist-left", "Twist torso left (,)"), new("twist-right", "Twist torso right (.)"),
        new("space", "Space key"), new("enter", "Enter key"), new("backspace", "Backspace key"), new("a", "A key"),
        new("f1", "F1 key"), new("f2", "F2 key"), new("f3", "F3 key"), new("f4", "F4 key"),
        new("pause", "Pause"), new("esc", "Esc (menus, exit prompt)"), new("none", "Nothing"),
    };
    private static string[] PadControls => new[] { "rt", "lt", "rb", "lb", "a", "b", "x", "y", "start", "back", "up", "right", "down", "left", "ls", "rs" };
    private static OptionDefinition PadButton(string id, string label, string standard) =>
        new("pad." + id, "Controls", label, OptionKind.Choice, OptionValue.From(standard), "What this controller button does in the game.", Choices: PadActions);

    /// <summary>The public download carries no game files: the launcher then shows Game setup, which reads the player's disc.</summary>
    private static bool NeedsDisc()
    {
        try { return GameInstallation.Current.NeedsDisc; }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException) { return false; }
    }

    public override async Task SetupAsync(ProfileDescriptor profile, IProgress<OperationProgress>? progress, CancellationToken cancellationToken)
    {
        var installation = GameInstallation.Current;
        if (!installation.NeedsDisc) throw new NotSupportedException("This build already contains the game.");
        var owner = Form.ActiveForm;
        var choice = DiscPicker.Ask(owner) ?? throw new OperationCanceledException("Setup was cancelled.");
        var expected = DiscSetup.Load(Path.Combine(installation.SetupFolder, "expected.json"));
        var stamp = await Task.Run(() =>
        {
            using var source = CueSource.Open(choice);
            return DiscSetup.Install(source, expected, Path.Combine(installation.SetupFolder, "host-shims.dll"), progress, cancellationToken);
        }, cancellationToken);
        var music = stamp.MusicTracks == 0 ? "\n\nNo CD music was found on that source, so the game will play without its soundtrack. To add it, run setup again with the real CD in a drive or a .cue dump."
            : stamp.MusicTracks < expected.Music.Count ? $"\n\nOnly {stamp.MusicTracks} of {expected.Music.Count} music tracks were found." : "";
        var differences = stamp.DataMismatches > 0 ? $"\n\n{stamp.DataMismatches} data file(s) differ from the disc this build was tested with. The game should still run; mention it if you report a bug." : "";
        MessageBox.Show(owner, "G-Nome is set up and ready to play. You can put the disc away." + music + differences, "Setup finished", MessageBoxButtons.OK, MessageBoxIcon.Information);
    }

    /// <summary>Library/background.jpg (game art, packed by build_bundle.py from .local/assets/library, never committed).
    /// Null when the installation cannot be resolved; the launcher then shows its plain background.</summary>
    private static string? BackgroundPicture()
    {
        try { return Path.Combine(GameInstallation.Current.Library, "background.jpg"); }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException) { return null; }
    }

    public GameAdapter() : base(Game, new[]{new ProfileDescriptor("original", "G-Nome (English CD)", "1997-en")},
        Path.Combine(UserRoot, "Companion")) { }

    public IReadOnlyList<LauncherTool> Tools { get; } = new LauncherTool[]
    {
        new("check-updates", "Check for updates",
            "G-Nome checks GitHub for a newer version each time the launcher opens. This checks now. An update replaces GNome.exe where it is and keeps everything in GNome Data.",
            context => Updater.CheckNowAsync(context.Owner, context.Progress), RequiresCleanDraft: false),
        new("bug-report", "Make a bug report",
            "Packs the logs, crash reports, settings, saves and a short system summary into one zip on your Desktop, ready to attach to a GitHub issue or send to the developer. Your Windows user name is left out. Works while the game is running too, and can then include a snapshot of a frozen game.",
            context => BugReport.MakeAsync(context.Values, context.Owner, context.Progress), RequiresCleanDraft: false),
        new("online-code", "Online game code (hosting)",
            "Shows the code friends type to join your online game, copies it, and can make a new one. Set Multiplayer > Online play to Host, press Play, then Network > Host > Internet TCP/IP.",
            context => { Online.ShowCode(context.Owner as IWin32Window, context.Values.TryGetValue("multiplayer.online-code", out var typed) ? typed.ToString() : ""); return Task.CompletedTask; }, RequiresCleanDraft: false),
        new("invite-link", "Copy invite link (hosting)",
            "Copies a link to paste in Discord or any chat. Friends click it and press Join: G-Nome opens already set to join your game, no code to type. Host now starts G-Nome hosting with that link's code.",
            context => { Invite.ShowLink(context.Owner as IWin32Window, context.Values); return Task.CompletedTask; }, RequiresCleanDraft: false),
        new("browse", "Browse public games",
            "Online games other players listed publicly (Multiplayer > List my game publicly), updated every few seconds. Pick one and press Join: G-Nome starts and joins it through the relay, no code to type. Games from another G-Nome version are shown but can't be joined.",
            context => Lobby.ShowAsync(context.Owner as IWin32Window, context.Values), RequiresCleanDraft: false),
        new("hosting", "What do I tell players? (hosting)",
            "Shows the port and the address players type to join your game, checks Windows Firewall, and copies the address. In the game choose Network > Host > Internet TCP/IP; there is no address box in the game itself.",
            context => Hosting.ShowAsync(context.Owner as IWin32Window, Port(context.Values)), RequiresCleanDraft: false),
        new("firewall", "Allow multiplayer through Windows Firewall",
            "For hosting. Lets other players reach your game on the multiplayer port (TCP and UDP), and keeps working after updates. Asks for administrator permission once. Over the internet the port must also be forwarded on your router, or use a VPN.",
            context =>
            {
                MessageBox.Show(context.Owner as IWin32Window, Firewall.Request(Port(context.Values)), "Windows Firewall", MessageBoxButtons.OK, MessageBoxIcon.Information);
                return Task.CompletedTask;
            }, RequiresCleanDraft: false),
        new("fetch-art", "Get the artwork from your CD",
            "The launcher's background and the Key art page come from your G-Nome CD. Installed before 0.1.2, or missing them? Point to the CD or disc image you installed from: only that picture is copied, nothing is reinstalled.",
            context => { FirstRun.ArtIfMissing(context.Owner as IWin32Window, true); return Task.CompletedTask; }, RequiresCleanDraft: false),
        new("add-scans", "Add the manual scans",
            "Have the scans of the printed manual, reference card and box (the \"G-Nome Manual & Box Scans\" zip)? Pick the zip, or any picture inside its folder, and they appear under Manual & extras. They are copied into GNome Data on this PC only.",
            context => AddScansAsync(context.Owner, context.Progress), RequiresCleanDraft: false),
        new("open-mods", "Open the mods folder",
            "Opens GNome Data, where every mod goes: Textures, Models and Art (each with Export and Replace folders) and Movies. The modding guide explains each.",
            _ => { foreach (var d in new[]{@"Textures\Replace",@"Models\Replace",@"Art\Replace","Movies"}) Directory.CreateDirectory(Path.Combine(UserRoot, d)); System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(UserRoot) { UseShellExecute = true })?.Dispose(); return Task.CompletedTask; },
            RequiresCleanDraft: false),
        new("mod-guide", "Open the modding guide",
            "Start here: a 5-minute first mod, then how to export, edit and replace textures, 3D models, 2D art (including wide-screen menus, cockpits and HUDs), movies and scripts, with Blender settings and troubleshooting. Opens on GitHub.",
            _ => { System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo("https://github.com/rages4calm/g-nome-recomp/blob/main/MODDING.md") { UseShellExecute = true })?.Dispose(); return Task.CompletedTask; },
            RequiresCleanDraft: false, Section: "Mods"),
        new("mod-browser", "Mod browser",
            "Find mods other players shared (maps, scripts, models, textures, art, movies) and install, update or remove each with one click. Every download is checked against its published fingerprint before anything is installed.",
            context => { using var form = new ModBrowserForm(ModBrowser.IndexUrl(null)); form.ShowDialog(context.Owner as IWin32Window); return Task.CompletedTask; }, RequiresCleanDraft: false, Section: "Mods"),
        new("map-editor", "Open the map editor",
            "Change any mission or multiplayer map, or make a new multiplayer map, in your web browser (Edge or Chrome). Nothing to install: the page reads the maps from this G-Nome folder on your PC, and nothing is uploaded.",
            _ => { System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo("https://carl-prewitt.com/gnome-map-editor/") { UseShellExecute = true })?.Dispose(); return Task.CompletedTask; },
            RequiresCleanDraft: false, Section: "Mods"),
        new("script-mods", "Script mods",
            "Lists the script mods in GNome Data\\Mods (mods that change how missions and units behave) and turns each on or off. Install them with the Mod browser, or make your own with tools/gnome_script.py (modding guide, Scripts).",
            context => { using var form = new ScriptModsForm(); form.ShowDialog(context.Owner as IWin32Window); return Task.CompletedTask; }, RequiresCleanDraft: false, Section: "Mods"),
        new("map-mods", "Map mods (restore the game's maps)",
            "The maps you changed or installed, and your new network maps. Turn each on or off, or put a map back exactly as the game ships it with Restore original. The game's own files are never changed.",
            context => { using var form = new MapModsForm(); form.ShowDialog(context.Owner as IWin32Window); return Task.CompletedTask; }, RequiresCleanDraft: false, Section: "Mods"),
        new("map-guide", "How to make maps",
            "The map editor guide: open a map, move and add things, save, play it, restore the original, make a new network map and share it through the Mod browser. Opens on GitHub.",
            _ => { System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(MapModsForm.Guide) { UseShellExecute = true })?.Dispose(); return Task.CompletedTask; },
            RequiresCleanDraft: false, Section: "Mods"),
        new("open-movies", "Open the Movies folder",
            "Replacement movies go here, named after the movie they replace: DREAM (the intro), G-NOME (the title), NEWS, WILKINS and CREDITS, as .mp4, .mkv, .webm, .mov, .avi or .wmv. Turn them on or off in Mods > Movie mods.",
            _ => { var movies = Path.Combine(UserRoot, "Movies"); Directory.CreateDirectory(movies); System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(movies) { UseShellExecute = true })?.Dispose(); return Task.CompletedTask; },
            RequiresCleanDraft: false),
        new("open-logs", "Open the logs folder",
            "Runtime logs (one per game run) and crash reports, in the Logs folder inside GNome Data, next to GNome.exe.",
            _ => { Directory.CreateDirectory(BugReport.LogsFolder); System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(BugReport.LogsFolder) { UseShellExecute = true })?.Dispose(); return Task.CompletedTask; },
            RequiresCleanDraft: false),
        new("report-page", "Open the G-Nome issue page",
            "Report a bug, a crash or a multiplayer test on GitHub.",
            _ => { System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(BugReport.IssuesUrl) { UseShellExecute = true })?.Dispose(); return Task.CompletedTask; },
            RequiresCleanDraft: false),
    };

    private static int Port(IReadOnlyDictionary<string, System.Text.Json.JsonElement> values) =>
        values.TryGetValue("multiplayer.port", out var p) && p.ValueKind == System.Text.Json.JsonValueKind.Number ? p.GetInt32()
        : values.TryGetValue("multiplayer.port", out var s) && int.TryParse(s.ToString(), out var parsed) ? parsed : 47700;

    private static async Task AddScansAsync(object? owner, IProgress<OperationProgress>? progress)
    {
        var window = owner as IWin32Window;
        if (!GameInstallation.Current.NeedsDisc) { MessageBox.Show(window, "This build already has the manual: see Manual & extras.", "Manual scans"); return; }
        if (!File.Exists(Path.Combine(DiscSetup.GameRoot, "setup.json"))) { MessageBox.Show(window, "Set up the game from your CD first (Game setup), then add the scans.", "Manual scans"); return; }
        using var dialog = new OpenFileDialog { Title = "Choose the G-Nome manual scans zip (or any picture in its folder)", Filter = "Manual scans (*.zip;*.png)|*.zip;*.png|All files (*.*)|*.*" };
        if (dialog.ShowDialog(window) != DialogResult.OK) return;
        try
        {
            var pages = await Task.Run(() => DiscLibrary.ImportScans(dialog.FileName, progress));
            MessageBox.Show(window, $"Added {pages} pages. Open Manual & extras to read them.", "Manual scans", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
        catch (Exception error) when (error is InvalidDataException or IOException or UnauthorizedAccessException or OutOfMemoryException)
        {
            MessageBox.Show(window, error.Message, "Manual scans", MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }

    public string? LogDirectory(ProfileDescriptor profile) => BugReport.LogsFolder;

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
        if (installation.NeedsDisc)
        {
            var expected = DiscSetup.Load(Path.Combine(installation.SetupFolder, "expected.json"));
            var stamp = DiscSetup.Installed(expected);
            return stamp is null ? new(false, "One step first: click Game setup on the left and point it at your G-Nome CD.")
                : new(true, stamp.MusicTracks == 0 ? "Ready to play (no CD music: run Game setup again with the CD or a .cue dump to add it)." : "Ready to play.");
        }
        var ready = File.Exists(Path.Combine(installation.Data,"G-NOME.BIN")) && File.Exists(installation.Runtime) &&
            File.Exists(Path.Combine(installation.Maps,"host-shims.dll")) && Enumerable.Range(2,19).All(n=>File.Exists(Path.Combine(installation.Data,$"TRACK{n:00}.WAV")));
        return new(ready, ready ? "Ready to play." : "The game files are incomplete. Download the complete build again.");
    }

    public override LaunchPlan BuildLaunchPlan(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values, bool resume)
    {
        BugReport.Prune();
        string Value(string key) => (values.TryGetValue(key, out var v) ? v : Game.Options.Single(o => o.Id == key).DefaultValue).ToString();
        var installation=GameInstallation.Current;
        var args = new List<string>{"--game-dir",installation.Data,"--map-dir",installation.Maps,"--scale",Value("graphics.scale")};
        args.Add(Value("display.fullscreen").Equals("True",StringComparison.OrdinalIgnoreCase)?"--fullscreen":"--windowed");
        args.AddRange(new[]{"--vsync",Value("display.vsync").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"});
        args.AddRange(new[]{"--music-volume",Value("audio.music-volume")});
        return new(installation.Runtime, installation.WorkingDirectory, args,
            new Dictionary<string,string>{
                /* Never PCRECOMP_MUTE=0: pcrecomp answers it with waveOutSetVolume(NULL,0xFFFFFFFF), which on Vista and later
                   sets G-Nome's volume-mixer level to 100% on every start. Empty = pcrecomp leaves the session alone; the
                   "Mute all sound" option is G-Nome's own (GNOME_MUTE, the session's mute flag, never its level). */
                {"PCRECOMP_MUTE",Environment.GetEnvironmentVariable("PCRECOMP_MUTE")=="1"?"1":""},
                {"GNOME_COOP_MISSION",Value("multiplayer.coop-campaign")},
                {"GNOME_SMART_AI",Value("gameplay.smart-ai").Equals("False",StringComparison.OrdinalIgnoreCase)?"0":"1"},
                {"GNOME_SMART_ALLIES",Value("gameplay.smart-allies").Equals("False",StringComparison.OrdinalIgnoreCase)?"0":"1"},
                {"GNOME_MUTE",Value("audio.mute").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_GPU3D",Value("graphics.renderer")=="hardware"?"1":"0"},
                {"GNOME_SHADOWS",Value("graphics.shadows").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_HARD_SHADOWS",Value("graphics.hard-shadows").Equals("False",StringComparison.OrdinalIgnoreCase)?"0":"1"},
                {"GNOME_GLOW",Value("graphics.glow").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_FOG",Value("graphics.fog").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_SSAO",Value("graphics.ambient-occlusion").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_GPU3D_SKIP_SOFTWARE",Value("graphics.renderer")=="hardware"?"1":"0"},
                {"GNOME_GPU_FILTER",Value("graphics.texture-filter")},{"GNOME_GPU_MSAA",Value("graphics.msaa")},
                {"GNOME_GPU_PERSPECTIVE",Value("graphics.perspective").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_GPU_DETAIL",Value("graphics.terrain-detail").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_TEXTURE_PACKS",Value("graphics.texture-packs").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_TEXTURE_DUMP",Value("graphics.texture-export").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_GAMEPAD",Value("input.gamepad").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_DIAG",Value("diagnostics.recorder").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_MOUSELOOK",Value("input.mouselook").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_MOUSE_SENS",Value("input.mouse-sensitivity")},
                {"GNOME_MOUSE_INVERT",Value("input.mouse-invert").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_GAMEPAD_INVERT",Value("input.gamepad-invert").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_VIEW_DISTANCE",Value("graphics.view-distance")},
                {"GNOME_FULL_DETAIL",Value("graphics.full-detail").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_PAD_THROTTLE",Value("input.gamepad-throttle")},
                {"GNOME_PAD_AIM",Value("input.gamepad-aim")},
                {"GNOME_PAD_DEADZONE",Value("input.gamepad-deadzone")},
                {"GNOME_SAVE_DIR",Value("saves.folder").Trim()},
                {"PCRECOMP_DPLAY_HOST",Value("multiplayer.join-address").Trim()},
                {"GNOME_ONLINE",Online.Mode(Value("multiplayer.online"),Value("multiplayer.online-code"))},
                {"GNOME_ONLINE_RELAY",Online.Relay},
                {"GNOME_LIST",Value("multiplayer.online")=="host"&&Value("multiplayer.list-public").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_LIST_NAME",Value("multiplayer.list-name").Trim()},
                {"GNOME_LIST_PASSWORD",Value("multiplayer.list-password")},
                {"GNOME_VERSION",ReleaseInfo.Version},
                {"PCRECOMP_DPLAY_PORT",Value("multiplayer.port")},
                {"GNOME_PAD_MAP",string.Join(",",PadControls.Select(c=>c+"="+Value("pad."+c)))},
                {"GNOME_ASPECT",Value("display.aspect")=="stretch"?"stretch":"original"},
                {"GNOME_WIDESCREEN",Value("display.aspect")=="wide"?"3":"0"},
                {"GNOME_MODEL_PACKS",Value("mods.model-packs").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_MODEL_EXPORT",Value("mods.model-export").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_MAP_MODS",Value("mods.map-mods").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_MODEL_MODS",Value("mods.model-mods").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_SCRIPT_MODS",Value("mods.script-mods").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_FREECAM",Value("input.photo-mode").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_KILLCAM",Value("gameplay.killcam")=="off"?"0":"1"},
                {"GNOME_PILOT_HEALTH",Value("gameplay.pilot-health").Equals("False",StringComparison.OrdinalIgnoreCase)?"0":"1"},
                {"GNOME_KILLCAM_VIEW",Value("gameplay.killcam")=="orbit"?"orbit":"killer"},
                {"GNOME_ART_PACKS",Value("mods.art-packs").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_ART_EXPORT",Value("mods.art-export").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_MOVIE_MODS",Value("graphics.movie-mods").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_FRAME_MS",Value("display.frame-rate") switch{"60"=>"15","120"=>"7",_=>"0"}},
                {"GNOME_BLUR_BORDERS",Value("display.blur-borders").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_BACKGROUND_PLAY",Value("display.background-play").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"},
                {"GNOME_UPNP",Value("multiplayer.upnp").Equals("True",StringComparison.OrdinalIgnoreCase)?"1":"0"}});
    }
}
