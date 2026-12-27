// Launcher der Quad-Views-Mod fuer Project Motor Racing. Baut mit dem csc.exe, das bei Windows dabei ist (C# 5).
using System; using System.Collections.Generic; using System.Diagnostics; using System.Drawing; using System.IO; using System.Linq; using System.Reflection; using System.Runtime.InteropServices; using System.Security.Cryptography; using System.Text; using System.Text.RegularExpressions; using System.Windows.Forms; using Microsoft.Win32;
[assembly: AssemblyTitle("PMR Quad Views")] [assembly: AssemblyVersion("1.0.0.0")]

static class Ini {
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern uint GetPrivateProfileStringW(string s, string k, string d, StringBuilder b, uint n, string f);
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool WritePrivateProfileStringW(string s, string k, string v, string f);
    public static string Datei = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "quadviews.ini");
    public static string Text(string s, string k, string d) { var b = new StringBuilder(520); GetPrivateProfileStringW(s, k, d, b, 520, Datei); return b.ToString(); }
    public static int Zahl(string k, int d, int lo, int hi) { int v; if (!int.TryParse(Text("QuadViews", k, ""), out v)) v = d; return Math.Max(lo, Math.Min(hi, v)); }
    public static void Setzen(string s, string k, string v) { if (Text(s, k, "") != v && !WritePrivateProfileStringW(s, k, v, Datei)) throw new IOException("The file quadviews.ini cannot be saved."); }
}

