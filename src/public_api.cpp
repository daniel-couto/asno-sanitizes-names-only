#include "public_api.h"
#include "asno.hpp"
#include <cstdlib>
#include <cstring>

namespace {
asno::Json parse_bounded(const char* data, size_t size) {
    return asno::Json::parse(std::string(data, size), [](int depth, asno::Json::parse_event_t, asno::Json&) {
        if (depth > 32)
            throw asno::Error("invalid_input", "JSON excede profundidade de 32 niveis.");
        return true;
    });
}
int output_json(const asno::Json& json, asno_buffer_v1* output, int code) {
    auto text = json.dump();
    auto* data = static_cast<char*>(std::malloc(text.size() + 1));
    if (!data)
        return 2;
    std::memcpy(data, text.data(), text.size());
    data[text.size()] = '\0';
    output->data = data;
    output->size = text.size();
    return code;
}
} // namespace
extern "C" ASNO_API uint32_t asno_api_version(void) {
    return 1;
}
extern "C" ASNO_API int asno_transform_v1(const char* names_json, size_t names_size, const char* profile_json,
                                          size_t profile_size, asno_buffer_v1* output) {
    if (!output)
        return 1;
    output->data = nullptr;
    output->size = 0;
    try {
        if (!names_json || names_size > 16 * 1024 * 1024 || profile_size > 1024 * 1024 ||
            (!profile_json && profile_size))
            throw asno::Error("invalid_input", "Buffer de entrada invalido.");
        auto names = parse_bounded(names_json, names_size);
        auto profile = profile_size ? parse_bounded(profile_json, profile_size) : asno::builtin_profile();
        asno::validate_profile(profile);
        if (!names.is_array() || names.size() > 10000)
            throw asno::Error("invalid_input", "Esperado array com ate 10000 nomes.");
        asno::Json result = {
            {"api_version", 1}, {"icu_version", asno::unicode_version()}, {"items", asno::Json::array()}};
        for (const auto& name : names) {
            if (!name.is_object() || !name.contains("name") || name.size() > 2)
                throw asno::Error("invalid_input", "Item deve conter name e directory opcional.");
            auto transformed = asno::normalize(name.at("name"), name.value("directory", false), profile);
            asno::Json item = {{"original", name.at("name")},
                               {"name", transformed.name},
                               {"trace", asno::Json::array()},
                               {"warnings", transformed.warnings}};
            for (const auto& trace : transformed.trace)
                item["trace"].push_back(
                    {{"rule", trace.rule}, {"before", trace.before}, {"after", trace.after}});
            result["items"].push_back(item);
        }
        return output_json(result, output, 0);
    } catch (const std::exception& error) {
        try {
            return output_json({{"error", error.what()}}, output, 1);
        } catch (...) {
            return 2;
        }
    } catch (...) {
        return 2;
    }
}
extern "C" ASNO_API void asno_release_buffer_v1(asno_buffer_v1* buffer) {
    if (buffer) {
        std::free(buffer->data);
        buffer->data = nullptr;
        buffer->size = 0;
    }
}
extern "C" ASNO_API int asno_profile_v1(const char* request_json, size_t request_size,
                                        asno_buffer_v1* output) {
    if (!output)
        return 1;
    output->data = nullptr;
    output->size = 0;
    try {
        if (!request_json || request_size > 1024 * 1024)
            throw asno::Error("invalid_input", "Requisicao de perfil invalida.");
        auto request = parse_bounded(request_json, request_size);
        if (!request.is_object())
            throw asno::Error("invalid_input", "Requisicao deve ser objeto.");
        for (const auto& [key, value] : request.items())
            if (key != "operation" && key != "profile" && key != "options")
                throw asno::Error("invalid_input", "Campo desconhecido na requisicao.");
        auto operation = request.value("operation", "describe");
        if (operation == "presets")
            return output_json({{"profiles", asno::builtin_profiles()}}, output, 0);
        auto profile = request.value("profile", asno::builtin_profile());
        asno::validate_profile(profile);
        if (operation == "configure")
            profile = asno::with_normalization_options(profile, request.at("options"));
        else if (operation != "describe" && operation != "validate")
            throw asno::Error("invalid_input", "Operacao de perfil desconhecida.");
        return output_json({{"profile", profile},
                            {"options", asno::normalization_options(profile)},
                            {"resolved_rules", asno::resolved_rules(profile)},
                            {"diagnostics", asno::profile_diagnostics(profile)}},
                           output, 0);
    } catch (const std::exception& error) {
        try {
            return output_json({{"error", error.what()}}, output, 1);
        } catch (...) {
            return 2;
        }
    } catch (...) {
        return 2;
    }
}
