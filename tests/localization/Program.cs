using ASNO.Desktop;
using System.Globalization;
using System.Reflection;
using System.Text.Json;
using System.Text.Json.Nodes;

static void Check(bool condition, string message) { if (!condition) throw new Exception(message); }
var fixture = Path.GetFullPath(Path.Combine("build", "localization-fixtures", Guid.NewGuid().ToString("N")));
Directory.CreateDirectory(fixture);
var originalCulture = CultureInfo.CurrentCulture;
var originalUi = CultureInfo.CurrentUICulture;
int checks = 0;
foreach (var culture in new[] { "pt-BR", "en-US", "tr-TR", "de-DE", "ja-JP" }) {
    CultureInfo.CurrentCulture = CultureInfo.GetCultureInfo(culture);
    CultureInfo.CurrentUICulture = CultureInfo.GetCultureInfo(culture);
    L.Initialize(fixture, "auto");
    Check(L.Language == (culture.StartsWith("pt") ? "pt-BR" : "en"), "Automatic fallback");
    Check(CultureInfo.CurrentCulture.Name == culture, "Formatting culture must not be overwritten");
    checks += 2;
}
foreach(var preference in new[] { "en", "pt-BR", "auto" }) {
    L.Initialize(fixture, preference); L.SavePreference(preference); L.Initialize(fixture);
    Check(L.Preference == preference, "Preference round trip"); checks++;
}
L.Initialize(fixture, "unsupported"); Check(L.Preference == "auto", "Unsupported preference fallback"); checks++;
L.Initialize(fixture, "en");
Check(L.T("Cancelar") == "Cancel", "English label");
Check(L.Engine("Conteudo diferente.") == "Different content.", "Engine translation");
Check(L.Engine("Campo desconhecido: I_İ_ı_ß_日本語.pdf") == "Unknown field: I_İ_ı_ß_日本語.pdf", "Opaque diagnostic argument");
Check(L.T("user-authored filename.pdf") == "user-authored filename.pdf", "No arbitrary translation"); checks+=4;
var operation = JsonNode.Parse("""{"report":"CANONICAL REPORT","state":"completed","events":[],"plan":{"id":"sample","digest":"unchanged","profile":{"name":"Seleção"},"entries":[{"source":"C:\\Seleção\\AÇÃO.txt","name":"acao.txt","action":"rename","reason":"Pipeline de normalizacao do perfil."}],"warnings":[]}}""")!;
var operationBytes = operation.ToJsonString();
var rendered = ReportView.Render(operation);
Check(rendered.Contains("C:\\Seleção\\AÇÃO.txt", StringComparison.Ordinal), "Report preserves paths");
Check(rendered.Contains("CANONICAL REPORT", StringComparison.Ordinal), "Report retains original");
Check(operationBytes == operation.ToJsonString(), "Report cannot mutate operation"); checks+=3;
using(var ptStream = Assembly.GetExecutingAssembly().GetManifestResourceStream("ASNO.Desktop.Localization.pt-BR.json")!)
using(var enStream = Assembly.GetExecutingAssembly().GetManifestResourceStream("ASNO.Desktop.Localization.en.json")!) {
    var pt = JsonSerializer.Deserialize<Dictionary<string,string>>(ptStream)!;
    var en = JsonSerializer.Deserialize<Dictionary<string,string>>(enStream)!;
    Check(pt.Keys.Order().SequenceEqual(en.Keys.Order()), "Catalog key parity"); checks++;
    foreach(var (key, value) in en) {
        var argsForFormat = Enumerable.Range(0, 16).Select(_ => (object)0.5).ToArray();
        Check(!string.IsNullOrWhiteSpace(value), "Empty translation: " + key);
        // Formatting placeholders must be parseable in each language.
        _ = string.Format(CultureInfo.InvariantCulture, value, argsForFormat);
        _ = string.Format(CultureInfo.InvariantCulture, key, argsForFormat);
        string Indices(string text) => string.Join(",", System.Text.RegularExpressions.Regex.Matches(text, @"(?<!\{)\{(\d+)(?:[,}:])").Select(m => m.Groups[1].Value).Order());
        Check(Indices(key) == Indices(value), "Translation lost a formatting argument: " + key);
        checks++;
    }
}
// Pure ABI transforms: no filesystem operations and no profile mutation.
var presets = NativeCore.Profile("presets")["profiles"]!.AsArray();
var samples = new[] { "AÇÃO__ - Final!!.PDF", "I_İ_ı_i.TXT", "Straße_日本語_😀.png", "e\u0301cole  --  ç.txt" };
foreach(var profile in presets) {
    var serialized = NativeCore.Serialize(profile!);
    foreach(var name in samples) {
        var outputs = new List<string>();
        foreach(var language in new[] { "pt-BR", "en" }) {
            foreach(var culture in new[] { "pt-BR", "en-US", "tr-TR" }) {
                CultureInfo.CurrentCulture = CultureInfo.GetCultureInfo(culture);
                L.Initialize(fixture, language);
                outputs.Add(NativeCore.Serialize(NativeCore.Normalize(name, profile!.AsObject())));
            }
        }
        Check(outputs.Distinct(StringComparer.Ordinal).Count() == 1, "Locale changed normalization: " + name);
        Check(NativeCore.Serialize(profile!) == serialized, "Locale changed profile"); checks+=2;
    }
}
CultureInfo.CurrentCulture = originalCulture; CultureInfo.CurrentUICulture = originalUi;
Console.WriteLine($"Localization: {checks} checks passed; fixtures: {fixture}");