static class Mod {
    public const string Exe = "ProjectMotorRacingGame.exe", Dll = "openxr_loader.dll", Orig = "openxr_loader_orig.dll", Fix = "pmr_vr_fix.ini", Log = "pmr_vr_fix.log";
    public static string Hier = AppDomain.CurrentDomain.BaseDirectory, Spiel = "";
    public enum Stand { KeinSpiel, Aus, Andere, Aktuell }
    static string Hash(string f) { using (var h = SHA256.Create()) using (var s = File.OpenRead(f)) return BitConverter.ToString(h.ComputeHash(s)); }
    static bool Enthaelt(string f, string t) { return Encoding.GetEncoding(28591).GetString(File.ReadAllBytes(f)).Contains(t); }
    public static bool IstMod(string f) { return Enthaelt(f, "PMR VR Fix"); }
    static bool IstOriginal(string f) { return File.Exists(f) && !IstMod(f) && Enthaelt(f, "xrGetInstanceProcAddr"); }
    public static bool Gueltig(string d) { return !string.IsNullOrEmpty(d) && File.Exists(Path.Combine(d, Exe)); }
    public static void Suchen() {
        var l = new List<string> { Ini.Text("Launcher", "GameDir", "") };
        try {
            var st = Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) as string;
            if (st != null) { var v = Path.Combine(st, @"steamapps\libraryfolders.vdf"); if (File.Exists(v)) foreach (Match m in Regex.Matches(File.ReadAllText(v), "\"path\"\\s+\"([^\"]+)\"")) l.Add(Path.Combine(m.Groups[1].Value.Replace(@"\\", @"\"), @"steamapps\common\Project Motor Racing\x64")); }
        } catch (Exception) { }
        Spiel = l.FirstOrDefault(Gueltig) ?? "";
    }
    static string S(string n) { return Path.Combine(Spiel, n); } static string H(string n) { return Path.Combine(Hier, n); }
    public static Stand Pruefen() {
        if (!Gueltig(Spiel)) return Stand.KeinSpiel; if (!File.Exists(S(Dll)) || !IstMod(S(Dll))) return Stand.Aus;
        return File.Exists(H(Dll)) && Hash(S(Dll)) == Hash(H(Dll)) && File.Exists(S(Orig)) && File.Exists(S(Fix)) ? Stand.Aktuell : Stand.Andere;
    }
    public static bool Laeuft() { return Process.GetProcessesByName("ProjectMotorRacingGame").Length > 0; }
    static void Sichern(string f) {
        var d = Path.Combine(H("Backup"), DateTime.Now.ToString("yyyy-MM-dd HH-mm-ss-fff")); Directory.CreateDirectory(d); var z = Path.Combine(d, Path.GetFileName(f)); File.Copy(f, z); if (Hash(z) != Hash(f)) throw new IOException("The backup copy is damaged. Nothing was changed.");
    }
    static void Kopie(string a, string b) { File.Copy(a, b, true); if (Hash(a) != Hash(b)) throw new IOException("The copy of " + Path.GetFileName(b) + " is damaged."); }
    static void Frei() { if (Laeuft()) throw new InvalidOperationException("Project Motor Racing is still running. Please close it first."); if (!Gueltig(Spiel)) throw new InvalidOperationException("The game folder was not found."); }
    public static void Einbauen() {
        Frei(); if (!File.Exists(H(Dll)) || !IstMod(H(Dll))) throw new FileNotFoundException("The mod file openxr_loader.dll is missing next to the launcher.");
        if (File.Exists(S(Dll)) && !IstMod(S(Dll))) { // Original des Spiels, auch nach einem Update
            if (!IstOriginal(S(Dll))) throw new InvalidOperationException("The file openxr_loader.dll in the game folder is unknown. Nothing was changed.");
            if (File.Exists(S(Orig)) && Hash(S(Orig)) != Hash(S(Dll))) Sichern(S(Orig)); Kopie(S(Dll), S(Orig));
        } else if (!IstOriginal(S(Orig))) throw new InvalidOperationException("The original file of the game is missing. Please verify the game files in Steam, then install again.");
        if (File.Exists(S(Dll)) && IstMod(S(Dll)) && Hash(S(Dll)) != Hash(H(Dll))) Sichern(S(Dll));
        if (!File.Exists(S(Fix))) Kopie(H(Fix), S(Fix)); Kopie(H(Dll), S(Dll));
    }
    public static void Ausbauen() {
        Frei(); if (!IstOriginal(S(Orig))) throw new InvalidOperationException("The original file of the game is missing. Please verify the game files in Steam.");
        if (File.Exists(S(Dll)) && IstMod(S(Dll)) && (!File.Exists(H(Dll)) || Hash(S(Dll)) != Hash(H(Dll)))) Sichern(S(Dll)); Kopie(S(Orig), S(Dll));
    }
    static void Ablegen() { // Protokoll des letzten Laufs aufheben, jedes nur einmal
        try { var l = S(Log); if (!File.Exists(l)) return; var d = Path.Combine(H("Logs"), File.GetLastWriteTime(l).ToString("yyyy-MM-dd HH-mm-ss")); if (Directory.Exists(d)) return; Directory.CreateDirectory(d); File.Copy(l, Path.Combine(d, Log)); File.Copy(Ini.Datei, Path.Combine(d, "quadviews.ini")); } catch (Exception) { }
    }
    public static ProcessStartInfo Startdaten() {
        var p = new ProcessStartInfo(S(Exe), "-name ProjectMotorRacing -vr") { WorkingDirectory = Spiel, UseShellExecute = false }; var e = p.EnvironmentVariables;
        e["DISABLE_XR_APILAYER_SIM_qvfr"] = "1"; e["SteamAppId"] = "299970"; e["SteamGameId"] = "299970"; e.Remove("PMR_LOCAL_TEST59"); e["PMR_QUADVIEWS_V2"] = "1"; e["PMR_QUADVIEWS_INI"] = Ini.Datei; return p;
    }
    public static void Starten(Action ende) {
        Frei(); if (Pruefen() != Stand.Aktuell) throw new InvalidOperationException("The mod is not installed yet."); if (Process.GetProcessesByName("steam").Length == 0) throw new InvalidOperationException("Steam is not running. Please start Steam first.");
        Ablegen(); var p = new Process { StartInfo = Startdaten(), EnableRaisingEvents = true }; p.Exited += delegate { Ablegen(); ende(); }; p.Start();
    }
}

class Fenster : Form {
    static readonly Color Grund = Color.FromArgb(24, 26, 30), Feld = Color.FromArgb(34, 37, 43), Hell = Color.FromArgb(232, 234, 238), Grau = Color.FromArgb(160, 166, 176), Akzent = Color.FromArgb(232, 121, 46);
    readonly Timer uhr = new Timer { Interval = 1000 }, spar = new Timer { Interval = 200 }; readonly Dictionary<string, int> neu = new Dictionary<string, int>(); readonly List<Action> lesen = new List<Action>(), standard = new List<Action>(); bool laden;
    Label stand, last; Button start, ein, aus; TrackBar fw, fh; readonly ToolTip tip = new ToolTip { AutoPopDelay = 20000 };
    public Fenster() {
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { } Text = "PMR Quad Views"; Font = new Font("Segoe UI", 9.5f); BackColor = Grund; ForeColor = Hell; ClientSize = new Size(880, 668); FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen;
        Controls.Add(new Label { Text = "PMR Quad Views", Font = new Font("Segoe UI Semibold", 17f), AutoSize = true, Location = new Point(18, 12) }); stand = new Label { AutoSize = false, Size = new Size(500, 40), Location = new Point(22, 50), ForeColor = Grau }; Controls.Add(stand);
        ein = Knopf("Install", 540, 22, 100, 36, Feld); aus = Knopf("Uninstall", 648, 22, 100, 36, Feld); start = Knopf("Start game", 756, 22, 106, 36, Akzent);
        ein.Click += delegate { Tun(Mod.Einbauen); }; aus.Click += delegate { if (Frage("Remove the mod and restore the original file of the game?\n\nThis also turns off the PMR VR Fix. \u201cInstall\u201d brings both back.")) Tun(Mod.Ausbauen); };
        start.Click += delegate { Speichern(); Tun(delegate { Mod.Starten(delegate { try { BeginInvoke((Action)Zeigen); } catch (Exception) { } }); }); };
        var a = Gruppe("Sharp area (focus)", 18, 100, 414, 340); int y = 34;
        fw = Regler(a, ref y, "Width", "FocusWidth", 15, 80, 25, v => v + " %", "Share of the field of view. Takes effect the next time the game starts."); fh = Regler(a, ref y, "Height", "FocusHeight", 15, 80, 23, v => v + " %", "Share of the field of view. Takes effect the next time the game starts.");
        last = new Label { Location = new Point(14, y - 2), Size = new Size(386, 36), ForeColor = Grau, Font = new Font("Segoe UI", 8.5f) }; a.Controls.Add(last); y += 38;
        Regler(a, ref y, "Soft edge", "SoftEdge", 0, 40, 20, v => v + " %", "How gently the focus blends into the surroundings."); Regler(a, ref y, "Dead zone", "DeadZoneTenths", 0, 100, 15, v => (v / 10.0).ToString("0.0") + "\u00b0", "How far your gaze can move before the focus follows.");
        Haken(a, ref y, "Focus follows your eyes (eye tracking)", "EyeTracking", 1); Haken(a, ref y, "Focus matches the distance you look at (depth correction)", "DepthFocus", 1); Haken(a, ref y, "Warning sound when eye tracking freezes", "FrozenSound", 1);
        var b = Gruppe("DLSS", 18, 452, 414, 160); y = 34;
        Wahl(b, ref y, "Mode", "Dlss", 5, new[] { 5, 6, 4, 3, 2 }, new[] { "DLAA (sharpest)", "Ultra Quality (77 %)", "Quality", "Balanced", "Performance (fastest)" });
        Wahl(b, ref y, "Model in focus", "ModelFocus", 11, new[] { 11, 10, 6 }, new[] { "K (recommended)", "J", "F" }); Wahl(b, ref y, "Model outside", "ModelOutside", 6, new[] { 6, 10, 11 }, new[] { "F (recommended, faster)", "J", "K" });
        var c = Gruppe("Colours", 448, 100, 414, 340); y = 34; Func<int, string> pm = v => (v > 0 ? "+" : "") + v;
        Regler(c, ref y, "Exposure", "Exposure", -100, 100, 0, pm, "Makes the whole picture brighter or darker, like on a camera."); Regler(c, ref y, "Brightness", "Brightness", -50, 50, 0, pm, "Raises or lowers the midtones. Black and white stay the same."); Regler(c, ref y, "Contrast", "Contrast", -50, 50, 0, pm, "Difference between bright and dark."); Regler(c, ref y, "Saturation", "Saturation", -100, 100, 0, pm, "How strong the colours are. -100 = black and white."); Regler(c, ref y, "Sharpness", "Sharpness", 0, 100, 0, v => v.ToString(), "Focus only. Too much makes edges shimmer.");
        c.Controls.Add(new Label { Text = "0 means unchanged. Colours apply on track, not in the menu.", Location = new Point(14, y + 4), Size = new Size(386, 36), ForeColor = Grau, Font = new Font("Segoe UI", 8.5f) });
        var d = Gruppe("Other", 448, 452, 414, 160); y = 30; Haken(d, ref y, "Log detailed timings (for troubleshooting only)", "Measure", 0);
        var st = Knopf("Reset all", 14, 72, 130, 32, Color.FromArgb(52, 56, 64)); Controls.Remove(st); d.Controls.Add(st); st.Click += delegate { if (Frage("Reset all settings to their defaults?")) { foreach (var f in standard) f(); Speichern(); } };
        var or = Knopf("Logs", 154, 72, 110, 32, Color.FromArgb(52, 56, 64)); Controls.Remove(or); d.Controls.Add(or); or.Click += delegate { Tun(delegate { var p = Path.Combine(Mod.Hier, "Logs"); Directory.CreateDirectory(p); Process.Start(p); }); };
        var sp = Knopf("Game folder...", 274, 72, 126, 32, Color.FromArgb(52, 56, 64)); Controls.Remove(sp); d.Controls.Add(sp); sp.Click += delegate { Waehlen(); };
        d.Controls.Add(new Label { Text = "For offline racing only.", Location = new Point(14, 118), AutoSize = true, ForeColor = Akzent });
        Controls.Add(new Label { Text = "Settings take effect right away, even while driving. Only width and height need a restart of the game.", Location = new Point(22, 626), Size = new Size(840, 24), ForeColor = Grau });
        spar.Tick += delegate { Speichern(); }; uhr.Tick += delegate { Zeigen(); }; Activated += delegate { Lesen(); Zeigen(); }; FormClosing += delegate { Speichern(); }; Lesen(); Zeigen(); uhr.Start();
    }
    Button Knopf(string t, int x, int y, int w, int h, Color f) { var b = new Button { Text = t, Location = new Point(x, y), Size = new Size(w, h), FlatStyle = FlatStyle.Flat, BackColor = f, ForeColor = Hell, Font = new Font("Segoe UI Semibold", 9f), UseVisualStyleBackColor = false }; b.FlatAppearance.BorderColor = Color.FromArgb(70, 75, 85); Controls.Add(b); return b; }
    Panel Gruppe(string t, int x, int y, int w, int h) { var p = new Panel { Location = new Point(x, y), Size = new Size(w, h), BackColor = Feld }; p.Controls.Add(new Label { Text = t, Font = new Font("Segoe UI Semibold", 10.5f), Location = new Point(12, 8), AutoSize = true }); Controls.Add(p); return p; }
    TrackBar Regler(Panel p, ref int y, string t, string k, int lo, int hi, int def, Func<int, string> f, string hilfe) {
        var l = new Label { Text = t, Location = new Point(14, y + 7), Size = new Size(96, 22) }; var w = new Label { Location = new Point(342, y + 7), Size = new Size(62, 22), TextAlign = ContentAlignment.TopRight, ForeColor = Akzent }; var b = new TrackBar { Location = new Point(110, y), Size = new Size(230, 34), AutoSize = false, Minimum = lo, Maximum = hi, TickStyle = TickStyle.None, SmallChange = 1, LargeChange = Math.Max(1, (hi - lo) / 20), BackColor = Feld };
        b.ValueChanged += delegate { w.Text = f(b.Value); Merken(k, b.Value); Aufwand(); }; tip.SetToolTip(b, hilfe); tip.SetToolTip(l, hilfe); lesen.Add(delegate { b.Value = Ini.Zahl(k, def, lo, hi); w.Text = f(b.Value); }); standard.Add(delegate { b.Value = def; }); p.Controls.AddRange(new Control[] { l, b, w }); y += 40; return b;
    }
    void Haken(Panel p, ref int y, string t, string k, int def) { var c = new CheckBox { Text = t, Location = new Point(16, y), Size = new Size(386, 26) }; c.CheckedChanged += delegate { Merken(k, c.Checked ? 1 : 0); }; lesen.Add(delegate { c.Checked = Ini.Zahl(k, def, 0, 1) == 1; }); standard.Add(delegate { c.Checked = def == 1; }); p.Controls.Add(c); y += 28; }
    void Wahl(Panel p, ref int y, string t, string k, int def, int[] w, string[] n) {
        var l = new Label { Text = t, Location = new Point(14, y + 4), Size = new Size(130, 22) }; var c = new ComboBox { Location = new Point(150, y), Size = new Size(250, 26), DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(52, 56, 64), ForeColor = Hell }; c.Items.AddRange(n);
        c.SelectedIndexChanged += delegate { Merken(k, w[c.SelectedIndex]); }; c.MouseWheel += delegate(object s, MouseEventArgs e) { ((HandledMouseEventArgs)e).Handled = !c.DroppedDown; }; lesen.Add(delegate { int i = Array.IndexOf(w, Ini.Zahl(k, def, 0, 99)); c.SelectedIndex = i < 0 ? Array.IndexOf(w, def) : i; }); standard.Add(delegate { c.SelectedIndex = Array.IndexOf(w, def); }); p.Controls.AddRange(new Control[] { l, c }); y += 38;
    }
    void Aufwand() { if (last == null || fw == null || fh == null) return; double q = fw.Value * fh.Value / 575.0 * 100; last.Text = "Pixels: " + q.ToString("0") + " % (100 % = 25 \u00d7 23). Larger is also sharper outside, but costs a lot of performance."; }
    void Merken(string k, int v) { if (laden) return; neu[k] = v; spar.Stop(); spar.Start(); }
    void Speichern() { spar.Stop(); try { foreach (var e in neu) Ini.Setzen("QuadViews", e.Key, e.Value.ToString()); neu.Clear(); } catch (Exception x) { neu.Clear(); Fehler(x); } }
    void Lesen() { if (neu.Count > 0) return; laden = true; foreach (var f in lesen) f(); laden = false; Aufwand(); }
    void Zeigen() {
        if (IsDisposed) return; bool l = Mod.Laeuft(); Mod.Stand s; try { s = Mod.Pruefen(); } catch (Exception) { s = Mod.Stand.Andere; }
        stand.Text = l ? "Project Motor Racing is running. Close the game to install or uninstall." : s == Mod.Stand.KeinSpiel ? "Project Motor Racing was not found. Please choose the game folder below." : s == Mod.Stand.Aus ? "The mod is not installed." : s == Mod.Stand.Andere ? "The game has a different version of the mod. Please click \u201cInstall\u201d." : "The mod is installed and ready.";
        stand.ForeColor = !l && s == Mod.Stand.Aktuell ? Color.FromArgb(120, 200, 130) : Grau; ein.Enabled = !l && (s == Mod.Stand.Aus || s == Mod.Stand.Andere); aus.Enabled = !l && (s == Mod.Stand.Andere || s == Mod.Stand.Aktuell); start.Enabled = !l && s == Mod.Stand.Aktuell;
    }
    void Waehlen() { using (var o = new OpenFileDialog { Title = "Select ProjectMotorRacingGame.exe", Filter = Mod.Exe + "|" + Mod.Exe }) if (o.ShowDialog(this) == DialogResult.OK) Tun(delegate { Mod.Spiel = Path.GetDirectoryName(o.FileName); Ini.Setzen("Launcher", "GameDir", Mod.Spiel); }); }
    void Tun(Action a) { try { a(); } catch (Exception x) { Fehler(x); } Zeigen(); }
    void Fehler(Exception x) { MessageBox.Show(this, x is UnauthorizedAccessException ? "Windows does not allow writing here:\n" + x.Message : x.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning); }
    bool Frage(string t) { return MessageBox.Show(this, t, Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes; }
    public void Foto(string f) { ShowInTaskbar = false; StartPosition = FormStartPosition.Manual; Location = new Point(-3000, 0); Show(); Application.DoEvents(); using (var b = new Bitmap(Width, Height)) { DrawToBitmap(b, new Rectangle(0, 0, Width, Height)); b.Save(f); } }
    public void Probe() { foreach (Control p in Controls) foreach (Control c in p.Controls) { var t = c as TrackBar; if (t != null) t.Value = t.Maximum; } Speichern(); if (Ini.Zahl("FocusWidth", 0, 0, 99) != 80 || Ini.Zahl("Saturation", 0, -100, 100) != 100) throw new Exception("Regler"); foreach (var f in standard) f(); Speichern(); if (Ini.Zahl("FocusWidth", 0, 0, 99) != 25 || Ini.Zahl("DeadZoneTenths", 0, 0, 99) != 15) throw new Exception("Standard"); }
}

static class Start {
    static void CK(bool b, string t) { if (!b) throw new Exception("Test: " + t); }
    static void Test(string d, string dll, string orig) { // Ein- und Ausbau in einem Probeordner, nie im echten Spiel
        var g = Path.Combine(d, "spiel"); var h = Path.Combine(d, "mod"); Directory.CreateDirectory(g); Directory.CreateDirectory(h); Mod.Hier = h; Mod.Spiel = g; Func<string, byte[]> r = File.ReadAllBytes; string L = Path.Combine(g, Mod.Dll), O = Path.Combine(g, Mod.Orig);
        CK(Mod.Pruefen() == Mod.Stand.KeinSpiel, "kein Spiel"); File.WriteAllText(Path.Combine(g, Mod.Exe), "x"); File.Copy(orig, L); File.Copy(dll, Path.Combine(h, Mod.Dll)); File.WriteAllText(Path.Combine(h, Mod.Fix), "[Fix]"); Ini.Datei = Path.Combine(h, "quadviews.ini"); File.Copy(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "quadviews.ini"), Ini.Datei);
        CK(Mod.Pruefen() == Mod.Stand.Aus, "aus"); Mod.Einbauen(); CK(Mod.Pruefen() == Mod.Stand.Aktuell && r(O).SequenceEqual(r(orig)), "einbauen"); Mod.Einbauen(); CK(r(O).SequenceEqual(r(orig)), "zweimal einbauen"); Mod.Ausbauen(); CK(Mod.Pruefen() == Mod.Stand.Aus && r(L).SequenceEqual(r(orig)), "ausbauen");
        Mod.Einbauen(); File.WriteAllBytes(L, r(orig).Concat(new byte[] { 1 }).ToArray()); Mod.Einbauen(); CK(r(O).Length == r(orig).Length + 1 && Mod.Pruefen() == Mod.Stand.Aktuell, "nach Spiel-Update"); File.WriteAllBytes(L, r(dll).Concat(new byte[] { 1 }).ToArray()); CK(Mod.Pruefen() == Mod.Stand.Andere, "andere Version"); Mod.Einbauen(); CK(Directory.GetFiles(Path.Combine(h, "Backup"), "*", SearchOption.AllDirectories).Length == 2, "Sicherungen");
        File.Delete(O); bool ok = false; try { Mod.Einbauen(); } catch (InvalidOperationException) { ok = true; } CK(ok, "fehlendes Original"); ok = false; try { Mod.Ausbauen(); } catch (InvalidOperationException) { ok = true; } CK(ok && Mod.IstMod(L), "ausbauen ohne Original"); File.WriteAllText(L, "fremd"); ok = false; try { Mod.Einbauen(); } catch (InvalidOperationException) { ok = true; } CK(ok && File.ReadAllText(L) == "fremd", "fremde Datei");
        var e = Mod.Startdaten().EnvironmentVariables; CK(e["PMR_QUADVIEWS_INI"] == Ini.Datei && e["PMR_QUADVIEWS_V2"] == "1" && e["DISABLE_XR_APILAYER_SIM_qvfr"] == "1", "Startwerte"); using (var f = new Fenster()) { f.Probe(); }
    }
    [STAThread] static int Main(string[] a) {
        Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
        try {
            if (a.Length == 4 && a[0] == "--test") { try { Test(a[1], a[2], a[3]); File.WriteAllText(Path.Combine(a[1], "ergebnis.txt"), "ok"); return 0; } catch (Exception x) { File.WriteAllText(Path.Combine(a[1], "ergebnis.txt"), x.ToString()); return 1; } }
            Mod.Suchen(); if (a.Length == 2 && a[0] == "--foto") { using (var f = new Fenster()) f.Foto(a[1]); return 0; }
            bool erst; using (var m = new System.Threading.Mutex(true, "PMR-Quad-Views-Launcher", out erst)) { if (!erst) { MessageBox.Show("The launcher is already open.", "PMR Quad Views"); return 0; } Application.Run(new Fenster()); }
        } catch (Exception x) { MessageBox.Show(x.Message, "PMR Quad Views"); return 1; } return 0;
    }
}
