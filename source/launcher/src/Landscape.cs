// Landscape.cs: the blocky landscape behind the launcher, invented here from noise. No picture of Minecraft is used.
// Each face points into a small colour sheet; light, shadow, fog and lamps are part of the key, so day turns to night by repainting the sheet only.
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Media.Media3D;
namespace MCUnrealLauncher;

struct V3(double r, double g, double b)
{
    public double R = r, G = g, B = b;
    public static V3 Hex(uint c) => new(Lin((c >> 16 & 255) / 255.0), Lin((c >> 8 & 255) / 255.0), Lin((c & 255) / 255.0));
    static double Lin(double v) => Math.Pow(v, 2.2);
    public static V3 operator *(V3 a, V3 b) => new(a.R * b.R, a.G * b.G, a.B * b.B);
    public static V3 operator *(V3 a, double f) => new(a.R * f, a.G * f, a.B * f);
    public static V3 operator +(V3 a, V3 b) => new(a.R + b.R, a.G + b.G, a.B + b.B);
    public static V3 Mix(V3 a, V3 b, double t) => a * (1 - t) + b * t;
    static byte Out(double v) => (byte)Math.Clamp(Math.Pow(Math.Max(0, v / (1 + 0.18 * v)), 1 / 2.2) * 255 * 1.04, 0, 255);
    public Color Color(double a = 1) => System.Windows.Media.Color.FromArgb((byte)(a * 255), Out(R), Out(G), Out(B));
}

/// The colours of one moment. Time 0 = midnight, 0.25 = sunrise, 0.5 = noon, 0.75 = sunset.
struct Moment
{
    public V3 Top, Low, Fog, Sun, Shade; public double Night, SunX, SunY, Time;
    record struct Mark(double T, uint Top, uint Low, uint Fog, uint Sun, double Power, uint Shade, double Fill, double Night);
    static readonly Mark[] Marks =
    [
        new(0.00, 0x070B1E, 0x1B2B52, 0x1A2A50, 0x9DB8FF, 0.34, 0x33498A, 0.50, 1.0),
        new(0.18, 0x0B1230, 0x31406F, 0x2C3B68, 0x9DB8FF, 0.32, 0x3A4F8C, 0.52, 1.0),
        new(0.24, 0x2B3A72, 0xF09A72, 0xB98A92, 0xFFB07A, 0.85, 0x7077A8, 0.66, 0.55),
        new(0.30, 0x4C86C9, 0xFFD9AE, 0xDCCDC4, 0xFFE0B0, 1.35, 0x94A9D0, 0.70, 0.0),
        new(0.50, 0x3F8EDC, 0xC6E6F7, 0xBFDDEE, 0xFFF6E2, 1.55, 0x9FC0E6, 0.74, 0.0),
        new(0.66, 0x4A83C6, 0xFFE2B4, 0xE4D0BC, 0xFFDDA4, 1.45, 0x9BAFD2, 0.70, 0.0),
        new(0.74, 0x3B4688, 0xFF9E62, 0xD28F7E, 0xFF9F5C, 1.15, 0x8478A8, 0.66, 0.35),
        new(0.79, 0x1F2558, 0xC0647A, 0x7A5480, 0xE88A8A, 0.45, 0x565C98, 0.58, 0.85),
        new(0.85, 0x0B1230, 0x34406F, 0x2A3563, 0x9DB8FF, 0.32, 0x3A4F8C, 0.52, 1.0),
        new(1.00, 0x070B1E, 0x1B2B52, 0x1A2A50, 0x9DB8FF, 0.34, 0x33498A, 0.50, 1.0),
    ];
    public static Moment At(double t)
    {
        t -= Math.Floor(t); int i = 0; while (Marks[i + 1].T < t) ++i; var a = Marks[i]; var b = Marks[i + 1]; double f = (t - a.T) / (b.T - a.T); f = f * f * (3 - 2 * f);
        V3 M(uint x, uint y) => V3.Mix(V3.Hex(x), V3.Hex(y), f); double N(double x, double y) => x + (y - x) * f;
        double day = (t - 0.22) / 0.56, night = t > 0.78 ? (t - 0.78) / 0.44 : (t + 0.22) / 0.44, p = day is >= 0 and <= 1 ? day : night, ang = Math.PI * Math.Clamp(p, 0, 1);
        return new Moment { Time = t, Top = M(a.Top, b.Top), Low = M(a.Low, b.Low), Fog = M(a.Fog, b.Fog), Sun = M(a.Sun, b.Sun) * N(a.Power, b.Power), Shade = M(a.Shade, b.Shade) * N(a.Fill, b.Fill), Night = N(a.Night, b.Night), SunX = -Math.Cos(ang), SunY = Math.Sin(ang) };
    }
}

