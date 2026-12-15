#include "asno.hpp"
#include "explorer_integration.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <thread>

namespace {
std::atomic_bool cancelled = false;
BOOL WINAPI control(DWORD signal) {
    if (signal == CTRL_C_EVENT || signal == CTRL_BREAK_EVENT) {
        cancelled = true;
        return TRUE;
    }
    return FALSE;
}
std::string take(std::vector<std::string>& args, const std::string& key, const std::string& fallback = "") {
    auto found = std::find(args.begin(), args.end(), key);
    if (found == args.end())
        return fallback;
    if (found + 1 == args.end())
        throw asno::Error("invalid_arguments", "Falta valor para " + key);
    auto value = *(found + 1);
    args.erase(found, found + 2);
    return value;
}
bool flag(std::vector<std::string>& args, const std::string& key) {
    auto found = std::find(args.begin(), args.end(), key);
    if (found == args.end())
        return false;
    args.erase(found);
    return true;
}
void no_extra(const std::vector<std::string>& args) {
    if (!args.empty())
        throw asno::Error("invalid_arguments", "Argumento desconhecido: " + args.front());
}
asno::fs::path active_state;
asno::Json profile(const std::string& value) {
    asno::Json result;
    if (value == "portugues-legivel" || value.empty())
        result = asno::builtin_profile();
    else if (asno::fs::exists(asno::native_path(value)))
        result = asno::read_json(asno::native_path(value));
    else {
        asno::Journal journal(active_state);
        auto split = value.find_last_of('@');
        auto id = split == std::string::npos ? value : value.substr(0, split);
        for (const auto& saved : journal.profiles())
            if (saved.at("id") == id &&
                (split == std::string::npos ||
                 std::to_string(saved.at("revision").get<int>()) == value.substr(split + 1))) {
                result = saved;
                break;
            }
        if (result.empty())
            throw asno::Error("invalid_profile", "Perfil local ou arquivo nao encontrado: " + value);
    }
    asno::validate_profile(result);
    return result;
}
int exit_code(const std::string& code) {
    if (code == "cancelled")
        return 7;
    if (code == "stale_plan")
        return 4;
    if (code == "invalid_profile" || code == "invalid_json" || code == "invalid_arguments")
        return 2;
    if (code == "io_error" || code == "journal_error")
        return 6;
    return 5;
}
} // namespace
int wmain(int argc, wchar_t** argv) {
    using namespace asno;
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(control, TRUE);
    try {
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i)
            args.push_back(utf8(argv[i]));
        if (args.empty() || args.front() == "--help") {
            std::cout << "ASNO " << version
                      << " — normalizacao segura de nomes (Windows local NTFS)\n"
                         "asno profile list | show | validate <profile.json>\n"
                         "asno normalize --name <nome> [--directory] [--profile <json>]\n"
                         "asno plan --selection-file <json> --output <plan.json> [--profile <json>]\n"
                         "Revisao opcional: plan --review-analysis [--review-file <array-de-caminhos.json>]\n"
                         "asno inspect --plan <plan.json>\n"
                         "asno apply --plan <plan.json> --approve-plan <digest>\n"
                         "asno history list\n"
                         "asno recover --operation <id> --preview | --apply\n"
                         "asno report --operation <id> --output <relatorio.txt>\n"
                         "Global: --state <pasta-local-privada>\n";
            return 0;
        }
        if (args.front() == "--version") {
            std::cout << Json({{"version", version},
                               {"icu", unicode_version()},
                               {"mutations", "local_ntfs_only"},
                               {"permanent_delete", false}})
                             .dump(2)
                      << "\n";
            return 0;
        }
        auto state = take(args, "--state");
        auto cancel_name = take(args, "--cancel-event");
        Handle cancel_event;
        std::jthread cancellation_watcher;
        if (!cancel_name.empty()) {
            if (!cancel_name.starts_with("Local\\ASNO.Cancel.") || cancel_name.size() > 100)
                throw Error("invalid_arguments", "Evento de cancelamento invalido.");
            cancel_event = Handle(OpenEventW(SYNCHRONIZE, FALSE, wide(cancel_name).c_str()));
            if (!cancel_event)
                win_error("Abrir evento de cancelamento");
            cancellation_watcher = std::jthread([event = cancel_event.value](std::stop_token token) {
                while (!token.stop_requested())
                    if (WaitForSingleObject(event, 100) == WAIT_OBJECT_0) {
                        cancelled = true;
                        return;
                    }
            });
        }
        active_state = state.empty() ? default_state_directory() : native_path(state);
        auto command = args.front();
        args.erase(args.begin());
        Json result;
        if (command == "profile") {
            if (args.empty())
                throw Error("invalid_arguments", "Especifique profile list, show ou validate.");
            auto sub = args.front();
            args.erase(args.begin());
            if (sub == "catalog") {
                no_extra(args);
                result = Json::array();
                for (const auto& p : builtin_profiles())
                    result.push_back({{"profile", p}, {"builtin", true}});
                Journal journal(active_state);
                for (const auto& p : journal.profiles())
                    result.push_back({{"profile", p}, {"builtin", false}});
            } else if (sub == "list") {
                no_extra(args);
                result = Json::array({{{"id", "portugues-legivel"}, {"revision", 1}, {"builtin", true}}});
                Journal journal(active_state);
                for (const auto& saved : journal.profiles())
                    result.push_back({{"id", saved.at("id")},
                                      {"revision", saved.at("revision")},
                                      {"name", saved.at("name")},
                                      {"builtin", false}});
            } else if (sub == "show") {
                no_extra(args);
                result = builtin_profile();
            } else if (sub == "validate") {
                if (args.size() != 1)
                    throw Error("invalid_arguments", "profile validate exige um JSON.");
                auto p = profile(args.front());
                result = {{"valid", true}, {"id", p.at("id")}};
            } else if (sub == "import") {
                if (args.size() != 1)
                    throw Error("invalid_arguments", "profile import exige um JSON.");
                auto p = read_json(native_path(args.front()));
                validate_profile(p);
                Journal journal(active_state);
                journal.save_profile(p);
                result = {{"imported", true},
                          {"id", p.at("id")},
                          {"revision", p.at("revision")},
                          {"authorization_inherited", false}};
            } else
                throw Error("invalid_arguments", "Subcomando de perfil desconhecido.");
        } else if (command == "normalize") {
            auto input = take(args, "--name");
            auto p = profile(take(args, "--profile"));
            bool directory = flag(args, "--directory");
            no_extra(args);
            auto name = normalize(input, directory, p);
            result = {{"name", name.name}, {"trace", Json::array()}, {"warnings", name.warnings}};
            for (const auto& trace : name.trace)
                result["trace"].push_back(
                    {{"rule", trace.rule}, {"before", trace.before}, {"after", trace.after}});
        } else {
            Journal journal(state.empty() ? default_state_directory() : native_path(state));
            Callbacks callbacks;
            callbacks.cancelled = &cancelled;
            callbacks.progress = [](const Json& event) { std::cerr << event.dump() << "\n"; };
#ifdef ASNO_TEST_HOOKS
            if (auto* fault = std::getenv("ASNO_TEST_CRASH_AFTER_MUTATION")) {
                const int limit = std::stoi(fault);
                auto count = std::make_shared<int>(0);
                callbacks.after_mutation = [count, limit]() {
                    if (++*count == limit)
                        TerminateProcess(GetCurrentProcess(), 91);
                };
            }
#endif
            if (command == "plan") {
                auto selection_file = take(args, "--selection-file"), output = take(args, "--output"),
                     p = take(args, "--profile"), excluded_file = take(args, "--exclude-file"),
                     review_file = take(args, "--review-file");
                bool review_analysis = flag(args, "--review-analysis");
                no_extra(args);
                if (selection_file.empty() || output.empty())
                    throw Error("invalid_arguments", "plan exige --selection-file e --output.");
                auto input = read_json(native_path(selection_file));
                if (!input.is_object() || input.size() != 1 || !input.contains("paths") ||
                    !input["paths"].is_array() || input["paths"].size() > 10000)
                    throw Error("invalid_arguments", "Selecao deve ser objeto com array paths.");
                std::vector<fs::path> paths;
                for (const auto& value : input.at("paths"))
                    paths.push_back(native_path(value.get<std::string>()));
                std::vector<fs::path> excluded;
                if (!excluded_file.empty()) {
                    auto document = read_json(native_path(excluded_file));
                    if (!document.is_array() || document.size() > 10000)
                        throw Error("invalid_arguments", "Exclusoes devem ser array com ate 10000 caminhos.");
                    for (const auto& value : document)
                        excluded.push_back(native_path(value.get<std::string>()));
                }
                std::vector<fs::path> review;
                if (!review_file.empty()) {
                    auto document = read_json(native_path(review_file));
                    if (!document.is_array() || document.size() > 10000)
                        throw Error("invalid_arguments", "Revisao deve ser array com ate 10000 caminhos.");
                    for (const auto& value : document)
                        review.push_back(native_path(value.get<std::string>()));
                }
                auto plan =
                    make_plan(paths, profile(p), journal, callbacks, excluded, review_analysis, review);
                write_new(native_path(output), plan.dump(2));
                result = {{"id", plan.at("id")},
                          {"digest", plan.at("digest")},
                          {"plan", output},
                          {"entries", plan["entries"].size()},
                          {"mutations", plan["steps"].size()},
                          {"warnings", plan["warnings"]}};
            } else if (command == "inspect") {
                auto file = take(args, "--plan");
                no_extra(args);
                auto supplied = read_json(native_path(file));
                result = journal.trusted_plan(supplied.at("id"), supplied.at("digest"));
                if (result != supplied)
                    throw Error("untrusted_plan", "Plano externo alterado.");
            } else if (command == "apply") {
                auto file = take(args, "--plan"), approval = take(args, "--approve-plan");
                no_extra(args);
                result = apply_plan(read_json(native_path(file)), approval, journal, callbacks);
            } else if (command == "history") {
                if (args.size() != 1 || args.front() != "list")
                    throw Error("invalid_arguments", "Use history list.");
                result = journal.history();
            } else if (command == "recover") {
                auto id = take(args, "--operation");
                bool preview = flag(args, "--preview"), apply = flag(args, "--apply");
                no_extra(args);
                if (id.empty() || preview == apply)
                    throw Error("invalid_arguments", "Escolha --preview ou --apply com --operation.");
                result = recover(id, apply, journal, callbacks);
            } else if (command == "operation") {
                auto id = take(args, "--id");
                no_extra(args);
                result = {{"plan", journal.registered_plan(id)},
                          {"state", journal.plan_state(id)},
                          {"events", journal.events(id)},
                          {"report", report_text(id, journal)}};
            } else if (command == "explorer") {
                if (args.empty())
                    throw Error("invalid_arguments",
                                "Use explorer status, profiles, save, enable ou disable.");
                auto action = args.front();
                args.erase(args.begin());
                auto favorites_file = take(args, "--profiles-file");
                no_extra(args);
                auto directory = application_directory();
                if (action == "profiles")
                    result = menu_favorites(journal);
                else if (action == "status")
                    result = explorer_status(directory);
                else if (action == "save" || action == "enable") {
                    if (favorites_file.empty())
                        throw Error("invalid_arguments",
                                    "Escolha os perfis explicitamente com --profiles-file.");
                    set_menu_favorites(journal, read_json(native_path(favorites_file)));
                    write_menu_cache(journal);
                    if (action == "enable")
                        register_explorer(directory, journal.directory(), true);
                    result = explorer_status(directory);
                } else if (action == "disable") {
                    register_explorer(directory, journal.directory(), false);
                    result = explorer_status(directory);
                } else
                    throw Error("invalid_arguments", "Acao desconhecida de integracao.");
            } else if (command == "report") {
                auto id = take(args, "--operation"), output = take(args, "--output"),
                     format = take(args, "--format", "txt");
                no_extra(args);
                if (id.empty() || output.empty() || format != "txt")
                    throw Error("invalid_arguments", "report exige operation, output e formato txt.");
                write_new(native_path(output), report_text(id, journal));
                result = {{"report", output}};
            } else
                throw Error("invalid_arguments", "Comando desconhecido: " + command);
        }
        std::cout << result.dump(2) << "\n";
        return 0;
    } catch (const Error& error) {
        std::cerr << Json({{"error", error.code}, {"message", error.what()}}).dump() << "\n";
        return exit_code(error.code);
    } catch (const std::exception& error) {
        std::cerr << Json({{"error", "invalid_input_or_internal"}, {"message", error.what()}}).dump() << "\n";
        return 2;
    }
}
