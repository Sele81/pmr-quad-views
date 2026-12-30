// Launcher der Quad-Views-Mod fuer Project Motor Racing. Baut mit dem csc.exe, das bei Windows dabei ist (C# 5).
using System; using System.Collections.Generic; using System.Diagnostics; using System.Drawing; using System.Drawing.Drawing2D; using System.IO; using System.Linq; using System.Reflection; using System.Runtime.InteropServices; using System.Security.Cryptography; using System.Text; using System.Text.RegularExpressions; using System.Windows.Forms; using Microsoft.Win32;
[assembly: AssemblyTitle("PMR Quad Views")] [assembly: AssemblyVersion("1.1.0.0")]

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
    static string Protokoll() { var l = S(Log); if (Spiel == "" || !File.Exists(l)) return ""; using (var f = new FileStream(l, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) using (var r = new StreamReader(f)) return r.ReadToEnd(); }
    public static Size Aufloesung() { try { var m = Regex.Match(Protokoll(), @"V2: (\d{3,5})x(\d{3,5}) per eye"); if (m.Success) return new Size(int.Parse(m.Groups[1].Value), int.Parse(m.Groups[2].Value)); } catch (IOException) { } return Size.Empty; }
    public static string LetzteFahrt() {
        var t = Protokoll();
        var m = Regex.Matches(t, @"V2 result \d+ .*?: ([\d.]+) fps"); return m.Count == 0 ? "" : "Last drive: " + m[m.Count - 1].Groups[1].Value + " FPS";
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

class Groessen { // gleiche Rechnung wie in der Mod (v2.h, v2n.h); das Spiel rundet auf Vielfache von 4 auf
    public int Fw, Fh, Ow, Oh; public double Fokus, Aussen, Voll; static int Auf(int v) { return (v + 3) & ~3; }
    public static readonly Dictionary<int, double> Dlss = new Dictionary<int, double> { { 5, 1 }, { 6, 0.77 }, { 4, 2 / 3.0 }, { 3, 0.58 }, { 2, 0.5 } };
    public Groessen(int w, int h, int fw, int fh, int de, int ou, int dlss) {
        bool auto = ou < 12; Ow = Auf((w * (auto ? fw : ou) + 50) / 100); Oh = Auf((h * (auto ? fh : ou) + 50) / 100);
        if (auto && de == 100) { Fw = Ow; Fh = Oh; } else { Fw = Auf((int)((long)w * fw * de / 10000)); Fh = Auf((int)((long)h * fh * de / 10000)); }
        double s; if (!Dlss.TryGetValue(dlss, out s)) s = 1; Fokus = Fw * (double)Fh * s * s / 1e6; Aussen = Ow * (double)Oh * s * s / 1e6; Voll = w * (double)h / 1e6;
    }
}

class Vorschau : Control { // ein Auge, massstabsgetreu; mit der Maus laesst sich der Blick bewegen
    public int W = 5190, H = 4168, Fw = 25, Fh = 23, De = 100, Ou = 11, Rand = 20, Radius = 0; public bool Folgt = true; public Groessen G; PointF blick = new PointF(0.5f, 0.5f);
    public Vorschau() { SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true); }
    protected override void OnMouseMove(MouseEventArgs e) { base.OnMouseMove(e); var r = Bild(); if (Folgt && r.Width > 0) { blick = new PointF(Math.Max(0, Math.Min(1, (e.X - r.X) / r.Width)), Math.Max(0, Math.Min(1, (e.Y - r.Y) / r.Height))); Invalidate(); } }
    protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); blick = new PointF(0.5f, 0.5f); Invalidate(); }
    RectangleF Bild() { float w = Width - 1, h = w * H / W; if (h > Height - 1) { h = Height - 1; w = h * W / H; } return new RectangleF((Width - 1 - w) / 2, (Height - 1 - h) / 2, w, h); }
    public RectangleF Fokus(RectangleF b) { // bleibt wie im Spiel ganz im Bild
        float w = b.Width * Fw / 100, h = b.Height * Fh / 100, mx = Folgt ? blick.X : 0.5f, my = Folgt ? blick.Y : 0.5f; return new RectangleF(Math.Max(b.X, Math.Min(b.Right - w, b.X + mx * b.Width - w / 2)), Math.Max(b.Y, Math.Min(b.Bottom - h, b.Y + my * b.Height - h / 2)), w, h);
    }
    static GraphicsPath Rund(RectangleF r, float d) { var p = new GraphicsPath(); d = Math.Min(d, Math.Min(r.Width, r.Height)); if (d < 1) { p.AddRectangle(new RectangleF(r.X, r.Y, Math.Max(1, r.Width), Math.Max(1, r.Height))); return p; } p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.Right - d, r.Y, d, d, 270, 90); p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); p.AddArc(r.X, r.Bottom - d, d, d, 90, 90); p.CloseFigure(); return p; }
    static void Gitter(Graphics g, RectangleF r, float n, Color c) { using (var s = new Pen(c)) { for (float x = r.X + n; x < r.Right; x += n) g.DrawLine(s, x, r.Y, x, r.Bottom); for (float y = r.Y + n; y < r.Bottom; y += n) g.DrawLine(s, r.X, y, r.Right, y); } }
    protected override void OnPaint(PaintEventArgs e) {
        var g = e.Graphics; g.Clear(BackColor); var b = Bild(); if (G == null || b.Width < 10) return; var f = Fokus(b); var orange = Color.FromArgb(232, 121, 46);
        using (var s = new SolidBrush(Color.FromArgb(52, 56, 64))) g.FillRectangle(s, b); float dichte = G.Ow / (float)W; Gitter(g, b, 5 / dichte, Color.FromArgb(82, 88, 99)); // Gitterabstand = Bildpunktabstand
        g.SmoothingMode = SmoothingMode.AntiAlias; float k = Math.Min(f.Width, f.Height), rand = k * Rand / 100, dm = k * Radius / 100; var kern = RectangleF.Inflate(f, -f.Width * Rand / 100, -f.Height * Rand / 100);
        using (var a = Rund(f, dm)) using (var s = new SolidBrush(Color.FromArgb(88, 56, 36))) { g.FillPath(s, a); if (kern.Width > 1 && kern.Height > 1) using (var i = Rund(RectangleF.Inflate(f, -rand, -rand), dm - 2 * rand)) using (var t = new SolidBrush(Color.FromArgb(186, 94, 34))) { var y = g.Save(); g.SetClip(kern, CombineMode.Intersect); g.FillPath(t, i); g.Restore(y); } var z = g.Save(); g.SetClip(a, CombineMode.Intersect); g.SmoothingMode = SmoothingMode.None; Gitter(g, f, 5 / (G.Fw / (W * Fw / 100f)), Color.FromArgb(70, 255, 210, 170)); g.Restore(z); using (var p = new Pen(orange, 1.6f)) g.DrawPath(p, a); }
        using (var p = new Pen(Color.White, 1.6f)) g.DrawEllipse(p, f.X + f.Width / 2 - 6, f.Y + f.Height / 2 - 6, 12, 12); g.FillEllipse(Brushes.White, f.X + f.Width / 2 - 1.5f, f.Y + f.Height / 2 - 1.5f, 3, 3);
        using (var s = new Font("Segoe UI Semibold", 8.5f)) { Schild(g, s, "Outside " + G.Ow + " x " + G.Oh, b.X + 5, b.Y + 4, Color.FromArgb(214, 218, 226)); string t = "Focus " + G.Fw + " x " + G.Fh; var m = g.MeasureString(t, s); float y = f.Y - 19 < b.Y + 22 ? f.Bottom + 3 : f.Y - 19; if (y + 17 > b.Bottom) y = f.Y + 4; Schild(g, s, t, Math.Max(b.X + 2, Math.Min(b.Right - m.Width - 4, f.X + f.Width / 2 - m.Width / 2)), y, Color.FromArgb(255, 176, 120)); }
        using (var p = new Pen(Color.FromArgb(110, 116, 128))) g.DrawRectangle(p, b.X, b.Y, b.Width, b.Height);
    }
    static void Schild(Graphics g, Font s, string t, float x, float y, Color c) { var m = g.MeasureString(t, s); using (var h = new SolidBrush(Color.FromArgb(200, 24, 26, 30))) g.FillRectangle(h, x, y, m.Width, m.Height); using (var f = new SolidBrush(c)) g.DrawString(t, s, f, x, y); }
}