class Landscape
{
    enum M : byte { Grass1, Grass2, Grass3, Meadow, Soil1, Soil2, Rock1, Rock2, Rock3, Snow, Sand, Trunk, Leaf1, Leaf2, Leaf3, Pine1, Pine2, Birch, Wood1, Wood2, Roof1, Roof2, Window, Lamp, Red, Yellow, White, Cloud, Water }
    static readonly uint[] Albedo = [0x6FA648, 0x79AF4E, 0x659B43, 0x93B653, 0x8A6545, 0x7A583C, 0x85888E, 0x787B82, 0x93959A, 0xF3F6FB, 0xDCC990, 0x6B4E36, 0x4F8F3C, 0x5C9C43, 0x437F37, 0x2F6B4A, 0x397754, 0xD9A441, 0xB08455, 0x9C7347, 0xA8503F, 0x934436, 0xF6D79A, 0xFFE0A0, 0xE05B52, 0xF4CF58, 0xF5F2EA, 0xFFFFFF, 0x2E7FA8];
    const int Near = 44, Far = -230, Side = 170, Cell = 4, Rows = 16, Wide = 1024, Per = Wide / Cell; const double Lake = 4;
    readonly int[,] ground = new int[2 * Side + 1, Near - Far + 1]; readonly float[,] top = new float[2 * Side + 1, Near - Far + 1]; readonly bool[,] taken = new bool[2 * Side + 1, Near - Far + 1];
    readonly Dictionary<int, int> keys = []; readonly List<(int Mat, int Dir, int Fog, int Sun, int Lamp)> cells = []; readonly List<(double X, double Y, double Z)> lamps = []; readonly Random dice = new(20264);
    class Net { public Point3DCollection P = []; public PointCollection T = []; public Int32Collection I = []; public List<(int Key, double S)> K = []; }
    readonly Net land = new(); public readonly List<(GeometryModel3D Model, TranslateTransform3D Move, double X, double Speed)> Clouds = [];
    public GeometryModel3D Land; public WriteableBitmap Sheet; int[] ink; public int Faces;
    public static readonly Point3D Eye = new(0, 27, 52); public static readonly Vector3D Look = new(0, -0.17, -1); public const double View = 58;

    static double Hash(int x, int z, int s) { unchecked { uint h = (uint)(x * 374761393 + z * 668265263 + s * 974634777); h = (h ^ (h >> 13)) * 1274126177; return ((h ^ (h >> 16)) & 0xFFFFFF) / 16777216.0; } }
    static double Noise(double x, double z, int s) { int i = (int)Math.Floor(x), j = (int)Math.Floor(z); double f = x - i, g = z - j; f = f * f * (3 - 2 * f); g = g * g * (3 - 2 * g); return (Hash(i, j, s) * (1 - f) + Hash(i + 1, j, s) * f) * (1 - g) + (Hash(i, j + 1, s) * (1 - f) + Hash(i + 1, j + 1, s) * f) * g; }
    static double Fbm(double x, double z, int s) => Noise(x, z, s) * 0.55 + Noise(x * 2.1, z * 2.1, s + 1) * 0.28 + Noise(x * 4.3, z * 4.3, s + 2) * 0.17;
    static double Soft(double a, double b, double v) { v = Math.Clamp((v - a) / (b - a), 0, 1); return v * v * (3 - 2 * v); }
    static double Height(int x, int z)
    {
        double mid = 13 * Math.Sin(z * 0.028 + 0.6) - 2, wide = 15 + 10 * Soft(-20, -110, z) + 16 * Soft(-110, -190, z) + 7 * (Noise(z * 0.07, x > mid ? 3 : 9, 5) - 0.5), d = Math.Abs(x - mid) - wide;
        double hill = Soft(0, 58, d) * (15 + 13 * Fbm(x * 0.03, z * 0.03, 11)) + 6 * (Fbm(x * 0.06, z * 0.06, 21) - 0.45) * Soft(0, 20, d), peak = Soft(-95, -200, z) * Soft(4, 95, d) * (24 + 66 * Math.Pow(Fbm(x * 0.021 + 7, z * 0.021, 31), 1.25));
        double h = d < 0 ? Lake - 1 - Math.Min(3, -d * 0.3) : Lake + 0.6 + Math.Min(2, d * 0.22) + hill + peak; double end = Soft(-196, -224, z) * (3 + 40 * Math.Pow(Fbm(x * 0.03 + 3, z * 0.02, 41), 1.4)); return Math.Max(h, end > 1.2 ? Lake + end : h) + 3.2 * Soft(8, 40, z) * Soft(2, 12, d);
    }
    int G(int x, int z) => ground[Math.Clamp(x + Side, 0, 2 * Side), Math.Clamp(z - Far, 0, Near - Far)];
    float Up(int x, int z) => top[Math.Clamp(x + Side, 0, 2 * Side), Math.Clamp(z - Far, 0, Near - Far)];
    void Raise(int x, int z, double y) { int i = x + Side, j = z - Far; if (i >= 0 && j >= 0 && i <= 2 * Side && j <= Near - Far) top[i, j] = Math.Max(top[i, j], (float)y); }
    void Take(int x, int z, int r) { for (int a = -r; a <= r; ++a) for (int b = -r; b <= r; ++b) { int i = x + a + Side, j = z + b - Far; if (i >= 0 && j >= 0 && i <= 2 * Side && j <= Near - Far) taken[i, j] = true; } }

