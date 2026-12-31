// Shell.xaml.cs: the one window's content and its few states: sign in, code, getting files, ready, playing, ended.
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
namespace MCUnrealLauncher;

partial class Shell : UserControl
{
    readonly SceneView scene; readonly Settings set; Player who; CancellationTokenSource work; Action main, link, first, second, third; bool filling, playing; string pageUrl; readonly bool still; readonly DispatcherTimer second1 = new() { Interval = TimeSpan.FromSeconds(1) }; DateTime codeEnds;
    Guide guide; public Guide Leading => guide; public string Hint => guide?.Now ?? "none"; TaskCompletionSource<Handed> waiting; int waited; public event Action Minimize, Restore, Close, Front; public Grid Handle => DragBar;

    public Shell(Settings s, bool picture = false)
    {
        set = s; light = Themes.Light(s); InitializeComponent(); Themes.Fill(Resources, light); scene = new SceneView(picture); still = scene.Still; scene.Day(light, true); Sky.Tag = Geometry.Parse(light ? Themes.Moon : Themes.Sun); Sky.ToolTip = light ? "Night" : "Day"; System.Windows.Automation.AutomationProperties.SetName(Sky, light ? "Dark theme" : "Light theme"); Back.Children.Add(scene); VersionText.Text = $"Minecraft Java {Paths.Version}\n{(Paths.Installed && Pack.Have is { } v ? "MCUnreal " + v : "Launcher " + Program.Version)}";
        if (Paths.Test != null || Paths.DryRun) { TestBadge.Visibility = Visibility.Visible; TestText.Text = Paths.Test != null ? $"TEST MODE   stand-in server {Paths.Test[7..]}{(Paths.DryRun ? ", dry run" : "")}" : "DRY RUN   the game will not start"; }
        second1.Tick += (_, _) => { if (waiting != null) { if (++waited == 45) CodeWait.Text = "Is MCUnreal picked beside the Play button there?"; return; } var t = codeEnds - DateTime.UtcNow; CodeLeft.Text = t > TimeSpan.Zero ? $"{(int)t.TotalMinutes}:{t.Seconds:00} left" : ""; };
        PreviewKeyDown += (_, e) => { if (e.Key != Key.Escape) return; if (Panel.Visibility == Visibility.Visible) OnGear(null, null); else if (ReportCard.Visibility == Visibility.Visible) OnReportNo(null, null); else if (Card.Visibility == Visibility.Visible) (CardThird.Visibility == Visibility.Visible ? third : CardSecond.Visibility == Visibility.Visible ? second : null)?.Invoke(); else return; e.Handled = true; };
        FillSettings(); Button("Sign in", null); StatusSay("");
    }
    // ---- day and night
    bool light;
    void OnSky(object s, RoutedEventArgs e) { SetLight(!light, false); set.Theme = light ? "light" : "dark"; if (!Paths.Fresh) set.Save(); }
    public void SetLight(bool on, bool atOnce) { light = on; Themes.Fill(Resources, on); scene.Day(on, atOnce); Sky.Tag = Geometry.Parse(on ? Themes.Moon : Themes.Sun); Sky.ToolTip = on ? "Night" : "Day"; System.Windows.Automation.AutomationProperties.SetName(Sky, on ? "Dark theme" : "Light theme"); if (Card.Visibility == Visibility.Visible) Animate(Dim, OpacityProperty, Shade); }
    double Shade => light ? 0.2 : 0.42;
    public void Run(bool on, bool front) => scene.Run(on && !playing, front);
    public SceneView Scene => scene;

