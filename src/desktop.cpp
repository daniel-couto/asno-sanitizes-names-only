#include "asno.hpp"
#include "explorer_integration.hpp"
#include "profile_editor.hpp"
#include <commctrl.h>
#include <commdlg.h>
#include <map>
#include <shellapi.h>
#include <shlobj.h>
#include <sstream>
#include <thread>

using namespace asno;
namespace {
constexpr UINT WM_RESULT = WM_APP + 1, WM_PROGRESS = WM_APP + 2;
enum Control {
    AddFiles = 101,
    AddFolder,
    Clear,
    LoadProfile,
    EditProfile,
    Preview,
    Apply,
    Cancel,
    History,
    Restore,
    Report,
    Recursive,
    RootNames,
    Deduplicate,
    SimilarNames,
    Selections,
    Entries,
    ProfileText,
    Status,
    EditorText,
    EditorSave,
    EditorCancel,
    ProfileSelect,
    AdvancedProfile,
    ExplorerSettings
};
struct Result {
    std::string task;
    Json data;
    std::string error;
};
struct Application {
    HWND window = nullptr, list = nullptr, selection_list = nullptr, status = nullptr,
         profile_label = nullptr, editor = nullptr, editor_text = nullptr;
    HFONT font = nullptr, title_font = nullptr;
    HBRUSH background = CreateSolidBrush(RGB(246, 248, 252));
    std::map<int, HWND> controls;
    std::vector<fs::path> selection;
    std::vector<fs::path> disabled;
    Json profile = builtin_profile(), plan;
    Json persisted_profile = builtin_profile();
    std::thread worker;
    std::atomic_bool cancelled = false;
    bool busy = false, dirty = true, populating = false, closing = false, history_mode = false;
    std::string latest_operation;
    fs::path state = default_state_directory();
    Json history;
    std::vector<Json> saved_profiles;
    ~Application() {
        if (worker.joinable())
            worker.join();
        if (font)
            DeleteObject(font);
        if (title_font)
            DeleteObject(title_font);
        DeleteObject(background);
    }
    HWND control(int id, const wchar_t* type, const wchar_t* text, DWORD style = 0) {
        auto result = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, window,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                      GetModuleHandleW(nullptr), nullptr);
        SendMessageW(result, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        controls[id] = result;
        return result;
    }
    void message(const std::wstring& text, UINT flags = MB_OK | MB_ICONINFORMATION) {
        MessageBoxW(window, text.c_str(), L"ASNO", flags);
    }
    void set_status(const std::wstring& text) {
        SetWindowTextW(status, text.c_str());
    }
    void invalidated() {
        dirty = true;
        EnableWindow(controls[Apply], FALSE);
        if (!busy)
            set_status(L"Seleção ou perfil alterado. Gere uma nova prévia.");
    }
    void refresh_selection() {
        SendMessageW(selection_list, LB_RESETCONTENT, 0, 0);
        for (const auto& path : selection)
            SendMessageW(selection_list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(path.c_str()));
        invalidated();
    }
    void title() {
        SetWindowTextW(profile_label, (L"Perfil: " + wide(profile.at("name")) + L"  •  revisão " +
                                       std::to_wstring(profile.at("revision").get<int>()))
                                          .c_str());
    }
    void reload_profiles() {
        saved_profiles.clear();
        saved_profiles.push_back(builtin_profile());
        try {
            Journal journal(state);
            for (const auto& saved : journal.profiles())
                saved_profiles.push_back(saved);
        } catch (const std::exception& error) {
            set_status(wide(error.what()));
        }
        SendMessageW(controls[ProfileSelect], CB_RESETCONTENT, 0, 0);
        int selected = 0, index = 0;
        for (const auto& saved : saved_profiles) {
            auto label =
                wide(saved.at("name")) + L" (r" + std::to_wstring(saved.at("revision").get<int>()) + L")";
            SendMessageW(controls[ProfileSelect], CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            if (saved == profile)
                selected = index;
            ++index;
        }
        SendMessageW(controls[ProfileSelect], CB_SETCURSEL, selected, 0);
    }
    void update_checks() {
        SendMessageW(controls[Recursive], BM_SETCHECK,
                     profile["scope"].value("recursive", true) ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(
            controls[RootNames], BM_SETCHECK,
            profile["scope"].value("rename_selected_directories", false) ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(controls[Deduplicate], BM_SETCHECK,
                     profile["duplicates"].value("enabled", false) ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(controls[SimilarNames], BM_SETCHECK,
                     profile["similarity"]["names"].value("enabled", false) ? BST_CHECKED : BST_UNCHECKED, 0);
        title();
    }
    void create() {
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
        metrics.lfMessageFont.lfHeight = -16;
        font = CreateFontIndirectW(&metrics.lfMessageFont);
        metrics.lfMessageFont.lfHeight = -28;
        metrics.lfMessageFont.lfWeight = FW_SEMIBOLD;
        title_font = CreateFontIndirectW(&metrics.lfMessageFont);
        auto heading = control(1, L"STATIC", L"ASNO");
        SendMessageW(heading, WM_SETFONT, reinterpret_cast<WPARAM>(title_font), TRUE);
        control(2, L"STATIC", L"Nomes organizados. Decisões visíveis. Arquivos preservados.");
        control(AddFiles, L"BUTTON", L"Adicionar &arquivos…", WS_TABSTOP);
        control(AddFolder, L"BUTTON", L"Adicionar &pastas…", WS_TABSTOP);
        control(Clear, L"BUTTON", L"Limpar seleção", WS_TABSTOP);
        control(LoadProfile, L"BUTTON", L"Importar perfil…", WS_TABSTOP);
        control(EditProfile, L"BUTTON", L"Configurar perfil…", WS_TABSTOP);
        control(AdvancedProfile, L"BUTTON", L"JSON avançado…", WS_TABSTOP);
        control(ExplorerSettings, L"BUTTON", L"Menu do Explorer…", WS_TABSTOP);
        profile_label = control(ProfileText, L"STATIC", L"");
        control(ProfileSelect, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP);
        control(Recursive, L"BUTTON", L"Incluir subpastas", BS_AUTOCHECKBOX | WS_TABSTOP);
        control(RootNames, L"BUTTON", L"Renomear pastas selecionadas", BS_AUTOCHECKBOX | WS_TABSTOP);
        control(Deduplicate, L"BUTTON", L"Investigar duplicatas exatas", BS_AUTOCHECKBOX | WS_TABSTOP);
        control(SimilarNames, L"BUTTON", L"Sugerir nomes semelhantes", BS_AUTOCHECKBOX | WS_TABSTOP);
        control(3, L"STATIC", L"Seleção");
        control(4, L"STATIC", L"Prévia — desmarque itens e gere novamente para excluí-los");
        selection_list = control(Selections, L"LISTBOX", L"",
                                 WS_BORDER | WS_VSCROLL | WS_HSCROLL | LBS_NOINTEGRALHEIGHT | WS_TABSTOP);
        list = control(Entries, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES |
                                                    LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP);
        const wchar_t* labels[] = {L"Nome original", L"Nome proposto", L"Ação", L"Motivo"};
        int widths[] = {240, 230, 120, 470};
        for (int index = 0; index < 4; ++index) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT | LVCF_WIDTH;
            column.pszText = const_cast<LPWSTR>(labels[index]);
            column.cx = widths[index];
            ListView_InsertColumn(list, index, &column);
        }
        control(Preview, L"BUTTON", L"1. Gerar &prévia", WS_TABSTOP | BS_DEFPUSHBUTTON);
        control(Apply, L"BUTTON", L"2. &Aplicar plano…", WS_TABSTOP);
        control(Cancel, L"BUTTON", L"&Cancelar operação", WS_TABSTOP);
        control(History, L"BUTTON", L"Histórico", WS_TABSTOP);
        control(Restore, L"BUTTON", L"Restaurar selecionado…", WS_TABSTOP);
        control(Report, L"BUTTON", L"Abrir relatório", WS_TABSTOP);
        status = control(Status, L"STATIC", L"Adicione arquivos ou pastas e escolha as regras do perfil.");
        control(5, L"STATIC",
                L"Prévia obrigatória • sem exclusão permanente • NTFS local • versão de desenvolvimento");
        EnableWindow(controls[Apply], FALSE);
        EnableWindow(controls[Cancel], FALSE);
        EnableWindow(controls[Restore], FALSE);
        EnableWindow(controls[Report], FALSE);
        DragAcceptFiles(window, TRUE);
        update_checks();
        reload_profiles();
    }
    void layout() {
        RECT area{};
        GetClientRect(window, &area);
        int width = area.right, height = area.bottom, pad = 22, left = 260;
        auto place = [&](int id, int x, int y, int w, int h) { MoveWindow(controls[id], x, y, w, h, TRUE); };
        place(1, pad, 16, 190, 38);
        place(2, 150, 27, width - 180, 25);
        place(AddFiles, pad, 68, 172, 32);
        place(AddFolder, pad + 182, 68, 172, 32);
        place(Clear, pad + 364, 68, 140, 32);
        place(AdvancedProfile, pad + 510, 68, 128, 32);
        place(ExplorerSettings, pad + 646, 68, 148, 32);
        place(LoadProfile, width - 344, 68, 140, 32);
        place(EditProfile, width - 194, 68, 172, 32);
        place(ProfileText, pad, 115, width - 490, 23);
        place(ProfileSelect, width - 460, 109, 438, 280);
        place(Recursive, pad, 145, 210, 25);
        place(RootNames, 240, 145, 300, 25);
        place(Deduplicate, 540, 145, 270, 25);
        place(SimilarNames, 815, 145, width - 837, 25);
        place(3, pad, 189, left, 24);
        place(4, pad + left + 18, 189, width - left - 62, 24);
        place(Selections, pad, 217, left, height - 370);
        place(Entries, pad + left + 18, 217, width - left - 62, height - 370);
        place(Preview, pad, height - 130, 180, 36);
        place(Apply, pad + 192, height - 130, 180, 36);
        place(Cancel, pad + 384, height - 130, 182, 36);
        place(History, width - 525, height - 130, 110, 36);
        place(Restore, width - 405, height - 130, 215, 36);
        place(Report, width - 180, height - 130, 158, 36);
        place(Status, pad, height - 81, width - 44, 28);
        place(5, pad, height - 42, width - 44, 23);
    }
    void pick(bool folders) {
        IFileOpenDialog* dialog = nullptr;
        if (FAILED(
                CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
            return;
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_ALLOWMULTISELECT |
                           (folders ? FOS_PICKFOLDERS : 0));
        dialog->SetTitle(folders ? L"Selecionar pastas para o ASNO" : L"Selecionar arquivos para o ASNO");
        if (SUCCEEDED(dialog->Show(window))) {
            IShellItemArray* items = nullptr;
            if (SUCCEEDED(dialog->GetResults(&items))) {
                DWORD count = 0;
                items->GetCount(&count);
                for (DWORD i = 0; i < count; ++i) {
                    IShellItem* item = nullptr;
                    if (SUCCEEDED(items->GetItemAt(i, &item))) {
                        PWSTR value = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &value))) {
                            fs::path path(value);
                            if (std::find(selection.begin(), selection.end(), path) == selection.end())
                                selection.push_back(path);
                            CoTaskMemFree(value);
                        }
                        item->Release();
                    }
                }
                items->Release();
                refresh_selection();
            }
        }
        dialog->Release();
    }
    fs::path file_dialog(bool save) {
        wchar_t buffer[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpstrFilter = L"Perfil JSON\0*.json\0Todos os arquivos\0*.*\0";
        dialog.lpstrFile = buffer;
        dialog.nMaxFile = 32768;
        dialog.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? 0 : OFN_FILEMUSTEXIST);
        dialog.lpstrDefExt = L"json";
        return (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog)) ? fs::path(buffer) : fs::path();
    }
    void set_busy(bool value) {
        busy = value;
        for (auto id :
             {AddFiles, AddFolder, Clear, LoadProfile, EditProfile, Preview, History, Recursive, RootNames,
              Deduplicate, SimilarNames, ProfileSelect, AdvancedProfile, ExplorerSettings})
            EnableWindow(controls[id], !value);
        EnableWindow(controls[Apply], !value && !dirty && !plan.empty() && !history_mode);
        EnableWindow(controls[Cancel], value);
        EnableWindow(controls[Restore], !value && history_mode);
    }
    void task(const std::string& kind, std::function<Json(Journal&, Callbacks)> function) {
        if (busy)
            return;
        if (worker.joinable())
            worker.join();
        cancelled = false;
        set_busy(true);
        set_status(kind == "plan" ? L"Analisando nomes e conflitos…" : L"Operação em andamento…");
        const HWND target = window;
        const auto state_path = state;
        worker = std::thread([this, target, state_path, kind, function = std::move(function)]() {
            auto result = std::make_unique<Result>();
            result->task = kind;
            try {
                Journal journal(state_path);
                Callbacks callbacks;
                callbacks.cancelled = &cancelled;
                callbacks.progress = [target](const Json& event) {
                    if (event.value("type", "") == "scan" && event.value("count", size_t(0)) % 50 != 0)
                        return;
                    auto* text = new std::wstring(event.value("type", "") == "scan"
                                                      ? L"Itens analisados: " +
                                                            std::to_wstring(event.value("count", size_t(0)))
                                                      : L"Alteração registrada com segurança.");
                    if (!PostMessageW(target, WM_PROGRESS, 0, reinterpret_cast<LPARAM>(text)))
                        delete text;
                };
                result->data = function(journal, callbacks);
            } catch (const std::exception& error) {
                result->error = error.what();
            }
            if (!PostMessageW(target, WM_RESULT, 0, reinterpret_cast<LPARAM>(result.get())))
                return;
            result.release();
        });
    }
    std::vector<fs::path> unchecked() {
        std::vector<fs::path> output = disabled;
        if (!plan.empty() && !history_mode)
            for (size_t i = 0; i < plan["entries"].size(); ++i)
                if (!ListView_GetCheckState(list, i))
                    output.push_back(native_path(plan["entries"][i].at("source")));
        return output;
    }
    void build_plan() {
        if (selection.empty()) {
            message(L"Adicione arquivos ou pastas para gerar a prévia.");
            return;
        }
        disabled = unchecked();
        auto selected = selection, excluded = disabled;
        auto settings = profile;
        task("plan", [selected, excluded, settings](Journal& journal, Callbacks callbacks) {
            return make_plan(selected, settings, journal, callbacks, excluded);
        });
    }
    void show_plan() {
        populating = true;
        history_mode = false;
        ListView_DeleteAllItems(list);
        const wchar_t* labels[] = {L"Nome original", L"Nome proposto", L"Ação", L"Motivo"};
        for (int i = 0; i < 4; ++i) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT;
            column.pszText = const_cast<LPWSTR>(labels[i]);
            ListView_SetColumn(list, i, &column);
        }
        int row = 0;
        std::map<std::string, int> counts;
        for (const auto& entry : plan["entries"]) {
            auto original = wide(path_text(native_path(entry.at("source")).filename())),
                 name = wide(entry.at("name"));
            auto action = entry.at("action").get<std::string>();
            std::wstring label = action == "rename"       ? L"Renomear"
                                 : action == "quarantine" ? L"Quarentena"
                                 : action == "skip"       ? L"Ignorar"
                                                          : L"Manter";
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = row;
            item.pszText = original.data();
            ListView_InsertItem(list, &item);
            ListView_SetItemText(list, row, 1, name.data());
            ListView_SetItemText(list, row, 2, label.data());
            auto reason = wide(entry.at("reason"));
            ListView_SetItemText(list, row, 3, reason.data());
            ListView_SetCheckState(list, row, TRUE);
            ++counts[action];
            ++row;
        }
        populating = false;
        dirty = false;
        EnableWindow(controls[Restore], FALSE);
        set_status(std::to_wstring(row) + L" itens • " + std::to_wstring(counts["rename"]) +
                   L" renomeações • " + std::to_wstring(counts["quarantine"]) + L" em quarentena • " +
                   std::to_wstring(plan["warnings"].size()) + L" alertas");
    }
    void apply() {
        if (plan.empty() || dirty)
            return;
        int renamed = 0, quarantined = 0;
        for (const auto& entry : plan["entries"]) {
            renamed += entry.at("action") == "rename";
            quarantined += entry.at("action") == "quarantine";
        }
        auto prompt = L"Aplicar esta prévia?\n\nRenomear: " + std::to_wstring(renamed) +
                      L"\nMover para quarentena: " + std::to_wstring(quarantined) +
                      L"\nRaízes selecionadas: " + std::to_wstring(plan["roots"].size()) +
                      L"\n\nNenhum arquivo será excluído permanentemente. A restauração fica disponível no "
                      L"histórico.\n\nConfirme somente se os destinos da prévia estiverem corretos.";
        if (MessageBoxW(window, prompt.c_str(), L"Aplicar alterações do ASNO",
                        MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK)
            return;
        auto approved = plan;
        task("apply", [approved](Journal& journal, Callbacks callbacks) {
            return apply_plan(approved, approved.at("digest"), journal, callbacks);
        });
    }
    void show_history(const Json& data) {
        populating = true;
        history_mode = true;
        history = data;
        ListView_DeleteAllItems(list);
        const wchar_t* labels[] = {L"ID da operação", L"Estado", L"Data UTC", L""};
        for (int i = 0; i < 4; ++i) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT;
            column.pszText = const_cast<LPWSTR>(labels[i]);
            ListView_SetColumn(list, i, &column);
        }
        int row = 0;
        for (const auto& operation : data) {
            auto id = wide(operation.at("id")), state_value = wide(operation.at("state")),
                 created = wide(operation.at("created"));
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = row;
            item.pszText = id.data();
            ListView_InsertItem(list, &item);
            ListView_SetItemText(list, row, 1, state_value.data());
            ListView_SetItemText(list, row, 2, created.data());
            ++row;
        }
        populating = false;
        EnableWindow(controls[Apply], FALSE);
        EnableWindow(controls[Restore], TRUE);
        set_status(L"Selecione uma operação para visualizar e confirmar sua restauração.");
    }
    void restore() {
        int index = ListView_GetNextItem(list, -1, LVNI_SELECTED);
        if (!history_mode || index < 0 || index >= static_cast<int>(history.size())) {
            message(L"Selecione uma operação no histórico.");
            return;
        }
        auto id = history[index].at("id").get<std::string>();
        task("recover_preview",
             [id](Journal& journal, Callbacks callbacks) { return recover(id, false, journal, callbacks); });
    }
    void completed(std::unique_ptr<Result> result) {
        if (worker.joinable())
            worker.join();
        set_busy(false);
        if (!result->error.empty()) {
            dirty = true;
            EnableWindow(controls[Apply], FALSE);
            set_status(L"Operação interrompida. Consulte o histórico antes de tentar novamente.");
            message(wide(result->error) +
                        L"\n\nSe houver alterações iniciadas, use Histórico para restaurar os itens.",
                    MB_OK | MB_ICONERROR);
        } else if (result->task == "plan") {
            plan = result->data;
            show_plan();
            EnableWindow(controls[Apply], TRUE);
        } else if (result->task == "history")
            show_history(result->data);
        else if (result->task == "recover_preview") {
            if (!result->data["conflicts"].empty()) {
                message(L"A restauração encontrou destinos ocupados. Nenhum nome foi alterado. Resolva os "
                        L"conflitos antes de tentar novamente.\n\n" +
                            wide(result->data["conflicts"].dump(2)),
                        MB_OK | MB_ICONWARNING);
            } else {
                auto prompt = L"Restaurar a operação " + wide(result->data.at("id")) +
                              L"?\n\nEtapas a verificar: " + std::to_wstring(result->data["steps"].size()) +
                              L"\n\nOs nomes e identidades serão verificados novamente. Arquivos externos "
                              L"nunca serão sobrescritos.";
                if (MessageBoxW(window, prompt.c_str(), L"Restaurar arquivos e nomes",
                                MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) == IDOK) {
                    auto id = result->data.at("id").get<std::string>();
                    task("recover", [id](Journal& journal, Callbacks callbacks) {
                        return recover(id, true, journal, callbacks);
                    });
                }
            }
        } else if (result->task == "apply" || result->task == "recover") {
            latest_operation = result->data.at("id");
            dirty = true;
            EnableWindow(controls[Apply], FALSE);
            EnableWindow(controls[Report], TRUE);
            set_status(result->task == "apply"
                           ? L"Plano aplicado. Relatório e recuperação disponíveis no histórico."
                           : L"Restauração concluída. Gere uma nova prévia antes de operar novamente.");
        }
        if (closing && !busy)
            DestroyWindow(window);
    }
    void persist_profile(Json edited) {
        if (edited == persisted_profile)
            return;
        Journal journal(state);
        int next = 1;
        for (const auto& stored : journal.profiles())
            if (stored.at("id") == edited.at("id"))
                next = std::max(next, stored.at("revision").get<int>() + 1);
        if (edited.at("id") == profile.at("id"))
            next = std::max(next, profile.at("revision").get<int>() + 1);
        edited["revision"] = next;
        journal.save_profile(edited);
        auto favorites = menu_favorites(journal);
        bool changed = false;
        for (auto& reference : favorites)
            if (reference.at("id") == edited.at("id")) {
                reference["revision"] = edited.at("revision");
                reference["builtin"] = false;
                changed = true;
            }
        if (changed) {
            set_menu_favorites(journal, favorites);
            try {
                write_menu_cache(journal);
            } catch (const std::exception& error) {
                message(L"Perfil salvo, mas o cache do menu precisa ser atualizado: " + wide(error.what()),
                        MB_OK | MB_ICONWARNING);
            }
        }
        profile = edited;
        persisted_profile = profile;
        reload_profiles();
        update_checks();
        invalidated();
    }
    void edit_profile() {
        auto edited = profile;
        if (edit_profile_visual(window, edited))
            persist_profile(edited);
    }
    void edit_json_profile();
    void command(int id) {
        try {
            if (id == AddFiles)
                pick(false);
            else if (id == AddFolder)
                pick(true);
            else if (id == Clear) {
                selection.clear();
                disabled.clear();
                refresh_selection();
            } else if (id == LoadProfile) {
                auto file = file_dialog(false);
                if (!file.empty()) {
                    auto imported = read_json(file);
                    validate_profile(imported);
                    Journal journal(state);
                    journal.save_profile(imported);
                    profile = imported;
                    persisted_profile = profile;
                    reload_profiles();
                    update_checks();
                    invalidated();
                }
            } else if (id == ProfileSelect) {
                int index = SendMessageW(controls[id], CB_GETCURSEL, 0, 0);
                if (index >= 0 && index < static_cast<int>(saved_profiles.size())) {
                    profile = saved_profiles[index];
                    persisted_profile = profile;
                    update_checks();
                    invalidated();
                }
            } else if (id == EditProfile)
                edit_profile();
            else if (id == AdvancedProfile)
                edit_json_profile();
            else if (id == ExplorerSettings)
                configure_explorer(window, state);
            else if (id == Preview)
                build_plan();
            else if (id == Apply)
                apply();
            else if (id == Cancel) {
                cancelled = true;
                set_status(L"Cancelamento solicitado. Aguardando ponto seguro…");
            } else if (id == Recursive || id == RootNames || id == Deduplicate || id == SimilarNames) {
                bool checked = SendMessageW(controls[id], BM_GETCHECK, 0, 0) == BST_CHECKED;
                if (id == Recursive)
                    profile["scope"]["recursive"] = checked;
                if (id == RootNames)
                    profile["scope"]["rename_selected_directories"] = checked;
                if (id == Deduplicate) {
                    profile["duplicates"]["enabled"] = checked;
                }
                if (id == SimilarNames)
                    profile["similarity"]["names"]["enabled"] = checked;
                invalidated();
            } else if (id == History)
                task("history", [](Journal& journal, Callbacks) { return journal.history(); });
            else if (id == Restore)
                restore();
            else if (id == Report) {
                int index = history_mode ? ListView_GetNextItem(list, -1, LVNI_SELECTED) : -1;
                auto id = index >= 0 ? history[index].at("id").get<std::string>() : latest_operation;
                if (id.empty())
                    return;
                Journal journal(state);
                auto output = state / wide("relatorio-" + id + "-" + uuid() + ".txt");
                write_new(output, report_text(id, journal));
                ShellExecuteW(window, L"open", output.c_str(), nullptr, nullptr, SW_SHOW);
            }
        } catch (const std::exception& error) {
            message(wide(error.what()), MB_OK | MB_ICONERROR);
        }
    }
};
LRESULT CALLBACK editor_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* app = reinterpret_cast<Application*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<Application*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app)
        return DefWindowProcW(window, message, wparam, lparam);
    if (message == WM_CREATE) {
        app->editor_text =
            CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", wide(app->profile.dump(2)).c_str(),
                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP | ES_MULTILINE |
                                ES_AUTOVSCROLL | ES_AUTOHSCROLL,
                            14, 14, 750, 520, window, reinterpret_cast<HMENU>(EditorText), nullptr, nullptr);
        SendMessageW(app->editor_text, WM_SETFONT, reinterpret_cast<WPARAM>(app->font), TRUE);
        SendMessageW(app->editor_text, EM_SETLIMITTEXT, 1024 * 1024, 0);
        CreateWindowW(L"BUTTON", L"Validar e usar perfil",
                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 14, 545, 200, 34, window,
                      reinterpret_cast<HMENU>(EditorSave), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Exportar JSON…", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 230, 545, 180, 34,
                      window, reinterpret_cast<HMENU>(LoadProfile), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Cancelar", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 580, 545, 180, 34, window,
                      reinterpret_cast<HMENU>(EditorCancel), nullptr, nullptr);
        return 0;
    }
    if (message == WM_COMMAND) {
        if (LOWORD(wparam) == EditorCancel) {
            SendMessageW(window, WM_CLOSE, 0, 0);
            return 0;
        }
        if (LOWORD(wparam) == EditorSave || LOWORD(wparam) == LoadProfile) {
            try {
                int length = GetWindowTextLengthW(app->editor_text);
                std::wstring text(length + 1, L'\0');
                GetWindowTextW(app->editor_text, text.data(), length + 1);
                text.resize(length);
                auto profile = Json::parse(utf8(text));
                validate_profile(profile);
                if (LOWORD(wparam) == LoadProfile) {
                    auto file = app->file_dialog(true);
                    if (!file.empty())
                        write_new(file, profile.dump(2));
                } else {
                    app->persist_profile(profile);
                    SendMessageW(window, WM_CLOSE, 0, 0);
                }
            } catch (const std::exception& error) {
                MessageBoxW(window, wide(error.what()).c_str(), L"Perfil inválido", MB_OK | MB_ICONERROR);
            }
            return 0;
        }
    }
    if (message == WM_CLOSE) {
        EnableWindow(app->window, TRUE);
        app->editor = nullptr;
        DestroyWindow(window);
        SetForegroundWindow(app->window);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
void Application::edit_json_profile() {
    if (editor) {
        SetForegroundWindow(editor);
        return;
    }
    editor = CreateWindowExW(WS_EX_DLGMODALFRAME, L"ASNO.ProfileEditor",
                             L"Editar perfil — ordem exata de execução e opções avançadas",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 180, 130, 800, 640, window,
                             nullptr, GetModuleHandleW(nullptr), this);
    EnableWindow(window, FALSE);
}
LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* app = reinterpret_cast<Application*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<Application*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        app->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app)
        return DefWindowProcW(window, message, wparam, lparam);
    switch (message) {
    case WM_CREATE:
        app->create();
        return 0;
    case WM_SIZE:
        app->layout();
        return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize = {1190, 660};
        return 0;
    case WM_COMMAND:
        app->command(LOWORD(wparam));
        return 0;
    case WM_NOTIFY: {
        auto* header = reinterpret_cast<NMHDR*>(lparam);
        if (header->idFrom == Entries && header->code == LVN_ITEMCHANGED && !app->populating &&
            !app->history_mode) {
            auto* item = reinterpret_cast<NMLISTVIEW*>(lparam);
            if ((item->uNewState ^ item->uOldState) & LVIS_STATEIMAGEMASK)
                app->invalidated();
        }
        if (header->idFrom == Entries && header->code == NM_DBLCLK && !app->history_mode &&
            !app->plan.empty()) {
            auto* item = reinterpret_cast<NMITEMACTIVATE*>(lparam);
            if (item->iItem >= 0 && item->iItem < static_cast<int>(app->plan["entries"].size()))
                app->message(wide(app->plan["entries"][item->iItem].dump(2, ' ', true)));
        }
        if (header->idFrom == Entries && header->code == LVN_GETINFOTIPW && !app->history_mode &&
            !app->plan.empty()) {
            auto* info = reinterpret_cast<NMLVGETINFOTIPW*>(lparam);
            if (info->iItem >= 0 && info->iItem < static_cast<int>(app->plan["entries"].size())) {
                const auto& item = app->plan["entries"][info->iItem];
                auto text = wide(item.at("source").dump(-1, ' ', true) + "\n" +
                                 item.at("final_path").dump(-1, ' ', true));
                wcsncpy_s(info->pszText, info->cchTextMax, text.c_str(), _TRUNCATE);
            }
        }
        return 0;
    }
    case WM_DROPFILES: {
        auto drop = reinterpret_cast<HDROP>(wparam);
        if (!app->busy) {
            auto count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                auto size = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring path(size + 1, L'\0');
                DragQueryFileW(drop, i, path.data(), size + 1);
                path.resize(size);
                app->selection.emplace_back(path);
            }
            app->refresh_selection();
        }
        DragFinish(drop);
        return 0;
    }
    case WM_RESULT:
        app->completed(std::unique_ptr<Result>(reinterpret_cast<Result*>(lparam)));
        return 0;
    case WM_PROGRESS: {
        std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lparam));
        app->set_status(*text);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        SetBkColor(reinterpret_cast<HDC>(wparam), RGB(246, 248, 252));
        SetTextColor(reinterpret_cast<HDC>(wparam), RGB(30, 45, 66));
        return reinterpret_cast<LRESULT>(app->background);
    }
    case WM_CLOSE:
        if (app->busy) {
            if (MessageBoxW(window, L"Solicitar cancelamento seguro e fechar após a operação atual?",
                            L"Fechar ASNO", MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
                return 0;
            app->closing = true;
            app->cancelled = true;
            return 0;
        }
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
} // namespace
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&common);
    Application app;
    WNDCLASSW type{};
    type.hInstance = instance;
    type.lpfnWndProc = window_proc;
    type.lpszClassName = L"ASNO.Desktop";
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.hbrBackground = app.background;
    RegisterClassW(&type);
    WNDCLASSW editor = type;
    editor.lpszClassName = L"ASNO.ProfileEditor";
    editor.lpfnWndProc = editor_proc;
    RegisterClassW(&editor);
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring argument_error;
    Json requested_profile;
    try {
#ifdef ASNO_UI_TEST_APP
        auto build = application_directory().parent_path();
        if (build.filename() != L"build")
            throw Error("unsafe_test_scope", "O aplicativo de teste deve permanecer sob a pasta build.");
        auto fixture = build / L"ui-fixtures" / wide(uuid());
        private_directory(fixture);
        write_new(fixture / L"ASNO_TEST_FIXTURE", "Dados artificiais para teste visual do ASNO.");
        auto input = fixture / L"input";
        private_directory(input);
        app.state = fixture / L"state";
        app.selection.push_back(input);
        write_new(input / L"AÇÃO__ Praia!.TXT", "one\nsame\n");
        write_new(input / L"acao__ praia.txt", "two\nsame\n");
        write_new(input / L"Cópia 1.txt", "exact\n");
        write_new(input / L"Copia 2.txt", "exact\n");
        write_new(input / L"FOTO___ -  TESTE.jpg", "artificial-image-bytes");
#endif
        for (int i = 1; i < argc; ++i) {
            std::wstring option = argv[i];
            if (option == L"--selection-file" && i + 1 < argc) {
                auto input = read_json(fs::path(argv[++i]));
                if (!input.is_object() || input.size() > 2 || !input.contains("paths") ||
                    !input["paths"].is_array() || input["paths"].size() > 10000)
                    throw Error("invalid_selection", "Selecao invalida.");
                for (const auto& [key, value] : input.items())
                    if (key != "paths" && key != "profile")
                        throw Error("invalid_selection", "Campo desconhecido na selecao.");
                for (const auto& path : input.at("paths"))
                    app.selection.push_back(native_path(path.get<std::string>()));
                if (input.contains("profile"))
                    requested_profile = input.at("profile");
            } else if (option == L"--path" && i + 1 < argc)
                app.selection.emplace_back(argv[++i]);
            else if (option == L"--state" && i + 1 < argc)
                app.state = fs::path(argv[++i]);
            else
                throw Error("invalid_arguments", "Argumento desconhecido.");
        }
        if (!requested_profile.empty()) {
            Journal journal(app.state);
            app.profile = menu_profile(journal, requested_profile);
            app.persisted_profile = app.profile;
        }
    } catch (const std::exception& error) {
        argument_error = wide(error.what());
    }
    LocalFree(argv);
    auto window =
        CreateWindowExW(0, type.lpszClassName, L"ASNO — organizar nomes com segurança", WS_OVERLAPPEDWINDOW,
                        CW_USEDEFAULT, CW_USEDEFAULT, 1320, 800, nullptr, nullptr, instance, &app);
    if (!window)
        return 1;
#ifdef ASNO_UI_TEST_APP
    SetWindowTextW(window, L"ASNO — Teste isolado (arquivos artificiais)");
#endif
    if (!app.selection.empty())
        app.refresh_selection();
    if (!argument_error.empty())
        app.message(argument_error, MB_OK | MB_ICONERROR);
    ShowWindow(window, show);
    UpdateWindow(window);
    if (!requested_profile.empty() && argument_error.empty() && !app.selection.empty())
        PostMessageW(window, WM_COMMAND, Preview, 0);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(app.editor ? app.editor : window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    CoUninitialize();
    return static_cast<int>(message.wParam);
}