    static bool Seen(double x, double z, double room = 6) => Math.Abs(x) < (Eye.Z + 8 - z) * 0.60 + room && z < Eye.Z - 6;
    /// 0 none, 1 lit from the left, 2 from the right, 3 both: a walk over the heights towards the morning and the evening side
    int Light(double x, double y, double z)
    {
        int r = 0; for (int s = 0; s < 2; ++s) { double dx = s == 0 ? -0.8 : 0.8, px = x, py = y + 0.05, pz = z; bool free = true; for (int i = 0; i < 46 && free; ++i) { px += dx; py += 0.62; pz += 0.22; free = Up((int)Math.Floor(px), (int)Math.Floor(pz)) <= py; } if (free) r |= 1 << s; }
        return r;
    }
    int Key(M m, int dir, double x, double y, double z, bool cloud = false)
    {
        double d = Math.Sqrt((x - Eye.X) * (x - Eye.X) + (z - Eye.Z) * (z - Eye.Z)); int fog = (int)Math.Round(10 * (1 - Math.Exp(-Math.Pow(Math.Max(0, d - 45) / 190, 1.35))) + (y < 12 && d > 120 ? 0.8 : 0)), lamp = 0, sun = cloud ? 3 : Light(x, y, z);
        if (m == M.Water) { sun = (int)(Hash((int)Math.Floor(x), (int)Math.Floor(z), 77) * 4); lamp = (int)(Hash((int)Math.Floor(x), (int)Math.Floor(z), 78) * 4); }
        else if (!cloud) { double g = 0; foreach (var l in lamps) { double q = (l.X - x) * (l.X - x) + (l.Y - y) * (l.Y - y) * 1.4 + (l.Z - z) * (l.Z - z); g += 9 / (3 + q); } lamp = (int)Math.Clamp(Math.Round(g * 4.2), 0, 6); }
        int k = (int)m | dir << 5 | Math.Min(fog, 10) << 7 | sun << 11 | lamp << 13; if (!keys.TryGetValue(k, out int n)) { keys[k] = n = cells.Count; cells.Add(((int)m, dir, Math.Min(fog, 10), sun, lamp)); } return n;
    }
    static void Quad(Net n, int key, Point3D a, Point3D b, Point3D c, Point3D d, double sa, double sb, double sc, double sd)
    {
        int i = n.P.Count; n.P.Add(a); n.P.Add(b); n.P.Add(c); n.P.Add(d); n.K.Add((key, sa)); n.K.Add((key, sb)); n.K.Add((key, sc)); n.K.Add((key, sd));
        if (sa + sc >= sb + sd) { n.I.Add(i); n.I.Add(i + 1); n.I.Add(i + 2); n.I.Add(i); n.I.Add(i + 2); n.I.Add(i + 3); } else { n.I.Add(i + 1); n.I.Add(i + 2); n.I.Add(i + 3); n.I.Add(i + 1); n.I.Add(i + 3); n.I.Add(i); }
    }
    /// A box seen from the front: its top, its front and the side that turns to the middle.
    void Box(Net n, double x0, double y0, double z0, double x1, double y1, double z1, M m, bool cloud = false, double low = 0.72)
    {
        double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, cz = (z0 + z1) / 2; if (!cloud && !Seen(cx, cz)) return;
        if (y1 < Eye.Y + 6) Quad(n, Key(m, 0, cx, y1, cz, cloud), new(x0, y1, z1), new(x1, y1, z1), new(x1, y1, z0), new(x0, y1, z0), 1, 1, 1, 1);
        if (cloud) Quad(n, Key(m, 0, cx, y0, cz, true), new(x0, y0, z0), new(x1, y0, z0), new(x1, y0, z1), new(x0, y0, z1), 0.1, 0.1, 0.1, 0.1);
        Quad(n, Key(m, 1, cx, cy, z1 + 0.6, cloud), new(x0, y0, z1), new(x1, y0, z1), new(x1, y1, z1), new(x0, y1, z1), low, low, 1, 1);
        if (cx > -9 || cloud) Quad(n, Key(m, 2, x0 - 0.6, cy, cz, cloud), new(x0, y0, z0), new(x0, y0, z1), new(x0, y1, z1), new(x0, y1, z0), low, low, 1, 1);
        if (cx < 9 || cloud) Quad(n, Key(m, 3, x1 + 0.6, cy, cz, cloud), new(x1, y0, z1), new(x1, y0, z0), new(x1, y1, z0), new(x1, y1, z1), low, low, 1, 1);
    }