    // ---- small helpers for showing things
    void Animate(DependencyObject o, DependencyProperty p, double to, int ms = 260) { var a = (IAnimatable)o; if (still) { a.BeginAnimation(p, null); o.SetValue(p, to); } else a.BeginAnimation(p, new DoubleAnimation(to, TimeSpan.FromMilliseconds(ms)) { EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut } }); }
    double shown; double partNow = 1;
    void SetFill(double part)
    {
        double w = Math.Clamp(part, 0, 1) * 400; Fill.HorizontalAlignment = HorizontalAlignment.Stretch; var r = new Rect(shown, 0, Math.Max(0, w), 74); Fill.Clip = new RectangleGeometry(r); Words.Clip = null;
        Bar.UpdateLayout(); var at = Words.TranslatePoint(new Point(0, 0), Bar); Words.Clip = new RectangleGeometry(new Rect(r.X - at.X, -20, r.Width, 114)); partNow = part;
    }
    void Button(string words, Action go)
    {
        main = go; Main.Tag = null; Main.IsEnabled = go != null; Main.Cursor = Cursors.Hand; Main.IsHitTestVisible = true; System.Windows.Automation.AutomationProperties.SetName(Main, words); Words.Text = words; WordsLight.Text = ""; Words.FontSize = words.Length > 12 ? 21 : 27; CompositionTarget.Rendering -= Sweep; shown = 0; SetFill(1); Main.Opacity = 1;
    }
    double sweep; void Sweep(object o, EventArgs e) { sweep = (sweep + 0.012) % 1.5; shown = Math.Max(0, sweep * 400 - 130); double end = Math.Min(400, sweep * 400); SetFill(Math.Max(0, end - shown) / 400); }
    void Busy(string words, double part = -1)
    {
        if (words != "") HideNews();
        main = null; Main.Tag = "busy"; Main.IsEnabled = true; Main.IsHitTestVisible = false; Main.Cursor = Cursors.Arrow; Words.FontSize = 19; Words.Text = WordsLight.Text = words; System.Windows.Automation.AutomationProperties.SetName(Main, words);
        CompositionTarget.Rendering -= Sweep; if (part >= 0) { shown = 0; SetFill(part); } else if (still) { shown = 0; SetFill(0); } else { shown = 0; CompositionTarget.Rendering += Sweep; }
    }
    void StatusSay(string text, string linkText = null, Action go = null) { text = text.ReplaceLineEndings(" ").Replace("  ", " "); Status.Text = text; Status.Visibility = text == "" ? Visibility.Collapsed : Visibility.Visible; link = go; StatusLink.Content = linkText; StatusLink.Visibility = go == null ? Visibility.Collapsed : Visibility.Visible; StatusLink.Margin = new Thickness(text == "" ? 0 : 8, 0, 0, 0); }
    void ShowWho(Player p) { who = p; Who.Visibility = p == null ? Visibility.Collapsed : Visibility.Visible; Leave.Visibility = Who.Visibility; if (p == null) return; WhoName.Text = p.Name; WhoNote.Text = p.Over ? "Sign-in has run out" : "Owns Minecraft: Java Edition"; HeadBox.Background = Head(); }
    static Brush Head()
    {
        BitmapSource skin = null; try { var b = new BitmapImage(); b.BeginInit(); b.CacheOption = BitmapCacheOption.OnLoad; b.StreamSource = new MemoryStream(File.ReadAllBytes(Account.SkinFile)); b.EndInit(); skin = b; } catch (Exception e) when (e is IOException or NotSupportedException or UnauthorizedAccessException or System.Runtime.InteropServices.COMException or FileFormatException) { }
        var g = new DrawingGroup(); RenderOptions.SetBitmapScalingMode(g, BitmapScalingMode.NearestNeighbor);
        if (skin != null && skin.PixelWidth >= 64 && skin.PixelWidth % 64 == 0) { int u = skin.PixelWidth / 8; g.Children.Add(new ImageDrawing(new CroppedBitmap(skin, new Int32Rect(u, u, u, u)), new Rect(0, 0, 8, 8))); g.Children.Add(new ImageDrawing(new CroppedBitmap(skin, new Int32Rect(5 * u, u, u, u)), new Rect(0, 0, 8, 8))); }
        else { void R(uint c, double x, double y, double w, double h) => g.Children.Add(new GeometryDrawing(new SolidColorBrush(Color.FromRgb((byte)(c >> 16), (byte)(c >> 8), (byte)c)), null, new RectangleGeometry(new Rect(x, y, w, h)))); R(0xE9B27C, 0, 0, 8, 8); R(0xC9512F, 0, 0, 8, 2); R(0xC9512F, 0, 2, 1, 2); R(0xC9512F, 7, 2, 1, 2); R(0xFFFFFF, 1, 4, 2, 1); R(0x2C6E8F, 2, 4, 1, 1); R(0xFFFFFF, 5, 4, 2, 1); R(0x2C6E8F, 5, 4, 1, 1); R(0xA8623F, 3, 6, 2, 1); }      // our own little face
        return new DrawingBrush(g) { Stretch = Stretch.Fill };
    }
    void ShowCard(string title, string text, string a, Action ga, string b = null, Action gb = null, string c = null, Action gc = null, string kind = "")
    {
        CardTitle.Text = title; CardText.Text = text; CardText.Visibility = text == "" ? Visibility.Collapsed : Visibility.Visible; CodeBox.Visibility = kind is "code" or "wait" or "number" ? Visibility.Visible : Visibility.Collapsed; CodeFrame.Visibility = kind is "code" or "number" ? Visibility.Visible : Visibility.Collapsed; CodeRow.Visibility = kind == "number" ? Visibility.Collapsed : Visibility.Visible; CardLink.Visibility = Visibility.Collapsed; CodeLeft.Visibility = kind == "code" ? Visibility.Visible : Visibility.Collapsed; WaitBar.Visibility = kind == "wait" ? Visibility.Visible : Visibility.Collapsed; Slide(kind == "wait"); AppBox.Visibility = kind == "app" ? Visibility.Visible : Visibility.Collapsed; PlaceBox.Visibility = kind == "place" ? Visibility.Visible : Visibility.Collapsed; Tick.Visibility = kind is "place" or "remove" ? Visibility.Visible : Visibility.Collapsed; TickNote.Visibility = Visibility.Collapsed;
        void One(Button w, string s, Action g) { w.Content = s; w.Visibility = s == null ? Visibility.Collapsed : Visibility.Visible; w.IsEnabled = true; } One(CardFirst, a, ga); CardFirst.Style = (Style)Resources[kind == "wait" ? "Soft" : "Strong"]; One(CardSecond, b, gb); One(CardThird, c, gc); first = ga; second = gb; third = gc;
        bool was = Card.Visibility == Visibility.Visible; Card.Visibility = Visibility.Visible; Action.Visibility = Visibility.Hidden; if (!was) { Card.BeginAnimation(OpacityProperty, null); Card.Opacity = still ? 1 : 0; CardMove.Y = still ? 0 : 18; Animate(Card, OpacityProperty, 1); Animate(CardMove, TranslateTransform.YProperty, 0, 340); }
        Animate(Dim, OpacityProperty, Shade); Animate(TitleScale, ScaleTransform.ScaleXProperty, 0.56); Animate(TitleScale, ScaleTransform.ScaleYProperty, 0.56); Animate(TitleMove, TranslateTransform.YProperty, kind == "app" ? -56 : -30); Under.Visibility = Visibility.Hidden; if (IsKeyboardFocusWithin || !was) Dispatcher.BeginInvoke(DispatcherPriority.Input, () => { if (IsVisible && Window.GetWindow(this)?.IsActive == true) CardFirst.Focus(); });
    }
    void HideCard()
    {
        second1.Stop(); Slide(false); Card.Visibility = Visibility.Collapsed; Action.Visibility = Visibility.Visible; Under.Visibility = Visibility.Visible; Animate(Dim, OpacityProperty, 0); Animate(TitleScale, ScaleTransform.ScaleXProperty, 1); Animate(TitleScale, ScaleTransform.ScaleYProperty, 1); Animate(TitleMove, TranslateTransform.YProperty, 0); if (Window.GetWindow(this)?.IsActive == true) Main.Focus();
    }
    void Slide(bool on)
    {
        if (on && !still) { WaitMove.BeginAnimation(TranslateTransform.XProperty, new DoubleAnimation(-120, 470, TimeSpan.FromSeconds(1.7)) { RepeatBehavior = RepeatBehavior.Forever, EasingFunction = new SineEase { EasingMode = EasingMode.EaseInOut } }); return; }
        WaitMove.BeginAnimation(TranslateTransform.XProperty, null); WaitMove.X = 170;
    }
    void OnMain(object s, RoutedEventArgs e) { if (main == null) return; if (!still) { MainScale.BeginAnimation(ScaleTransform.ScaleXProperty, Press()); MainScale.BeginAnimation(ScaleTransform.ScaleYProperty, Press()); } main(); }
    static DoubleAnimation Press() => new(0.97, 1, TimeSpan.FromMilliseconds(260)) { EasingFunction = new BackEase { Amplitude = 0.6, EasingMode = EasingMode.EaseOut } };
    void OnStatusLink(object s, RoutedEventArgs e) => link?.Invoke(); void OnCardFirst(object s, RoutedEventArgs e) => first?.Invoke(); void OnCardSecond(object s, RoutedEventArgs e) => second?.Invoke(); void OnCardThird(object s, RoutedEventArgs e) => third?.Invoke();
    void OnSmall(object s, RoutedEventArgs e) => Minimize?.Invoke(); void OnShut(object s, RoutedEventArgs e) => Close?.Invoke();
    public void Stop() => work?.Cancel();
    static void Open(string url) { if (Paths.Test != null || !url.StartsWith("https://")) return; try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true })?.Dispose(); } catch (System.ComponentModel.Win32Exception) { } }   // a test opens no browser
    void OnAzure(object s, RoutedEventArgs e) => Open("https://portal.azure.com/#view/Microsoft_AAD_RegisteredApps/ApplicationsListBlade"); void OnReview(object s, RoutedEventArgs e) => Open("https://aka.ms/mce-reviewappid");

    // ---- the way from the start to Play
    async Task Do(Func<CancellationToken, Task> job, Action again)
    {
        work?.Cancel(); var mine = work = new CancellationTokenSource();
        try { await job(mine.Token); }
        catch (OperationCanceledException) { }
        catch (Trouble e) { if (mine == work) Say(e, again); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.Net.Http.HttpRequestException or InvalidOperationException or System.ComponentModel.Win32Exception) { if (mine == work) Say(new Trouble("other", "Something went wrong", e.Message), again); }
    }
    void Say(Trouble e, Action again)
    {
        if (e.Kind == "noapp") { NeedApp(null); return; } if (e.Kind == "badapp" && !Account.CodeOnly) { NeedApp(e.Message); return; }
        if (e.Kind == "again") { SignedOut(e.Message); return; }
        void Back() { HideCard(); if (who == null) SignedOut(); else Ready(""); }
        if (e.Kind is "notapproved" or "badapp") { ShowCard(e.Title, e.Message, "Use the Minecraft Launcher", ByLauncher, e.Link == null ? null : e.LinkText, () => Open(e.Link), "Back", Back); return; }      // until the app id is good, the other way still works
        if (e.Kind == "over") { ShowCard(e.Title, e.Message, "Sign in", SignIn, "Back", Back); return; }
        if (e.Kind == "engine") { ShowCard(e.Title, e.Message, "Choose the folder", () => { var d = new Microsoft.Win32.OpenFolderDialog { Title = "Choose the folder UE_5.9" }; if (d.ShowDialog() == true) { if (Game.TakeEngine(set, d.FolderName)) { HideCard(); Ready(""); } else CardText.Text = "That folder has no Engine\\Binaries\\Win64\\UnrealEditor.exe in it. Choose the folder UE_5.9."; } }, "Back", Back); return; }
        if (e.Link != null) ShowCard(e.Title, e.Message, e.LinkText, () => Open(e.Link), "Try again", () => { HideCard(); again(); }, "Back", Back); else ShowCard(e.Title, e.Message, "Try again", () => { HideCard(); again(); }, "Back", Back);
    }
    public void Begin()
    {
        if (Paths.Fresh) { InstallPage(); return; } if (Program.Removing) { RemovePage(); return; }
        Busy("Signing in"); StatusSay("");
        _ = Do(async stop => { var p = await Account.Resume(stop); if (p == null) SignedOut(); else await Signed(p, stop); }, Begin);
    }
    // ---- the downloaded program: where should MCUnreal go
    void InstallPage()
    {
        ShowWho(null); Button("Install", null); StatusSay(""); Gear.Visibility = Visibility.Collapsed; Tick.Content = "Put MCUnreal on the desktop"; Tick.IsChecked = true;
        ShowCard("Install MCUnreal", "Choose a folder, sign in through the Minecraft Launcher, and the rest is downloaded. You need an account that owns Minecraft: Java Edition.", "Install", DoInstall, "Not now", () => Close?.Invoke(), null, null, "place"); PlaceField.Text = Home.Default; OnPlace(null, null); PlaceField.CaretIndex = PlaceField.Text.Length;
    }
    void OnPlace(object s, TextChangedEventArgs e)
    {
        if (CardFirst == null || PlaceBox.Visibility != Visibility.Visible) return; string t = PlaceField.Text.Trim().Trim('"'), dir = null; try { if (Path.IsPathFullyQualified(t)) dir = Home.Fit(t); } catch (Exception x) when (x is ArgumentException or NotSupportedException or IOException) { }
        var (no, note) = dir == null ? ("Write a whole path, such as D:\\Games\\MCUnreal", "") : Home.Judge(dir); CardFirst.IsEnabled = no == null; bool there = no == null && File.Exists(Path.Combine(dir, Paths.Mark)); CardFirst.Content = there ? "Renew" : "Install"; PlaceNote.Text = no ?? (there ? "MCUnreal is here already. Its launcher is renewed, your worlds stay." : dir != t.TrimEnd('\\') ? $"It goes into {dir}. {note}" : note);
    }
    void OnChoose(object s, RoutedEventArgs e)
    {
        if (Program.Hidden) return; var d = new Microsoft.Win32.OpenFolderDialog { Title = "Choose the folder for MCUnreal" }; var up = PlaceField.Text; while (!string.IsNullOrEmpty(up) && !Directory.Exists(up)) up = Path.GetDirectoryName(up); if (!string.IsNullOrEmpty(up)) d.InitialDirectory = up; if (d.ShowDialog() == true) PlaceField.Text = Home.Fit(d.FolderName);
    }
    void DoInstall()
    {
        var dir = Home.Fit(PlaceField.Text.Trim().Trim('"')); bool desk = Tick.IsChecked == true; HideCard(); Busy("Installing");
        _ = Do(async stop => { var exe = await Sta(() => Home.Install(dir, desk)); if (Paths.Test == null) Process.Start(new ProcessStartInfo(exe) { UseShellExecute = true, WorkingDirectory = dir })?.Dispose(); else Console.WriteLine("installed " + exe); await Task.Delay(400, stop); Close?.Invoke(); }, InstallPage);
    }
    static Task<T> Sta<T>(Func<T> job) { var done = new TaskCompletionSource<T>(TaskCreationOptions.RunContinuationsAsynchronously); var t = new System.Threading.Thread(() => { try { done.SetResult(job()); } catch (Exception e) { done.SetException(e); } }) { IsBackground = true }; t.SetApartmentState(System.Threading.ApartmentState.STA); t.Start(); return done.Task; }

    // ---- "Uninstall" in the settings of Windows
    void RemovePage() { ShowWho(null); Button("Remove", null); StatusSay(""); Gear.Visibility = Visibility.Collapsed; AskRemove(Paths.Project, () => Close?.Invoke(), RemovePage); }
    /// Says what goes and what stays before anything is taken away. From the settings, or from "Installed apps" of Windows.
    void AskRemove(string home, Action cancel, Action again)
    {
        saved = Path.Combine(home, "mcunreal", "Saved"); Tick.Content = "Keep my MCUnreal worlds, settings and screenshots"; Tick.IsChecked = true;
        ShowCard("Remove MCUnreal from this PC", $"This removes the game in {home}, its shortcuts and the MCUnreal entry in the Minecraft Launcher.\n\nMinecraft: Java Edition, its worlds and your account are not touched.", "Remove MCUnreal", () =>
        {
            bool keep = Tick.IsChecked == true; HideCard(); Busy("Removing MCUnreal"); _ = Do(async stop =>
            {
                if (Process.GetProcessesByName("MCUnreal").Any(p => { using (p) try { return p.MainModule.FileName.StartsWith(Paths.Project + "\\", StringComparison.OrdinalIgnoreCase); } catch (Exception e) when (e is InvalidOperationException or System.ComponentModel.Win32Exception) { return false; } })) throw new Trouble("open", "MCUnreal is still running", "Close the game first."); var d = MinecraftFolder.Find(set);
                if (MinecraftFolder.Installed(d)) { if (await Task.Run(() => Official.IsRunning, stop)) throw new Trouble("open", "Please close the Minecraft Launcher first", "It writes its list back when it closes, and MCUnreal would be in it again."); await Task.Run(() => MinecraftFolder.Remove(d), stop); }
                await Task.Run(() => Home.Remove(keep), stop); ShowCard("MCUnreal is removed", keep && Directory.Exists(Path.Combine(Paths.Project, "mcunreal", "Saved")) ? $"Your worlds, settings and screenshots are still in {Path.Combine(Paths.Project, "mcunreal", "Saved")}. Delete that folder yourself when you no longer want them." : "Nothing of it is left on this PC. Minecraft: Java Edition was not touched.", "Close", () => Close?.Invoke());
            }, again);
        }, "Cancel", cancel, null, null, "remove"); OnTick(null, null);
    }

    string saved = ""; void OnTick(object s, RoutedEventArgs e) { if (TickNote == null || CardTitle == null) return; bool here = Tick.Visibility == Visibility.Visible && PlaceBox.Visibility != Visibility.Visible; TickNote.Visibility = here ? Visibility.Visible : Visibility.Collapsed; if (here) TickNote.Text = Tick.IsChecked == true ? $"They stay in {saved}" : "They are deleted for good. This cannot be undone."; }

    // ---- a PC without the Minecraft Launcher
    void NeedOfficial()
    {
        ShowWho(null); Button("Play", SignIn); ShowCard("First, the Minecraft Launcher", "MCUnreal signs you in through Mojang's own launcher and takes Minecraft's files from it. It is not on this PC yet. It is free and comes straight from Mojang.", "Install it", GetOfficial, "Open minecraft.net", () => { Open("https://www.minecraft.net/download"); AwaitOfficial("Install the Minecraft Launcher from the page in your browser."); }, "Back", () => { HideCard(); SignedOut(); });
    }
    void GetOfficial()
    {
        HideCard(); Busy("Getting the Minecraft Launcher"); StatusSay(""); void Tell(Step s) => Dispatcher.BeginInvoke(() => { if (main == null && Card.Visibility != Visibility.Visible) Busy(s.Words, s.Part); });
        _ = Do(async stop => { await Task.Run(() => OfficialSetup.Run(Tell, stop), stop); await Waiting("Go through the window of Mojang's installer. MCUnreal goes on by itself when it is done.", stop); }, GetOfficial);
    }
    void AwaitOfficial(string text) => _ = Do(stop => Waiting(text, stop), NeedOfficial);
    async Task Waiting(string text, CancellationToken stop) { WaitCard(text, "Waiting for the Minecraft Launcher"); while (!await Task.Run(() => Official.Installed, stop)) await Task.Delay(1000, stop); await Task.Delay(still ? 100 : 1500, stop); Front?.Invoke(); ByLauncher(); }
    /// The Minecraft Launcher was never used here: it opens, the player signs in there, then it closes for a moment so that MCUnreal can be added to its list.
    async Task<string> FirstTime(CancellationToken stop)
    {
        WaitCard("The Minecraft Launcher opens. Sign in there with the account that owns Minecraft: Java Edition.", "Waiting for you to sign in"); if (!await Task.Run(() => Official.IsRunning, stop)) Official.Open(); var g = guide = set.Help == "off" ? null : new Guide(set.Help == "guide"); long begun = Environment.TickCount64; bool ran = false;
        try { while (true) { await Task.Delay(500, stop); bool runs = await Task.Run(() => Official.IsRunning, stop); ran |= runs; if (g is { SignedIn: true } || !runs && (ran || Environment.TickCount64 - begun > 60_000)) break; if (g == null && waited > 20) CodeWait.Text = "Signed in? Then close the Minecraft Launcher"; } }
        finally { g?.Dispose(); guide = null; }
        CodeWait.Text = "One moment, MCUnreal is being added there"; await Official.CloseAgain(); for (int i = 0; i < 40 && await Task.Run(() => Official.IsRunning, stop); ++i) await Task.Delay(500, stop); await Task.Delay(still ? 100 : 800, stop); return MinecraftFolder.Find(set);
    }
    void NeedApp(string problem)
    {
        if (who == null) SignedOut(); AppField.Text = Account.AppId() ?? ""; AppHint.Text = problem ?? "";
        ShowCard("Sign-in by code", "Without the Minecraft Launcher, MCUnreal needs its own free app id, so that Microsoft and Mojang know who is asking. Only the maker of MCUnreal does this, once for all players.", "Save and sign in", () => { Account.SaveAppId(AppField.Text); HideCard(); ByCode(); }, "Later", () => { HideCard(); }, null, null, "app"); OnAppField(null, null);
    }
    void OnAppField(object s, TextChangedEventArgs e) { if (CardFirst == null || AppBox.Visibility != Visibility.Visible) return; bool ok = Account.IsAppId(AppField.Text.Trim()); CardFirst.IsEnabled = ok; if (s != null) AppHint.Text = ok || AppField.Text == "" ? "" : "It looks like this: 00000000-0000-0000-0000-000000000000"; }
    void SignedOut(string note = "") { ShowWho(null); if (Card.Visibility == Visibility.Visible) HideCard(); Button(Account.CodeOnly ? "Sign in with Microsoft" : "Play", SignIn); StatusSay(note != "" ? note : Account.CodeOnly ? "Use the account that owns Minecraft: Java Edition" : Official.Installed ? "The Minecraft Launcher signs you in. It gets a version called MCUnreal" : "First comes the Minecraft Launcher, it signs you in"); }
    void SignIn() { if (Account.CodeOnly) ByCode(); else ByLauncher(); }
    void ByCode()
    {
        if (Card.Visibility == Visibility.Visible) HideCard(); Busy("Asking Microsoft for a code"); StatusSay("");
        _ = Do(async stop =>
        {
            var d = await Account.Begin(stop); pageUrl = d.Page; codeEnds = d.Ends; CodeText.Text = d.Code; CodeWait.Text = "Waiting for you to sign in"; CodeLeft.Text = "";
            ShowCard("Type this code on Microsoft's page", $"{d.Page[8..]} opens in your browser. Sign in there with the account that owns Minecraft. This launcher never sees your password.", "Open the page", () => Open(pageUrl), "Copy the code", () => { try { Clipboard.SetText(d.Code); CardSecond.Content = "Copied"; } catch (System.Runtime.InteropServices.COMException) { } }, "Cancel", () => { work.Cancel(); SignedOut(); }, "code"); second1.Start(); Open(pageUrl);
            var p = await Account.Finish(d, () => Dispatcher.Invoke(() => { HideCard(); Busy("Checking your Minecraft"); }), stop); await Signed(p, stop);
        }, ByCode);
    }

    void WaitCard(string text, string note)
    {
        waited = 0; CodeWait.Text = note; bool code = Account.AppId() != null; ShowCard("Sign in", text, "Cancel", () => { work?.Cancel(); after = null; if (who == null) SignedOut(); else { HideCard(); Ready(""); } }, code ? "Use a code instead" : null, code ? ByCode : null, null, null, "wait"); second1.Start();
    }
    /// The way mod loaders do it: the Minecraft Launcher starts our version, and that hands name and token over. It is opened only for this and closed again afterwards.
    void ByLauncher()
    {
        if (Card.Visibility == Visibility.Visible) HideCard(); Busy("Opening the Minecraft Launcher"); StatusSay("");
        _ = Do(async stop =>
        {
            if (!await Task.Run(() => Official.Installed, stop)) { NeedOfficial(); return; }
            var dir = MinecraftFolder.Find(set) ?? await FirstTime(stop) ?? throw new Trouble("neverrun", "The Minecraft folder was not found", "Open the Minecraft Launcher once and close it again. If your Minecraft folder lies in another place, choose it in the settings.");
            var got = waiting = new(TaskCreationOptions.RunContinuationsAsynchronously); Handed h; bool open = await Task.Run(() => Official.IsRunning, stop);
            try
            {
                if (open && !await Task.Run(() => MinecraftFolder.UpToDate(dir), stop))                          // it writes its list back when it closes, so ours would be lost
                {
                    WaitCard("Please close the Minecraft Launcher. It then opens again by itself.", "Waiting until it is closed"); while (await Task.Run(() => Official.IsRunning, stop)) await Task.Delay(400, stop); await Task.Delay(1000, stop); open = false;
                }
                if (!open) await Task.Run(() => MinecraftFolder.Install(dir), stop); WaitCard("Press Play once in the Minecraft Launcher. It closes by itself.", "Waiting for the Minecraft Launcher"); Official.Open(); guide = set.Help == "off" ? null : new Guide(set.Help == "guide"); h = await got.Task.WaitAsync(stop);
            }
            finally { guide?.Dispose(); guide = null; if (waiting == got) waiting = null; }
            await Task.Run(OfficialSetup.Sweep); await Arrived(h, stop);
        }, ByLauncher);
    }
    /// The player pressed Play over there: that window goes, this one comes back at once and shows how far it is, until Play lights up.
    async Task Arrived(Handed h, CancellationToken stop)
    {
        if (Card.Visibility == Visibility.Visible) HideCard(); StatusSay(""); Busy("Signing in", 0.08); Front?.Invoke(); _ = Official.CloseAgain(); await Pace(stop); Busy("Checking your Minecraft", 0.35);
        var p = await Account.Accept(h, stop); Setup.KeepJava(h.Java); ShowWho(p); await Pace(stop); await Signed(p, stop);
    }
    Task Pace(CancellationToken stop) => still ? Task.CompletedTask : Task.Delay(550, stop);                    // long enough to be read
    /// A sign-in arrives. False = not now, the game is running.
    public bool Take(Handed h)
    {
        if (playing) return false; if (waiting is { } w) { w.TrySetResult(h); return true; }                   // else the player pressed Play over there without being asked: just as good
        _ = Do(stop => Arrived(h, stop), SignIn); return true;
    }
    async Task Signed(Player p, CancellationToken stop)
    {
        if (Card.Visibility == Visibility.Visible) HideCard(); ShowWho(p); Busy("Checking the game", 0.7); var no = await Task.Run(Setup.Lacking, stop); if (no.Count == 0) { /* straight to Play: a full button that says "Ready" in small letters looked like a broken Play that takes no click */ if (after is { } go) { after = null; Ready(""); go(); return; } Ready(""); return; } await Get(stop);
    }
    void Ready(string note) { Busy("", 0); Button("Play", Play); StatusSay(note); if (note == "") _ = LookForNew(); }
    // ---- a newer MCUnreal: said once, loaded only when the player wants it
    Release newest;
    async Task LookForNew()
    {
        if (!Paths.Installed || who is null) return; newest ??= await Task.Run(() => Pack.Newest(CancellationToken.None)); if (newest != null && !playing && main == (Action)Play && Pack.HalfDone(newest)) { GetAgain(); return; } if (newest == null || !Pack.IsNew(newest) || playing || main != (Action)Play || Status.Text != "") return;
        if (later == newest.Build) StatusSay($"MCUnreal {newest.Name} is out.", "Update", Renew); else ShowNews(newest);
    }
    string later;                                                                       // "Later" was pressed for this version: only the small line until the next start
    void Renew() { HideNews(); StatusSay("Your worlds, servers and settings stay.", "Stop", () => { work.Cancel(); Ready("Stopped"); }); _ = Do(async stop => await Get(stop, newest), () => Ready("")); }
    void OnNews(object s, RoutedEventArgs e) => Renew();
    void OnNewsLater(object s, RoutedEventArgs e) { later = newest?.Build; HideNews(); if (newest != null) StatusSay($"MCUnreal {newest.Name} is out.", "Update", Renew); if (Window.GetWindow(this)?.IsActive == true) Main.Focus(); }
    void ShowNews(Release r)
    {
        NewsTitle.Text = $"MCUnreal {r.Name} is here"; NewsText.Text = r.News.Length > 0 ? string.Join("\n", r.News.Select(t => "\u2022 " + t)) : "A newer version is ready for you."; if (News.Visibility == Visibility.Visible) return; News.Visibility = Visibility.Visible; if (still) return;
        void Loop(IAnimatable o, DependencyProperty p, double a, double b, double seconds, bool back) => o.BeginAnimation(p, new DoubleAnimation(a, b, TimeSpan.FromSeconds(seconds)) { RepeatBehavior = RepeatBehavior.Forever, AutoReverse = back, EasingFunction = new SineEase { EasingMode = EasingMode.EaseInOut } });
        News.Opacity = 0; NewsMove.Y = 26; Animate(News, OpacityProperty, 1, 420); Animate(NewsMove, TranslateTransform.YProperty, 0, 520); Loop(NewsGlow, System.Windows.Media.Effects.DropShadowEffect.OpacityProperty, 0.35, 0.95, 1.3, true); Loop(NewsNod, TranslateTransform.YProperty, -2.5, 2.5, 0.75, true);
        var shine = new DoubleAnimationUsingKeyFrames { Duration = TimeSpan.FromSeconds(4), RepeatBehavior = RepeatBehavior.Forever }; shine.KeyFrames.Add(new DiscreteDoubleKeyFrame(-160, TimeSpan.Zero)); shine.KeyFrames.Add(new LinearDoubleKeyFrame(560, TimeSpan.FromSeconds(1.3))); NewsShine.BeginAnimation(TranslateTransform.XProperty, shine);
    }
    void HideNews()
    {
        News.Visibility = Visibility.Collapsed; News.BeginAnimation(OpacityProperty, null); News.Opacity = 1; NewsMove.BeginAnimation(TranslateTransform.YProperty, null); NewsGlow.BeginAnimation(System.Windows.Media.Effects.DropShadowEffect.OpacityProperty, null); NewsNod.BeginAnimation(TranslateTransform.YProperty, null); NewsShine.BeginAnimation(TranslateTransform.XProperty, null);
    }

    Task Get(CancellationToken stop) => Get(stop, null);
    async Task Get(CancellationToken stop, Release wanted)
    {
        if (who is { Over: true }) throw new Trouble("over", "Please sign in again", "Getting the game's files needs a sign-in that is still good."); if (who == null) throw new Trouble("over", "Please sign in", "Getting the game's files needs an account that owns Minecraft: Java Edition.");
        void Hold(string text) => StatusSay(text, "Pause", () => { work.Cancel(); Button("Go on", GetAgain); StatusSay("Paused. What is already here stays."); });
        void Tell(Step s) => Dispatcher.BeginInvoke(() => { if (!stop.IsCancellationRequested) Busy(s.Words, s.Part); }); bool files = !Paths.Installed;
        if (Paths.Installed)                                                             // first MCUnreal itself, from GitHub
        {
            Busy("Looking for the newest MCUnreal"); bool lost = !Game.HasPackage || !File.Exists(Path.Combine(Paths.Launcher, "setup", "setup.bin")); if (lost || wanted != null)
            {
                Hold("You can close the launcher, it goes on where it stopped."); var r = wanted ?? await Task.Run(() => Pack.Newest(stop), stop) ?? throw new Trouble("network", "GitHub cannot be reached", "MCUnreal's own files come from github.com. Check your internet connection and try again."); await Task.Run(() => Pack.Install(r, Tell, stop), stop); files = r.Files != Pack.HaveFiles; made = r.Files;
                if (await Task.Run(() => Pack.NewLauncher(r, Tell, stop), stop)) after = null;
            }
            files |= (await Task.Run(Setup.Lacking, stop)).Count > 0;
        }
        List<string> gaps = [];
        if (files)
        {
            Hold("You can close the launcher, it goes on where it stopped."); await Task.Run(() => new GameFiles(Tell, MinecraftFolder.Find(set)).Run(stop), stop);
            Hold("All files are from Mojang and checked. This takes about a minute."); gaps = await Task.Run(() => Setup.Build(Tell, stop), stop); Busy("Putting it together"); await Task.Run(Setup.Install, stop); if (gaps.Count == 0 && Paths.Installed && (made ?? Pack.Due) is { } now) Pack.FilesMade(now);
        }
        var no = await Task.Run(Setup.Lacking, stop); if (no.Count == 0) { Ready(wanted != null ? $"MCUnreal {wanted.Name} is ready" : Paths.Installed ? "Everything is ready. Have fun!" : gaps.Count == 0 ? "The files are complete and checked" : ""); return; }
        Button("Check again", GetAgain); StatusSay("");
        throw new Trouble("notinstalled", gaps.Count == 0 ? "The files are ready, but not in the game yet" : "Some files could not be made", gaps.Count == 0 ? $"They are complete in {Path.Combine(Paths.Built, "Content")}. {no[0]}" : string.Join("\n", gaps.Take(4)));
    }
    string made;
    void GetAgain() => _ = Do(Get, GetAgain);
    void OnVerify(object s, RoutedEventArgs e) { OnGear(null, null); if (who == null || playing) return; _ = Do(async stop => { StatusSay("", "Stop", () => { work.Cancel(); Ready(""); }); void Tell(Step t) => Dispatcher.BeginInvoke(() => { if (!stop.IsCancellationRequested) Busy(t.Words, t.Part); }); if (who.Over) throw new Trouble("over", "Please sign in again", "Checking the files needs a sign-in that is still good."); if (Paths.Installed) { Busy("Checking files"); if ((await Task.Run(Setup.Lacking, stop)).Count > 0) await Get(stop); else Ready("All files are there"); return; } var g = new GameFiles(Tell, MinecraftFolder.Find(set)); await Task.Run(() => g.Run(stop), stop); var no = await Task.Run(Setup.Lacking, stop); if (no.Count > 0) { await Get(stop); return; } Ready($"All files are complete{(g.Fetched > 0 ? $", {g.Fetched} were fetched" : "")}"); }, () => OnVerify(null, null)); }

    // ---- playing
    Action after;                                                                       // what the player wanted when the sign-in had run out
    void Play()
    {
        if (who is not { Over: true }) { Start(); return; } ShowWho(who); after = null;
        ShowCard("Your sign-in has run out", "MCUnreal asks Mojang before every start whether your account owns Minecraft: Java Edition. Sign in again to play.", "Sign in", SignIn, null, null, "Back", () => { HideCard(); Ready(""); });
    }
    void Start()
    {
        _ = Do(async stop =>
        {
            Busy("Checking your account"); StatusSay(""); // before every start, not only when the launcher opens
            if (await Account.Resume(stop) is not { Over: false } sure) { who = who == null ? null : who with { RunOut = true }; Ready(""); if (who == null) SignedOut(); else Play(); return; } ShowWho(sure); if (set.Mods != "none") { StatusSay("", "Stop", () => { work.Cancel(); Ready(""); }); void Tell(Step t) => Dispatcher.BeginInvoke(() => { if (!stop.IsCancellationRequested && !playing) Busy(t.Words, t.Part); }); await Task.Run(() => Mods.Ensure(set.Mods, Tell, stop, set), stop); StatusSay(""); } Busy("Starting the game"); bool closes = set.While == "close" && !Paths.DryRun, later = closes && set.Mods == "fabric"; /* a Fabric server may want the game to start once more: somebody has to be there for it */ playing = true; Verify.IsEnabled = Leave.IsEnabled = false;
            try
            {
                var end = await Game.Play(set, who, note => { Run(false, false); Busy("The game is running", 0); StatusSay(note ?? ""); if (closes && !later) Close?.Invoke(); else if (later || set.While == "hide") Minimize?.Invoke(); });
                playing = false; if (later && !end.Crashed) { Close?.Invoke(); return; } Restore?.Invoke(); Ready(""); if (!end.Crashed) StatusSay(end.Note, "Open the log", OpenLog);
                else Crashed(end);
            }
            finally { playing = false; Verify.IsEnabled = Leave.IsEnabled = true; Restore?.Invoke(); }
        }, Start);
    }
    void Crashed(Ending end) { ShowCard("The game crashed", end.Note, "Play again", () => { HideCard(); Play(); }, "Send a report", () => ShowReport(end), "Close", HideCard); CardLink.Visibility = Visibility.Visible; }
    void OnCardLink(object s, RoutedEventArgs e) => OpenLog();

    // ---- the crash report: made when asked for, shown whole, sent only by the button
    Report report; Ending reported; CancellationTokenSource sending;
    async void ShowReport(Ending end)
    {
        reported = end; CardSecond.IsEnabled = false; var player = who; Report r; try { r = await Task.Run(() => new Report(Report.ReadLog(Paths.Log, end.Run.Ended.AddSeconds(-end.Run.Seconds - 5)), end.Run, player)); } finally { CardSecond.IsEnabled = true; }
        if (Card.Visibility != Visibility.Visible) return; Page(r);
    }
    void Page(Report r) { report = r; ReportComment.Text = ""; ReportNote.Text = ""; ReportSend.IsEnabled = ReportNo.IsEnabled = ReportComment.IsEnabled = true; ReportSend.Content = "Send"; OnComment(null, null); Card.Visibility = Visibility.Collapsed; Reporting(true); ReportText.ScrollToHome(); if (Window.GetWindow(this)?.IsActive == true) ReportComment.Focus(); }
    void OnComment(object s, TextChangedEventArgs e) { if (report == null) return; report.Say(ReportComment.Text); ReportText.Text = report.Text(); ReportCount.Text = $"{ReportComment.Text.Length} of {Report.MostComment}"; }
    void OnReportNo(object s, RoutedEventArgs e) { sending?.Cancel(); report = null; Reporting(false); Crashed(reported); }
    void Reporting(bool on) { ReportCard.Visibility = on ? Visibility.Visible : Visibility.Collapsed; Title.Visibility = VersionText.Visibility = on ? Visibility.Hidden : Visibility.Visible; Who.Visibility = on || who == null ? Visibility.Collapsed : Visibility.Visible; }
    async void OnReportSend(object s, RoutedEventArgs e)
    {
        if (report is not { } r) return; ReportSend.IsEnabled = ReportComment.IsEnabled = false; ReportSend.Content = "Sending"; ReportNote.Text = ""; sending = new CancellationTokenSource(); string no; try { no = await Report.Send(ReportText.Text, sending.Token); } catch (OperationCanceledException) { return; } if (report != r) return;
        if (no != null) { ReportNote.Text = no; ReportSend.IsEnabled = ReportComment.IsEnabled = true; ReportSend.Content = "Send"; return; }
        Thanks(r.Id); report = null;
    }
    void Thanks(string id) { Reporting(false); Card.Visibility = Visibility.Visible; ShowCard("Thank you", "Your report has arrived. If you write about this crash on GitHub, name this number.", "Close", HideCard, "Copy the number", () => { try { Clipboard.SetText(id); CardSecond.Content = "Copied"; } catch (System.Runtime.InteropServices.COMException) { } }, null, null, "number"); CodeText.Text = id; }
    static void OpenLog() { if (File.Exists(Paths.Log)) try { Process.Start(new ProcessStartInfo("notepad.exe", $"\"{Paths.Log}\"") { UseShellExecute = false })?.Dispose(); } catch (System.ComponentModel.Win32Exception) { } }
    void OnLog(object s, RoutedEventArgs e) => OpenLog();

    // ---- settings
    void FillSettings()
    {
        filling = true; Ram.Minimum = Settings.RamMin; Ram.Maximum = Settings.RamMax; RamAuto.IsChecked = set.WorldRam == 0; RamOwn.IsChecked = set.WorldRam != 0; Ram.Value = set.WorldRam == 0 ? Math.Clamp(Settings.RamTotal / 8, Settings.RamMin, 6) : set.WorldRam;
        WhileHide.IsChecked = set.While == "hide"; WhileStay.IsChecked = set.While == "stay"; WhileClose.IsChecked = set.While == "close"; HelpGuide.IsChecked = set.Help == "guide"; HelpHints.IsChecked = set.Help == "hints"; HelpOff.IsChecked = set.Help == "off"; filling = false; Texts(); ShowGraphics(); ShowMods();
    }
    void Texts()
    {
        bool own = set.WorldRam != 0; RamRow.Visibility = own ? Visibility.Visible : Visibility.Collapsed; RamText.Text = $"{(int)Ram.Value} GB"; RamNote.Text = "The game takes what your view distance needs. Best for almost everyone."; RamNote.Visibility = own ? Visibility.Collapsed : Visibility.Visible;
        SizeText.Text = set.Window == "fullscreen" ? "Fullscreen" : set.Window.Replace("x", " × "); int i = Array.IndexOf(Settings.Windows, set.Window); SizeLess.IsEnabled = i > 0; SizeMore.IsEnabled = i < Settings.Windows.Length - 1; SizeLess.Opacity = SizeLess.IsEnabled ? 1 : 0.3; SizeMore.Opacity = SizeMore.IsEnabled ? 1 : 0.3;
    }
    void OnSetting(object s, RoutedEventArgs e)
    {
        if (filling) return; set.WorldRam = RamOwn.IsChecked == true ? (int)Ram.Value : 0; set.While = WhileStay.IsChecked == true ? "stay" : WhileClose.IsChecked == true ? "close" : "hide"; set.Help = HelpHints.IsChecked == true ? "hints" : HelpOff.IsChecked == true ? "off" : "guide"; set.Save(); Texts();
    }
    /// The same lines the game's Video Settings write. While it runs, only the game changes them.
    void ShowGraphics(string now = null)
    {
        now ??= GameOptions.Graphics; bool was = filling; filling = true; ApiDx.IsChecked = now == "dx12"; ApiVk.IsChecked = now == "vulkan"; ApiFast.IsChecked = now == "performance"; filling = was; ApiBox.IsEnabled = !playing; ApiBox.Opacity = playing ? 0.5 : 1;
        ApiNote.Text = playing ? "Close the game to change this." : now == "performance" ? "The most FPS. Only the basics are drawn, without Fabulous and Ultra." : now == "vulkan" ? "Try it when DirectX 12 makes trouble." : "The right one for most PCs.";
    }
    void OnGraphics(object s, RoutedEventArgs e) { if (filling) return; string to = s == ApiFast ? "performance" : s == ApiVk ? "vulkan" : "dx12"; if (!still && !GameOptions.Choose(to)) { ShowGraphics(); ApiNote.Text = "This could not be saved. Try again."; } else ShowGraphics(to); }
    void ShowMods()
    {
        bool was = filling; filling = true; ModNone.IsChecked = set.Mods == "none"; ModFabric.IsChecked = set.Mods == "fabric"; ModNeo.IsChecked = set.Mods == "neoforge"; ModForge.IsChecked = set.Mods == "forge"; filling = was; ModBox.IsEnabled = !playing; ModBox.Opacity = playing ? 0.5 : 1; int n = still ? 3 : Mods.Count; ModFolder.Visibility = set.Mods == "none" ? Visibility.Collapsed : Visibility.Visible;
        ModNote.Text = playing ? "Close the game to change this." : set.Mods == "none" ? "Your worlds run without mods." : n == 0 ? $"Put {Mods.Name(set.Mods)} mods for Minecraft {Paths.Version} into the folder." : $"{n} {(n == 1 ? "mod" : "mods")} in the folder. {(set.Mods == "fabric" ? "They work in your own worlds and on Fabric servers that have the same ones. Fabric API comes along." : "They work in your own worlds.")}";
    }
    void OnMods(object s, RoutedEventArgs e) { if (filling) return; set.Mods = s == ModFabric ? "fabric" : s == ModNeo ? "neoforge" : s == ModForge ? "forge" : "none"; set.Save(); ShowMods(); }
    void OnModFolder(object s, RoutedEventArgs e) => Mods.Open();
    void OnRam(object s, RoutedPropertyChangedEventArgs<double> e) { if (!filling) OnSetting(null, null); }
    void OnSize(object s, RoutedEventArgs e) { int i = Array.IndexOf(Settings.Windows, set.Window) + (s == SizeLess ? -1 : 1); set.Window = Settings.Windows[Math.Clamp(i, 0, Settings.Windows.Length - 1)]; set.Save(); Texts(); }
    void OnGear(object s, RoutedEventArgs e)
    {
        bool show = Panel.Visibility != Visibility.Visible; if (!show) { Panel.Visibility = Visibility.Collapsed; if (Window.GetWindow(this)?.IsActive == true) Gear.Focus(); return; }
        FolderButtons(); ShowGraphics(still ? "dx12" : null); ShowMods(); AppPage.Visibility = Account.CodeOnly || playing || Paths.Installed ? Visibility.Collapsed : Visibility.Visible; Leave.Visibility = who == null ? Visibility.Collapsed : Visibility.Visible; Verify.IsEnabled = who != null && !playing && main != null; Panel.Visibility = Visibility.Visible; PanelMove.X = still ? 0 : 392; Animate(PanelMove, TranslateTransform.XProperty, 0, 300); if (Window.GetWindow(this)?.IsActive == true) (RamAuto.IsChecked == true ? RamAuto : RamOwn).Focus();
    }
    void OnLeave(object s, RoutedEventArgs e) { OnGear(null, null); work?.Cancel(); after = null; Account.SignOut(); SignedOut("Signed out on this computer"); }
    void FolderButtons() { var d = MinecraftFolder.Find(set); Unhook.Visibility = (Paths.Installed ? main != null : MinecraftFolder.Installed(d)) && !playing ? Visibility.Visible : Visibility.Collapsed; Unhook.Content = Paths.Installed ? "Remove MCUnreal" : "Remove from the Minecraft Launcher"; FolderText.Text = d ?? "Not found yet"; FolderText.ToolTip = d; FolderNote.Text = d == null ? "Start the Minecraft Launcher once, then it is there. Or choose the folder yourself." : FolderWords; }
    const string FolderWords = "Minecraft: Java Edition lives here. MCUnreal takes Minecraft's files from it, and never touches the worlds in it.";
    void OnUnhook(object s, RoutedEventArgs e) { OnGear(null, null); if (Paths.Installed) { AskRemove(Paths.Project, HideCard, () => OnUnhookAgain()); return; }
        var d = MinecraftFolder.Find(set); ShowCard("Remove MCUnreal from the Minecraft Launcher?", "This removes only the MCUnreal entry in its list.\n\nMCUnreal itself, your worlds and Minecraft: Java Edition stay. The next sign-in through the Minecraft Launcher puts the entry back.", "Remove the entry", () => { HideCard(); TakeOut(d); }, "Cancel", HideCard); }
    void OnUnhookAgain() => AskRemove(Paths.Project, () => { HideCard(); Begin(); }, OnUnhookAgain);
    void TakeOut(string d) => _ = Do(async stop =>
    {
        if (playing || d == null) return; if (await Task.Run(() => Official.IsRunning, stop)) throw new Trouble("open", "Please close the Minecraft Launcher first", "It writes its list back when it closes, and MCUnreal would be in it again.");
        await Task.Run(() => MinecraftFolder.Remove(d), stop); if (who == null) SignedOut("MCUnreal was removed from the Minecraft Launcher"); else Ready("MCUnreal was removed from the Minecraft Launcher");
    }, () => TakeOut(d));
    void OnFolder(object s, RoutedEventArgs e)
    {
        if (Program.Hidden) return; var d = new Microsoft.Win32.OpenFolderDialog { Title = "Where is Minecraft: Java Edition? The folder is called .minecraft" }; if (d.ShowDialog() != true) return;
        if (MinecraftFolder.Fits(d.FolderName)) { set.Minecraft = d.FolderName; set.Save(); FolderButtons(); } else FolderNote.Text = "That is not a Minecraft: Java Edition folder. The right one is called .minecraft and has launcher_profiles.json in it.";
    }
    void OnAppPage(object s, RoutedEventArgs e) { OnGear(null, null); NeedApp(null); }

    /// For the test that walks through the window: what is shown, and whether the big button waits for a press.
    public (string Text, bool Idle) State => ReportCard.Visibility == Visibility.Visible ? ($"report: {ReportSend.Content} / {ReportNote.Text}", false) : Card.Visibility == Visibility.Visible ? ("card: " + CardTitle.Text + " / " + CardText.Text, false) : (Words.Text + " / " + (News.Visibility == Visibility.Visible ? NewsTitle.Text : Status.Text), main != null);
    public void Act(string what) { switch (what) { case "report" or "second": second?.Invoke(); break; case "comment": ReportComment.Text = "It happened at sunset. Mail me: fox@example.com"; break; case "send": OnReportSend(null, null); break; case "no": OnReportNo(null, null); break; case "close" or "first": if (CardFirst.IsEnabled) first?.Invoke(); break; case "sky": OnSky(null, null); break; case "untick": Tick.IsChecked = false; break; case "update": OnNews(null, null); break; case "later": OnNewsLater(null, null); break; } }
    public string ReportShown => ReportText.Text;
    public void PressMain() => OnMain(null, null);
    /// For the test that films the button: what stands on it and how, whether a click counts, and how it looks.
    public string Look => $"{Words.Text}|{Words.FontSize:0}|part {partNow:0.00}|clip {(Words.Clip is RectangleGeometry c ? $"{c.Rect.X:0},{c.Rect.Width:0}" : "none")}|word {Words.ActualWidth:0}x{Words.ActualHeight:0}|{(main != null && Main.IsEnabled && Main.IsHitTestVisible ? "click" : "no click")}|{(Action.Visibility == Visibility.Visible ? "seen" : "hidden")}";
    public FrameworkElement Whole => Action;

    // ---- made-up states for the pictures; nothing is asked or loaded
    public void Pose(string name)
    {
        var p = new Player("Lantern_Fox", "00000000000000000000000000000001");
        switch (name)
        {
            case "signin": SignedOut(); break;
            case "place": InstallPage(); PlaceField.Text = @"C:\Users\Fox\AppData\Local\Programs\MCUnreal"; PlaceNote.Text = @"A folder of its own, not your Minecraft folder. Needs 1.2 GB, 412 GB are free on C:\"; CardFirst.IsEnabled = true; break;
            case "official": NeedOfficial(); break;
            case "game": ShowWho(p); Busy("Getting MCUnreal, 62%", 0.62); StatusSay("You can close the launcher, it goes on where it stopped.", "Pause", () => { }); break;
            case "remove": AskRemove(@"D:\Games\MCUnreal", null, null); break;
            case "app": NeedApp(null); break;
            case "wait": SignedOut(); WaitCard("Press Play once in the Minecraft Launcher. It closes by itself.", "Waiting for the Minecraft Launcher"); second1.Stop(); break;
            case "over": who = p with { RunOut = true }; Ready(""); Play(); break;
            case "code": SignedOut(); CodeText.Text = "BLOCK-SKY"; CodeWait.Text = "Waiting for you to sign in"; CodeLeft.Text = "14:32 left"; ShowCard("Type this code on Microsoft's page", "www.microsoft.com/link opens in your browser. Sign in there with the account that owns Minecraft. This launcher never sees your password.", "Open the page", null, "Copy the code", null, "Cancel", null, "code"); break;
            case "ready": ShowWho(p); Ready(""); break;
            case "news": ShowWho(p); Ready(""); ShowNews(new("1.0.2", "", null, null, "", ["Own worlds start in every folder", "Added servers stay in the list", "A bigger notice when something new is out"])); break;
            case "downloading": ShowWho(p); Busy("Getting sounds, 40%", 0.52); StatusSay("You can close the launcher, it goes on where it stopped.", "Pause", () => { }); break;
            case "settings": ShowWho(p); Ready(""); set.WorldRam = 8; FillSettings(); OnGear(null, null); FolderText.Text = @"C:\Users\Fox\AppData\Roaming\.minecraft"; FolderNote.Text = FolderWords; Unhook.Content = "Remove MCUnreal"; Unhook.Visibility = Visibility.Visible; AppPage.Visibility = Visibility.Collapsed; break;
            case "error": Say(new Trouble("notowned", "No Minecraft: Java Edition on this account", "MCUnreal needs the game's own files, and only an account that owns Minecraft: Java Edition may load them. Do you perhaps have it on another account?", "About Minecraft: Java Edition", "https://www.minecraft.net"), () => { }); break;
            case "crash": ShowWho(p); Ready(""); Crashed(new Ending(true, 3, "The game stopped unexpectedly (code 3). The log shows what it did last.")); break;
            case "report": ShowWho(p); Ready(""); ShowCard("", "", "", null); Page(new Report(Report.Example, new Run(new DateTime(2026, 12, 27, 18, 42, 0, DateTimeKind.Utc), 1834, 3, new() { ["unrealeditor-mcunreal.dll"] = 0x7ff9b4e00000, ["unrealeditor-engine.dll"] = 0x7ffa40000000 }), p)); ReportComment.Text = "It happened when I flew over a big lake at sunset."; break;
            case "thanks": ShowWho(p); Ready(""); Thanks("K7QF-2MXD"); break;
        }
    }
}
