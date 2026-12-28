using System.Diagnostics;
using System.IO.Compression;
using System.Text;
using System.Text.Json;
using System.Globalization;
using System.Security.Cryptography;
using Microsoft.Web.WebView2.WinForms;
using Microsoft.Web.WebView2.Core;

static class Program
{
    public static string Home = AppContext.BaseDirectory, Dir;
    public static string Cache = Path.Combine(Directory.Exists(@"E:\") ? @"E:\Bichescope" : Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Bichescope.data", Environment.UserName);
    public static Dictionary<string, string> Models;
    public static ProcessStartInfo Command(string name, params string[] args)
    {
        var i = new ProcessStartInfo(Path.Combine(Dir, name + ".exe")) { WorkingDirectory = Dir, UseShellExecute = false, CreateNoWindow = true, RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true, StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8 };
        if(name=="droneid_rx") i.Environment["BICH_PIPE_STOP"]="1";
        foreach (var a in args) i.ArgumentList.Add(a); return i;
    }
    public static ProcessStartInfo FileRX(string path, bool cf = false) => Command("droneid_rx", "--input", Path.GetFullPath(path), "--format", cf ? "cf32" : "cs8", "--sample-rate", cf ? "50000000" : "15360000");
    static void Extract()
    {
        using var stream = typeof(Program).Assembly.GetManifestResourceStream("payload");
        var id = Convert.ToHexString(SHA256.HashData(stream))[..16]; stream.Position = 0;
        Dir = Path.Combine(Cache, id);
        using var z = new ZipArchive(stream);
        foreach (var e in z.Entries)
        {
            var path = Path.Combine(Dir, e.FullName); Directory.CreateDirectory(Path.GetDirectoryName(path));
            if (File.Exists(path)) { using var old = File.OpenRead(path); using var src = e.Open(); if (SHA256.HashData(old).SequenceEqual(SHA256.HashData(src))) continue; }
            e.ExtractToFile(path, true);
        }
        Models = JsonSerializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(Path.Combine(Dir, "models.json")));
    }
    [STAThread]
    static int Main(string[] a)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        ApplicationConfiguration.Initialize();
        try
        {
            Extract();
            if (a.FirstOrDefault() == "--selftest")
            {
                using var f = new MainWindow();
                if (Models["63"] != "Mini 2" || !File.ReadAllText(Path.Combine(Dir, "map.html")).Contains("locate(") || !File.Exists(Path.Combine(Dir, "drivers", "setup.ps1"))) throw new Exception("Assets");
                if (Packet.Read("{\"crc_valid\":false}") != null) throw new Exception("CRC");
                var v = Packet.Read("{\"version\":3,\"raw_i32_27\":174533,\"raw_i32_23\":349066,\"crc_valid\":true}");
                if (!v.Est || v.Lat != 1 || v.Lon != 2 || v.Row[2] != "") throw new Exception("v3");
                using var g = Process.Start(Command("generator", "63", "174533", "349066", "check.cs8")); g.WaitForExit();
                var check = Path.Combine(Dir, "check.cs8"); if (g.ExitCode != 0 || new FileInfo(check).Length != 15360000) throw new Exception("Generator"); File.Delete(check);
                return 0;
            }
            if (a.FirstOrDefault() == "--verify")
            {
                using var p = Process.Start(FileRX(a[1], true)); var err = p.StandardError.ReadToEndAsync(); int n = 0;
                while (p.StandardOutput.ReadLine() is string line) if (Packet.Read(line) is Packet packet) { packet.Save(); n++; }
                p.WaitForExit(); File.AppendAllText(Path.Combine(Home, "verify.log"), $"{Path.GetFileName(a[1])}: {n} CRC OK\n{err.Result}\n"); return n > 0 && p.ExitCode == 0 ? 0 : 1;
            }
            using var window = new MainWindow(); window.Shown += async (_, _) => await window.Startup(a); Application.Run(window); return 0;
        }
        catch (Exception e) { File.WriteAllText(Path.Combine(Home, "error.log"), e.ToString()); if (!a.Any()) MessageBox.Show(e.Message); return 2; }
    }
}
record Packet(string[] Row, double? Lat, double? Lon, bool Est, string Detail)
{
    public int Number { get; set; }
    public static Packet FromCsv(string[] row)
    {
        double? lat=null, lon=null;
        if(double.TryParse(row[2],out var x) && double.TryParse(row[3],out var y) && Math.Abs(x)<=90 && Math.Abs(y)<=180 && (x!=0||y!=0)){lat=x;lon=y;}
        var detail=$"{row[1]} · {row[0]}\r\n\r\nСерийный №: {row[5]}\r\nМГц: {row[4]}\r\n"+(lat==null?"Нет координат":$"GPS: {lat}, {lon}")+"\r\n\r\nИз журнала CSV. HEX не сохранён.";
        return new(row,lat,lon,false,detail);
    }
    public static Packet Read(string line)
    {
        if (!line.StartsWith('{')) return null;
        using var doc = JsonDocument.Parse(line); var j = doc.RootElement;
        JsonElement Get(string k) => j.TryGetProperty(k, out var v) ? v : default;
        double? N(string k) => Get(k).ValueKind == JsonValueKind.Number ? Get(k).GetDouble() : null;
        if (Get("crc_valid").ValueKind != JsonValueKind.True) return null;
        double? x = null, y = null; bool est = false;
        if (Get("note").ValueKind == JsonValueKind.Undefined)
        {
            if (Get("coordinates_valid").ValueKind == JsonValueKind.True || (Get("coordinates_valid").ValueKind == JsonValueKind.Undefined && ((int)(N("state_info") ?? 16384) & 16384) != 0)) { x = N("latitude"); y = N("longitude"); }
            if ((x == null || y == null) && N("version") == 3) { x = N("raw_i32_27") / 174533; y = N("raw_i32_23") / 174533; est = true; }
        }
        if (x == null || y == null || x == 0 && y == 0 || Math.Abs(x.Value) > 90 || Math.Abs(y.Value) > 180) { x = y = null; est = false; }
        var model = Get("note").ValueKind == JsonValueKind.String ? Get("note").GetString() : Program.Models.GetValueOrDefault(Get("device_type").ToString(), "DJI");
        var row = new[] { DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss"), model, est ? "" : x?.ToString("F8") ?? "", est ? "" : y?.ToString("F8") ?? "", (N("frequency") / 1e6)?.ToString("F3") ?? "", Get("serial_number").ToString() };
        var fields = string.Join("\r\n", j.EnumerateObject().Where(p => p.Name != "frame_hex").Select(p => $"{p.Name,-20} {p.Value}"));
        return new(row, x, y, est, $"{model}   ·   {row[0]}\r\n" + (est ? $"Оценка v3: {x:F7}, {y:F7} — не подтверждена" : x == null ? "Нет GPS" : "GPS подтверждён") + "\r\n\r\n" + fields + "\r\n\r\nHEX\r\n" + Get("frame_hex"));
    }
    public void Save()
    {
        string Quote(string s) { if ("=+-@".Contains(s.TrimStart().FirstOrDefault()) && !double.TryParse(s, out _)) s = "'" + s; return "\"" + s.Replace("\"", "\"\"") + "\""; }
        using var f = new StreamWriter(Path.Combine(Program.Home, "receptions.csv"), true, Encoding.UTF8);
        if (f.BaseStream.Length == 0) f.WriteLine("datetime,model,latitude,longitude,MHz,serial"); f.WriteLine(string.Join(',', Row.Select(Quote)));
    }
}