    public Landscape()
    {
        for (int x = -Side; x <= Side; ++x) for (int z = Far; z <= Near; ++z) { int h = (int)Math.Floor(Height(x, z)); ground[x + Side, z - Far] = h; top[x + Side, z - Far] = h; }
        Village(); Forest(true); Forest(false); Ground(); Sky(); Finish();
    }

    readonly List<Action> later = [];                                                  // drawn after all heights are known, so that shadows fall on everything
    void Put(double x0, double y0, double z0, double x1, double y1, double z1, M m, double low = 0.8) { for (int x = (int)Math.Floor(x0); x < x1; ++x) for (int z = (int)Math.Floor(z0); z < z1; ++z) if (x1 - x0 >= 0.9 && z1 - z0 >= 0.9) Raise(x, z, y1); later.Add(() => Box(land, x0, y0, z0, x1, y1, z1, m, false, low)); }
    void Village()
    {
        House(-31, -14, 9, 7, 5); House(-45, -34, 7, 6, 4); House(33, -40, 8, 7, 5);
        for (int i = 0; i < 9; ++i) { int x = -24 + i, z = -9; if (G(x, z) >= Lake) continue; Put(x, Lake + 0.5, z, x + 1, Lake + 0.8, z + 3, i % 2 == 0 ? M.Wood1 : M.Wood2); if (i % 3 == 2) Put(x + 0.3, Lake - 2, z + 2.5, x + 0.7, Lake + 0.6, z + 2.9, M.Trunk); }   // a jetty
        Lantern(-19, -10); Lantern(-27, -5); Lantern(-38, -22); Lantern(27, -32); Lantern(24, -8); Lantern(-23, 8);
        Put(-13.5, Lake - 0.1, -13, -10.5, Lake + 0.7, -7.5, M.Wood2); Put(-13.1, Lake + 0.7, -12.5, -10.9, Lake + 0.75, -8, M.Wood1);                                                      // a boat
    }
    void Lantern(int x, int z) { double y = Math.Max(G(x, z), Lake + 0.8); Put(x + 0.38, y, z + 0.38, x + 0.62, y + 2.6, z + 0.62, M.Trunk); Put(x + 0.2, y + 2.6, z + 0.2, x + 0.8, y + 3.3, z + 0.8, M.Lamp, 1); Put(x + 0.1, y + 3.3, z + 0.1, x + 0.9, y + 3.5, z + 0.9, M.Trunk); lamps.Add((x + 0.5, y + 2.6, z + 0.5)); Take(x, z, 1); }
    void House(int x, int z, int w, int d, int h)
    {
        int y = 0; for (int a = 0; a < w; ++a) for (int b = 0; b < d; ++b) y = Math.Max(y, G(x + a, z + b)); for (int a = -1; a <= w; ++a) for (int b = -1; b <= d; ++b) { ground[x + a + Side, z + b - Far] = y; Raise(x + a, z + b, y); } Take(x + w / 2, z + d / 2, w / 2 + 6);
        for (int i = 0; i < h; ++i) Put(x, y + i, z, x + w, y + i + 1, z + d, i == 0 ? M.Rock1 : i % 2 == 0 ? M.Wood1 : M.Wood2, 0.94);
        foreach (int c in new[] { 0, w - 1 }) Put(x + c - (c == 0 ? 0.1 : 0), y, z + d - 0.9, x + c + (c == 0 ? 1 : 1.1), y + h + 0.2, z + d + 0.12, M.Trunk, 0.9);      // stands out on both sides, never in one plane with the wall
        for (int i = 1; i < w - 2; i += 3) { Put(x + i + 0.5, y + 1.8, z + d - 0.5, x + i + 2, y + 3.4, z + d + 0.08, M.Window, 1); lamps.Add((x + i + 1.2, y + 2, z + d + 2.0)); }
        Put(x + w - 0.5, y + 1.8, z + 2, x + w + 0.08, y + 3.4, z + 4, M.Window, 1); lamps.Add((x + w + 2, y + 2, z + 3));
        for (int i = 0; i <= d / 2; ++i) Put(x - 1, y + h + i, z - 1 + i, x + w + 1, y + h + i + 1, z + d + 1 - i, i % 2 == 0 ? M.Roof1 : M.Roof2, 0.85);
        Put(x + w - 3, y + h + 1, z + 1, x + w - 1.6, y + h + d / 2 + 3, z + 2.4, M.Rock2);
    }

