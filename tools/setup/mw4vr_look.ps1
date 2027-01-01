# The look of MW4VR's windows (setup, settings, benchmark, Quest): a menu in the manner of the game's own era, as the
# film on the mod's site opens in (site/film/film.css) - weathered steel with ochre edges and hazard stripes, an orange
# title on a black tab, dark green plates, a black box for messages. All of it is drawn here; no picture of the game's.
#   . (Join-Path $PSScriptRoot 'mw4vr_look.ps1')     after the script's functions, before its window
# It brings: $hue (the colours), $dpi (the screen's scale, 1 at 100 per cent), New-Look* (the window and its parts).
# Without a compiler at hand (Add-Type fails) the parts are Windows' own in the same colours: everything works, plainer.
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$look = $false
try {
    Add-Type -ReferencedAssemblies System.Windows.Forms, System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace Mw4vr {

public static class Look {
    public static float S = 1f; // the screen's scale
    public static readonly Color Ochre = C("#b88a35"), Orange = C("#ff8a1f"), Green = C("#7dff6a"), Ink = C("#0b0c0b"),
        Plate = C("#15302a"), PlateEdge = C("#5f8f78"), PlateHead = C("#1f4a3c"), HazardA = C("#e2b028"), HazardB = C("#4a5a72"),
        Text = C("#e6eae0"), Grey = C("#7f8d85");
    static Color C(string s) { return ColorTranslator.FromHtml(s); }
    public static int Px(double n) { return (int)Math.Round(n * S); }

    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h, int attr, ref int v, int size);
    [DllImport("uxtheme.dll", CharSet = CharSet.Unicode)] static extern int SetWindowTheme(IntPtr h, string app, string ids);
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    public static void DarkTitle(IntPtr h) { try { int on = 1; DwmSetWindowAttribute(h, 20, ref on, 4); } catch { } }
    public static void DarkBars(IntPtr h) { try { SetWindowTheme(h, "DarkMode_Explorer", null); } catch { } }
    public static void Sharp() { try { SetProcessDPIAware(); } catch { } }

    // worn steel: a grain and a crosshatch over a shade from light to dark, some rust
    static Bitmap grain;
    static Bitmap Grain() {
        if (grain != null) return grain;
        Bitmap b = new Bitmap(144, 144);
        Random r = new Random(4);
        for (int y = 0; y < 144; y++) for (int x = 0; x < 144; x++) {
            int a = r.Next(46);
            bool hi = (x + y) % 9 < 1, lo = (x - y + 144) % 9 < 1;
            b.SetPixel(x, y, hi ? Color.FromArgb(22, 255, 255, 255) : lo ? Color.FromArgb(70, 0, 0, 0) : Color.FromArgb(a, 0, 0, 0));
        }
        return grain = b;
    }
    public static void Steel(Graphics g, Rectangle r, bool across) {
        if (r.Width < 2 || r.Height < 2) return;
        using (LinearGradientBrush b = new LinearGradientBrush(r, C("#5d5f55"), C("#2a2c29"), across ? 90f : 0f)) g.FillRectangle(b, r);
        GraphicsState st = g.Save();
        g.SetClip(r, CombineMode.Intersect);
        for (int i = 0; i < 2; i++) {
            Rectangle e = new Rectangle(r.X + r.Width * (i * 55 + 5) / 100, r.Y + r.Height * (i * 45 - 10) / 100, Math.Max(8, r.Width * 45 / 100), Math.Max(8, r.Height * 75 / 100));
            using (GraphicsPath p = new GraphicsPath()) {
                p.AddEllipse(e);
                using (PathGradientBrush b = new PathGradientBrush(p)) {
                    b.CenterColor = Color.FromArgb(96, 106, 63, 28);
                    b.SurroundColors = new Color[] { Color.FromArgb(0, 106, 63, 28) };
                    g.FillPath(b, p);
                }
            }
        }
        using (TextureBrush t = new TextureBrush(Grain())) g.FillRectangle(t, r);
        g.Restore(st);
    }
    public static void Hazard(Graphics g, Rectangle r, int step, Color a, Color b) {
        if (r.Width < 2 || r.Height < 2) return;
        GraphicsState st = g.Save();
        g.SetClip(r, CombineMode.Intersect);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using (SolidBrush f = new SolidBrush(b)) g.FillRectangle(f, r);
        using (SolidBrush f = new SolidBrush(a))
            for (int x = r.Left - r.Height - 2 * step; x < r.Right + r.Height; x += 2 * step)
                g.FillPolygon(f, new Point[] { new Point(x, r.Bottom), new Point(x + step, r.Bottom), new Point(x + step + r.Height, r.Top), new Point(x + r.Height, r.Top) });
        g.Restore(st);
        using (Pen p = new Pen(Ink, Px(2))) g.DrawRectangle(p, r);
    }
    public static void Bolt(Graphics g, int x, int y) {
        int n = Px(4);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using (SolidBrush b = new SolidBrush(C("#1f1f1c"))) g.FillEllipse(b, x - n, y - n, 2 * n, 2 * n);
        n = Px(2.6);
        using (SolidBrush b = new SolidBrush(C("#b5b4a6"))) g.FillEllipse(b, x - n, y - n, 2 * n, 2 * n);
    }
    // a rectangle with its corners cut off
    public static GraphicsPath Cut(RectangleF r, float c) {
        GraphicsPath p = new GraphicsPath();
        p.AddPolygon(new PointF[] { new PointF(r.Left + c, r.Top), new PointF(r.Right - c, r.Top), new PointF(r.Right, r.Top + c), new PointF(r.Right, r.Bottom - c),
            new PointF(r.Right - c, r.Bottom), new PointF(r.Left + c, r.Bottom), new PointF(r.Left, r.Bottom - c), new PointF(r.Left, r.Top + c) });
        return p;
    }
    public static GraphicsPath Round(RectangleF r, float d) {
        GraphicsPath p = new GraphicsPath();
        p.AddArc(r.Left, r.Top, d, d, 180, 90); p.AddArc(r.Right - d, r.Top, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); p.AddArc(r.Left, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }
    // what lies behind a part whose shape is no rectangle
    public static void Behind(Graphics g, Control c, Action<Control, PaintEventArgs> paint) {
        if (c.Parent == null) return;
        GraphicsState st = g.Save();
        g.TranslateTransform(-c.Left, -c.Top);
        using (PaintEventArgs e = new PaintEventArgs(g, c.Bounds)) paint(c.Parent, e);
        g.Restore(st);
    }
}

// The window: the title's bar above, a rail at each side, a deck of steel below for the messages and buttons.
public class Shell : Form {
    public string Title = "";
    public int Deck = 0; // the deck's height, pixels (0: a narrow bar)
    public Font TitleFont;
    Bitmap drawn; Size was; int wasDeck;
    public Shell() { SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true); }
    public static int Edge { get { return Look.Px(5); } }
    public static int Bar { get { return Look.Px(44); } }
    public static int Rail { get { return Look.Px(26); } }
    public Rectangle Inner { get { // what is left for the plates
        int low = Math.Max(Deck, Look.Px(16));
        return new Rectangle(Rail + Edge, Bar + Edge, Math.Max(10, ClientSize.Width - 2 * (Rail + Edge)), Math.Max(10, ClientSize.Height - Bar - low - 2 * Edge)); } }
    public Rectangle DeckArea { get { Rectangle i = Inner; return new Rectangle(Rail + Edge, i.Bottom + Edge, i.Width, Math.Max(10, ClientSize.Height - i.Bottom - Edge)); } }
    protected override void OnPaintBackground(PaintEventArgs e) { }
    protected override void OnPaint(PaintEventArgs e) {
        if (ClientSize.Width < 50 || ClientSize.Height < 50) return;
        if (drawn == null || was != ClientSize || wasDeck != Deck) {
            if (drawn != null) drawn.Dispose();
            drawn = new Bitmap(ClientSize.Width, ClientSize.Height, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
            was = ClientSize; wasDeck = Deck;
            using (Graphics g = Graphics.FromImage(drawn)) Draw(g);
        }
        e.Graphics.DrawImage(drawn, e.ClipRectangle, e.ClipRectangle, GraphicsUnit.Pixel);
    }
    void Draw(Graphics g) {
        int w = ClientSize.Width, h = ClientSize.Height;
        Rectangle i = Inner;
        using (SolidBrush b = new SolidBrush(BackColor)) g.FillRectangle(b, 0, 0, w, h);
        Look.Steel(g, new Rectangle(0, 0, Rail, h), false);
        Look.Steel(g, new Rectangle(w - Rail, 0, Rail, h), false);
        Look.Steel(g, new Rectangle(0, i.Bottom, w, h - i.Bottom), true);
        Look.Steel(g, new Rectangle(0, 0, w, Bar), true);
        // the ochre edge about the plates, dark to both sides
        Rectangle o = Rectangle.Inflate(i, Edge, Edge);
        using (Pen p = new Pen(Look.Ochre, Edge)) { p.Alignment = PenAlignment.Inset; g.DrawRectangle(p, o); }
        using (Pen p = new Pen(Look.Ink, Math.Max(1, Look.Px(1)))) { g.DrawRectangle(p, o); g.DrawRectangle(p, i); }
        using (Pen p = new Pen(Color.FromArgb(150, Look.Ochre), Math.Max(1, Look.Px(1)))) g.DrawRectangle(p, Look.Px(3), Look.Px(3), w - Look.Px(7), h - Look.Px(7));
        int s = Look.Px(10), m = (Rail - s) / 2;
        Rectangle z = new Rectangle(m, i.Top + Look.Px(18), s, Math.Max(0, i.Height - Look.Px(36)));
        Look.Hazard(g, z, Look.Px(9), Look.HazardA, Look.HazardB);
        Look.Hazard(g, new Rectangle(w - m - s, z.Y, s, z.Height), Look.Px(9), Look.HazardA, Look.HazardB);
        foreach (int y in new int[] { Look.Px(14), h - Look.Px(14) }) { Look.Bolt(g, Look.Px(14), y); Look.Bolt(g, w - Look.Px(14), y); }
        // the title's tab, hazard stripes at both sides of it
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        Font f = TitleFont ?? Font;
        SizeF t = g.MeasureString(Title, f);
        int tw = (int)t.Width + Look.Px(64);
        Rectangle tab = new Rectangle((w - tw) / 2, 0, tw, Bar - Look.Px(5));
        int side = tab.Left - Look.Px(60);
        if (side > Look.Px(40)) {
            Look.Hazard(g, new Rectangle(Look.Px(34), Look.Px(15), side, Look.Px(11)), Look.Px(9), Look.HazardA, Look.HazardB);
            Look.Hazard(g, new Rectangle(w - Look.Px(34) - side, Look.Px(15), side, Look.Px(11)), Look.Px(9), Look.HazardA, Look.HazardB);
        }
        using (LinearGradientBrush b = new LinearGradientBrush(tab, Color.FromArgb(35, 37, 33), Color.FromArgb(14, 15, 13), 90f)) g.FillRectangle(b, tab);
        using (Pen p = new Pen(Color.FromArgb(74, 75, 67), Look.Px(2))) g.DrawLines(p, new Point[] { new Point(tab.Left, 0), new Point(tab.Left, tab.Bottom), new Point(tab.Right, tab.Bottom), new Point(tab.Right, 0) });
        float tx = tab.Left + (tab.Width - t.Width) / 2, ty = tab.Top + (tab.Height - t.Height) / 2;
        using (SolidBrush b = new SolidBrush(Color.FromArgb(38, 255, 106, 0)))
            for (int dx = -2; dx <= 2; dx += 2) for (int dy = -2; dy <= 2; dy += 2) g.DrawString(Title, f, b, tx + dx, ty + dy);
        using (SolidBrush b = new SolidBrush(Look.Orange)) g.DrawString(Title, f, b, tx, ty);
    }
}

// A dark green plate; with a Heading: a lighter band at its top, the heading on it in orange.
public class Plate : Panel {
    public string Heading = "";
    public Font HeadingFont;
    public Plate() {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        BackColor = Look.Plate;
    }
    protected override void OnPaint(PaintEventArgs e) {
        Graphics g = e.Graphics;
        if (Heading != "") {
            Rectangle r = new Rectangle(0, 0, Width, Look.Px(25));
            using (LinearGradientBrush b = new LinearGradientBrush(r, Look.PlateHead, Look.Plate, 90f)) g.FillRectangle(b, r);
            TextRenderer.DrawText(g, Heading, HeadingFont ?? Font, new Rectangle(Look.Px(9), 0, Width - Look.Px(18), r.Height), Look.Orange,
                TextFormatFlags.PreserveGraphicsTranslateTransform | TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        }
        using (Pen p = new Pen(Look.Ink, Look.Px(2))) { p.Alignment = PenAlignment.Inset; g.DrawRectangle(p, 0, 0, Width, Height); }
        using (Pen p = new Pen(Look.PlateEdge, Math.Max(1, Look.Px(1)))) g.DrawRectangle(p, Look.Px(2), Look.Px(2), Width - 2 * Look.Px(2) - 1, Height - 2 * Look.Px(2) - 1);
    }
}

// The black box with the light round edge the messages stand in.
public class Screen : Panel {
    public Screen() {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        BackColor = Color.FromArgb(5, 8, 6);
    }
    protected override void OnPaintBackground(PaintEventArgs e) { }
    protected override void OnPaint(PaintEventArgs e) {
        Graphics g = e.Graphics;
        Look.Behind(g, this, delegate(Control c, PaintEventArgs a) { InvokePaintBackground(c, a); InvokePaint(c, a); });
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using (GraphicsPath p = Look.Round(new RectangleF(1, 1, Width - 3, Height - 3), Look.Px(12))) {
            using (SolidBrush b = new SolidBrush(BackColor)) g.FillPath(b, p);
            using (Pen n = new Pen(Color.FromArgb(205, 212, 200), Look.Px(2))) g.DrawPath(n, p);
        }
    }
}

// Look: 0 a button as on the game's screens, 1 the launch button, 2 a line of the main menu (Chosen: it glows)
public class PushButton : Button {
    public int Kind = 0;
    bool over, down, chosen;
    public bool Chosen { get { return chosen; } set { chosen = value; Invalidate(); } }
    public PushButton() { SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true); }
    protected override void OnMouseEnter(EventArgs e) { over = true; Invalidate(); base.OnMouseEnter(e); }
    protected override void OnMouseLeave(EventArgs e) { over = false; down = false; Invalidate(); base.OnMouseLeave(e); }
    protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
    protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
    protected override void OnEnabledChanged(EventArgs e) { over = false; down = false; Invalidate(); base.OnEnabledChanged(e); }
    protected override void OnPaintBackground(PaintEventArgs e) { }
    protected override void OnPaint(PaintEventArgs e) {
        Graphics g = e.Graphics;
        Look.Behind(g, this, delegate(Control c, PaintEventArgs a) { InvokePaintBackground(c, a); InvokePaint(c, a); });
        g.SmoothingMode = SmoothingMode.AntiAlias;
        Rectangle all = new Rectangle(0, 0, Width, Height);
        bool focus = Focused && ShowFocusCues;
        TextFormatFlags how = TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix;
        if (Kind == 2) { Line(g, all, focus); return; }
        float c1 = Kind == 1 ? Look.Px(5) : Math.Min(Look.Px(9), Height / 3f);
        using (GraphicsPath p = Look.Cut(new RectangleF(1, 1, Width - 3, Height - 3), c1)) {
            Color a = Color.FromArgb(91, 110, 100), b = Color.FromArgb(34, 48, 42);
            if (Kind == 1) { a = Color.FromArgb(150, 24, 16); b = Color.FromArgb(72, 8, 6); }
            if (over) { a = ControlPaint.Light(a, .35f); b = ControlPaint.Light(b, .25f); }
            if (down) { Color t = a; a = b; b = t; }
            if (!Enabled) { a = Color.FromArgb(50, 58, 54); b = Color.FromArgb(32, 38, 35); }
            using (LinearGradientBrush f = new LinearGradientBrush(all, a, b, 90f)) g.FillPath(f, p);
            if (Kind == 1 && Enabled) {
                GraphicsState st = g.Save();
                g.SetClip(p, CombineMode.Intersect);
                int z = Math.Min(Look.Px(24), Width / 6);
                Look.Hazard(g, new Rectangle(0, 0, z, Height), Look.Px(8), Color.FromArgb(214, 34, 20), Color.FromArgb(30, 8, 6));
                Look.Hazard(g, new Rectangle(Width - z, 0, z, Height), Look.Px(8), Color.FromArgb(214, 34, 20), Color.FromArgb(30, 8, 6));
                g.Restore(st);
            }
            using (Pen n = new Pen(Look.Ink, Look.Px(3))) g.DrawPath(n, p);
            using (Pen n = new Pen(!Enabled ? Color.FromArgb(84, 94, 88) : focus ? Look.Orange : Color.FromArgb(170, 184, 172), Math.Max(1f, 1.3f * Look.S))) g.DrawPath(n, p);
        }
        Color ink = !Enabled ? Look.Grey : over ? Color.White : Look.Text;
        if (Enabled) { Rectangle r = all; r.Offset(Look.Px(1), Look.Px(1)); TextRenderer.DrawText(g, Text, Font, r, Look.Ink, how); }
        TextRenderer.DrawText(g, Text, Font, all, ink, how);
    }
    void Line(Graphics g, Rectangle r, bool focus) {
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        using (StringFormat f = new StringFormat(StringFormatFlags.NoWrap)) {
            f.Alignment = StringAlignment.Center; f.LineAlignment = StringAlignment.Center; f.Trimming = StringTrimming.EllipsisCharacter;
            if (chosen || over) using (SolidBrush b = new SolidBrush(Color.FromArgb(chosen ? 26 : 12, 61, 255, 42)))
                for (int x = -3; x <= 3; x++) for (int y = -3; y <= 3; y++) if (x * x + y * y < 12)
                    g.DrawString(Text, Font, b, new RectangleF(x * Look.S, y * Look.S, r.Width, r.Height), f);
            using (SolidBrush b = new SolidBrush(chosen ? Color.FromArgb(226, 255, 220) : over ? Look.Green : Color.FromArgb(92, 190, 82))) g.DrawString(Text, Font, b, r, f);
        }
        if (focus) using (Pen p = new Pen(Look.Orange)) { p.DashStyle = DashStyle.Dot; g.DrawRectangle(p, 1, 1, r.Width - 3, r.Height - 3); }
    }
}

// A box to tick: black with a light edge, orange when chosen. Its text breaks into lines; Tall: the height it needs.
public class Tick : CheckBox {
    bool over;
    const TextFormatFlags How = TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix | TextFormatFlags.TextBoxControl;
    public Tick() { SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true); }
    public int Tall(string text, int width) { return TextRenderer.MeasureText(text, Font, new Size(width - Look.Px(22), 10000), How).Height; }
    protected override void OnMouseEnter(EventArgs e) { over = true; Invalidate(); base.OnMouseEnter(e); }
    protected override void OnMouseLeave(EventArgs e) { over = false; Invalidate(); base.OnMouseLeave(e); }
    protected override void OnPaint(PaintEventArgs e) {
        Graphics g = e.Graphics;
        g.Clear(BackColor);
        int n = Look.Px(13), line = TextRenderer.MeasureText(g, "X", Font).Height, y = Math.Max(0, (line - n) / 2);
        Rectangle r = new Rectangle(0, y, n, n);
        using (SolidBrush b = new SolidBrush(Color.Black)) g.FillRectangle(b, r);
        Color edge = !Enabled ? Color.FromArgb(70, 92, 82) : over || (Focused && ShowFocusCues) ? Look.Orange : Color.FromArgb(196, 205, 192);
        using (Pen p = new Pen(edge, Math.Max(1, Look.Px(1)))) g.DrawRectangle(p, r);
        if (Checked) {
            Rectangle i = Rectangle.Inflate(r, -Look.Px(3), -Look.Px(3)); i.Width++; i.Height++;
            using (SolidBrush b = new SolidBrush(Enabled ? Color.FromArgb(255, 106, 24) : Color.FromArgb(110, 82, 56))) g.FillRectangle(b, i);
        }
        TextRenderer.DrawText(g, Text, Font, new Rectangle(Look.Px(20), 0, Width - Look.Px(20), Height), Enabled ? ForeColor : Look.Grey, How);
    }
}

// A list to choose from, closed: black with a light arrow on a steel button. (The opened list's lines: OnDrawItem.)
public class Choice : ComboBox {
    public Choice() {
        DropDownStyle = ComboBoxStyle.DropDownList; DrawMode = DrawMode.OwnerDrawFixed;
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
    }
    const TextFormatFlags How = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix;
    protected override void OnFontChanged(EventArgs e) { base.OnFontChanged(e); ItemHeight = Font.Height + Look.Px(3); }
    protected override void OnSelectedIndexChanged(EventArgs e) { Invalidate(); base.OnSelectedIndexChanged(e); }
    protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
    protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
    protected override void OnDrawItem(DrawItemEventArgs e) {
        bool on = (e.State & DrawItemState.Selected) != 0;
        using (SolidBrush b = new SolidBrush(on ? Color.FromArgb(38, 74, 130) : BackColor)) e.Graphics.FillRectangle(b, e.Bounds);
        if (e.Index >= 0) TextRenderer.DrawText(e.Graphics, GetItemText(Items[e.Index]), Font, e.Bounds, on ? Color.White : ForeColor, How);
    }
    protected override void OnPaint(PaintEventArgs e) {
        Graphics g = e.Graphics;
        g.Clear(BackColor);
        int n = Math.Min(Height, Look.Px(20));
        Rectangle b = new Rectangle(Width - n, 0, n, Height);
        using (LinearGradientBrush f = new LinearGradientBrush(b, Color.FromArgb(91, 110, 100), Color.FromArgb(34, 48, 42), 90f)) g.FillRectangle(f, b);
        TextRenderer.DrawText(g, Text, Font, new Rectangle(0, 0, Width - n, Height), Enabled ? ForeColor : Look.Grey, How);
        using (Pen p = new Pen(Focused ? Look.Orange : Color.FromArgb(100, 100, 100))) { g.DrawRectangle(p, 0, 0, Width - 1, Height - 1); g.DrawLine(p, b.Left, 0, b.Left, Height); }
        g.SmoothingMode = SmoothingMode.AntiAlias;
        float x = b.Left + n / 2f, y = Height / 2f, a = 4 * Look.S;
        using (SolidBrush f = new SolidBrush(Look.Text)) g.FillPolygon(f, new PointF[] { new PointF(x - a, y - a / 2), new PointF(x + a, y - a / 2), new PointF(x, y + a * .7f) });
    }
}

// A slider of whole steps: a black groove, filled in orange up to a steel handle.
public class Slider : Control {
    int low = 0, high = 100, now = 0;
    public int Step = 10;
    public event EventHandler ValueChanged;
    public Slider() {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
        TabStop = true;
    }
    public int Minimum { get { return low; } set { low = value; Value = now; } }
    public int Maximum { get { return high; } set { high = value; Value = now; } }
    public int Value { get { return now; } set {
        int v = Math.Max(low, Math.Min(high, value));
        if (v == now) return;
        now = v; Invalidate();
        if (ValueChanged != null) ValueChanged(this, EventArgs.Empty); } }
    int Half { get { return Look.Px(5); } }
    void Take(int x) { Value = low + (int)Math.Round((x - Half) * (double)(high - low) / Math.Max(1, Width - 2 * Half) / Step) * Step; }
    protected override void OnMouseDown(MouseEventArgs e) { Focus(); if (e.Button == MouseButtons.Left) Take(e.X); base.OnMouseDown(e); }
    protected override void OnMouseMove(MouseEventArgs e) { if (e.Button == MouseButtons.Left) Take(e.X); base.OnMouseMove(e); }
    protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
    protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
    protected override bool IsInputKey(Keys k) { return k == Keys.Left || k == Keys.Right || k == Keys.Up || k == Keys.Down || base.IsInputKey(k); }
    protected override void OnKeyDown(KeyEventArgs e) {
        if (!e.Control) {
            if (e.KeyCode == Keys.Left || e.KeyCode == Keys.Down) Value = now - Step;
            else if (e.KeyCode == Keys.Right || e.KeyCode == Keys.Up) Value = now + Step;
            else if (e.KeyCode == Keys.Home) Value = low;
            else if (e.KeyCode == Keys.End) Value = high;
        }
        base.OnKeyDown(e);
    }
    protected override void OnPaint(PaintEventArgs e) {
        Graphics g = e.Graphics;
        g.Clear(BackColor);
        int x = Half + (int)((Width - 2 * Half) * (double)(now - low) / Math.Max(1, high - low)), y = Height / 2, t = Look.Px(3);
        Rectangle r = new Rectangle(0, y - t, Width - 1, 2 * t);
        using (SolidBrush b = new SolidBrush(Look.Ink)) g.FillRectangle(b, r);
        using (SolidBrush b = new SolidBrush(Look.Orange)) g.FillRectangle(b, 0, y - t, x, 2 * t);
        using (Pen p = new Pen(Look.PlateEdge)) g.DrawRectangle(p, r);
        Rectangle k = new Rectangle(x - Half, y - Look.Px(9), 2 * Half - 1, Look.Px(18));
        using (LinearGradientBrush b = new LinearGradientBrush(k, Color.FromArgb(150, 160, 150), Color.FromArgb(60, 72, 66), 90f)) g.FillRectangle(b, k);
        using (Pen p = new Pen(Focused ? Look.Orange : Look.Text)) g.DrawRectangle(p, k);
    }
}
}
'@
    [Mw4vr.Look]::Sharp() # (before anything of Windows' own drawing is asked for: later it does not take)
    $look = $true
} catch { $look = $false }
$lookScreen = [Drawing.Graphics]::FromHwnd([IntPtr]::Zero)
$dpi = $lookScreen.DpiX / 96.0 # (1 where Windows goes on stretching the window)
$lookScreen.Dispose()
if ($look) { [Mw4vr.Look]::S = $dpi }
[Windows.Forms.Application]::EnableVisualStyles()

