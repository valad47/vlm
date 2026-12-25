// Language server: diagnostics, completion, hover and go to definition
#include "analysis.h"

#include "Luau/AstQuery.h"
#include "Luau/Autocomplete.h"
#include "Luau/Error.h"
#include "Luau/ToString.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <iostream>

using json = nlohmann::json;

static std::string uri_to_path(const std::string &uri) {
    std::string path;
    for(size_t i = uri.rfind("file://", 0) == 0 ? 7 : 0; i < uri.size(); i++) {
        if(uri[i] == '%' && i + 2 < uri.size()) {
            path += (char)strtol(uri.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else path += uri[i];
    }
    return std::filesystem::path(path).lexically_normal().string();
}

static std::string path_to_uri(const std::string &path) {
    std::string uri = "file://";
    for(unsigned char c : path) {
        char escaped[4];
        snprintf(escaped, sizeof(escaped), "%%%02X", c);
        if(isalnum(c) || strchr("/-._~", c)) uri += c;
        else uri += escaped;
    }
    return uri;
}

static json to_json(const Luau::Location &location) {
    return {
        {"start", {{"line", location.begin.line}, {"character", location.begin.column}}},
        {"end", {{"line", location.end.line}, {"character", location.end.column}}},
    };
}

static void send(json message) {
    message["jsonrpc"] = "2.0";
    std::string text = message.dump(-1, ' ', false, json::error_handler_t::replace);
    std::cout << "Content-Length: " << text.size() << "\r\n\r\n" << text << std::flush;
}

static std::optional<json> receive() {
    size_t size = 0;
    std::string line;
    while(std::getline(std::cin, line) && line != "\r" && !line.empty())
        if(line.rfind("Content-Length:", 0) == 0) size = std::stoul(line.substr(15));
    if(!std::cin) return std::nullopt;

    std::string text(size, '\0');
    if(!std::cin.read(text.data(), size)) return std::nullopt;
    return json::parse(text);
}

struct Server {
    Analysis analysis{true};
    Luau::Frontend &frontend = analysis.frontend;
    std::unordered_map<std::string, std::string> &opened = analysis.files.opened;
    bool stopped = false;

    // Rechecks opened files affected by the last change
    void publish_diagnostics() {
        for(const auto &[path, text] : opened) {
            if(!frontend.isDirty(path)) continue;
            Luau::CheckResult result = frontend.check(path);

            json diagnostics = json::array();
            auto add = [&](const Luau::Location &location, int severity, const std::string &message) {
                diagnostics.push_back({
                    {"range", to_json(location)}, {"severity", severity}, {"source", "vlm"}, {"message", message}});
            };
            for(const Luau::TypeError &error : result.errors) // has errors of required modules too
                if(error.moduleName == path) {
                    std::string text = Luau::toString(error, Luau::TypeErrorToStringOptions{&analysis.files});
                    // Placeholder name in unfinished code, syntax error is already reported there
                    if(text.find("%error-id%") == std::string::npos) add(error.location, 1, text);
                }
            for(const Luau::LintWarning &warning : result.lintResult.errors) add(warning.location, 1, warning.text);
            for(const Luau::LintWarning &warning : result.lintResult.warnings) add(warning.location, 2, warning.text);

            send({{"method", "textDocument/publishDiagnostics"},
                  {"params", {{"uri", path_to_uri(path)}, {"diagnostics", diagnostics}}}});
        }
    }

    json completion(const std::string &path, Luau::Position position) {
        auto no_strings = [](auto...) { return std::nullopt; };
        Luau::AutocompleteResult result = Luau::autocomplete(frontend, path, position, no_strings);

        json items = json::array();
        for(const auto &[name, entry] : result.entryMap) {
            if(name == Luau::kGeneratedAnonymousFunctionEntryName) continue;

            json item = {{"label", name}};
            bool function = false;
            if(entry.type) {
                item["detail"] = Luau::toString(*entry.type);
                function = Luau::get<Luau::FunctionType>(Luau::follow(*entry.type));
            }
            switch(entry.kind) { // LSP CompletionItemKind
                case Luau::AutocompleteEntryKind::Keyword: item["kind"] = 14; break;
                case Luau::AutocompleteEntryKind::Type: item["kind"] = 7; break;
                case Luau::AutocompleteEntryKind::Property: item["kind"] = function ? 2 : 5; break;
                default: item["kind"] = function ? 3 : 6;
            }
            items.push_back(item);
        }
        return items;
    }

    json hover(const Luau::SourceModule &source, const Luau::Module &module, Luau::Position position) {
        std::optional<Luau::TypeId> type = Luau::findTypeAtPosition(module, source, position);
        if(!type) return nullptr;

        Luau::ToStringOptions options;
        options.useLineBreaks = true;
        options.functionTypeArguments = true;
        return {{"contents", {{"kind", "markdown"}, {"value", "```lua\n" + Luau::toString(*type, options) + "\n```"}}}};
    }

    json definition(const std::string &path, const Luau::SourceModule &source, const Luau::Module &module, Luau::Position position) {
        auto location = [&](const std::string &file, const Luau::Location &range) -> json {
            bool exists = opened.count(file) || std::filesystem::exists(file);
            if(!exists || range == Luau::Location()) return nullptr; // builtin
            return {{"uri", path_to_uri(file)}, {"range", to_json(range)}};
        };

        std::vector<Luau::AstNode*> ancestry = Luau::findAstAncestryOfPosition(source, position);
        if(ancestry.empty()) return nullptr;

        // Name of the module in require("name")
        if(auto *str = ancestry.back()->as<Luau::AstExprConstantString>(); str && ancestry.size() > 1) {
            auto *call = ancestry[ancestry.size() - 2]->as<Luau::AstExprCall>();
            auto *function = call ? call->func->as<Luau::AstExprGlobal>() : nullptr;
            if(!function || !(function->name == "require")) return nullptr;
            auto file = analysis.files.find_module(path, std::string(str->value.data, str->value.size));
            if(!file || std::filesystem::path(*file).extension() == ".vlb") return nullptr;
            return {{"uri", path_to_uri(*file)}, {"range", to_json({{0, 0}, {0, 0}})}};
        }

        if(auto *index = ancestry.back()->as<Luau::AstExprIndexName>()) {
            const Luau::TypeId *owner = module.astTypes.find(index->expr);
            if(!owner) return nullptr;
            Luau::TypeId type = Luau::follow(*owner);
            if(auto *meta = Luau::get<Luau::MetatableType>(type)) type = Luau::follow(meta->table);
            auto *table = Luau::get<Luau::TableType>(type);
            if(!table) return nullptr;
            auto property = table->props.find(index->index.value);
            if(property == table->props.end()) return nullptr;

            if(property->second.readTy)
                if(auto *function = Luau::get<Luau::FunctionType>(Luau::follow(*property->second.readTy)))
                    if(function->definition && function->definition->definitionModuleName)
                        return location(*function->definition->definitionModuleName, function->definition->definitionLocation);
            auto range = property->second.location ? property->second.location : property->second.typeLocation;
            return range ? location(table->definitionModuleName, *range) : json(nullptr);
        }

        std::optional<Luau::Binding> binding = Luau::findBindingAtPosition(module, source, position);
        return binding ? location(path, binding->location) : json(nullptr);
    }

    json request(const std::string &method, const json &params) {
        if(method == "shutdown") {
            stopped = true;
            return nullptr;
        }
        if(method == "initialize") {
            json capabilities = {
                {"textDocumentSync", {{"openClose", true}, {"change", 1}, {"save", true}}},
                {"completionProvider", {{"triggerCharacters", {".", ":"}}}},
                {"hoverProvider", true},
                {"definitionProvider", true},
            };
            // Luau counts columns in bytes. Clients without utf-8 get wrong columns after non-ASCII text
            for(const json &encoding : params.value("/capabilities/general/positionEncodings"_json_pointer, json::array()))
                if(encoding == "utf-8") capabilities["positionEncoding"] = "utf-8";
            return {{"capabilities", capabilities}, {"serverInfo", {{"name", "vlm-analyzer"}}}};
        }

        std::string path = uri_to_path(params.at("textDocument").at("uri"));
        Luau::Position position(params.at("position").at("line"), params.at("position").at("character"));
        frontend.check(path);
        if(method == "textDocument/completion") return completion(path, position);

        const Luau::SourceModule *source = frontend.getSourceModule(path);
        Luau::ModulePtr module = frontend.moduleResolver.getModule(path);
        if(!source || !module) return nullptr;
        if(method == "textDocument/hover") return hover(*source, *module, position);
        return definition(path, *source, *module, position);
    }

    void notification(const std::string &method, const json &params) {
        if(method.rfind("textDocument/did", 0) != 0) return;
        std::string path = uri_to_path(params.at("textDocument").at("uri"));

        if(method == "textDocument/didOpen") {
            opened[path] = params.at("textDocument").at("text");
            frontend.markDirty(path);
        } else if(method == "textDocument/didChange") {
            opened[path] = params.at("contentChanges").back().at("text");
            frontend.markDirty(path);
        } else if(method == "textDocument/didClose") {
            opened.erase(path);
            frontend.markDirty(path);
            send({{"method", "textDocument/publishDiagnostics"},
                  {"params", {{"uri", path_to_uri(path)}, {"diagnostics", json::array()}}}});
        } else if(method == "textDocument/didSave") {
            frontend.clear(); // installed modules and closed files could change too
        }
        publish_diagnostics();
    }
};

int run_lsp() {
    static const char *requests[] = {
        "initialize", "shutdown", "textDocument/completion", "textDocument/hover", "textDocument/definition"};

    Server server;
    while(std::optional<json> message = receive()) {
        std::string method = message->value("method", "");
        json params = message->value("params", json::object());
        if(method == "exit") return !server.stopped;

        if(!message->contains("id")) {
            try {
                server.notification(method, params);
            } catch(const std::exception &error) {
                fprintf(stderr, "vlm-analyzer: %s: %s\n", method.c_str(), error.what());
            }
            continue;
        }
        if(method.empty()) continue; // response, server never asks anything

        json response = {{"id", message->at("id")}};
        if(std::find(std::begin(requests), std::end(requests), method) == std::end(requests)) {
            response["error"] = {{"code", -32601}, {"message", "Unknown method: " + method}};
        } else {
            try {
                response["result"] = server.request(method, params);
            } catch(const std::exception &error) {
                response["error"] = {{"code", -32603}, {"message", error.what()}};
            }
        }
        send(response);
    }
    return 1;
}
