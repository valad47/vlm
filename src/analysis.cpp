#include "analysis.h"
#include "headers.h"

#include "Luau/BuiltinDefinitions.h"
#include "Luau/ExperimentalFlags.h"
#include "Luau/Parser.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

// Syntax flags must match setup_fflags() in fflags.cpp
LUAU_FASTFLAG(DebugLuauUserDefinedClasses);

static fs::path module_dir() {
    if(const char *dir = getenv("VLM_MODULE_DIR")) return dir;
    const char *home = getenv("HOME");
    return fs::path(home ? home : "") / ".vlm";
}

std::optional<std::string> read_file(const fs::path &path) {
    std::error_code ec;
    if(!fs::is_regular_file(path, ec)) return std::nullopt;
    std::ifstream file(path, std::ios::binary);
    if(!file) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(file), {});
}

struct StubVisitor : Luau::AstVisitor {
    std::vector<Luau::AstExprFunction*> stubs;
    bool load_so = false;

    bool visit(Luau::AstExprFunction *func) override {
        if(func->body->body.size == 0) stubs.push_back(func);
        return true;
    }

    bool visit(Luau::AstExprIndexName *index) override {
        load_so |= index->index == "LOAD_SO";
        return true;
    }

    bool visit(Luau::AstExprTable *table) override {
        for(const auto &item : table->items) {
            auto *key = item.key ? item.key->as<Luau::AstExprConstantString>() : nullptr;
            load_so |= key && std::string_view(key->value.data, key->value.size) == "LOAD_SO";
        }
        return true;
    }
};

// Luau only follows require(), and sees C function stubs as functions that do nothing.
// Rewrite both on the source text, keeping line numbers intact.
static std::string prepare_source(const std::string &source) {
    Luau::Allocator allocator;
    Luau::AstNameTable names(allocator);

    Luau::ParseResult parsed = Luau::Parser::parse(source.data(), source.size(), names, allocator);

    struct RequireVisitor : Luau::AstVisitor {
        std::vector<Luau::Location> found;
        bool visit(Luau::AstExprGlobal *global) override {
            if(global->name == "require_shared") found.push_back(global->location);
            return true;
        }
    } requires_;
    parsed.root->visit(&requires_);

    SourceEditor editor(source);
    for(const Luau::Location &location : requires_.found)
        editor.replace(location, "require       ");

    // Function locations are not reliable in unfinished code
    if(!parsed.errors.empty()) return editor.apply();

    StubVisitor visitor;
    parsed.root->visit(&visitor);
    if(visitor.load_so)
        for(Luau::AstExprFunction *func : visitor.stubs) editor.strip_function(func);

    return editor.apply();
}

VlmFileResolver::VlmFileResolver() : modules(module_dir()) {}

std::optional<std::string> VlmFileResolver::find_module(const std::string &requirer, const std::string &name) const {
    fs::path local = fs::path(requirer).parent_path() / name;
    fs::path installed = modules / name;

    const fs::path candidates[] = {
        local.string() + ".luau",
        local.string() + ".vlb",
        installed / "src" / (name + ".luau"),
        installed / (name + ".luau"),
        installed / (name + ".vlb"),
    };
    for(const fs::path &candidate : candidates) {
        std::string path = candidate.lexically_normal().string();
        std::error_code ec;
        if(path != requirer && fs::is_regular_file(path, ec)) return path;
    }
    return std::nullopt;
}

std::optional<Luau::SourceCode> VlmFileResolver::readSource(const Luau::ModuleName &name) {
    if(auto it = opened.find(name); it != opened.end())
        return Luau::SourceCode{prepare_source(it->second), Luau::SourceCode::Module};
    if(fs::path(name).extension() == ".vlb") {
        fprintf(stderr, "vlm-analyzer: no source for %s, its type is any. Rebuild and reinstall the module\n", name.c_str());
        return Luau::SourceCode{"return (nil :: any)", Luau::SourceCode::Module};
    }
    std::optional<std::string> source = read_file(name);
    if(!source) return std::nullopt;
    return Luau::SourceCode{prepare_source(*source), Luau::SourceCode::Module};
}

std::optional<Luau::ModuleInfo> VlmFileResolver::resolveModule(
    const Luau::ModuleInfo *context, Luau::AstExpr *expr, const Luau::TypeCheckLimits &) {
    auto *str = expr->as<Luau::AstExprConstantString>();
    if(!str) return std::nullopt;

    std::string name(str->value.data, str->value.size);
    // Unresolved name makes Luau report "Unknown require: <name>"
    return Luau::ModuleInfo{find_module(context->name, name).value_or(name)};
}

static Luau::FrontendOptions frontend_options(bool keep_types) {
    for(Luau::FValue<bool> *flag = Luau::FValue<bool>::list; flag; flag = flag->next)
        if(!strncmp(flag->name, "Luau", 4) && !Luau::isAnalysisFlagExperimental(flag->name))
            flag->value = true;
    FFlag::DebugLuauUserDefinedClasses.value = true;

    Luau::FrontendOptions options;
    options.runLintChecks = true;
    options.retainFullTypeGraphs = keep_types;
    return options;
}

Analysis::Analysis(bool keep_types) : frontend(Luau::SolverMode::New, &files, &config, frontend_options(keep_types)) {
    Luau::registerBuiltinGlobals(frontend, frontend.globals);
    // Calls of require_shared are rewritten to require, declaration is only for completion
    frontend.loadDefinitionFile(
        frontend.globals, frontend.globals.globalScope,
        "declare _VLM: string\ndeclare argv: {string}\ndeclare function require_shared(name: string): any\n", "@vlm", false);
    Luau::freeze(frontend.globals.globalTypes);
}