    void Forest(bool near)
    {
        for (int n = 0; n < (near ? 5200 : 5200); ++n)
        {
            int z = near ? dice.Next(-70, 34) : dice.Next(-175, -70), x = dice.Next(-Side + 6, Side - 6); if (!Seen(x, z, 2)) continue; int y = G(x, z); if (y <= Lake + 1 || y > 40 || taken[x + Side, z - Far]) continue;
            if (Fbm(x * 0.045, z * 0.045, 51) < (near ? 0.47 : 0.44) || (z > 14 && Math.Abs(x) < 24) || (x is > -37 and < -8 && z is > -20 and < 27) || (x is > 12 and < 37 && z is > -44 and < -14)) continue; bool pine = y > 15 + 7 * Hash(x, z, 5); Take(x, z, near ? 2 : 2); double s = Hash(x, z, 6);
            if (near) Tree(x, y, z, pine, s); else
            {
                double e = 0.05 + 0.4 * Hash(x, z, 23), u = 0.6 * Hash(x, z, 24); void Part(double wide, double from, double to, M m, double low = 0.8) => Put(x + 0.5 - wide + e, y + from, z + 0.5 - wide + e, x + 0.5 + wide - e, y + to + u, z + 0.5 + wide - e, m, low);      // every tree a little different: where two grow into each other no faces lie in one plane
                Put(x + 0.05, y, z + 0.05, x + 0.95, y + 3 + u / 2, z + 0.95, M.Trunk); if (pine) { Part(2.5, 2, 4, M.Pine1); Part(1.5, 4, 7, M.Pine2); Part(0.95, 7, 9, M.Pine1); } else { M l = (M)((int)M.Leaf1 + (int)(s * 3)); Part(2.5, 3, 5, l, 0.6); Part(1.5, 5, 7, l); }
            }
        }
        if (near) for (int n = 0; n < 1700; ++n) { int x = dice.Next(-70, 70), z = dice.Next(-40, 40); if (!Seen(x, z, 0)) continue; int y = G(x, z); if (y <= Lake + 1 || y > 20 || taken[x + Side, z - Far]) continue; double s = Hash(x, z, 9), q = 0.3; if (Fbm(x * 0.11, z * 0.11, 71) < 0.46) continue; Put(x + q + 0.12, y, z + q + 0.12, x + q + 0.24, y + 0.5, z + q + 0.24, M.Leaf3); Put(x + q, y + 0.45, z + q, x + q + 0.36, y + 0.8, z + q + 0.36, s < 0.4 ? M.Yellow : s < 0.7 ? M.White : M.Red, 0.9); }
    }
    readonly HashSet<(int, int, int)> leaves = [];
    void Tree(int x, int y, int z, bool pine, double s)
    {
        bool gold = !pine && Hash(x, z, 13) > 0.9; int trunk = pine ? 2 : 3 + (int)(s * 3); Put(x + 0.05, y, z + 0.05, x + 0.95, y + trunk + 0.9, z + 0.95, M.Trunk, 0.8); var at = new HashSet<(int, int, int)>(); int tall = pine ? 8 + (int)(s * 5) : 0;
        if (pine) { for (int i = 0; i < tall; ++i) { double r = Math.Max(0.4, (1 - (double)i / tall) * 3.4 + (i % 2 == 0 ? 0.35 : -0.75)); for (int a = -4; a <= 4; ++a) for (int b = -4; b <= 4; ++b) if (a * a + b * b <= r * r) at.Add((a, i, b)); } }
        else { double r = 2.4 + s * 1.3; for (int a = -4; a <= 4; ++a) for (int c = -1; c <= 5; ++c) for (int b = -4; b <= 4; ++b) { double q = (a * a + b * b) / (r * r) + (c - 1.6) * (c - 1.6) / (r * r * 0.62); if (q < 1 - 0.3 * Hash(x + a * 7 + c, z + b * 5 - c, 15)) at.Add((a, c, b)); } }
        at.RemoveWhere(q => y + trunk + q.Item2 < G(x + q.Item1, z + q.Item3) || !leaves.Add((x + q.Item1, y + trunk + q.Item2, z + q.Item3)));      // a block belongs to one tree only, and none is inside the hill
        foreach (var (a, c, b) in at) Raise(x + a, z + b, y + trunk + c + 1);
        later.Add(() =>
        {
            foreach (var (a, c, b) in at)
            {
                int wx = x + a, wy = y + trunk + c, wz = z + b; double r = Hash(wx * 3 + wy, wz * 5 - wy, 17); M m = pine ? (r < 0.5 ? M.Pine1 : M.Pine2) : gold ? M.Birch : r < 0.4 ? M.Leaf1 : r < 0.75 ? M.Leaf2 : M.Leaf3; bool Has(int i, int j, int k) => leaves.Contains((wx + i, wy + j, wz + k));
                double Lo(int i, int k) => 0.62 + (Has(i, -1, k) ? -0.18 : 0.12) + 0.05 * c; double lo = Math.Min(1, Lo(0, 1)), hi = Math.Min(1, 0.78 + 0.05 * c);
                if (!Seen(wx, wz)) continue;
                if (!Has(0, 1, 0)) Quad(land, Key(m, 0, wx + 0.5, wy + 1, wz + 0.5), new(wx, wy + 1, wz + 1), new(wx + 1, wy + 1, wz + 1), new(wx + 1, wy + 1, wz), new(wx, wy + 1, wz), 1, 1, Has(0, 1, -1) ? 0.7 : 1, Has(0, 1, -1) ? 0.7 : 1);
                if (!Has(0, 0, 1)) Quad(land, Key(m, 1, wx + 0.5, wy + 0.5, wz + 1.6), new(wx, wy, wz + 1), new(wx + 1, wy, wz + 1), new(wx + 1, wy + 1, wz + 1), new(wx, wy + 1, wz + 1), lo, lo, hi, hi);
                if (!Has(-1, 0, 0) && wx > -9) Quad(land, Key(m, 2, wx - 0.6, wy + 0.5, wz + 0.5), new(wx, wy, wz), new(wx, wy, wz + 1), new(wx, wy + 1, wz + 1), new(wx, wy + 1, wz), lo, lo, hi, hi);
                if (!Has(1, 0, 0) && wx < 9) Quad(land, Key(m, 3, wx + 1.6, wy + 0.5, wz + 0.5), new(wx + 1, wy, wz + 1), new(wx + 1, wy, wz), new(wx + 1, wy + 1, wz), new(wx + 1, wy + 1, wz + 1), lo, lo, hi, hi);
            }
        });
    }

