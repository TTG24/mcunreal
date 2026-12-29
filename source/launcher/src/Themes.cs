// Themes.cs: light and dark. The landscape goes along: light is day, dark is night, and in between the sun sets or rises.
using System.Windows;
using System.Windows.Media;
using Microsoft.Win32;
namespace MCUnrealLauncher;

static class Themes
{
    static readonly (string Name, uint Dark, uint Light)[] All =
    [
        ("Ink", 0xFFFFFFFF, 0xFF16203A), ("Body", 0xFFDCE3F0, 0xFF34415E), ("Quiet", 0xFFC9D2E3, 0xFF55627E), ("LinkInk", 0xFFFFD9A0, 0xFF8F4A00), ("Glass", 0xD9121828, 0xF0FAFCFF), ("Thick", 0xF2121828, 0xF8FAFCFF), ("Sheet", 0xFF121827, 0xFFF5F8FD),
        ("Line", 0x26FFFFFF, 0x260B1636), ("Field", 0x1FFFFFFF, 0x160B1636), ("GroupBack", 0x17FFFFFF, 0x0D0B1636),
    ];
    public static bool Light(Settings s) => s.Theme == "light" || s.Theme != "dark" && Windows();
    static bool Windows() { try { return Registry.GetValue(@"HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize", "AppsUseLightTheme", 0) is 1; } catch (Exception e) when (e is System.IO.IOException or System.Security.SecurityException) { return false; } }
    public static void Fill(ResourceDictionary to, bool light) { foreach (var (name, dark, day) in All) { uint c = light ? day : dark; var b = new SolidColorBrush(Color.FromArgb((byte)(c >> 24), (byte)(c >> 16), (byte)(c >> 8), (byte)c)); b.Freeze(); to[name] = b; } }
    public const string Sun = "M9,4.6 A4.4,4.4 0 1 1 8.99,4.6 M9,0 L9,1.6 M9,16.4 L9,18 M0,9 L1.6,9 M16.4,9 L18,9 M2.6,2.6 L3.8,3.8 M14.2,14.2 L15.4,15.4 M2.6,15.4 L3.8,14.2 M14.2,3.8 L15.4,2.6", Moon = "M15.5,10.6 A7,7 0 1 1 7.4,2.5 A5.6,5.6 0 0 0 15.5,10.6 Z";
}
