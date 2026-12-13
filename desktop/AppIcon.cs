/// <summary>The G-Nome icon (assets/gnome.ico, built into GNome.exe as its application icon), for windows to show.</summary>
internal static class AppIcon
{
    private static Icon? icon;
    internal static Icon? Get()
    {
        try { return icon ??= Environment.ProcessPath is string path ? Icon.ExtractAssociatedIcon(path) : null; }
        catch (Exception error) when (error is IOException or ArgumentException) { return null; }
    }
}