    void Ground()
    {
        foreach (var a in later) a();
        for (int z = Near; z >= Far; ) { int step = z < -150 ? 3 : z < -75 ? 2 : 1; for (int x = -Side; x + step <= Side; x += step) if (Seen(x, z)) Column(x, z - step + 1, step); z -= step; }
    }
    void Column(int x, int z, int s)
    {
        int h = G(x, z); double c = s / 2.0; double r = Hash(x, z, 3); int slope = Math.Max(Math.Abs(G(x + s, z) - h), Math.Abs(G(x, z + s) - h));
        if (h < Lake) { Quad(land, Key(M.Water, 0, x + c, Lake, z + c), new(x, Lake - 0.25, z + s), new(x + s, Lake - 0.25, z + s), new(x + s, Lake - 0.25, z), new(x, Lake - 0.25, z), 1, 1, 1, 1); return; }
        double snow = 44 + 7 * Noise(x * 0.09, z * 0.09, 91), rock = 31 + 9 * Noise(x * 0.07, z * 0.07, 92);
        M m = h > snow ? M.Snow : h > rock || slope > 4 * s ? (r < 0.34 ? M.Rock1 : r < 0.67 ? M.Rock2 : M.Rock3) : h <= Lake + 1 && Noise(x * 0.12, z * 0.12, 93) > 0.35 ? M.Sand : Fbm(x * 0.05, z * 0.05, 94) > 0.6 ? M.Meadow : r < 0.4 ? M.Grass1 : r < 0.72 ? M.Grass2 : M.Grass3;
        double Dark(int i, int k) { int n = 0; if (G(x + i * s, z) > h) ++n; if (G(x, z + k * s) > h) ++n; if (n < 2 && G(x + i * s, z + k * s) > h) ++n; return 1 - 0.2 * n; }                                            // the soft shade in corners
        Quad(land, Key(m, 0, x + c, h, z + c), new(x, h, z + s), new(x + s, h, z + s), new(x + s, h, z), new(x, h, z), Dark(-1, 1), Dark(1, 1), Dark(1, -1), Dark(-1, -1));
        void Wall(int dir, int other, Func<double, double, Point3D> p)
        {
            if (other < Lake) other = (int)Lake - 1; if (other >= h) return; double y = h; bool stone = m is M.Snow or M.Rock1 or M.Rock2 or M.Rock3; int part = 0;
            while (y > other) { double to = part < 3 && s == 1 ? y - 1 : other; M w = stone ? (Hash(x * 3 + (int)y, z, 4) < 0.5 ? M.Rock1 : M.Rock2) : part == 0 && s == 1 ? (m == M.Sand ? M.Sand : m) : h - y < 4 && s == 1 ? (Hash(x + (int)y * 5, z, 4) < 0.5 ? M.Soil1 : M.Soil2) : M.Soil2; double lo = to <= other ? 0.6 : 0.85, hi = part == 0 ? 0.95 : 0.85;
                double foot = to <= other && s > 1 ? to - 1.5 : to; Quad(land, Key(w, dir, dir == 2 ? x - 0.6 : dir == 3 ? x + s + 0.6 : x + c, (y + to) / 2, dir == 1 ? z + s + 0.6 : z + c), p(0, foot), p(1, foot), p(1, y), p(0, y), lo, lo, hi, hi); y = to; ++part; }
        }
        Wall(1, G(x, z + s), (t, y) => new(x + t * s, y, z + s)); if (x > -9) Wall(2, G(x - s, z), (t, y) => new(x, y, z + t * s)); if (x < 9) Wall(3, G(x + s, z), (t, y) => new(x + s, y, z + s - t * s));
    }

