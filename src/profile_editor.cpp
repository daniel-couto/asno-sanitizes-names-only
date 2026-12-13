#include "profile_editor.hpp"
#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <commdlg.h>
#include <sstream>

namespace asno {
namespace {
enum Kind { Choice, Check, Text, Lines, Percent };
struct Field {
    int page, id;
    Kind kind;
    std::string binding;
    bool normalization;
    Json fallback, initial;
    std::vector<std::pair<std::string, std::wstring>> choices;
    HWND control;
};
struct ProfileEditor {
    HWND owner = nullptr, window = nullptr, tabs = nullptr, sample = nullptr, output = nullptr,
         status = nullptr, rules_list = nullptr;
    HFONT font = nullptr;
    Json draft;
    bool accepted = false, finished = false, loading = false, rules_dirty = false;
    int page = 0, next_id = 3000, slots[5]{};
    std::vector<Field> fields;
    std::vector<std::vector<HWND>> pages = std::vector<std::vector<HWND>>(5);
    std::vector<Json> rules;
    std::vector<bool> enabled;
    NameResult last_example;
    HWND make(const wchar_t* cls, const std::wstring& text, int id, int x, int y, int width, int height,
              DWORD style, int page_id = -1) {
        auto control = CreateWindowExW((std::wstring(cls) == L"EDIT") ? WS_EX_CLIENTEDGE : 0, cls,
                                       text.c_str(), WS_CHILD | WS_VISIBLE | style, x, y, width, height,
                                       window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                       GetModuleHandleW(nullptr), nullptr);
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        if (page_id >= 0)
            pages[page_id].push_back(control);
        return control;
    }
    Json source(const Field& field) {
        if (field.normalization)
            return normalization_options(draft).at(field.binding);
        Json::json_pointer pointer(field.binding);
        return draft.contains(pointer) ? draft.at(pointer) : field.fallback;
    }
    void add(int target, Kind kind, const wchar_t* title, const std::string& binding, const Json& fallback,
             std::initializer_list<std::pair<std::string, std::wstring>> choices = {},
             bool normalization = false) {
        int slot = slots[target]++, x = slot % 2 ? 566 : 26, y = 60 + (slot / 2) * 54;
        auto id = next_id++;
        if (kind != Check)
            make(L"STATIC", title, 0, x, y, 506, 20, 0, target);
        auto ctl = make(kind == Choice  ? L"COMBOBOX"
                        : kind == Check ? L"BUTTON"
                                        : L"EDIT",
                        kind == Check ? title : L"", id, x, kind == Check ? y + 18 : y + 20, 506,
                        kind == Choice  ? 220
                        : kind == Lines ? 90
                                        : 27,
                        WS_TABSTOP | (kind == Choice  ? CBS_DROPDOWNLIST | WS_VSCROLL
                                      : kind == Check ? BS_AUTOCHECKBOX
                                      : kind == Lines ? ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL
                                                      : ES_AUTOHSCROLL),
                        target);
        if (kind == Text || kind == Lines || kind == Percent)
            SendMessageW(ctl, EM_SETLIMITTEXT, kind == Lines ? 16000 : 4096, 0);
        Field field{target,
                    id,
                    kind,
                    binding,
                    normalization,
                    fallback,
                    fallback,
                    std::vector<std::pair<std::string, std::wstring>>(choices),
                    ctl};
        if (kind == Choice)
            for (const auto& [value, label] : field.choices)
                SendMessageW(ctl, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        fields.push_back(std::move(field));
    }
    void add_lines(int target, const wchar_t* title, const std::string& binding, const Json& fallback) {
        add(target, Lines, title, binding, fallback); // Two multiline fields share the same visual row.
    }
    void text(HWND control, const std::string& value) {
        SetWindowTextW(control, wide(value).c_str());
    }
    std::string text(HWND control) {
        int size = GetWindowTextLengthW(control);
        std::wstring value(size + 1, L'\0');
        GetWindowTextW(control, value.data(), size + 1);
        value.resize(size);
        return utf8(value);
    }
    static std::string join(const Json& values) {
        std::string result;
        for (const auto& item : values) {
            if (!result.empty())
                result += "\r\n";
            result += item.get<std::string>();
        }
        return result;
    }
    static Json split(const std::string& value) {
        Json result = Json::array();
        std::istringstream input(value);
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            auto first = line.find_first_not_of(" \t");
            if (first == std::string::npos)
                continue;
            auto last = line.find_last_not_of(" \t");
            result.push_back(line.substr(first, last - first + 1));
        }
        return result;
    }
    void fill() {
        loading = true;
        for (auto& field : fields) {
            Json value = source(field);
            if (field.kind == Choice) {
                int selected = -1;
                for (size_t i = 0; i < field.choices.size(); ++i)
                    if (value == field.choices[i].first)
                        selected = i;
                SendMessageW(field.control, CB_SETCURSEL, selected, 0);
                field.initial = value;
            } else if (field.kind == Check) {
                SendMessageW(field.control, BM_SETCHECK, value.get<bool>() ? BST_CHECKED : BST_UNCHECKED, 0);
                field.initial = value;
            } else if (field.kind == Lines) {
                text(field.control, join(value));
                field.initial = value;
            } else if (field.kind == Percent) {
                std::ostringstream format;
                format.precision(8);
                format << value.get<double>() * 100;
                auto displayed = format.str();
                text(field.control, displayed);
                field.initial = std::stod(displayed);
            } else {
                text(field.control, value.get<std::string>());
                field.initial = value;
            }
        }
        rules.clear();
        enabled.clear();
        if (draft["normalization"].value("order_mode", "manual") == "assisted") {
            for (const auto& rule : resolved_rules(draft)) {
                rules.push_back(rule);
                enabled.push_back(true);
            }
            for (const auto& rule : draft["normalization"]["rules"])
                if (!rule.value("enabled", true)) {
                    rules.push_back(rule);
                    enabled.push_back(false);
                }
        } else
            for (const auto& rule : draft["normalization"]["rules"]) {
                rules.push_back(rule);
                enabled.push_back(rule.value("enabled", true));
            }
        rules_dirty = false;
        show_rules();
        loading = false;
    }
    Json read(const Field& field) {
        if (field.kind == Check)
            return SendMessageW(field.control, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if (field.kind == Choice) {
            int index = SendMessageW(field.control, CB_GETCURSEL, 0, 0);
            if (index < 0)
                return field.initial;
            return field.choices.at(index).first;
        }
        if (field.kind == Lines)
            return split(text(field.control));
        if (field.kind == Percent) {
            auto value = text(field.control);
            std::replace(value.begin(), value.end(), ',', '.');
            size_t end = 0;
            double number = std::stod(value, &end);
            if (end != value.size() || !std::isfinite(number) || number < 0 || number > 100)
                throw Error("invalid_options", "Percentual deve estar entre 0 e 100.");
            return number;
        }
        return text(field.control);
    }
    Json collect() {
        auto result = draft;
        auto options = normalization_options(draft);
        for (const auto& field : fields)
            if (field.page == page) {
                auto value = read(field);
                if (value == field.initial)
                    continue;
                if (field.normalization)
                    options[field.binding] = value;
                else
                    result[Json::json_pointer(field.binding)] =
                        field.kind == Percent ? Json(value.get<double>() / 100) : value;
            }
        if (page == 0)
            result = with_normalization_options(result, options);
        if (page == 1 && rules_dirty) {
            result["normalization"]["order_mode"] = "manual";
            result["normalization"].erase("explicit_order");
            result["normalization"]["rules"] = Json::array();
            for (size_t i = 0; i < rules.size(); ++i) {
                auto rule = rules[i];
                if (!enabled[i] || rule.contains("enabled"))
                    rule["enabled"] = enabled[i];
                result["normalization"]["rules"].push_back(rule);
            }
        }
        // Enabling text comparison chooses its explicitly displayed implementation.
        if (result["similarity"]["content"].value("enabled", false) &&
            result["similarity"]["content"]["comparators"].empty())
            result["similarity"]["content"]["comparators"] = Json::array({"utf8_line_jaccard_v1"});
        validate_profile(result);
        return result;
    }
    void preview() {
        if (loading)
            return;
        try {
            auto current = collect();
            last_example = normalize(text(sample), false, current);
            text(output, last_example.name);
            SetWindowTextW(status,
                           L"Exemplo calculado sem alterar arquivos. A ordem efetiva das regras prevalece.");
        } catch (const std::exception& error) {
            text(status, error.what());
            text(output, "");
        }
    }
    void show_rules(int select = -1) {
        bool was_loading = loading;
        loading = true;
        ListView_DeleteAllItems(rules_list);
        for (size_t i = 0; i < rules.size(); ++i) {
            auto label = wide(rule_label(rules[i]));
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = i;
            item.pszText = label.data();
            ListView_InsertItem(rules_list, &item);
            ListView_SetCheckState(rules_list, i, enabled[i]);
        }
        if (select >= 0) {
            ListView_SetItemState(rules_list, select, LVIS_SELECTED | LVIS_FOCUSED,
                                  LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(rules_list, select, FALSE);
        }
        loading = was_loading;
    }
    void activate(int next) {
        page = next;
        for (int index = 0; index < 5; ++index)
            for (auto control : pages[index])
                ShowWindow(control, index == page ? SW_SHOW : SW_HIDE);
        preview();
    }
    void initialize() {
        loading = true;
        font = reinterpret_cast<HFONT>(SendMessageW(owner, WM_GETFONT, 0, 0));
        if (!font)
            font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        tabs = make(WC_TABCONTROLW, L"", 2000, 12, 12, 1080, 620, WS_TABSTOP);
        for (const auto* label : {L"Nomes", L"Regras e teste", L"Duplicatas e semelhança",
                                  L"Limpeza e proteção", L"Perfil, escopo e relatório"}) {
            TCITEMW item{};
            item.mask = TCIF_TEXT;
            item.pszText = const_cast<LPWSTR>(label);
            TabCtrl_InsertItem(tabs, TabCtrl_GetItemCount(tabs), &item);
        }
        add(0, Choice, L"Caixa das letras", "case", "preserve",
            {{"preserve", L"Manter"}, {"lowercase", L"Minúsculas"}, {"uppercase", L"Maiúsculas"}}, true);
        add(0, Choice, L"Acentos", "accents", "preserve",
            {{"preserve", L"Preservar"},
             {"latin", L"Remover apenas de letras latinas"},
             {"all", L"Remover marcas de todos os alfabetos"}},
            true);
        add(0, Choice, L"Cedilha (ç / Ç)", "cedilla", "preserve",
            {{"preserve", L"Preservar"}, {"convert", L"Converter em c / C"}}, true);
        add(0, Choice, L"Underscore (_)", "underscores", "preserve",
            {{"preserve", L"Preservar"},
             {"hyphen", L"Trocar por hífen (-)"},
             {"space", L"Trocar por espaço"},
             {"remove", L"Remover"}},
            true);
        add(0, Choice, L"Espaços internos", "spaces", "preserve",
            {{"preserve", L"Manter"},
             {"hyphen", L"Trocar por hífen (-)"},
             {"underscore", L"Trocar por underscore (_)"},
             {"remove", L"Remover"}},
            true);
        add(0, Choice, L"Símbolos e pontuação", "special", "preserve",
            {{"legacy", L"Política do preset original (compatibilidade)"},
             {"preserve", L"Preservar caracteres válidos"},
             {"remove", L"Remover, exceto a lista abaixo"},
             {"separator", L"Trocar por separador"},
             {"space", L"Trocar por espaço"}},
            true);
        add(0, Text, L"Símbolos que a regra de pontuação deve preservar", "whitelist", "._-", {}, true);
        add(0, Choice, L"Caracteres sem equivalente ASCII (outros alfabetos, emoji)", "non_ascii", "preserve",
            {{"preserve", L"Preservar"}, {"separator", L"Substituir por separador"}, {"remove", L"Remover"}},
            true);
        add(0, Choice, L"Separador para símbolos e unificação", "separator", "-",
            {{"-", L"Hífen (-)"}, {"_", L"Underscore (_)"}}, true);
        add(0, Choice, L"Caixa da extensão (não converte o conteúdo)", "extension", "preserve_lowercase",
            {{"preserve", L"Preservar"},
             {"preserve_lowercase", L"Minúsculas"},
             {"preserve_uppercase", L"Maiúsculas"}},
            true);
        add(0, Check, L"Reduzir sequências de espaços a um espaço", "collapse_spaces", false, {}, true);
        add(0, Check, L"Aparar espaços nas extremidades", "trim_spaces", false, {}, true);
        add(0, Check, L"Reduzir hífens repetidos (--- → -)", "collapse_hyphens", false, {}, true);
        add(0, Check, L"Reduzir underscores repetidos (___ → _)", "collapse_underscores", false, {}, true);
        add(0, Check, L"Unificar hífens e underscores no separador escolhido", "unify_separators", false, {},
            true);
        add(0, Check, L"Aparar o separador escolhido das extremidades", "trim_separators", false, {}, true);
        add(0, Choice, L"Normalização Unicode", "unicode", "NFC",
            {{"preserve", L"Sem regra adicional"},
             {"NFC", L"NFC (recomendado)"},
             {"NFD", L"NFD"},
             {"NFKC", L"NFKC (pode perder distinções)"},
             {"NFKD", L"NFKD (pode perder distinções)"}},
            true);
        add(0, Choice, L"Transliteração (não traduz o nome)", "transliteration", "preserve",
            {{"preserve", L"Não transliterar"},
             {"latin_ascii", L"Letras latinas → ASCII"},
             {"any_latin_ascii", L"Outros alfabetos → latino → ASCII (ICU)"}},
            true);
        add(0, Choice, L"Quando o nome ultrapassar o limite", "long_names", "block",
            {{"block", L"Bloquear e solicitar revisão"},
             {"truncate_graphemes", L"Reduzir por grafemas, preservando extensão e identificador"}},
            true);
        make(L"STATIC",
             L"Validações de nome do Windows continuam obrigatórias. Mudanças ficam visíveis na prévia.", 0,
             26, 600, 1040, 28, 0, 0);
        rules_list = make(WC_LISTVIEWW, L"", 2100, 26, 70, 1040, 390,
                          LVS_REPORT | LVS_SINGLESEL | WS_BORDER | WS_TABSTOP, 1);
        ListView_SetExtendedListViewStyle(rules_list,
                                          LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH;
        column.pszText =
            const_cast<LPWSTR>(L"Ordem efetiva — desmarque para desativar; parâmetros preservados");
        column.cx = 1000;
        ListView_InsertColumn(rules_list, 0, &column);
        make(L"BUTTON", L"Subir", 2101, 26, 480, 120, 32, WS_TABSTOP, 1);
        make(L"BUTTON", L"Descer", 2102, 156, 480, 120, 32, WS_TABSTOP, 1);
        make(L"BUTTON", L"Ordem recomendada", 2103, 300, 480, 210, 32, WS_TABSTOP, 1);
        make(L"STATIC",
             L"A ordem que você escolher é exata. Regras sem efeito e resultados intermediários podem ser "
             L"conferidos no teste abaixo.",
             0, 26, 530, 1040, 50, 0, 1);
        add(2, Check, L"Checar conteúdo quando nomes de destino colidirem",
            "/conflicts/compare_exact_on_collision", true);
        add(2, Check, L"Agrupar mesmo nome-base com extensões diferentes",
            "/conflicts/same_stem_different_extensions", false);
        add(2, Check, L"Buscar duplicatas exatas além das colisões de nomes", "/duplicates/enabled", false);
        add(2, Choice, L"Onde buscar duplicatas por conteúdo", "/duplicates/scope", "selected_tree",
            {{"selected_tree", L"Toda a seleção e descendentes incluídos"},
             {"same_directory", L"Somente dentro de cada pasta"}});
        add(2, Check, L"Incluir extensões diferentes na deduplicação",
            "/duplicates/include_different_extensions", false);
        add(2, Choice, L"O que fazer com duplicatas exatas comprovadas", "/duplicates/action", "suggest",
            {{"suggest", L"Apenas informar e preservar"},
             {"quarantine", L"Propor mover excedentes para quarentena"}});
        add(2, Choice, L"Qual cópia manter (proteções e caminhos preferidos vêm antes)",
            "/duplicates/keeper_policy", "protected_then_preferred_root_then_stable_path",
            {{"protected_then_preferred_root_then_stable_path", L"Ordem estável de caminho"},
             {"oldest_modified", L"Data de modificação mais antiga"},
             {"newest_modified", L"Data de modificação mais recente"},
             {"shortest_path", L"Caminho mais curto"}});
        add(2, Check, L"Unir a análise entre todas as raízes selecionadas", "/scope/combine_selected_roots",
            false);
        add(2, Check, L"Sugerir arquivos com nomes semelhantes", "/similarity/names/enabled", false);
        add(2, Percent, L"Semelhança mínima dos nomes (%)", "/similarity/names/threshold", 0.9);
        add(2, Choice, L"Texto usado na comparação dos nomes", "/similarity/names/comparison_target",
            "filename",
            {{"filename", L"Nome completo, incluindo extensão"},
             {"stem", L"Nome-base, sem extensão"},
             {"relative_path", L"Caminho relativo completo"}});
        add(2, Check, L"Sinalizar números diferentes como possível sequência",
            "/similarity/names/preserve_numeric_tokens", true);
        add(2, Check, L"Comparar semelhança de conteúdo de texto UTF-8", "/similarity/content/enabled",
            false);
        add(2, Percent, L"Semelhança mínima do conteúdo de texto (%)", "/similarity/content/threshold", 0.8);
        add_lines(2, L"Priorizar cópias nestes caminhos absolutos (um por linha)",
                  "/duplicates/preferred_paths", Json::array());
        add(2, Check, L"Incluir percentual de texto no sufixo em colisões",
            "/conflicts/suffix/append_similarity", false);
        make(L"STATIC",
             L"Similaridade nunca autoriza remoção. Texto: Jaccard de linhas. PDF, imagens e mídia ainda não "
             L"têm comparadores.",
             0, 566, 500, 506, 80, 0, 2);
        add(3, Check, L"Ativar regras de descarte recuperável", "/cleanup/enabled", false);
        add(3, Check, L"Diferenciar maiúsculas nas listas", "/cleanup/case_sensitive", false);
        add_lines(3, L"Extensões indesejadas, com ponto (uma por linha)", "/cleanup/unwanted_extensions",
                  Json::array());
        add_lines(3, L"Substrings indesejadas no nome original", "/cleanup/unwanted_substrings",
                  Json::array());
        slots[3] += 4;
        add_lines(3, L"Substrings que protegem o arquivo", "/cleanup/protected_substrings", Json::array());
        add_lines(3, L"Caminhos absolutos protegidos e seus descendentes", "/cleanup/protected_paths",
                  Json::array());
        slots[3] += 4;
        add(3, Check, L"Proteção também impede quarentena por duplicidade",
            "/cleanup/protect_from_deduplication", true);
        make(L"STATIC",
             L"A proteção vence o descarte. As listas comparam o nome original; não procuram texto dentro "
             L"dos arquivos.\r\nA ação é quarentena no mesmo volume, não exclusão permanente.",
             0, 26, 505, 1040, 65, 0, 3);
        add(4, Text, L"Nome do perfil", "/name", "");
        add(4, Text, L"Identificador estável do perfil", "/id", "");
        add(4, Text, L"Descrição", "/description", "");
        add(4, Choice, L"Nível do relatório TXT", "/report/verbosity", "decisions",
            {{"summary", L"Resumo"},
             {"decisions", L"Decisões por item"},
             {"trace", L"Cada transformação"},
             {"diagnostic", L"Diagnóstico técnico"}});
        add(4, Check, L"Processar arquivos", "/scope/files", true);
        add(4, Check, L"Processar nomes de pastas", "/scope/directories", true);
        add(4, Check, L"Renomear as próprias pastas selecionadas", "/scope/rename_selected_directories",
            false);
        add(4, Check, L"Processar o conteúdo das pastas selecionadas", "/scope/include_directory_contents",
            true);
        add(4, Check, L"Incluir subpastas recursivamente", "/scope/recursive", true);
        add(4, Check, L"Gerar relatório também nos locais selecionados", "/report/enabled", true);
        make(L"STATIC",
             L"O diário interno para recuperação é obrigatório. O relatório adicional é "
             L"opcional.\r\nArquivos de configuração não executam comandos. Extensões são preservadas; não "
             L"há conversão de formatos.",
             0, 26, 430, 1040, 70, 0, 4);
        make(L"STATIC", L"Nome de teste:", 0, 26, 651, 100, 24, 0);
        sample =
            make(L"EDIT", L"  AÇÃO__ -  Final!!.PDF", 2200, 130, 646, 660, 29, WS_TABSTOP | ES_AUTOHSCROLL);
        make(L"BUTTON", L"Ver etapas do exemplo", 2201, 810, 646, 255, 31, WS_TABSTOP);
        make(L"STATIC", L"Resultado:", 0, 26, 689, 100, 24, 0);
        output = make(L"EDIT", L"", 2202, 130, 684, 935, 29, ES_READONLY | ES_AUTOHSCROLL | WS_TABSTOP);
        status = make(L"STATIC", L"", 2203, 26, 722, 1040, 28, 0);
        make(L"BUTTON", L"Duplicar perfil", 2300, 26, 765, 170, 34, WS_TABSTOP);
        make(L"BUTTON", L"Salvar perfil", 2301, 700, 765, 170, 34, WS_TABSTOP | BS_DEFPUSHBUTTON);
        make(L"BUTTON", L"Cancelar", 2302, 895, 765, 170, 34, WS_TABSTOP);
        fill();
        activate(0);
    }
    void move_rule(int direction) {
        int index = ListView_GetNextItem(rules_list, -1, LVNI_SELECTED), target = index + direction;
        if (index < 0 || target < 0 || target >= static_cast<int>(rules.size()))
            return;
        std::swap(rules[index], rules[target]);
        bool flag = enabled[index];
        enabled[index] = enabled[target];
        enabled[target] = flag;
        rules_dirty = true;
        show_rules(target);
        preview();
    }
    void command(int id, int notification) {
        if (loading)
            return;
        try {
            if (id == 2302) {
                DestroyWindow(window);
                return;
            }
            if (id == 2301) {
                draft = collect();
                accepted = true;
                DestroyWindow(window);
                return;
            }
            if (id == 2300) {
                draft = collect();
                draft["id"] = "perfil-" + uuid().substr(0, 8);
                draft["name"] = draft.at("name").get<std::string>() + " — cópia";
                draft["revision"] = 1;
                fill();
                preview();
                return;
            }
            if (id == 2101)
                move_rule(-1);
            else if (id == 2102)
                move_rule(1);
            else if (id == 2103) {
                std::vector<size_t> order(rules.size());
                for (size_t i = 0; i < order.size(); ++i)
                    order[i] = i;
                std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                    return rule_order_rank(rules[a].at("id")) < rule_order_rank(rules[b].at("id"));
                });
                auto old = rules;
                auto flags = enabled;
                for (size_t i = 0; i < order.size(); ++i) {
                    rules[i] = old[order[i]];
                    enabled[i] = flags[order[i]];
                }
                rules_dirty = true;
                show_rules();
                preview();
            } else if (id == 2201) {
                preview();
                std::wstring detail;
                for (const auto& trace : last_example.trace)
                    detail += wide(trace.rule + ": " + Json(trace.before).dump(-1, ' ', true) + " -> " +
                                   Json(trace.after).dump(-1, ' ', true)) +
                              L"\r\n";
                MessageBoxW(window, detail.c_str(), L"Etapas do exemplo (nenhum arquivo alterado)", MB_OK);
            } else if ((id == 2200 || (id >= 3000 && id < next_id)) &&
                       (notification == CBN_SELCHANGE || notification == BN_CLICKED ||
                        notification == EN_CHANGE))
                preview();
        } catch (const std::exception& error) {
            MessageBoxW(window, wide(error.what()).c_str(), L"Revise as configurações", MB_OK | MB_ICONERROR);
        }
    }
};
LRESULT CALLBACK profile_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* editor = reinterpret_cast<ProfileEditor*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        editor = static_cast<ProfileEditor*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        editor->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(editor));
    }
    if (!editor)
        return DefWindowProcW(window, message, wparam, lparam);
    if (message == WM_CREATE) {
        editor->initialize();
        return 0;
    }
    if (message == WM_COMMAND) {
        editor->command(LOWORD(wparam), HIWORD(wparam));
        return 0;
    }
    if (message == WM_NOTIFY) {
        auto* header = reinterpret_cast<NMHDR*>(lparam);
        if (header->idFrom == 2000 && header->code == TCN_SELCHANGING && !editor->loading) {
            try {
                editor->draft = editor->collect();
            } catch (const std::exception& error) {
                MessageBoxW(window, wide(error.what()).c_str(), L"Revise esta aba", MB_OK | MB_ICONERROR);
                return TRUE;
            }
            return FALSE;
        }
        if (header->idFrom == 2000 && header->code == TCN_SELCHANGE && !editor->loading) {
            editor->fill();
            editor->activate(TabCtrl_GetCurSel(editor->tabs));
            return 0;
        }
        if (header->idFrom == 2100 && header->code == LVN_ITEMCHANGED && !editor->loading) {
            auto* changed = reinterpret_cast<NMLISTVIEW*>(lparam);
            if (changed->iItem >= 0 && static_cast<size_t>(changed->iItem) < editor->enabled.size() &&
                ((changed->uNewState ^ changed->uOldState) & LVIS_STATEIMAGEMASK)) {
                editor->enabled[changed->iItem] = ListView_GetCheckState(editor->rules_list, changed->iItem);
                editor->rules_dirty = true;
                editor->preview();
            }
            return 0;
        }
    }
    if (message == WM_CLOSE) {
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_DESTROY) {
        editor->finished = true;
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
} // namespace
bool edit_profile_visual(HWND owner, Json& profile) {
    ProfileEditor editor;
    editor.owner = owner;
    editor.draft = profile;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = profile_proc;
    cls.lpszClassName = L"ASNO.VisualProfileEditor";
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&cls);
    auto window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, cls.lpszClassName,
                                  L"Configurar perfil — nomes, duplicatas e decisões",
                                  WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, 90, 50, 1120, 860, owner, nullptr,
                                  cls.hInstance, &editor);
    if (!window)
        throw Error("ui_error", "Nao foi possivel abrir o editor de perfis.");
    EnableWindow(owner, FALSE);
    ShowWindow(window, SW_SHOW);
    MSG message{};
    while (!editor.finished && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    if (editor.accepted)
        profile = editor.draft;
    return editor.accepted;
}
} // namespace asno
