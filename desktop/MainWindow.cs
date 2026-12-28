using System.Diagnostics;
using System.Text.Json;
using Microsoft.Web.WebView2.WinForms;
using Microsoft.Web.WebView2.Core;
using static Program;
class MainWindow : Form
{
    static readonly Color Ink = Color.FromArgb(21, 46, 66), Teal = Color.FromArgb(0, 115, 119);
    static Label L(string s) => new() { Text = s, AutoSize = true, Margin = new(6, 9, 3, 3), ForeColor = Ink };
    static Button B(string s, Action click, bool red = false) { var b = new Button { Text = s, AutoSize = true, BackColor = red ? Color.Firebrick : Teal, ForeColor = Color.White, FlatStyle = FlatStyle.Flat, Padding = new(6, 1, 6, 1), Cursor = Cursors.Hand }; b.Click += (_, _) => click(); return b; }
    static ComboBox C(params string[] values) { var c = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = 132, Margin = new(4, 6, 4, 0) }; if (values.Length > 0) { c.Items.AddRange(values); c.SelectedIndex = 0; } return c; }
    static NumericUpDown N(decimal min, decimal max, decimal val, decimal step = 1) => new() { Minimum = min, Maximum = max, Value = val, Increment = step, DecimalPlaces = step < 1 ? 6 : 0, Width = step < 1 ? 128 : max > 100 ? 96 : 62, Margin = new(3, 6, 3, 1) };
    static FlowLayoutPanel Bar(params Control[] items) { var p = new FlowLayoutPanel { Dock = DockStyle.Top, AutoSize = true, Padding = new(6, 3, 6, 3) }; p.Controls.AddRange(items); return p; }
    ComboBox radio = C("HackRF One", "PlutoSDR"), freq = C("2414.5 МГц", "2444.5 МГц"), model = C();
    TextBox uri = new() { Text = "usb:", Width = 180, Margin = new(4, 6, 4, 1) }, detail = new() { Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, BackColor = Ink, ForeColor = Color.White, Font = new("Consolas", 10), Text = "  Пакет данных  /  HEX\r\n\r\n  Ожидание пакета с верной CRC…" };
    NumericUpDown lna = N(0, 40, 24, 8), vga = N(0, 62, 16, 2), lat = N(-90, 90, 55.7558m, .000001m), lon = N(-180, 180, 37.6173m, .000001m), gain = N(0, 47, 0), atten = N(0, 89, 60), seconds = N(1, 9999999, 10);
    CheckBox scan = new() { Text = "Сканирование", AutoSize = true, Checked = true, Margin = new(6, 8, 4, 1) }, forecast = new() { Text = "Показать оценку v3", AutoSize = true, Margin = new(6, 8, 4, 1) }, forever = new() { Text = "Бесконечно", AutoSize = true, Margin = new(6, 8, 4, 1) };
    Label status = L("Готово"), count = L("Принято: 0"), gps = L("Нет GPS"), power = L("TX, дБ");
    ListView list = new() { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true, HideSelection = false, MultiSelect = false, BorderStyle = BorderStyle.None };
    WebView2 rx = new() { Dock = DockStyle.Fill }, tx = new() { Dock = DockStyle.Fill };
    Button stop; Control[] settings; Process active; bool quitting, stopping, updating; int total; Packet selected, last; bool Pluto => radio.SelectedIndex == 1;
    public MainWindow()
    {
        Icon = System.Drawing.Icon.ExtractAssociatedIcon(Environment.ProcessPath);
        Font = new("Segoe UI", 10); Text = "Bichescope   /   Drone-ID SDR"; Size = new(1280, 820); MinimumSize = new(980, 670); StartPosition = FormStartPosition.CenterScreen; BackColor = Color.FromArgb(235, 242, 246);
        var title = L("BICHESCOPE    /    DRONE-ID     "); title.Font = new(Font, FontStyle.Bold); title.ForeColor = Teal;
        stop = B("■  Стоп", Stop, true); stop.Enabled = false;
        var devices = Bar(title, radio, uri, B("Драйверы", () => _ = Drivers()), B("Проверка SDR", () => _ = Run(Pluto ? Command(Path.Combine("pluto", "iio_info"), "-s") : Command("hackrf_info"))));
        var top = Bar(devices, stop); top.BackColor = Color.White;
        var tabs = new TabControl { Dock = DockStyle.Fill }; var r = new TabPage("   Приём  /  RX   "); var t = new TabPage("   Стенд  /  TEST TX   "); tabs.TabPages.AddRange([r, t]);
        var h = Bar(L("LNA"), lna, L("VGA"), vga, scan); var agc = L("AGC slow_attack");
        var options = Bar(B("▶  Начать приём", Receive), B("Открыть IQ…", Replay), freq, h, agc);
        void Change() { uri.Visible = agc.Visible = atten.Visible = Pluto; gain.Visible = h.Visible = !Pluto; freq.Enabled = Pluto || !scan.Checked; power.Text = Pluto ? "Ослабление, дБ" : "TX, дБ"; }
        radio.SelectedIndexChanged += (_, _) => Change(); scan.CheckedChanged += (_, _) => Change(); Change();
        var split = new SplitContainer { Dock = DockStyle.Fill, Width = 1180, SplitterDistance = 755, SplitterWidth = 6 };
        var left = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Horizontal, Height = 640, SplitterDistance = 395, SplitterWidth = 6 };
        left.Panel1.Controls.Add(rx); left.Panel2.Controls.Add(list); split.Panel1.Controls.Add(left); split.Panel2.Controls.Add(detail);
        r.Controls.Add(split); r.Controls.Add(Bar(B("К последнему", () => { list.SelectedItems.Clear(); ShowPacket(selected = null); }), B("Стереть принятые", ConfirmClear, true), forecast, gps, count)); r.Controls.Add(options);
        foreach (var (s, w) in new[] { ("№", 58), ("Дата и время", 162), ("Модель", 126), ("Широта", 108), ("Долгота", 110), ("МГц", 85), ("Серийный №", 175) }) list.Columns.Add(s, w);
        list.SelectedIndexChanged += (_, _) => { if (list.SelectedItems.Count > 0) ShowPacket(selected = (Packet)list.SelectedItems[0].Tag); }; forecast.CheckedChanged += (_, _) => ShowPacket(selected);
        model.Width = 193; model.DataSource = Models.ToArray(); model.DisplayMember = "Value"; model.ValueMember = "Key";
        forever.CheckedChanged += (_, _) => seconds.Enabled = !forever.Checked;
        lat.ValueChanged += (_, _) => MoveTx(); lon.ValueChanged += (_, _) => MoveTx();
        var controls = Bar(model, power, gain, atten, L("Секунды"), seconds, forever, B("Запустить TEST TX", () => _ = Transmit(), true));
        var coords = Bar(L("Широта"), lat, L("Долгота"), lon, L("Только для закрытого экранированного стенда  ·  2414.5 МГц"));
        t.Controls.Add(tx); t.Controls.Add(coords); t.Controls.Add(controls); settings = [devices, options, controls, coords];
        status.AutoSize = false; status.Height = 36; status.Dock = DockStyle.Bottom; status.Padding = new(10, 6, 0, 0); status.AutoEllipsis = true;
        Controls.Add(tabs); Controls.Add(top); Controls.Add(status);
        try {
            if (File.Exists(zoomPath) && double.TryParse(File.ReadAllText(zoomPath), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out var saved) && saved is >= 0 and <= 23) lastZoom = saved;
        } catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { status.Text = "Не удалось прочитать масштаб: " + ex.Message; }
        tabs.SelectedIndexChanged += (_, _) => RestoreZoom(tabs.SelectedIndex == 0 ? rx : tx);
        FormClosing += (_, e) => { if (active != null) { e.Cancel = true; quitting = true; Stop(); } };
    }
    double? lastZoom;
    readonly string zoomPath = Path.Combine(Cache, "zoom.txt");
    async void RestoreZoom(WebView2 view)
    {
        if (lastZoom is not double zoom || view.CoreWebView2 == null) return;
        try { await view.ExecuteScriptAsync($"window.applyZoom?.({JsonSerializer.Serialize(zoom)})"); }
        catch (InvalidOperationException) { }
    }
    async Task Map(WebView2 w, bool send)
    {
        try
        {
            var env = await CoreWebView2Environment.CreateAsync(null, Path.Combine(Cache, "WebView")); await w.EnsureCoreWebView2Async(env);
            w.CoreWebView2.NewWindowRequested += (_, e) => e.Handled = true;
            w.CoreWebView2.WebMessageReceived += (_, e) => {
                if(!send && e.WebMessageAsJson.StartsWith('{')) {
                    using var data=JsonDocument.Parse(e.WebMessageAsJson);
                    if(data.RootElement.TryGetProperty("record",out var field) && field.ValueKind==JsonValueKind.Number && field.TryGetInt32(out int n) && n>0 && n<=total){
                        var item=list.Items[total-n];list.SelectedItems.Clear();item.Selected=true;item.EnsureVisible();
                    }
                    return;
                }
                if (!w.Visible || !double.TryParse(e.WebMessageAsJson, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out var z) || !(z is >= 0 and <= 23) || z == lastZoom) return;
                lastZoom = z;
                try { File.WriteAllText(zoomPath, JsonSerializer.Serialize(z)); }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { status.Text = "Не удалось сохранить масштаб: " + ex.Message; }
            };
            w.CoreWebView2.DocumentTitleChanged += (_, _) =>
            {
                var s = w.CoreWebView2.DocumentTitle; if (s == "ready") { if (send) MoveTx(); else { ready=true; sent=0; ShowPacket(selected); } RestoreZoom(w); }
                else if (send && active == null && s.StartsWith('[')) try { var p = JsonSerializer.Deserialize<decimal[]>(s); if (p.Length == 2 && Math.Abs(p[0]) <= 90 && Math.Abs(p[1]) <= 180) { updating = true; lat.Value = p[0]; lon.Value = p[1]; updating = false; MoveTx(); } } catch (JsonException) { }
            };
            w.NavigateToString(File.ReadAllText(Path.Combine(Dir, "map.html")).Replace("TX_MODE", send ? "true" : "false").Replace("MAP_KEY", Uri.EscapeDataString(Environment.GetEnvironmentVariable("YANDEX_MAPS_API_KEY") ?? "")));
        }
        catch (Exception e) { if (!IsDisposed) { w.Parent.Controls.Add(L("Карта: установите Edge WebView2 Runtime. " + e.Message)); w.Hide(); } }
    }
    async void Pin(WebView2 w, object p, bool estimate = false) { try { if (w.CoreWebView2 != null) await w.ExecuteScriptAsync($"window.locate?.({JsonSerializer.Serialize(p)},{(estimate ? "true" : "false")})"); } catch (InvalidOperationException) { } }
    void MoveTx() { if (!updating) Pin(tx, new[] { lat.Value, lon.Value }); }
    readonly List<Packet> history = new();
    int sent;
    bool ready;
    void Append(Packet p)
    {
        last=p; p.Number=++total; history.Add(p);
        list.Items.Insert(0,new ListViewItem([p.Number.ToString(),..p.Row]){Tag=p});
        count.Text=$"Принято: {total}";
    }
    async void ConfirmClear()
    {
        if(total==0){status.Text="Нет принятых записей";return;}
        if(MessageBox.Show(this,"Удалить все принятые записи, включая журнал receptions.csv?\nМетки исчезнут с карты. Нумерация начнётся с 1.\nОтменить удаление нельзя.","Стереть принятые",MessageBoxButtons.YesNo,MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
        try { await ClearJournal(Path.Combine(Home,"receptions.csv")); status.Text="Принятые записи удалены"; }
        catch(Exception ex){MessageBox.Show(this,ex.Message,"Ошибка очистки");}
    }
    async Task ClearJournal(string path)
    {
        File.Delete(path);
        history.Clear();selected=last=null;sent=total=0;list.Items.Clear();
        detail.Clear();gps.Text="Нет GPS";count.Text="Принято: 0";
        if(ready&&rx.CoreWebView2!=null)await rx.ExecuteScriptAsync("window.clearRX?.()");
    }
    void LoadJournal()
    {
        var path=Path.Combine(Home,"receptions.csv"); if(!File.Exists(path))return;
        list.BeginUpdate();
        try {
            using var f=new Microsoft.VisualBasic.FileIO.TextFieldParser(path,System.Text.Encoding.UTF8,true);
            f.SetDelimiters(","); f.HasFieldsEnclosedInQuotes=true;
            while(!f.EndOfData){
                try {var row=f.ReadFields();if(row?.Length==6 && DateTime.TryParse(row[0],out _))Append(Packet.FromCsv(row));}
                catch(Microsoft.VisualBasic.FileIO.MalformedLineException){continue;}
            }
        } catch(Exception e) when(e is IOException or UnauthorizedAccessException){count.Text="Ошибка чтения CSV: "+e.Message;}
        finally { list.EndUpdate(); }
        ShowPacket(null);
    }
    void ShowPacket(Packet p)
    {
        p??=last; if(p==null)return;
        detail.Text=$"№{p.Number}  ·  {p.Detail}";
        gps.Text=p.Est?"GPS v3  ·  не подтверждено":p.Lat!=null?"GPS  ·  координаты пакета":"Нет GPS";
        UpdateMap(p.Number);
    }
    async void UpdateMap(int id)
    {
        if(!ready||rx.CoreWebView2==null)return;
        var rows=history.Skip(sent).Select(p=>new object[]{p.Number,p.Row[0],p.Lat!=null?new[]{p.Lat,p.Lon}:null,p.Est}).ToArray();
        sent=history.Count;
        try {await rx.ExecuteScriptAsync($"historyRX({JsonSerializer.Serialize(rows)},{id},{JsonSerializer.Serialize(forecast.Checked)})");}
        catch(InvalidOperationException){sent=0;}
    }
    public async Task Startup(string[] a)
    {
        LoadJournal();
        _ = Map(rx, false); _ = Map(tx, true);
        if(a.Contains("--history-test")){
            await Task.Delay(8000);
            var data=await rx.ExecuteScriptAsync("[points.size,map.geoObjects.getLength(),focusId,Array.from(points.values()).filter(r=>r.mark).map(r=>decodeURIComponent(r.mark.options.get('iconImageHref')).includes('>'+r.n+'</text>'))]");
            await rx.ExecuteScriptAsync("Array.from(points.values()).find(r=>r.mark)?.mark.events.fire('click')");await Task.Delay(500);
            var before=$"{total} {data} selected={selected?.Number}";
            var testPath=Path.Combine(Home,Guid.NewGuid()+".test.csv");
            File.WriteAllText(testPath,"test");await ClearJournal(testPath);
            var after=await rx.ExecuteScriptAsync("[points.size,map.geoObjects.getLength()]");
            File.WriteAllText(Path.Combine(Home,"history-test.log"),$"{before} cleared={after} rows={list.Items.Count} csv={File.Exists(testPath)}");Close();return;
        }
        if (a.Length == 2 && a[0] == "--replay") { await Run(FileRX(a[1])); return; }
        if (a.Contains("--smoke")) { await Task.Delay(8000); File.WriteAllText(Path.Combine(Home, "smoke.log"), $"{Width} {rx.Width}x{rx.Height} WebView2={rx.CoreWebView2 != null} TX={tx.CoreWebView2 != null} map={rx.CoreWebView2?.DocumentTitle} model={model.SelectedValue} stop={stop.Bounds} top={stop.Parent.Width}"); Close(); return; }
        await Drivers();
        if(a.Contains("--rx") && !quitting) Receive();
    }
    async Task Drivers() { var i = Command("setup"); i.FileName = Path.Combine(Environment.SystemDirectory, "WindowsPowerShell", "v1.0", "powershell.exe"); foreach (var s in new[] { "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", Path.Combine(Dir, "drivers", "setup.ps1") }) i.ArgumentList.Add(s); await Run(i); }
    void Replay() { using var f = new OpenFileDialog { Filter = "CS8 · 15.36 MS/s|*.cs8|CF32 · 50 MS/s|*.*" }; if (f.ShowDialog() == DialogResult.OK) _ = Run(FileRX(f.FileName, f.FilterIndex == 2)); }
    void Receive()
    {
        var hz = freq.SelectedIndex == 0 ? "2414500000" : "2444500000";
        if (Pluto) { _ = Run(Command(Path.Combine("pluto", "pluto"), "rx", uri.Text, hz)); return; }
        if (lna.Value % 8 != 0 || vga.Value % 2 != 0) { status.Text = "Шаг LNA — 8 дБ, VGA — 2 дБ"; return; }
        var c = Command("droneid_rx", "--sample-rate", "15360000", "--lna-gain", lna.Text, "--gain", vga.Text); if (!scan.Checked) { c.ArgumentList.Add("--frequency"); c.ArgumentList.Add(hz); }
        _ = Run(c);
    }
    async Task Transmit()
    {
        var x = Math.Round(lat.Value * 174533); var y = Math.Round(lon.Value * 174533); if (x == 0 && y == 0) { status.Text = "Задайте ненулевые координаты"; return; }
        var sec = forever.Checked ? "0" : seconds.Value.ToString(); var db = Pluto ? -atten.Value : gain.Value;
        if (MessageBox.Show(this, $"Экранированный бокс закрыт?\n{radio.Text} · TEST · {model.Text}\n{lat.Value:F6}, {lon.Value:F6} · {db} дБ · {(forever.Checked ? "без ограничения" : sec + " с")}\nНе соединяйте TX со входом RX напрямую.", "Подтвердите передачу", MessageBoxButtons.OKCancel, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) != DialogResult.OK) return;
        var file = Guid.NewGuid() + ".cs8";
        try
        {
            if (await Run(Command("generator", model.SelectedValue.ToString(), x.ToString("0"), y.ToString("0"), file)) && !quitting)
                await Run(Pluto ? Command(Path.Combine("pluto", "pluto"), "tx", uri.Text, sec, atten.Text, file) : Command("test_tx", sec, gain.Text, file));
        }
        finally { File.Delete(Path.Combine(Dir, file)); }
    }
    async void Stop()
    {
        var p = active; if (p == null || stopping) return; stopping = true; stop.Enabled = false;
        try { p.StandardInput.Close(); await Task.Delay(4000); if (active == p && !p.HasExited) p.Kill(true); } catch (Exception e) { status.Text = e.Message; }
    }
    async Task<bool> Run(ProcessStartInfo i)
    {
        if (active != null) return false;
        foreach (var c in settings) c.Enabled = false; tx.Enabled = false; stopping = false; stop.Enabled = true; status.Text = "Запуск…";
        using var p = new Process { StartInfo = i }; active = p; string info = ""; bool failed = false;
        async Task Pump(StreamReader reader)
        {
            while (await reader.ReadLineAsync() is string line)
            {
                if (string.IsNullOrWhiteSpace(line)) continue;
                try { if (Packet.Read(line) is Packet packet) { Append(packet); if (selected == null) ShowPacket(packet); else UpdateMap(selected.Number); packet.Save(); } else { info = line; status.Text = line; } }
                catch (Exception e) { failed = true; count.Text = "Ошибка: " + e.Message; }
            }
        }
        try { p.Start(); await Task.WhenAll(Pump(p.StandardOutput), Pump(p.StandardError), p.WaitForExitAsync()); bool ok = p.ExitCode == 0 && !failed && !stopping; status.Text = (stopping ? "Остановлено" : ok ? "Готово" : $"Ошибка {p.ExitCode}") + "   ·   " + info; return ok; }
        catch (Exception e) { status.Text = e.Message; return false; }
        finally { active = null; foreach (var c in settings) c.Enabled = true; tx.Enabled = true; stop.Enabled = false; if (quitting) BeginInvoke(Close); }
    }
}