    void Sky()
    {
        for (int i = 0; i < 15; ++i)
        {
            var n = new Net(); double z = -190 - i * 10, x = (Hash(i, 1, 61) - 0.5) * 480, y = 52 + (i * 0.9) + 15 * Hash(i, 2, 61); int w = 16 + (int)(Hash(i, 3, 61) * 22), d = 10 + (int)(Hash(i, 4, 61) * 12);
            Box(n, 0, y, z, w, y + 4, z + d, M.Cloud, true, 0.45); Box(n, w * 0.2, y + 3, z + 2, w * 0.7, y + 8, z + d - 2, M.Cloud, true, 0.6); Box(n, -w * 0.3, y + 1, z + 2, w * 0.1, y + 4, z + d - 1, M.Cloud, true, 0.5); Box(n, w * 0.95, y + 1, z + 3, w * 1.35, y + 3.5, z + d - 2, M.Cloud, true, 0.5);
            nets.Add((n, x, 1.1 + Hash(i, 5, 61) * 1.4));
        }
    }
    readonly List<(Net, double, double)> nets = [];

    void Finish()
    {
        int high = Rows * ((cells.Count + Per - 1) / Per); ink = new int[Wide * high]; Sheet = new WriteableBitmap(Wide, high, 96, 96, PixelFormats.Bgr32, null);
        var brush = new ImageBrush(Sheet) { ViewportUnits = BrushMappingMode.Absolute, Viewport = new Rect(0, 0, 1, 1), Stretch = Stretch.Fill }; RenderOptions.SetBitmapScalingMode(brush, BitmapScalingMode.Linear); var paint = new DiffuseMaterial(brush);
        GeometryModel3D Make(Net n)
        {
            foreach (var (k, s) in n.K) n.T.Add(new Point((k % Per * Cell + Cell / 2.0) / Wide, (k / Per * Rows + 1.5 + Math.Clamp(s, 0, 1) * (Rows - 3)) / high)); n.P.Freeze(); n.T.Freeze(); n.I.Freeze(); Faces += n.I.Count / 6;
            var g = new MeshGeometry3D { Positions = n.P, TextureCoordinates = n.T, TriangleIndices = n.I }; g.Freeze(); return new GeometryModel3D(g, paint);
        }
        Land = Make(land); foreach (var (n, x, v) in nets) { var m = Make(n); var t = new TranslateTransform3D(x, 0, 0); m.Transform = t; Clouds.Add((m, t, x, v)); }
        later.Clear(); land.K.Clear(); nets.Clear();
    }