function Get-Hue([string]$Hex) { return [Drawing.ColorTranslator]::FromHtml($Hex) }
$hue = @{
    Bg = Get-Hue '#0d1512'; Plate = Get-Hue '#15302a'; Field = Get-Hue '#050806'; Steel = Get-Hue '#3a3c3a'
    Text = Get-Hue '#e6eae0'; Dim = Get-Hue '#9db3a7'; Good = Get-Hue '#7dff6a'; Orange = Get-Hue '#ff8a1f'
    Amber = Get-Hue '#ffc54d'; Bad = Get-Hue '#ff8270'
}
function New-LookFont([double]$Size, [switch]$Bold, [string]$Face = 'Tahoma') {
    return (New-Object Drawing.Font($Face, $Size, $(if ($Bold) { [Drawing.FontStyle]::Bold } else { [Drawing.FontStyle]::Regular })))
}

# the window; $Title stands on its tab
function New-LookWindow([string]$Text, [string]$Title) {
    if ($look) { $w = New-Object Mw4vr.Shell; $w.Title = $Title; $w.TitleFont = New-LookFont 13 -Bold -Face 'Verdana' } else { $w = New-Object Windows.Forms.Form }
    $w.Text = $Text
    $w.AutoScaleMode = 'None' # (every place is reckoned with the screen's scale)
    $w.StartPosition = 'CenterScreen'
    $w.Font = New-LookFont 9
    $w.BackColor = $hue.Bg; $w.ForeColor = $hue.Text
    if ($look) { [Mw4vr.Look]::DarkTitle($w.Handle) }
    return $w
}
# where the plates go and where the deck is, for a deck that tall (pixels)
function Get-LookArea($Window, [int]$Deck) {
    if ($look) { $Window.Deck = $Deck; return @($Window.Inner, $Window.DeckArea) }
    $s = $Window.ClientSize
    return @((New-Object Drawing.Rectangle(0, 0, $s.Width, ($s.Height - $Deck))), (New-Object Drawing.Rectangle(0, ($s.Height - $Deck), $s.Width, $Deck)))
}
function New-LookPlate([string]$Heading = '') {
    if ($look) { $p = New-Object Mw4vr.Plate; $p.Heading = $Heading; $p.HeadingFont = New-LookFont 9 -Bold -Face 'Verdana' }
    else {
        $p = New-Object Windows.Forms.Panel
        if ($Heading) { $l = New-Object Windows.Forms.Label; $l.Text = $Heading; $l.ForeColor = $hue.Orange; $l.Dock = 'Top'; $p.Controls.Add($l) }
    }
    $p.BackColor = $hue.Plate
    return $p
}
# -Kind Launch: the red one that starts the work; Line: a line of a menu
function New-LookButton([string]$Text, [ValidateSet('Plain', 'Launch', 'Line')][string]$Kind = 'Plain') {
    if ($look) { $b = New-Object Mw4vr.PushButton; $b.Kind = @{ Plain = 0; Launch = 1; Line = 2 }[$Kind] }
    else {
        $b = New-Object Windows.Forms.Button
        $b.FlatStyle = 'Flat'; $b.UseVisualStyleBackColor = $false
        $b.BackColor = if ($Kind -eq 'Launch') { Get-Hue '#7a120c' } else { $hue.Steel }
        $b.ForeColor = $hue.Text
    }
    $b.Text = $Text
    $b.Font = if ($Kind -eq 'Plain') { New-LookFont 8 -Bold -Face 'Verdana' } else { New-LookFont 10 -Bold -Face 'Verdana' }
    return $b
}
function New-LookTick([string]$Text, [bool]$On = $false) {
    $c = if ($look) { New-Object Mw4vr.Tick } else { New-Object Windows.Forms.CheckBox }
    $c.Text = $Text; $c.Checked = $On; $c.BackColor = $hue.Plate; $c.ForeColor = $hue.Text
    return $c
}
function New-LookField([string]$Text = '') {
    $t = New-Object Windows.Forms.TextBox
    $t.BorderStyle = 'FixedSingle'; $t.BackColor = $hue.Field; $t.ForeColor = $hue.Text; $t.Text = $Text
    return $t
}
function New-LookChoice {
    if ($look) { $c = New-Object Mw4vr.Choice } else { $c = New-Object Windows.Forms.ComboBox; $c.DropDownStyle = 'DropDownList'; $c.FlatStyle = 'Flat' }
    $c.BackColor = $hue.Field; $c.ForeColor = $hue.Text
    return $c
}
# a slider from $Low to $High in steps of $Step
function New-LookSlider([int]$Low, [int]$High, [int]$Step) {
    if ($look) { $c = New-Object Mw4vr.Slider; $c.Step = $Step }
    else { $c = New-Object Windows.Forms.TrackBar; $c.AutoSize = $false; $c.TickStyle = 'None'; $c.SmallChange = $Step; $c.LargeChange = $Step }
    $c.Maximum = $High; $c.Minimum = $Low; $c.BackColor = $hue.Plate
    return $c
}
# the box for messages with $Inside (a text box, a label) in it; Set-LookScreen puts both in their place
function New-LookScreen($Inside) {
    $p = if ($look) { New-Object Mw4vr.Screen } else { New-Object Windows.Forms.Panel }
    $p.BackColor = $hue.Field
    $Inside.BackColor = $hue.Field; $Inside.ForeColor = $hue.Good
    if ($Inside -is [Windows.Forms.TextBox]) { $Inside.BorderStyle = 'None'; if ($look -and $Inside.Multiline) { [Mw4vr.Look]::DarkBars($Inside.Handle) } }
    $p.Controls.Add($Inside)
    return $p
}
function Set-LookScreen($Box, [int]$X, [int]$Y, [int]$Width, [int]$Height) {
    $Box.SetBounds($X, $Y, $Width, $Height)
    $m = [int](7 * $dpi)
    $Box.Controls[0].SetBounds($m, $m, [Math]::Max(10, $Width - 2 * $m), [Math]::Max(10, $Height - 2 * $m))
}
# a test's picture of a window
function Save-LookPicture($Window, [string]$Path) {
    $bmp = New-Object Drawing.Bitmap($Window.Width, $Window.Height)
    $Window.DrawToBitmap($bmp, (New-Object Drawing.Rectangle(0, 0, $Window.Width, $Window.Height)))
    $bmp.Save($Path); $bmp.Dispose()
}
