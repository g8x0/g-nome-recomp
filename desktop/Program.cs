using Companion.Launcher.Windows;
using Companion.Launcher.Core;
using System.Text.Json;

internal static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        Portable.Apply();
        try {
            /* An invite link from the web (Invite.cs), before every other option: whatever else such a command line holds is ignored */
            if(args.Length>0&&args[0]==Invite.Flag)return Invite.Open(args.Length==2?args[1]:"");
            /* RecompLauncher's setup step (recomplauncher.json "prepare"): no window, progress lines on stdout */
            if(RecompLauncherPrepare.IsRequested(args))return RecompLauncherPrepare.Run(new RecompLauncherSetup(),args);
            if(ModTests.Run(args) is int modTest)return modTest;   /* tests: Mod browser, Script mods, Map mods (ModTests.cs) */
            var verify=Array.IndexOf(args,"--verify-install");
            if(verify>=0){var report=JsonSerializer.Serialize(GameInstallation.Verify(),new JsonSerializerOptions{WriteIndented=true});if(verify+1<args.Length)File.WriteAllText(args[verify+1],report);Console.WriteLine(report);return 0;}
            var reportTo=Array.IndexOf(args,"--bug-report-to");   /* tests: the report zip without dialogs */
            if(reportTo>=0&&reportTo+1<args.Length){var reporter=new GameAdapter();BugReport.BuildForTest(args[reportTo+1],reporter.ReadSettings(reporter.Profiles.Single()).Values);return 0;}
            var setupFrom=Array.IndexOf(args,"--setup-from");   /* tests: Game setup without the dialog */
            if(setupFrom>=0&&setupFrom+1<args.Length){
                var installation=GameInstallation.Current;
                var expected=DiscSetup.Load(Path.Combine(installation.SetupFolder,"expected.json"));
                using var source=CueSource.Open(args[setupFrom+1]);
                var stamp=DiscSetup.Install(source,expected,Path.Combine(installation.SetupFolder,"host-shims.dll"),new Progress<OperationProgress>(p=>Console.WriteLine(p.Detail)),default);
                Console.WriteLine(JsonSerializer.Serialize(stamp));Console.WriteLine("library: "+DiscLibrary.Ensure());return 0;}
            if(setupFrom>=0)return 2;
            if(args.Contains("--update-test"))return Updater.Test(new Progress<OperationProgress>(p=>Console.WriteLine(p.Detail)));   /* tests: GNOME_UPDATE_FEED, no dialogs */
            if(Array.IndexOf(args,"--online-code-test")>=0){Application.EnableVisualStyles();   /* tests: the code shown is the one the game hosts with, also with a friend's code still in the settings (clipboard left alone) */
                var a=new GameAdapter();var wrong=0;
                foreach(var typed in new[]{"","FRNDXX"}){var values=new Dictionary<string,JsonElement>(a.ReadSettings(a.Profiles.Single()).Values){["multiplayer.online"]=OptionValue.From("host"),["multiplayer.online-code"]=OptionValue.From(typed)};
                    var shown=Online.ShowCode(null,typed,test:true);var hosted=a.BuildLaunchPlan(a.Profiles.Single(),values,false).Environment!["GNOME_ONLINE"];
                    if(hosted!="host:"+shown)wrong++;Console.WriteLine($"{(hosted=="host:"+shown?"ok  ":"FAIL")} code setting \"{typed}\": shown {shown}, game started with GNOME_ONLINE={hosted}");}
                Console.WriteLine(wrong==0?"online code dialog: ok":"online code dialog: wrong code");return wrong==0?0:1;}
            if(args.Contains("--invite-test"))return Invite.Test();   /* tests */
            if(args.Contains("--invite-link-test")){Application.EnableVisualStyles();var a=new GameAdapter();Invite.ShowLink(null,a.ReadSettings(a.Profiles.Single()).Values,test:true);return 0;}   /* tests: the Copy invite link dialog, clipboard left alone */
            if(Array.IndexOf(args,"--lobby-test")>=0){   /* tests: the public list and a join's code from GNOME_ONLINE_RELAY, no game started */
                var games=Lobby.ListAsync().GetAwaiter().GetResult();Console.WriteLine($"games: {games.Count} (this launcher v{Lobby.MyVersion})");
                foreach(var g in games){Console.WriteLine($"  {g.Name} | {g.Map} | {Lobby.ModeName(g.Mode)} | {g.Players}/{g.Max} | {g.State} | v{g.Version}{(g.Version==Lobby.MyVersion?"":" (other version: Join blocked)")} | password {g.Password}");
                    var pw=Environment.GetEnvironmentVariable("GNOME_LOBBY_TEST_PASSWORD")??"";
                    try{var code=Lobby.CodeAsync(g,g.Password?pw:"").GetAwaiter().GetResult();var env=Lobby.Plan(new GameAdapter().ReadSettings(new GameAdapter().Profiles.Single()).Values,code).Environment!;Console.WriteLine($"    code: {code}; the game would start with GNOME_ONLINE={env["GNOME_ONLINE"]} GNOME_LIST={env["GNOME_LIST"]}");}catch(HttpRequestException e){Console.WriteLine("    join refused: "+e.Message);}}
                return 0;}
            var lobbyUi=Array.IndexOf(args,"--lobby-ui-test");   /* tests: the Browse public games dialog, saved as a PNG after its first refresh */
            if(lobbyUi>=0&&lobbyUi+1<args.Length){Application.EnableVisualStyles();var a=new GameAdapter();Lobby.ShowAsync(null,a.ReadSettings(a.Profiles.Single()).Values,args[lobbyUi+1]).GetAwaiter().GetResult();return 0;}
            if(Array.IndexOf(args,"--host-info")>=0){Console.WriteLine("lan: "+string.Join(", ",Hosting.LanAddresses()));Console.WriteLine("firewall 47700: "+Firewall.Allowed(47700));return 0;}   /* tests */
            var firewall=Array.IndexOf(args,"--firewall");   /* elevated by Tools > Allow multiplayer through Windows Firewall */
            if(firewall>=0&&firewall+1<args.Length)return Firewall.Apply(int.TryParse(args[firewall+1],out var fwPort)?fwPort:0);
            var fetchArt=Array.IndexOf(args,"--fetch-art");   /* tests: the key art from a disc without dialogs */
            if(fetchArt>=0&&fetchArt+1<args.Length){var failed=FirstRun.FetchArt(args[fetchArt+1]);Console.WriteLine(failed??"key art: "+DiscLibrary.Ensure());return failed is null?0:3;}
            var scans=Array.IndexOf(args,"--add-scans");   /* tests: the Add the manual scans tool without dialogs */
            if(scans>=0&&scans+1<args.Length){Console.WriteLine("pages: "+DiscLibrary.ImportScans(args[scans+1],null));return 0;}
            if (!args.Contains("--no-launcher")) {
                /* The welcome notice and disc setup open windows, which must not happen in the launcher's process before it starts
                   (WinForms refuses SetCompatibleTextRenderingDefault after any window): run them as a quick step of their own. */
                if (args.Contains("--first-run")) { Application.SetHighDpiMode(HighDpiMode.PerMonitorV2); Application.EnableVisualStyles(); ReleaseInfo.ShowOnce(); FirstRun.SetUpIfNeeded(); FirstRun.ArtIfMissing(null, false); return 0; }
                if (args.Length == 0) Invite.Register();
                Updater.CleanUp();   /* first: the welcome notice and disc setup below wait for the player */
                if (args.Length == 0 && (ReleaseInfo.NoticeDue() || FirstRun.Needed() || FirstRun.ArtMissing()) && Environment.ProcessPath is string self)
                    System.Diagnostics.Process.Start(self, "--first-run")?.WaitForExit();
                if (args.Length == 0) Updater.OfferAtStart();
                /* The launcher's windows don't set an icon: give each one G-Nome's as it appears. */
                Application.Idle += (_, _) => { if (AppIcon.Get() is Icon icon) foreach (Form form in Application.OpenForms) if (form.Icon != icon) form.Icon = icon; };
                return CompanionApplication.Run(new GameAdapter(), args); }
            /* --no-launcher: Play in RecompLauncher (recomplauncher.json "start"), straight into the game with the saved settings */
            if(!RecompLauncherSetup.Ready()){Console.Error.WriteLine("G-Nome is not set up yet: its files have not been copied from your CD.");return RecompLauncherSetup.NotSetUp;}
            Invite.Register();
            var adapter=new GameAdapter();var profile=adapter.Profiles.Single();
            var plan=adapter.BuildLaunchPlan(profile,adapter.ReadSettings(profile).Values,false);
            var arguments=plan.Arguments.Concat(args.Where(a=>a!="--no-launcher")).ToList();
            if(Environment.GetEnvironmentVariable("RECOMPLAUNCHER_MODE")=="bigpicture")arguments=arguments.Select(a=>a=="--windowed"?"--fullscreen":a).ToList();   /* Big Picture: full screen */
            using var game=ProcessGameRuntime.Start(plan with {Arguments=arguments});
            game.WaitForExitAsync().GetAwaiter().GetResult();return game.ExitCode;
        }
        catch (Exception ex) {
            Directory.CreateDirectory(GameAdapter.UserRoot);
            File.AppendAllText(Path.Combine(GameAdapter.UserRoot, "desktop-error.log"), ex + Environment.NewLine);
            if (!args.Contains("--test-output")&&!args.Contains("--smoke-test")&&!args.Contains("--verify-install")&&!args.Contains("--setup-from")&&!args.Contains("--bug-report-to")&&!args.Contains("--add-scans")&&!args.Contains("--update-test")&&!args.Contains("--lobby-test")&&!args.Contains("--no-launcher")) MessageBox.Show(ex.Message, "G-Nome could not start");
            return 1;
        }
    }
}
