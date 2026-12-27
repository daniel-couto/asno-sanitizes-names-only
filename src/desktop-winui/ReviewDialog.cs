using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using System.Text.Json.Nodes;

namespace ASNO.Desktop;

internal sealed class ReviewDialog : ContentDialog
{
    private readonly Dictionary<string, CheckBox> choices = new(StringComparer.OrdinalIgnoreCase);
    public string[] ChosenPaths => choices.Where(pair => pair.Value.IsChecked == true).Select(pair => pair.Key).ToArray();
    public ReviewDialog(XamlRoot root, JsonObject plan)
    {
        XamlRoot = root; Title = L.T("Grupos para revisão");
        PrimaryButtonText = L.T("Preparar isolamento selecionado"); CloseButtonText = L.T("Fechar");
        DefaultButton = ContentDialogButton.Close; IsPrimaryButtonEnabled = false;
        Resources["ContentDialogMaxWidth"] = 1100d;
        var body = new StackPanel { Spacing = 16 };
        body.Children.Add(new TextBlock { Text = L.T("Os arquivos permanecem no lugar. Marque apenas os que deseja mover para uma pasta de revisão. Este botão gera outra prévia; aplicar exige uma confirmação separada. Não há exclusão permanente."), TextWrapping = TextWrapping.Wrap });
        var groups = plan["review_groups"]?.AsArray() ?? new JsonArray();
        var blocked = groups.Where(g => g!["kind"]!.ToString() == "exact").SelectMany(g => g!["members"]!.AsArray()).Where(m => m!["compatible"]?.GetValue<bool>() != true).Select(m => m!["source"]!.ToString()).ToHashSet(StringComparer.OrdinalIgnoreCase);
        var pending = plan["entries"]!.AsArray().Where(e => e!["action"]!.ToString() == "quarantine").Select(e => e!["source"]!.ToString()).ToHashSet(StringComparer.OrdinalIgnoreCase);
        foreach (var group in groups)
        {
            var panel = new StackPanel { Spacing = 8 };
            panel.Children.Add(new TextBlock { Text = KindTitle(group!["kind"]!.ToString()), FontSize = 20, TextWrapping = TextWrapping.Wrap });
            if (group["keeper"] != null) panel.Children.Add(new TextBlock { Text = L.T("Cópia preservada sugerida: ") + group["keeper"] + L.T("\nDeixe ao menos uma cópia desmarcada. O próximo plano informa a cópia que será preservada."), TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true });
            foreach (var member in group["members"]!.AsArray())
            {
                var path = member!["source"]!.ToString();
                if (choices.ContainsKey(path))
                {
                    panel.Children.Add(new TextBlock { Text = path + L.T("\nJá listado em outro grupo acima; a seleção é única por arquivo."), TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true });
                    continue;
                }
                bool enabled = !blocked.Contains(path) && !pending.Contains(path) && member["can_isolate"]!.GetValue<bool>();
                var label = new TextBlock { Text = $"{path}\n{member["size"]} bytes · {member["extension"]}\n" + (member["sha256"]!.ToString() is { Length: > 0 } hash ? "SHA-256: " + hash : L.T("Hash não calculado")) + (enabled ? "" : L.T("\nPreservado/protegido ou já destinado à quarentena; consulte a prévia.")) + "\n" + L.Engine(member["warning"]?.ToString() ?? ""), TextWrapping = TextWrapping.Wrap };
                var check = new CheckBox { Content = label, IsEnabled = enabled };
                check.Checked += (_, _) => IsPrimaryButtonEnabled = choices.Values.Any(c => c.IsChecked == true);
                check.Unchecked += (_, _) => IsPrimaryButtonEnabled = choices.Values.Any(c => c.IsChecked == true);
                choices.Add(path, check); panel.Children.Add(check);
            }
            body.Children.Add(panel);
        }
        if (groups.Count == 0) body.Children.Add(new TextBlock { Text = L.T("Nenhum grupo encontrado neste escopo. Isso não prova que formatos diferentes representem obras distintas."), TextWrapping = TextWrapping.Wrap });
        body.Children.Add(new TextBlock { Text = L.T("Formatos diferentes não comprovam conteúdo equivalente. O orçamento de hashes é de 8 GiB; a comparação integral lê dados adicionais. Cobertura parcial aparece nos avisos da prévia. As pastas de revisão são organizadas sob .asno-quarantine e podem ser restauradas pelo histórico."), TextWrapping = TextWrapping.Wrap });
        Content = new ScrollViewer { Content = body, MaxHeight = 600 };
    }
    internal static string KindTitle(string kind) => kind switch
    {
        "exact" => L.T("Duplicatas exatas — bytes verificados"),
        "same_name_different_content" => L.T("Mesmo nome e extensão — conteúdos diferentes"),
        "different_formats" => L.T("Mesmo nome — possíveis versões em outros formatos"),
        _ => L.T("Mesmo nome — comparação incompleta")
    };
}
