using System.Text;
using System.Text.Json.Nodes;

namespace ASNO.Desktop;

internal static class ReportView
{
    public static string Render(JsonNode operation)
    {
        var raw = operation["report"]?.ToString() ?? "";
        if (L.IsPortuguese) return raw;
        var plan = operation["plan"]!.AsObject();
        var text = new StringBuilder();
        text.AppendLine(L.T("Visão do relatório — somente leitura"));
        text.AppendLine("ID: " + plan["id"]);
        text.AppendLine(L.T("Estado: ") + operation["state"]);
        text.AppendLine(L.T("Perfil: ") + plan["profile"]?["name"]);
        text.AppendLine("Digest: " + plan["digest"]);
        text.AppendLine(L.T("PLANEJADO — não comprova execução:"));
        foreach (var entry in plan["entries"]!.AsArray()) {
            text.AppendLine(entry!["source"] + " → " + entry["name"]);
            text.AppendLine(entry["action"] + ": " + L.Engine(entry["reason"]?.ToString() ?? ""));
        }
        text.AppendLine(L.T("EVENTOS REGISTRADOS — dados originais:"));
        foreach (var item in operation["events"]!.AsArray()) text.AppendLine(item!.ToJsonString());
        text.AppendLine(L.T("AVISOS DA ANÁLISE:"));
        foreach (var warning in plan["warnings"]!.AsArray()) text.AppendLine(L.Engine(warning?["reason"]?.ToString() ?? warning?.ToString() ?? ""));
        text.AppendLine(L.T("Quarentena não libera espaço. O histórico não substitui backup."));
        text.AppendLine(L.T("RELATÓRIO ORIGINAL — preservado para auditoria:"));
        return text.Append(raw).ToString();
    }
}
