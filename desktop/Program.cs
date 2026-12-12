using Companion.Launcher.Windows;
using Companion.Launcher.Core;
using System.Text.Json;

internal static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        try {
            var verify=Array.IndexOf(args,"--verify-install");
            if(verify>=0){var report=JsonSerializer.Serialize(GameInstallation.Verify(),new JsonSerializerOptions{WriteIndented=true});if(verify+1<args.Length)File.WriteAllText(args[verify+1],report);Console.WriteLine(report);return 0;}
            if (!args.Contains("--no-launcher")) return CompanionApplication.Run(new GameAdapter(), args);
            var adapter=new GameAdapter();var profile=adapter.Profiles.Single();
            var plan=adapter.BuildLaunchPlan(profile,adapter.ReadSettings(profile).Values,false);
            using var game=ProcessGameRuntime.Start(plan with {Arguments=plan.Arguments.Concat(args.Where(a=>a!="--no-launcher")).ToArray()});
            game.WaitForExitAsync().GetAwaiter().GetResult();return game.ExitCode;
        }
        catch (Exception ex) {
            Directory.CreateDirectory(GameAdapter.UserRoot);
            File.AppendAllText(Path.Combine(GameAdapter.UserRoot, "desktop-error.log"), ex + Environment.NewLine);
            if (!args.Contains("--test-output")&&!args.Contains("--smoke-test")&&!args.Contains("--verify-install")) MessageBox.Show(ex.Message, "G-Nome could not start");
            return 1;
        }
    }
}
