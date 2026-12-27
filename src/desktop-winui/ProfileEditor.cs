using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Markup;
using System.Collections.ObjectModel;
using System.Text.Json.Nodes;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace ASNO.Desktop;
internal sealed record Choice(string Value, string Label)
{
    public override string ToString() => Label;
}
internal sealed class ProfileEditor : ContentDialog
{
    private JsonObject draft;
    private readonly JsonObject original;
    private readonly Dictionary<string, Func<JsonNode?>> options = new();
    private readonly HashSet<string> changedOptions = new();
    private readonly List<Action<JsonObject>> fields = new();
    private readonly List<Action<JsonObject>> refillOptions = new();
    private readonly ObservableCollection<ListViewItem> ruleItems = new();
    private readonly ListView rules = new() { MaxHeight = 260, SelectionMode = ListViewSelectionMode.Single };
    private JsonArray? dragRules;
    private ListViewItem? draggedRule;
    private double dragY, dragX;
    private int insertionIndex;
    private readonly Border insertionLine = new() { Height = 2, VerticalAlignment = VerticalAlignment.Top, IsHitTestVisible = false, Visibility = Visibility.Collapsed, Background = new SolidColorBrush(Microsoft.UI.Colors.DodgerBlue) };
    private bool reordering;
    private readonly TextBox pattern = new() { Header = L.T("Texto a procurar"), MaxLength = 4096 };
    private readonly TextBox replacement = new() { Header = L.T("Substituir por"), MaxLength = 4096 };
    private readonly CheckBox ignoreCase = new() { Content = L.T("Ignorar diferenças entre maiúsculas e minúsculas") };
    private readonly CheckBox replaceAll = new() { Content = L.T("Substituir todas as ocorrências"), IsChecked = true };
    private readonly TextBox example = new() { Header = L.T("Nome para testar"), Text = "  AÇÃO__ - Final!!.PDF", MaxLength = 32767 };
    private readonly TextBlock result = new() { TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true };
    private readonly TextBlock diagnostics = new() { TextWrapping = TextWrapping.Wrap };
    private readonly TextBlock error = new() { TextWrapping = TextWrapping.Wrap };
    private bool filling, pendingRule;
    private int selectedRule = -1;
    public JsonObject? SavedProfile { get; private set; }
    public ProfileEditor(XamlRoot root, JsonObject profile)
    {
        XamlRoot = root; Title = L.T("Configurar perfil"); PrimaryButtonText = L.T("Salvar revisão");
        CloseButtonText = L.T("Cancelar"); DefaultButton = ContentDialogButton.Close;
        FullSizeDesired = true; Resources["ContentDialogMaxWidth"] = 1000d;
        draft = profile.DeepClone().AsObject(); original = profile.DeepClone().AsObject();
        var body = new StackPanel { Spacing = 14 };
        var tabs = new Pivot();
        var names = Page(tabs, L.T("Nomes"));
        var source = NativeCore.Profile("describe", draft)["options"]!.AsObject();
        void N(string key, string label, params (string Value, string Label)[] values) => AddOption(names, source, key, label, values);
        N("case", L.T("Caixa das letras"), ("preserve", L.T("Preservar")), ("lowercase", L.T("Minúsculas")), ("uppercase", L.T("Maiúsculas")));
        N("accents", L.T("Acentuação"), ("preserve", L.T("Preservar acentos")), ("latin", L.T("Remover de letras latinas")), ("all", L.T("Remover marcas de todos os alfabetos")));
        N("cedilla", L.T("Cedilha — independente dos outros acentos"), ("preserve", L.T("Preservar ç / Ç")), ("convert", L.T("Converter para c / C")));
        N("underscores", L.T("Underscore (_)"), ("preserve", L.T("Preservar")), ("hyphen", L.T("Trocar por hífen (-)")), ("space", L.T("Trocar por espaço")), ("remove", L.T("Remover")));
        N("spaces", L.T("Espaços internos"), ("preserve", L.T("Preservar")), ("hyphen", L.T("Trocar por hífen (-)")), ("underscore", L.T("Trocar por underscore (_)")), ("remove", L.T("Remover")));
        N("special", L.T("Símbolos e pontuação"), ("legacy", L.T("Política do preset original")), ("preserve", L.T("Preservar símbolos válidos")), ("remove", L.T("Remover")), ("separator", L.T("Trocar por separador")), ("space", L.T("Trocar por espaço")));
        var whitelist = new TextBox { Header = L.T("Símbolos preservados como exceção"), Text = source["whitelist"]!.ToString(), MaxLength = 1024 };
        names.Children.Add(whitelist); options["whitelist"] = () => JsonValue.Create(whitelist.Text);
        whitelist.TextChanged += (_, _) => { if (!filling) changedOptions.Add("whitelist"); };
        refillOptions.Add(o => whitelist.Text = o["whitelist"]!.ToString());
        N("separator", L.T("Separador escolhido"), ("-", L.T("Hífen (-)")), ("_", L.T("Underscore (_)")));
        N("non_ascii", L.T("Caracteres que continuarem fora de ASCII"), ("preserve", L.T("Preservar outros alfabetos e emoji")), ("remove", L.T("Remover")), ("separator", L.T("Trocar por separador")));
        N("transliteration", L.T("Transliteração — não é tradução"), ("preserve", L.T("Não transliterar")), ("latin_ascii", L.T("Letras latinas para ASCII")), ("any_latin_ascii", L.T("Romanizar outros alfabetos com ICU e converter para ASCII")));
        N("extension", L.T("Caixa da extensão — não altera o formato"), ("preserve", L.T("Preservar")), ("preserve_lowercase", L.T("Minúsculas")), ("preserve_uppercase", L.T("Maiúsculas")));
        N("unicode", L.T("Normalização Unicode"), ("preserve", L.T("Sem regra adicional")), ("NFC", L.T("NFC — equivalência canônica")), ("NFD", L.T("NFD — decomposição canônica")), ("NFKC", L.T("NFKC — compatibilidade, pode perder distinções")), ("NFKD", L.T("NFKD — decomposição de compatibilidade")));
        N("long_names", L.T("Se o nome ultrapassar o limite"), ("block", L.T("Bloquear para revisão")), ("truncate_graphemes", L.T("Reduzir sem separar grafemas, preservando extensão e identificador")));
        foreach (var (key, label) in new[] { ("collapse_spaces", L.T("Reduzir espaços repetidos")), ("trim_spaces", L.T("Aparar espaços das extremidades")), ("collapse_hyphens", L.T("Reduzir hífens repetidos")), ("collapse_underscores", L.T("Reduzir underscores repetidos")), ("unify_separators", L.T("Unificar hífens e underscores no separador escolhido")), ("trim_separators", L.T("Aparar o separador escolhido das extremidades")) })
        {
            var input = new CheckBox { Content = label, IsChecked = source[key]!.GetValue<bool>() };
            names.Children.Add(input); options[key] = () => JsonValue.Create(input.IsChecked == true);
            input.Checked += (_, _) => { if (!filling) changedOptions.Add(key); };
            input.Unchecked += (_, _) => { if (!filling) changedOptions.Add(key); };
            refillOptions.Add(o => input.IsChecked = o[key]!.GetValue<bool>());
        }
        var order = Page(tabs, L.T("Regras e ordem"));
        order.Children.Add(Note(L.T("Arraste uma regra pelo ícone à esquerda para mudar a ordem. A posição indicada será usada ao soltar. Regras desativadas preservam seus parâmetros.")));
        rules.ItemsSource = ruleItems;
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(rules, L.T("Ordem de execução das regras"));
        var ruleHost = new Grid(); ruleHost.Children.Add(rules); ruleHost.Children.Add(insertionLine);
        order.Children.Add(ruleHost);
        var ruleActions = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        ruleActions.Children.Add(LocalButton(L.T("Subir"), () => MoveRule(-1)));
        ruleActions.Children.Add(LocalButton(L.T("Descer"), () => MoveRule(1)));
        ruleActions.Children.Add(LocalButton(L.T("Adicionar substituição"), () => AddRule(false)));
        ruleActions.Children.Add(LocalButton(L.T("Adicionar regex"), () => AddRule(true)));
        ruleActions.Children.Add(LocalButton(L.T("Remover regra"), RemoveRule)); order.Children.Add(ruleActions);
        order.Children.Add(pattern); order.Children.Add(replacement); order.Children.Add(ignoreCase); order.Children.Add(replaceAll);
        order.Children.Add(LocalButton(L.T("Aplicar parâmetros à regra"), CommitPendingRule));
        order.Children.Add(Note(L.T("Regex usa RE2: \\1 a \\9 na substituição referem-se a capturas. Lookaround e referências dentro do padrão não são suportados. Máximo de 256 substituições por nome e memória limitada.")));
        rules.SelectionChanged += (_, _) =>
        {
            if (filling || reordering) return;
            try { CommitPendingRule(); LoadRule(); error.Text = ""; }
            catch (Exception failure) { filling = true; rules.SelectedIndex = selectedRule; filling = false; error.Text = L.Engine(failure.Message); }
        };
        pattern.TextChanged += (_, _) => { if (!filling) pendingRule = true; };
        replacement.TextChanged += (_, _) => { if (!filling) pendingRule = true; };
        ignoreCase.Click += (_, _) => pendingRule = true; replaceAll.Click += (_, _) => pendingRule = true;
        var duplicates = Page(tabs, L.T("Duplicatas"));
        Check(duplicates, L.T("Checar conteúdo em colisões de nomes"), "/conflicts/compare_exact_on_collision", true);
        Check(duplicates, L.T("Agrupar mesmo nome-base com extensões diferentes"), "/conflicts/same_stem_different_extensions", false);
        Check(duplicates, L.T("Buscar duplicatas exatas além das colisões"), "/duplicates/enabled", false);
        Select(duplicates, L.T("Onde buscar duplicatas"), "/duplicates/scope", "selected_tree", ("selected_tree", L.T("Árvore incluída na seleção")), ("same_directory", L.T("Dentro de cada pasta")));
        Check(duplicates, L.T("Unir a análise entre as raízes selecionadas"), "/scope/combine_selected_roots", false);
        Check(duplicates, L.T("Incluir extensões diferentes na deduplicação"), "/duplicates/include_different_extensions", false);
        Select(duplicates, L.T("Ação para cópias exatas comprovadas"), "/duplicates/action", "suggest", ("suggest", L.T("Apenas informar e preservar")), ("quarantine", L.T("Propor enviar excedentes à quarentena")));
        Select(duplicates, L.T("Cópia preservada — proteções e locais preferidos vêm antes"), "/duplicates/keeper_policy", "protected_then_preferred_root_then_stable_path", ("protected_then_preferred_root_then_stable_path", L.T("Ordem estável de caminho")), ("oldest_modified", L.T("Modificação mais antiga")), ("newest_modified", L.T("Modificação mais recente")), ("shortest_path", L.T("Caminho mais curto")));
        Text(duplicates, L.T("Caminhos absolutos preferidos — um por linha"), "/duplicates/preferred_paths", true);
        Check(duplicates, L.T("Sugerir nomes semelhantes"), "/similarity/names/enabled", false);
        Select(duplicates, L.T("Texto usado para comparar nomes"), "/similarity/names/comparison_target", "filename", ("filename", L.T("Nome com extensão")), ("stem", L.T("Nome-base sem extensão")), ("relative_path", L.T("Caminho relativo completo")));
        Percent(duplicates, L.T("Semelhança mínima dos nomes (%)"), "/similarity/names/threshold", 0.9);
        Check(duplicates, L.T("Sinalizar números diferentes como possível sequência"), "/similarity/names/preserve_numeric_tokens", true);
        Check(duplicates, L.T("Comparar conteúdo de texto UTF-8 por conjuntos de linhas"), "/similarity/content/enabled", false);
        Percent(duplicates, L.T("Semelhança mínima do texto (%)"), "/similarity/content/threshold", 0.8);
        Check(duplicates, L.T("Acrescentar percentual de texto ao sufixo em colisões"), "/conflicts/suffix/append_similarity", false);
        duplicates.Children.Add(Note(L.T("Similaridade nunca autoriza remoção. Quarentena exige igualdade integral e verificação de metadados. Arquivos sem comparador não recebem um percentual inventado.")));
        var cleanup = Page(tabs, L.T("Limpeza e proteção"));
        Check(cleanup, L.T("Ativar regras de descarte recuperável"), "/cleanup/enabled", false);
        Check(cleanup, L.T("Diferenciar maiúsculas e minúsculas nas listas"), "/cleanup/case_sensitive", false);
        Text(cleanup, L.T("Extensões indesejadas com ponto — uma por linha"), "/cleanup/unwanted_extensions", true);
        Text(cleanup, L.T("Substrings indesejadas no nome original — uma por linha"), "/cleanup/unwanted_substrings", true);
        Text(cleanup, L.T("Substrings que protegem o arquivo — uma por linha"), "/cleanup/protected_substrings", true);
        Text(cleanup, L.T("Caminhos absolutos protegidos e seus descendentes"), "/cleanup/protected_paths", true);
        Check(cleanup, L.T("A proteção também impede quarentena por duplicidade"), "/cleanup/protect_from_deduplication", true);
        cleanup.Children.Add(Note(L.T("A proteção prevalece sobre o descarte. As listas procuram no nome original, não no texto dentro do arquivo. Não há exclusão permanente.")));
        var scope = Page(tabs, L.T("Perfil e relatório"));
        Text(scope, L.T("Nome do perfil"), "/name"); Text(scope, L.T("Descrição"), "/description");
        Check(scope, L.T("Processar arquivos"), "/scope/files", true); Check(scope, L.T("Processar nomes de pastas"), "/scope/directories", true);
        Check(scope, L.T("Renomear as próprias pastas selecionadas"), "/scope/rename_selected_directories", false);
        Check(scope, L.T("Processar o conteúdo das pastas selecionadas"), "/scope/include_directory_contents", true);
        Check(scope, L.T("Incluir subpastas recursivamente"), "/scope/recursive", true);
        Check(scope, L.T("Gerar relatório TXT nos locais selecionados"), "/report/enabled", true);
        Select(scope, L.T("Detalhamento do relatório"), "/report/verbosity", "decisions", ("summary", L.T("Resumo")), ("decisions", L.T("Decisões por item")), ("trace", L.T("Cada transformação")), ("diagnostic", L.T("Diagnóstico técnico")));
        var duplicateProfile = new CheckBox { Content = L.T("Salvar como novo perfil independente") };
        scope.Children.Add(duplicateProfile);
        fields.Add(p => { if (duplicateProfile.IsChecked == true) { p["id"] = "perfil-" + Guid.NewGuid().ToString("N")[..12]; p["revision"] = 1; } });
        scope.Children.Add(Note(L.T("O diário interno de recuperação é obrigatório, mesmo com o relatório adicional desativado. Perfis importados não executam comandos.")));
        body.Children.Add(tabs); body.Children.Add(example);
        body.Children.Add(LocalButton(L.T("Testar nome e mostrar etapas"), TestName));
        body.Children.Add(result); body.Children.Add(diagnostics); body.Children.Add(error);
        Content = new ScrollViewer { Content = body, MaxHeight = Math.Max(260, root.Size.Height - 190) };
        tabs.SelectionChanged += (_, _) => Try(() => { CommitPendingRule(); CommitNames(); RefreshRules(); });
        PrimaryButtonClick += (_, args) =>
        {
            try { CommitPendingRule(); var next = Build(); SavedProfile = JsonNode.DeepEquals(next, original) ? null : next; }
            catch (Exception failure) { args.Cancel = true; error.Text = L.Engine(failure.Message); }
        };
        RefreshRules(); TestName();
    }
    private static TextBlock Note(string text) => new() { Text = text, TextWrapping = TextWrapping.Wrap, Opacity = 0.75 };
    private StackPanel Page(Pivot tabs, string title)
    {
        var form = new StackPanel { Spacing = 12, Margin = new Thickness(0, 10, 12, 10) };
        tabs.Items.Add(new PivotItem { Header = title, Content = new ScrollViewer { Content = form, MaxHeight = 355, HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled } });
        return form;
    }
    private Button LocalButton(string title, Action action)
    {
        var button = new Button { Content = title }; button.Click += (_, _) => Try(action); return button;
    }
    private void Try(Action action) { try { action(); error.Text = ""; } catch (Exception failure) { error.Text = L.Engine(failure.Message); } }
    private static JsonNode? Get(JsonObject value, string path)
    {
        JsonNode? current = value; foreach (var key in path.Trim('/').Split('/')) current = current?[key]; return current;
    }
    private static void Put(JsonObject value, string path, JsonNode? item)
    {
        var parts = path.Trim('/').Split('/'); JsonObject current = value;
        foreach (var part in parts[..^1]) { current[part] ??= new JsonObject(); current = current[part]!.AsObject(); }
        current[parts[^1]] = item;
    }
    private void AddOption(StackPanel parent, JsonObject source, string key, string label, (string Value, string Label)[] values)
    {
        var items = values.Select(p => new Choice(p.Value, p.Label)).ToList();
        var input = new ComboBox { Header = label, ItemsSource = items, SelectedItem = items.First(p => p.Value == source[key]!.ToString()), HorizontalAlignment = HorizontalAlignment.Stretch };
        parent.Children.Add(input); options[key] = () => JsonValue.Create(((Choice)input.SelectedItem).Value);
        input.SelectionChanged += (_, _) => { if (!filling) changedOptions.Add(key); };
        refillOptions.Add(o => input.SelectedItem = items.First(p => p.Value == o[key]!.ToString()));
    }
    private void Check(StackPanel parent, string title, string path, bool fallback)
    {
        var input = new CheckBox { Content = title, IsChecked = Get(draft, path)?.GetValue<bool>() ?? fallback };
        parent.Children.Add(input); fields.Add(p => { if ((input.IsChecked == true) != (Get(original, path)?.GetValue<bool>() ?? fallback)) Put(p, path, JsonValue.Create(input.IsChecked == true)); });
    }
    private void Select(StackPanel parent, string title, string path, string fallback, params (string Value, string Label)[] choices)
    {
        var items = choices.Select(p => new Choice(p.Value, p.Label)).ToList(); var initial = Get(draft, path)?.ToString() ?? fallback;
        var input = new ComboBox { Header = title, ItemsSource = items, SelectedItem = items.First(p => p.Value == initial), HorizontalAlignment = HorizontalAlignment.Stretch };
        parent.Children.Add(input); fields.Add(p => { var value = ((Choice)input.SelectedItem).Value; if (value != initial) Put(p, path, JsonValue.Create(value)); });
    }
    private void Text(StackPanel parent, string title, string path, bool lines = false)
    {
        var initial = Get(draft, path); var text = lines ? string.Join(Environment.NewLine, initial?.AsArray().Select(p => p!.ToString()) ?? []) : initial?.ToString() ?? "";
        var input = new TextBox { Header = title, Text = text, AcceptsReturn = lines, MaxLength = lines ? 16000 : 4096, TextWrapping = lines ? TextWrapping.Wrap : TextWrapping.NoWrap, MinHeight = lines ? 100 : 0 };
        parent.Children.Add(input); fields.Add(p => { if (input.Text != text) Put(p, path, lines ? new JsonArray(input.Text.Split(['\r', '\n'], StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries).Select(s => (JsonNode?)JsonValue.Create(s)).ToArray()) : JsonValue.Create(input.Text)); });
    }
    private void Percent(StackPanel parent, string title, string path, double fallback)
    {
        var initial = Get(draft, path)?.GetValue<double>() ?? fallback;
        var input = new NumberBox { Header = title, Minimum = 0, Maximum = 100, Value = initial * 100, SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Compact };
        parent.Children.Add(input); fields.Add(p => { if (!double.IsFinite(input.Value) || input.Value < 0 || input.Value > 100) throw new InvalidOperationException(L.T("O percentual deve ficar entre 0 e 100.")); if (Math.Abs(input.Value - initial * 100) > 0.0000001) Put(p, path, JsonValue.Create(input.Value / 100)); });
    }
    private void CommitNames()
    {
        if (changedOptions.Count == 0) return;
        var values = new JsonObject(); foreach (var key in changedOptions) values[key] = options[key]();
        draft = NativeCore.Profile("configure", draft, values)["profile"]!.AsObject(); changedOptions.Clear();
    }
    private JsonObject Build()
    {
        CommitNames(); var value = draft.DeepClone().AsObject(); foreach (var field in fields) field(value);
        if (Get(value, "/similarity/content/enabled")!.GetValue<bool>() && Get(value, "/similarity/content/comparators")!.AsArray().Count == 0)
            Put(value, "/similarity/content/comparators", new JsonArray("utf8_line_jaccard_v1"));
        return NativeCore.Profile("validate", value)["profile"]!.AsObject();
    }
    private JsonArray OrderedRules()
    {
        if (Get(draft, "/normalization/order_mode")?.ToString() == "manual")
            return Get(draft, "/normalization/rules")!.DeepClone().AsArray();
        var resolved = NativeCore.Profile("describe", draft)["resolved_rules"]!.DeepClone().AsArray();
        foreach (var rule in Get(draft, "/normalization/rules")!.AsArray()) if (rule?["enabled"]?.GetValue<bool>() == false) resolved.Add(rule.DeepClone());
        return resolved;
    }
    private void ManualRules(JsonArray value)
    {
        Put(draft, "/normalization/rules", value); Put(draft, "/normalization/order_mode", JsonValue.Create("manual")); draft["normalization"]!.AsObject().Remove("explicit_order");
    }
    private void RefreshRules(int index = -1)
    {
        filling = true; selectedRule = -1; pendingRule = false; ruleItems.Clear();
        var entries = OrderedRules();
        for (int i = 0; i < entries.Count; ++i)
        {
            int position = i; var entry = entries[i]!.AsObject();
            var item = new ListViewItem { Tag = i, HorizontalContentAlignment = HorizontalAlignment.Stretch };
            var check = new CheckBox { IsChecked = entry["enabled"]?.GetValue<bool>() ?? true, Content = RuleTitle(entry) };
            check.Click += (_, _) => Try(() => { CommitPendingRule(); var next = OrderedRules(); next[position]!["enabled"] = check.IsChecked == true; ManualRules(next); RefreshRules(position); });
            var grip = new Thumb { Width = 24, Height = 32, VerticalAlignment = VerticalAlignment.Center };
            grip.Template = (ControlTemplate)XamlReader.Load("""
                <ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">
                    <Grid Background="Transparent"><FontIcon Glyph="&#xE700;" FontSize="16" Opacity="0.7" /></Grid>
                </ControlTemplate>
                """);
            ToolTipService.SetToolTip(grip, L.T("Arraste para mudar a ordem"));
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(grip, L.T("Arrastar ") + RuleTitle(entry));
            grip.DragStarted += (_, _) => StartRuleDrag(item, grip);
            grip.DragDelta += (_, args) => UpdateRuleDrag(args.HorizontalChange, args.VerticalChange);
            grip.DragCompleted += (_, args) => CompleteRuleDrag(args.Canceled);
            var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
            row.Children.Add(grip); row.Children.Add(check); item.Content = row;
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(item, RuleTitle(entry));
            ruleItems.Add(item);
        }
        filling = false; if (index >= 0 && index < entries.Count) rules.SelectedIndex = index; else LoadRule();
        filling = true; var values = NativeCore.Profile("describe", draft)["options"]!.AsObject(); foreach (var fill in refillOptions) fill(values); filling = false;
    }
    internal static string RuleTitle(JsonObject rule)
    {
        var id = rule["id"]!.ToString();
        var labels = new Dictionary<string, string> { ["strip_diacritics"] = L.T("Remover acentos"), ["cedilla_to_c"] = L.T("Converter cedilha"), ["transliterate"] = L.T("Transliterar com ICU"), ["lowercase"] = L.T("Minúsculas"), ["uppercase"] = L.T("Maiúsculas"), ["punctuation"] = L.T("Pontuação do preset"), ["special_characters"] = L.T("Tratar símbolos"), ["non_ascii"] = L.T("Tratar caracteres fora de ASCII"), ["underscores"] = L.T("Tratar underscore"), ["collapse_whitespace"] = L.T("Reduzir espaços"), ["trim_whitespace"] = L.T("Aparar espaços"), ["spaces_to_separator"] = L.T("Trocar espaços por separador"), ["collapse_separator"] = L.T("Reduzir separadores"), ["trim_separator"] = L.T("Aparar separadores"), ["unicode_normalize"] = L.T("Normalizar Unicode"), ["replace_literal"] = L.T("Substituição literal"), ["replace_regex"] = L.T("Substituição por regex"), ["unify_separators"] = L.T("Unificar separadores"), ["remove_whitespace"] = L.T("Remover espaços") };
        return labels.GetValueOrDefault(id, id);
    }
    private void LoadRule()
    {
        if (filling) return;
        filling = true; selectedRule = rules.SelectedIndex; pendingRule = false;
        var entries = OrderedRules(); var entry = selectedRule >= 0 ? entries[selectedRule] : null;
        var id = entry?["id"]?.ToString(); bool literal = id == "replace_literal", regex = id == "replace_regex";
        pattern.IsEnabled = replacement.IsEnabled = literal || regex; ignoreCase.IsEnabled = replaceAll.IsEnabled = regex;
        pattern.Header = regex ? L.T("Padrão RE2") : L.T("Texto literal a procurar");
        pattern.Text = entry?["params"]?[literal ? "from" : "pattern"]?.ToString() ?? "";
        replacement.Text = entry?["params"]?[literal ? "to" : "replacement"]?.ToString() ?? "";
        ignoreCase.IsChecked = entry?["params"]?["case_sensitive"]?.GetValue<bool>() == false;
        replaceAll.IsChecked = entry?["params"]?["replace_all"]?.GetValue<bool>() ?? true;
        filling = false;
    }
    private void CommitPendingRule()
    {
        if (!pendingRule || selectedRule < 0) return;
        var entries = OrderedRules(); var entry = entries[selectedRule]!.AsObject();
        bool regex = entry["id"]!.ToString() == "replace_regex";
        if (!regex && entry["id"]!.ToString() != "replace_literal") return;
        entry["params"] = regex ? new JsonObject { ["pattern"] = pattern.Text, ["replacement"] = replacement.Text, ["case_sensitive"] = ignoreCase.IsChecked != true, ["replace_all"] = replaceAll.IsChecked == true, ["max_replacements"] = entry["params"]?["max_replacements"]?.GetValue<int>() ?? 256 }
            : new JsonObject { ["from"] = pattern.Text, ["to"] = replacement.Text };
        var candidate = draft.DeepClone().AsObject(); Put(candidate, "/normalization/rules", entries); Put(candidate, "/normalization/order_mode", JsonValue.Create("manual")); candidate["normalization"]!.AsObject().Remove("explicit_order");
        NativeCore.Profile("validate", candidate); draft = candidate; pendingRule = false;
    }
    private void MoveRule(int direction)
    {
        CommitPendingRule(); int from = rules.SelectedIndex, to = from + direction; var entries = OrderedRules();
        if (from < 0 || to < 0 || to >= entries.Count) return;
        var value = entries[from]!.DeepClone(); entries.RemoveAt(from); entries.Insert(to, value); ManualRules(entries); RefreshRules(to);
    }
    private void StartRuleDrag(ListViewItem item, Thumb grip)
    {
        try
        {
            CommitPendingRule();
            dragRules = OrderedRules(); draggedRule = item; reordering = true;
            var start = grip.TransformToVisual(rules).TransformPoint(new Point(grip.ActualWidth / 2, grip.ActualHeight / 2));
            dragX = start.X; dragY = start.Y;
            rules.SelectedItem = item;
            UpdateRuleDrag(0, 0); error.Text = "";
        }
        catch (Exception failure)
        {
            reordering = false; dragRules = null; draggedRule = null;
            insertionLine.Visibility = Visibility.Collapsed; error.Text = L.Engine(failure.Message);
        }
    }
    private void UpdateRuleDrag(double horizontalChange, double verticalChange)
    {
        if (!reordering) return;
        dragX += horizontalChange; dragY += verticalChange;
        insertionIndex = ruleItems.Count;
        double lineY = 0;
        for (int i = 0; i < ruleItems.Count; ++i)
        {
            var item = ruleItems[i];
            double top = item.TransformToVisual(rules).TransformPoint(new Point()).Y;
            lineY = top + item.ActualHeight;
            if (dragY < top + item.ActualHeight / 2) { insertionIndex = i; lineY = top; break; }
        }
        bool inside = dragX >= 0 && dragX <= rules.ActualWidth && dragY >= 0 && dragY <= rules.ActualHeight;
        insertionLine.Margin = new Thickness(0, Math.Clamp(lineY, 0, Math.Max(0, rules.ActualHeight - 2)), 0, 0);
        insertionLine.Visibility = inside ? Visibility.Visible : Visibility.Collapsed;
    }
    private void CompleteRuleDrag(bool cancelled)
    {
        var snapshot = dragRules;
        if (!reordering || snapshot == null) return;
        int originalIndex = draggedRule?.Tag is int index ? index : selectedRule;
        try
        {
            bool inside = dragX >= 0 && dragX <= rules.ActualWidth && dragY >= 0 && dragY <= rules.ActualHeight;
            int target = insertionIndex > originalIndex ? insertionIndex - 1 : insertionIndex;
            if (cancelled || !inside || target == originalIndex) return;
            if (target < 0 || target >= snapshot.Count || originalIndex < 0 || originalIndex >= snapshot.Count)
                throw new InvalidOperationException(L.T("A posição da regra não pôde ser conferida."));
            var value = snapshot[originalIndex]!.DeepClone(); snapshot.RemoveAt(originalIndex); snapshot.Insert(target, value);
            ManualRules(snapshot);
            RefreshRules(target); error.Text = "";
        }
        catch (Exception failure) { error.Text = L.Engine(failure.Message); }
        finally { reordering = false; dragRules = null; draggedRule = null; insertionLine.Visibility = Visibility.Collapsed; LoadRule(); }
    }
    private void AddRule(bool regex)
    {
        CommitPendingRule(); var entries = OrderedRules();
        if (entries.Count >= 64) throw new InvalidOperationException(L.T("O perfil permite até 64 regras."));
        entries.Add(new JsonObject { ["id"] = regex ? "replace_regex" : "replace_literal", ["params"] = regex ? new JsonObject { ["pattern"] = "[ _-]+", ["replacement"] = "-" } : new JsonObject { ["from"] = "texto", ["to"] = "substituição" } });
        ManualRules(entries); RefreshRules(entries.Count - 1);
    }
    private void RemoveRule() { int index = rules.SelectedIndex; if (index < 0) return; var entries = OrderedRules(); entries.RemoveAt(index); ManualRules(entries); RefreshRules(); }
    private void TestName()
    {
        CommitPendingRule(); var value = Build(); var transformed = NativeCore.Normalize(example.Text, value);
        result.Text = L.T("Resultado: ") + transformed["name"] + Environment.NewLine + string.Join(Environment.NewLine, transformed["trace"]!.AsArray().Select(t => $"{RuleTitle(new JsonObject { ["id"] = t!["rule"]!.DeepClone() })}: {t["before"]} → {t["after"]}"));
        diagnostics.Text = string.Join(Environment.NewLine, NativeCore.Profile("describe", value)["diagnostics"]!.AsArray().Select(d => L.Engine(d!["message"]!.ToString())));
    }
}

