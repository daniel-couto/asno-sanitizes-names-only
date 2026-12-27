using System.Globalization;
using System.Reflection;
using System.Text.Json;

namespace ASNO.Desktop;

// Localization is presentation-only. Never pass user names, paths, profile values
// or serialized operation documents through T/F.
internal static class L
{
    private static readonly IReadOnlyDictionary<string, string> English = Load("en");
    private static readonly IReadOnlyDictionary<string, string> EngineEnglish = Load("engine.en");
    public static string Preference { get; private set; } = "auto";
    public static bool IsPortuguese { get; private set; }
    public static string Language => IsPortuguese ? "pt-BR" : "en";
    public static string StateDirectory { get; private set; } = "";
    public static string T(string source) => !IsPortuguese && English.TryGetValue(source, out var text) ? text : source;
    public static string F(string source, params object?[] values) => string.Format(CultureInfo.CurrentCulture, T(source), values);
    public static string ProfileName(System.Text.Json.Nodes.JsonObject profile, bool builtin)
        => builtin ? Engine(profile["name"]?.ToString() ?? "") : profile["name"]?.ToString() ?? "";
    public static string Engine(string source)
    {
        if (IsPortuguese || source.Length == 0) return source;
        if (EngineEnglish.TryGetValue(source, out var text)) return text;
        // Dynamic diagnostics have fixed prefixes followed by opaque user data.
        // Translate only an explicit prefix, preserving paths/IDs byte-for-byte.
        const string related = " Analises relacionadas disponiveis nos detalhes.";
        if (source.EndsWith(related, StringComparison.Ordinal))
            return Engine(source[..^related.Length]) + EngineEnglish[related];
        foreach (var prefix in EngineEnglish.Keys.Where(k => k.EndsWith(": ", StringComparison.Ordinal) || k.EndsWith("(Windows ", StringComparison.Ordinal)).OrderByDescending(k => k.Length))
            if (source.StartsWith(prefix, StringComparison.Ordinal)) return EngineEnglish[prefix] + source[prefix.Length..];
        return source;
    }
    private static IReadOnlyDictionary<string, string> Load(string language)
    {
        using var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream($"ASNO.Desktop.Localization.{language}.json")
            ?? throw new InvalidOperationException("Missing localization resource: " + language);
        return JsonSerializer.Deserialize<Dictionary<string, string>>(stream) ?? throw new InvalidOperationException("Invalid localization resource");
    }
    public static void Initialize(string state, string? sessionLanguage = null)
    {
        StateDirectory = state;
        string saved = "auto";
        try {
            var path = Path.Combine(state, "language.txt");
            var info = new FileInfo(path);
            if (info.Exists && info.Length <= 32 && !info.Attributes.HasFlag(FileAttributes.ReparsePoint))
                saved = File.ReadAllText(path).Trim();
        } catch (IOException) { } catch (UnauthorizedAccessException) { }
        Preference = sessionLanguage ?? saved;
        if (Preference is not ("auto" or "pt-BR" or "en")) Preference = "auto";
        IsPortuguese = Preference == "pt-BR" || (Preference == "auto" && CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "pt");
        // UI resources follow our choice. Filesystem and profile algorithms retain
        // their explicit invariant/ordinal policies and CurrentCulture is untouched.
        CultureInfo.CurrentUICulture = CultureInfo.GetCultureInfo(Language);
        CultureInfo.DefaultThreadCurrentUICulture = CultureInfo.CurrentUICulture;
    }
    public static void SavePreference(string value)
    {
        if (value is not ("auto" or "pt-BR" or "en")) throw new ArgumentException("Unsupported language", nameof(value));
        Directory.CreateDirectory(StateDirectory);
        if (File.GetAttributes(StateDirectory).HasFlag(FileAttributes.ReparsePoint))
            throw new IOException("Language state directory cannot be a reparse point.");
        var destination = Path.Combine(StateDirectory, "language.txt");
        if (File.Exists(destination) && File.GetAttributes(destination).HasFlag(FileAttributes.ReparsePoint))
            throw new IOException("Language preference cannot be a reparse point.");
        var temporary = Path.Combine(StateDirectory, "language-" + Guid.NewGuid().ToString("N") + ".tmp");
        try {
            using (var file = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None)) {
                var bytes = System.Text.Encoding.UTF8.GetBytes(value);
                file.Write(bytes); file.Flush(true);
            }
            File.Move(temporary, destination, true);
            Preference = value;
        } finally { if (File.Exists(temporary)) File.Delete(temporary); }
    }
}