    static readonly V3[] Colours = [.. Albedo.Select(V3.Hex)]; static readonly V3 Warm = V3.Hex(0xFFAE57);
    /// Paints the sheet for one moment. The seconds let the water glitter.
    public void Paint(Moment o, double seconds)
    {
        double left = Math.Max(0, -o.SunX), right = Math.Max(0, o.SunX), hi = 0.25 + 0.75 * o.SunY, morning = Soft(0.35, -0.35, o.SunX);
        Parallel.For(0, (cells.Count + Per - 1) / Per, row =>
        {
            for (int k = row * Per; k < Math.Min(cells.Count, (row + 1) * Per); ++k)
            {
                var (mat, dir, fog, sun, lamp) = cells[k]; V3 a = Colours[mat]; double lit = ((sun & 1) != 0 ? morning : 0) + ((sun & 2) != 0 ? 1 - morning : 0), face = dir switch { 0 => hi, 1 => 0.42 + 0.2 * (1 - o.SunY), 2 => 0.18 + 0.85 * left, _ => 0.18 + 0.85 * right }, f = fog * 0.088, glow = lamp / 6.0; glow *= glow;
                for (int s = 0; s < Rows; ++s)
                {
                    double ao = Math.Clamp((s - 1) / (Rows - 3.0), 0, 1); V3 c;
                    if ((M)mat == M.Water) { double wave = 0.5 + 0.5 * Math.Sin(seconds * (0.5 + 0.13 * sun) + lamp * 1.7 + sun * 2.6 + fog); c = V3.Mix(a * (o.Shade + o.Sun * 0.35), o.Low, 0.30 + 0.05 * fog) + o.Low * (0.13 * wave) + o.Sun * (wave > 0.9 ? (wave - 0.9) * 2.2 : 0); }
                    else if ((M)mat == M.Cloud) { c = V3.Mix(o.Shade * 1.05, o.Sun * 0.62 + o.Low * 0.35, 0.25 + 0.75 * ao * (dir == 0 ? 1 : 0.85)); c = V3.Mix(c, o.Low, 0.25) * (1.55 - 0.45 * o.Night); }
                    else if ((M)mat is M.Window or M.Lamp) c = V3.Mix(a * (o.Shade + o.Sun * face * 0.7), new V3(1.9, 1.15, 0.45), o.Night);
                    else c = a * (o.Shade * (0.35 + 0.65 * ao) + o.Sun * (face * lit * (0.55 + 0.45 * ao)) + Warm * (glow * o.Night * 2.3 * (0.4 + 0.6 * ao)));
                    if ((M)mat != M.Cloud) c = V3.Mix(c, o.Fog, f); var q = c.Color(); int v = q.R << 16 | q.G << 8 | q.B, at = ((k / Per) * Rows + s) * Wide + k % Per * Cell; ink[at] = ink[at + 1] = ink[at + 2] = ink[at + 3] = v;
                }
            }
        });
        Sheet.WritePixels(new Int32Rect(0, 0, Sheet.PixelWidth, Sheet.PixelHeight), ink, Wide * 4, 0);
    }
    public int Cells => cells.Count;
    /// For the test: faces that look the same way and lie on each other in one plane. The graphics card cannot decide between them, they flicker when the camera moves. Only pairs that differ in colour count.
    public List<string> Twins()
    {
        var g = (MeshGeometry3D)Land.Geometry; var p = g.Positions; var t = g.TextureCoordinates; var cellsOf = new Dictionary<(int, int, int, int), List<(int I, double A0, double A1, double B0, double B1, double T)>>(); var found = new List<string>();
        for (int i = 0; i + 3 < p.Count; i += 4)
        {
            Point3D a = p[i], b = p[i + 1], c = p[i + 2]; var n = Vector3D.CrossProduct(b - a, c - a); int dir = Math.Abs(n.Y) > Math.Abs(n.X) && Math.Abs(n.Y) > Math.Abs(n.Z) ? 0 : Math.Abs(n.Z) > Math.Abs(n.X) ? 1 : n.X < 0 ? 2 : 3;
            double at = dir == 0 ? a.Y : dir == 1 ? a.Z : a.X; double U(Point3D q) => dir >= 2 ? q.Z : q.X; double V(Point3D q) => dir == 0 ? q.Z : q.Y; double u0 = Math.Min(U(a), U(c)), u1 = Math.Max(U(a), U(c)), v0 = Math.Min(V(a), V(c)), v1 = Math.Max(V(a), V(c)); int plane = (int)Math.Round(at * 100); bool hit = false;
            for (int x = (int)Math.Floor(u0 / 4); x <= (int)Math.Floor(u1 / 4); ++x) for (int y = (int)Math.Floor(v0 / 4); y <= (int)Math.Floor(v1 / 4); ++y)
            {
                if (!cellsOf.TryGetValue((dir, plane, x, y), out var l)) cellsOf[(dir, plane, x, y)] = l = []; if (!hit) foreach (var o in l) { double w = Math.Min(u1, o.A1) - Math.Max(u0, o.A0), h = Math.Min(v1, o.B1) - Math.Max(v0, o.B0); if (w > 0.02 && h > 0.02 && (t[i] != t[o.I] || t[i + 2] != t[o.I + 2])) { hit = true; found.Add($"dir {dir} at {a.X:0.##} {a.Y:0.##} {a.Z:0.##} size {w:0.##} x {h:0.##}"); break; } } l.Add((i, u0, u1, v0, v1, 0));
            }
        }
        return found;
    }
}
