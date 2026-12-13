#include "explorer_integration.hpp"
#include <commctrl.h>

namespace asno {
namespace {
struct ExplorerDialog {
    HWND owner = nullptr, window = nullptr, status = nullptr, list = nullptr;
    fs::path state;
    Json profiles = Json::array(), references = Json::array();
    bool finished = false;
    HWND control(const wchar_t* cls, const wchar_t* title, int id, int x, int y, int width, int height,
                 DWORD style = 0) {
        auto handle = CreateWindowW(cls, title, WS_CHILD | WS_VISIBLE | style, x, y, width, height, window,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                    GetModuleHandleW(nullptr), nullptr);
        SendMessageW(handle, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        return handle;
    }
    void refresh_status() {
        auto value = explorer_status(application_directory());
        std::wstring label = value.at("other_installation").get<bool>()
                                 ? L"A integração pertence a outra instalação do ASNO."
                             : value.at("enabled").get<bool>()
                                 ? L"Ativa para este usuário. No Windows 11: Mostrar mais opções."
                                 : L"Desativada para este usuário.";
        SetWindowTextW(status, label.c_str());
    }
    void initialize() {
        control(L"STATIC", L"Menu de contexto do Explorer", 0, 22, 18, 720, 26);
        status = control(L"STATIC", L"", 0, 22, 52, 720, 42);
        control(L"STATIC",
                L"Escolha até oito perfis salvos. O menu abre a prévia do perfil; nada é aplicado "
                L"silenciosamente.",
                0, 22, 100, 720, 40);
        list = control(WC_LISTVIEWW, L"", 3100, 22, 147, 720, 300,
                       LVS_REPORT | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP);
        ListView_SetExtendedListViewStyle(list,
                                          LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        const wchar_t* labels[] = {L"Perfil", L"Identificador", L"Revisão / origem"};
        int widths[] = {330, 240, 130};
        for (int index = 0; index < 3; ++index) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT | LVCF_WIDTH;
            column.cx = widths[index];
            column.pszText = const_cast<LPWSTR>(labels[index]);
            ListView_InsertColumn(list, index, &column);
        }
        Journal journal(state);
        auto builtin = builtin_profile();
        profiles.push_back(builtin);
        references.push_back(
            {{"id", builtin.at("id")}, {"revision", builtin.at("revision")}, {"builtin", true}});
        for (const auto& profile : journal.profiles()) {
            profiles.push_back(profile);
            references.push_back(
                {{"id", profile.at("id")}, {"revision", profile.at("revision")}, {"builtin", false}});
        }
        auto favorites = menu_favorites(journal);
        for (size_t i = 0; i < profiles.size(); ++i) {
            auto name = wide(profiles[i].at("name")), id = wide(profiles[i].at("id"));
            auto revision =
                std::to_wstring(profiles[i].at("revision").get<int>()) + (i ? L" / salvo" : L" / padrão");
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = i;
            item.pszText = name.data();
            ListView_InsertItem(list, &item);
            ListView_SetItemText(list, i, 1, id.data());
            ListView_SetItemText(list, i, 2, revision.data());
            bool checked = false;
            for (const auto& ref : favorites)
                if (ref.at("id") == references[i].at("id") &&
                    ref.at("revision") == references[i].at("revision") &&
                    ref.value("builtin", i == 0) == references[i].at("builtin").get<bool>())
                    checked = true;
            ListView_SetCheckState(list, i, checked);
        }
        control(L"STATIC",
                L"Arquivos, pastas e seleções mistas são encaminhados ao ASNO. A recursão vem do "
                L"perfil.\r\nEsta opção registra o menu clássico para o usuário atual, sem "
                L"administrador.\r\nO menu principal do Windows 11 ainda depende do pacote moderno assinado.",
                0, 22, 463, 720, 75);
        control(L"BUTTON", L"Salvar perfis e ativar menu", 3101, 22, 554, 240, 36,
                WS_TABSTOP | BS_DEFPUSHBUTTON);
        control(L"BUTTON", L"Salvar apenas os perfis", 3102, 272, 554, 215, 36, WS_TABSTOP);
        control(L"BUTTON", L"Desativar integração", 3103, 497, 554, 245, 36, WS_TABSTOP);
        control(L"BUTTON", L"Fechar", 3104, 572, 608, 170, 34, WS_TABSTOP);
        refresh_status();
    }
    void command(int id) {
        try {
            if (id == 3104) {
                DestroyWindow(window);
                return;
            }
            if (id == 3103) {
                register_explorer(application_directory(), state, false);
                refresh_status();
                return;
            }
            if (id == 3101 || id == 3102) {
                Json favorites = Json::array();
                for (size_t index = 0; index < references.size(); ++index)
                    if (ListView_GetCheckState(list, index))
                        favorites.push_back(references[index]);
                Journal journal(state);
                set_menu_favorites(journal, favorites);
                write_menu_cache(journal);
                if (id == 3101)
                    register_explorer(application_directory(), state, true);
                refresh_status();
                MessageBoxW(window, L"Perfis do menu salvos. O Explorer não foi reiniciado.", L"ASNO", MB_OK);
            }
        } catch (const std::exception& error) {
            MessageBoxW(window, wide(error.what()).c_str(), L"Integração com Explorer", MB_OK | MB_ICONERROR);
        }
    }
};
LRESULT CALLBACK integration_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* dialog = reinterpret_cast<ExplorerDialog*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        dialog = static_cast<ExplorerDialog*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        dialog->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(dialog));
    }
    if (!dialog)
        return DefWindowProcW(window, message, wparam, lparam);
    if (message == WM_CREATE) {
        try {
            dialog->initialize();
        } catch (const std::exception& error) {
            MessageBoxW(window, wide(error.what()).c_str(), L"Explorer", MB_OK | MB_ICONERROR);
            return -1;
        }
        return 0;
    }
    if (message == WM_COMMAND) {
        dialog->command(LOWORD(wparam));
        return 0;
    }
    if (message == WM_CLOSE) {
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_DESTROY) {
        dialog->finished = true;
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
} // namespace
void configure_explorer(HWND owner, const fs::path& state) {
    ExplorerDialog dialog;
    dialog.owner = owner;
    dialog.state = state;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = integration_proc;
    cls.lpszClassName = L"ASNO.ExplorerSettings";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassW(&cls);
    auto window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, cls.lpszClassName,
                                  L"ASNO — menu do Explorer", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, 160,
                                  100, 790, 700, owner, nullptr, cls.hInstance, &dialog);
    if (!window)
        throw Error("ui_error", "Nao foi possivel abrir configuracao do Explorer.");
    EnableWindow(owner, FALSE);
    ShowWindow(window, SW_SHOW);
    MSG message{};
    while (!dialog.finished && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
}
} // namespace asno