class Balken : Control { // gezeichnete Bildpunkte im Verhaeltnis zum vollen Bild
    public double A, F, V = 1; public Balken() { SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint, true); }
    protected override void OnPaint(PaintEventArgs e) { var g = e.Graphics; g.Clear(BackColor); int w = Width - 1, a = (int)Math.Min(w, w * A / V), f = (int)Math.Min(w - a, w * F / V); using (var s = new SolidBrush(Color.FromArgb(120, 127, 140))) g.FillRectangle(s, 0, 0, a, Height); using (var s = new SolidBrush(Color.FromArgb(232, 121, 46))) g.FillRectangle(s, a, 0, f, Height); using (var p = new Pen(Color.FromArgb(110, 116, 128))) g.DrawRectangle(p, 0, 0, w, Height - 1); }
}

class Fenster : Form {
    static readonly Color Grund = Color.FromArgb(24, 26, 30), Feld = Color.FromArgb(34, 37, 43), Hell = Color.FromArgb(232, 234, 238), Grau = Color.FromArgb(160, 166, 176), Akzent = Color.FromArgb(232, 121, 46);
    readonly Timer uhr = new Timer { Interval = 1000 }, spar = new Timer { Interval = 200 }; readonly Dictionary<string, int> neu = new Dictionary<string, int>(); readonly List<Action> lesen = new List<Action>(), standard = new List<Action>(); bool laden;
    Label stand, zahl, anteil, legende, quelle, fahrt; Vorschau bild; Balken balken; NumericUpDown rw, rh; ComboBox modus; CheckBox folgt; TrackBar rand, ecke; Size gelesen; Button start, ein, aus; TrackBar fw, fh, de, ou; readonly ToolTip tip = new ToolTip { AutoPopDelay = 20000 };
    public Fenster() {
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { } Text = "PMR Quad Views"; Font = new Font("Segoe UI", 9.5f); BackColor = Grund; ForeColor = Hell; ClientSize = new Size(1296, 794); FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen;
        var logo = Assembly.GetExecutingAssembly().GetManifestResourceStream("logo.png"); if (logo != null) Controls.Add(new PictureBox { Image = Image.FromStream(logo), SizeMode = PictureBoxSizeMode.Zoom, Location = new Point(18, 12), Size = new Size(72, 72) });
        Controls.Add(new Label { Text = "PMR Quad Views", Font = new Font("Segoe UI Semibold", 17f), AutoSize = true, Location = new Point(98, 14) }); stand = new Label { AutoSize = false, Size = new Size(500, 34), Location = new Point(102, 52), ForeColor = Grau }; Controls.Add(stand);
        ein = Knopf("Install", 956, 22, 100, 36, Feld); aus = Knopf("Uninstall", 1064, 22, 100, 36, Feld); start = Knopf("Start game", 1172, 22, 106, 36, Akzent);
        ein.Click += delegate { Tun(Mod.Einbauen); }; aus.Click += delegate { if (Frage("Remove the mod and restore the original file of the game?\n\nThis also turns off the PMR VR Fix. \u201cInstall\u201d brings both back.")) Tun(Mod.Ausbauen); };
        start.Click += delegate { Speichern(); Tun(delegate { Mod.Starten(delegate { try { BeginInvoke((Action)Zeigen); } catch (Exception) { } }); }); };
        int y = 34; Func<int, string> pz = v => v + " %", pm = v => (v > 0 ? "+" : "") + v; var klein = new Font("Segoe UI", 8.5f); var taste = Color.FromArgb(52, 56, 64); const string neustart = " Takes effect the next time the game starts.";
        var a = Gruppe("Picture", 18, 100, 414, 512);
        fw = Regler(a, ref y, "Focus width", "FocusWidth", 15, 80, 25, pz, "Width of the sharp area, share of the field of view." + neustart); fh = Regler(a, ref y, "Focus height", "FocusHeight", 15, 80, 23, pz, "Height of the sharp area, share of the field of view." + neustart);
        de = Regler(a, ref y, "Focus resolution", "FocusDensity", 60, 150, 100, pz, "Resolution inside the sharp area. 100 % = full resolution of the headset." + neustart); ou = Regler(a, ref y, "Outside", "Outside", 11, 60, 11, v => v < 12 ? "auto" : v + " %", "Resolution outside the sharp area. Auto = as many pixels as the sharp area at 100 %." + neustart);
        rand = Regler(a, ref y, "Soft edge", "SoftEdge", 0, 40, 20, pz, "How gently the sharp area blends into the surroundings."); ecke = Regler(a, ref y, "Corner radius", "CornerRadius", 0, 100, 0, v => v == 0 ? "square" : v + " %", "Rounds the corners of the sharp area. 0 = square, 100 = fully round."); Regler(a, ref y, "Dead zone", "DeadZoneTenths", 0, 100, 15, v => (v / 10.0).ToString("0.0") + "\u00b0", "How far your gaze can move before the sharp area follows.");
        y += 4; folgt = Haken(a, ref y, "Sharp area follows your eyes (eye tracking)", "EyeTracking", 1); Haken(a, ref y, "Match the distance you look at (depth correction)", "DepthFocus", 1); Haken(a, ref y, "Warning sound when eye tracking freezes", "FrozenSound", 1); y += 6; Wahl(a, ref y, "Highlight focus area", "HighlightFocus", 0, new[] { 0, 1, 2, 3 }, new[] { "Off", "Magenta", "Red", "Green" });
        var c = Gruppe("Colours and sharpening", 448, 100, 414, 294); y = 34;
        Regler(c, ref y, "Sharpness", "Sharpness", 0, 100, 0, v => v.ToString(), "Sharp area only. Too much makes edges shimmer."); Regler(c, ref y, "Exposure", "Exposure", -100, 100, 0, pm, "Makes the whole picture brighter or darker, like on a camera."); Regler(c, ref y, "Brightness", "Brightness", -50, 50, 0, pm, "Raises or lowers the midtones. Black and white stay the same."); Regler(c, ref y, "Contrast", "Contrast", -50, 50, 0, pm, "Difference between bright and dark."); Regler(c, ref y, "Saturation", "Saturation", -100, 100, 0, pm, "How strong the colours are. -100 = black and white.");
        c.Controls.Add(new Label { Text = "0 means unchanged. Applies on track, not in the menu.", Location = new Point(14, y + 2), Size = new Size(386, 22), ForeColor = Grau, Font = klein });
        var b = Gruppe("Anti-aliasing (DLSS) and mirrors", 448, 406, 414, 206); var m = b; y = 36;
        modus = Wahl(b, ref y, "Mode", "Dlss", 5, new[] { 5, 6, 4, 3, 2 }, new[] { "DLAA (sharpest)", "Ultra Quality (77 %)", "Quality", "Balanced", "Performance (fastest)" });
        Wahl(b, ref y, "Model in focus", "ModelFocus", 11, new[] { 11, 10, 6 }, new[] { "K (recommended)", "J", "F" }); Wahl(b, ref y, "Model outside", "ModelOutside", 6, new[] { 6, 10, 11 }, new[] { "F (recommended, faster)", "J", "K" });
        Wahl(m, ref y, "Mirrors", "Mirrors", 2, new[] { 2, 3, 1, 0 }, new[] { "Full (as in the game)", "Full only where you look", "Reduced (faster)", "Off (fastest, black)" });
        var vs = Gruppe("Quad views preview", 878, 100, 400, 646); vs.Controls.Add(new Label { Text = "Full resolution per eye", Location = new Point(14, 42), Size = new Size(170, 22) });
        rw = Zahlfeld(vs, 206, 5190); vs.Controls.Add(new Label { Text = "x", Location = new Point(290, 42), Size = new Size(14, 22) }); rh = Zahlfeld(vs, 306, 4168);
        quelle = new Label { Text = "Example: Pimax Dream Air. After your first drive the value\nof your own headset appears here.", Location = new Point(14, 72), Size = new Size(376, 38), ForeColor = Grau, Font = klein }; vs.Controls.Add(quelle);
        bild = new Vorschau { Location = new Point(14, 116), Size = new Size(372, 300), BackColor = Feld }; vs.Controls.Add(bild); tip.SetToolTip(bild, "One eye, to scale. Move the mouse to look around.");
        zahl = new Label { Location = new Point(12, 426), Size = new Size(376, 32), Font = new Font("Segoe UI Semibold", 14f) }; anteil = new Label { Location = new Point(14, 460), Size = new Size(376, 38), ForeColor = Grau, Font = klein }; balken = new Balken { Location = new Point(14, 504), Size = new Size(372, 16), BackColor = Feld }; legende = new Label { Location = new Point(14, 532), Size = new Size(376, 100), ForeColor = Grau, Font = klein }; vs.Controls.AddRange(new Control[] { zahl, anteil, balken, legende });
        var d = Gruppe("Other", 18, 624, 844, 122); y = 38; Haken(d, ref y, "Log detailed timings (for troubleshooting only)", "Measure", 0);
        d.Controls.Add(new Label { Text = "For offline racing only.", Location = new Point(14, 95), AutoSize = true, ForeColor = Akzent });
        var st = Knopf("Reset all", 430, 34, 126, 32, taste); Controls.Remove(st); d.Controls.Add(st); st.Click += delegate { if (Frage("Reset all settings to their defaults?")) { foreach (var f in standard) f(); Speichern(); } };
        var or = Knopf("Logs", 566, 34, 126, 32, taste); Controls.Remove(or); d.Controls.Add(or); or.Click += delegate { Tun(delegate { var p = Path.Combine(Mod.Hier, "Logs"); Directory.CreateDirectory(p); Process.Start(p); }); };
        var sp = Knopf("Game folder...", 702, 34, 126, 32, taste); Controls.Remove(sp); d.Controls.Add(sp); sp.Click += delegate { Waehlen(); };
        fahrt = new Label { Location = new Point(430, 76), Size = new Size(400, 22), ForeColor = Grau, Font = klein }; d.Controls.Add(fahrt);
        Controls.Add(new Label { Text = "Settings are saved right away. The first four sliders need a restart of the game, everything else works while driving.", Location = new Point(22, 758), Size = new Size(840, 24), ForeColor = Grau });
        spar.Tick += delegate { Speichern(); }; uhr.Tick += delegate { Zeigen(); }; Activated += delegate { Lesen(); Zeigen(); }; FormClosing += delegate { Speichern(); }; Lesen(); Zeigen(); uhr.Start();
    }
    NumericUpDown Zahlfeld(Panel p, int x, int def) { var n = new NumericUpDown { Location = new Point(x, 38), Size = new Size(80, 26), Minimum = 500, Maximum = 12000, Increment = 10, Value = def, BackColor = Color.FromArgb(52, 56, 64), ForeColor = Hell, BorderStyle = BorderStyle.FixedSingle, TextAlign = HorizontalAlignment.Right }; n.ValueChanged += delegate { Aufwand(); }; p.Controls.Add(n); return n; }
    Button Knopf(string t, int x, int y, int w, int h, Color f) { var b = new Button { Text = t, Location = new Point(x, y), Size = new Size(w, h), FlatStyle = FlatStyle.Flat, BackColor = f, ForeColor = Hell, Font = new Font("Segoe UI Semibold", 9f), UseVisualStyleBackColor = false }; b.FlatAppearance.BorderColor = Color.FromArgb(70, 75, 85); Controls.Add(b); return b; }
    Panel Gruppe(string t, int x, int y, int w, int h) { var p = new Panel { Location = new Point(x, y), Size = new Size(w, h), BackColor = Feld }; p.Controls.Add(new Label { Text = t, Font = new Font("Segoe UI Semibold", 10.5f), Location = new Point(12, 8), AutoSize = true }); Controls.Add(p); return p; }
    TrackBar Regler(Panel p, ref int y, string t, string k, int lo, int hi, int def, Func<int, string> f, string hilfe) {
        var l = new Label { Text = t, Location = new Point(14, y + 7), Size = new Size(108, 22) }; var w = new Label { Location = new Point(342, y + 7), Size = new Size(62, 22), TextAlign = ContentAlignment.TopRight, ForeColor = Akzent }; var b = new TrackBar { Location = new Point(122, y), Size = new Size(218, 34), AutoSize = false, Minimum = lo, Maximum = hi, TickStyle = TickStyle.None, SmallChange = 1, LargeChange = Math.Max(1, (hi - lo) / 20), BackColor = Feld };
        b.ValueChanged += delegate { w.Text = f(b.Value); Merken(k, b.Value); Aufwand(); }; tip.SetToolTip(b, hilfe); tip.SetToolTip(l, hilfe); lesen.Add(delegate { b.Value = Ini.Zahl(k, def, lo, hi); w.Text = f(b.Value); }); standard.Add(delegate { b.Value = def; }); p.Controls.AddRange(new Control[] { l, b, w }); y += 38; return b;
    }
    CheckBox Haken(Panel p, ref int y, string t, string k, int def) { var c = new CheckBox { Text = t, Location = new Point(16, y), Size = new Size(386, 26) }; c.CheckedChanged += delegate { Merken(k, c.Checked ? 1 : 0); Aufwand(); }; lesen.Add(delegate { c.Checked = Ini.Zahl(k, def, 0, 1) == 1; }); standard.Add(delegate { c.Checked = def == 1; }); p.Controls.Add(c); y += 28; return c; }
    ComboBox Wahl(Panel p, ref int y, string t, string k, int def, int[] w, string[] n) {
        var l = new Label { Text = t, Location = new Point(14, y + 4), Size = new Size(130, 22) }; var c = new ComboBox { Location = new Point(150, y), Size = new Size(250, 26), DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(52, 56, 64), ForeColor = Hell }; c.Items.AddRange(n);
        c.SelectedIndexChanged += delegate { Merken(k, w[c.SelectedIndex]); Aufwand(); }; c.MouseWheel += delegate(object s, MouseEventArgs e) { ((HandledMouseEventArgs)e).Handled = !c.DroppedDown; }; lesen.Add(delegate { int i = Array.IndexOf(w, Ini.Zahl(k, def, 0, 99)); c.SelectedIndex = i < 0 ? Array.IndexOf(w, def) : i; }); standard.Add(delegate { c.SelectedIndex = Array.IndexOf(w, def); }); p.Controls.AddRange(new Control[] { l, c }); y += 38; return c;
    }
    static readonly int[] dlss = { 5, 6, 4, 3, 2 };
    void Aufwand() {
        if (bild == null || modus == null || modus.SelectedIndex < 0) return; var g = new Groessen((int)rw.Value, (int)rh.Value, fw.Value, fh.Value, de.Value, ou.Value, dlss[modus.SelectedIndex]); double n = g.Fokus + g.Aussen;
        bild.W = (int)rw.Value; bild.H = (int)rh.Value; bild.Fw = fw.Value; bild.Fh = fh.Value; bild.De = de.Value; bild.Ou = ou.Value; bild.Rand = rand.Value; bild.Radius = ecke.Value; bild.Folgt = folgt.Checked; bild.G = g; bild.Invalidate(); balken.A = g.Aussen; balken.F = g.Fokus; balken.V = g.Voll; balken.Invalidate();
        zahl.Text = n.ToString("0.0") + " million pixels per eye"; anteil.Text = (100 * n / g.Voll).ToString("0") + " % of a full picture (" + g.Voll.ToString("0.0") + " million)" + (n > 0 && g.Voll > n ? ", " + (g.Voll / n).ToString("0.0") + "x fewer pixels" : "") + (modus.SelectedIndex > 0 ? "\nDLSS already included: it draws fewer pixels than the sizes shown." : "");
        double k = 1 - rand.Value / 50.0, sw = fw.Value * k, sh = fh.Value * k;
        legende.Text = "Grey: outside, " + g.Aussen.ToString("0.0") + " million pixels.\nOrange: sharp area, " + g.Fokus.ToString("0.0") + " million. Fully sharp: " + sw.ToString("0") + " x " + sh.ToString("0") + " % of the view.\nBrown: soft edge, fading into the outside.\nA tighter grid means a sharper picture.";
    }
    void Brille() { var s = Mod.Aufloesung(); if (s.IsEmpty || s == gelesen) return; gelesen = s; rw.Value = Math.Max(rw.Minimum, Math.Min(rw.Maximum, s.Width)); rh.Value = Math.Max(rh.Minimum, Math.Min(rh.Maximum, s.Height)); quelle.Text = "From your last drive. Type other values to try them out;\nthe real one is set in your headset software."; }
    void Fahrt() { try { fahrt.Text = Mod.LetzteFahrt(); } catch (Exception) { fahrt.Text = ""; } }
    void Merken(string k, int v) { if (laden) return; neu[k] = v; spar.Stop(); spar.Start(); }
    void Speichern() { spar.Stop(); try { foreach (var e in neu) Ini.Setzen("QuadViews", e.Key, e.Value.ToString()); neu.Clear(); } catch (Exception x) { neu.Clear(); Fehler(x); } }
    void Lesen() { if (neu.Count > 0) return; laden = true; foreach (var f in lesen) f(); laden = false; Aufwand(); }
    void Zeigen() {
        if (IsDisposed) return; bool l = Mod.Laeuft(); if (!l) { Fahrt(); Brille(); } Mod.Stand s; try { s = Mod.Pruefen(); } catch (Exception) { s = Mod.Stand.Andere; }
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
        File.WriteAllText(Path.Combine(g, Mod.Log), "12:00:00 V2 result 0 (driving, outside 6): 71.5 fps | frame median 13.95 | graphics card 13.83 p95 15.03 ms\n"); CK(Mod.LetzteFahrt() == "Last drive: 71.5 FPS", "letzte Fahrt"); CK(Mod.Aufloesung().IsEmpty, "ohne Aufloesung"); File.AppendAllText(Path.Combine(g, Mod.Log), "17:59:43 V2: 5190x4168 per eye, focus 25 % wide, 23 % high\n"); CK(Mod.Aufloesung() == new Size(5190, 4168), "Aufloesung");
        var q = new Groessen(5190, 4168, 25, 23, 100, 20, 5); CK(q.Fw == 1300 && q.Fh == 960 && q.Ow == 1040 && q.Oh == 836, "Groessen wie im Protokoll"); q = new Groessen(5190, 4168, 25, 23, 100, 11, 2); CK(q.Ow == 1300 && q.Oh == 960 && q.Fw == 1300 && Math.Abs(q.Fokus - 1300 * 960 / 4e6) < 1e-9, "Groessen auto und DLSS");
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
