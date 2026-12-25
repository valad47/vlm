// vlm-analyzer: Luau type checker that resolves modules the same way vlm_require() in stdlib.c does
#include "headers.h"

#include "Luau/BuiltinDefinitions.h"
#include "Luau/Config.h"
#include "Luau/Error.h"
#include "Luau/FileResolver.h"
#include "Luau/Frontend.h"
#include "Luau/Parser.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// Syntax flags must match setup_fflags() in fflags.cpp
LUAU_FASTFLAG(DebugLuauIfLocalSyntax);
LUAU_FASTFLAG(DebugLuauIfLocalAnalysis);
LUAU_FASTFLAG(DebugLuauUserDefinedClasses);

static fs::path module_dir() {
    if(const char *dir = getenv("VLM_MODULE_DIR")) return dir;
    const char *home = getenv("HOME");
    return fs::path(home ? home : "") / ".vlm";
}

static std::optional<std::string> read_file(const fs::path &path) {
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
    if(!parsed.errors.empty()) return source;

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

    StubVisitor visitor;
    parsed.root->visit(&visitor);
    if(visitor.load_so)
        for(Luau::AstExprFunction *func : visitor.stubs) editor.strip_function(func);

    return editor.apply();
}

struct VlmFileResolver : Luau::FileResolver {
    fs::path modules = module_dir();

    std::optional<Luau::SourceCode> readSource(const Luau::ModuleName &name) override {
        if(fs::path(name).extension() == ".vlb") {
            fprintf(stderr, "vlm-analyzer: no source for %s, its type is any. Rebuild and reinstall the module\n", name.c_str());
            return Luau::SourceCode{"return (nil :: any)", Luau::SourceCode::Module};
        }
        std::optional<std::string> source = read_file(name);
        if(!source) return std::nullopt;
        return Luau::SourceCode{prepare_source(*source), Luau::SourceCode::Module};
    }

    std::optional<Luau::ModuleInfo> resolveModule(
        const Luau::ModuleInfo *context, Luau::AstExpr *expr, const Luau::TypeCheckLimits &) override {
        auto *str = expr->as<Luau::AstExprConstantString>();
        if(!str) return std::nullopt;

        std::string name(str->value.data, str->value.size);
        fs::path local = fs::path(context->name).parent_path() / name;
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
            if(path != context->name && fs::is_regular_file(path, ec)) return Luau::ModuleInfo{path};
        }
        // Unresolved name makes Luau report "Unknown require: <name>"
        return Luau::ModuleInfo{name};
    }
};

static bool is_installed(const fs::path &modules, const std::string &name) {
    fs::path relative = fs::path(name).lexically_relative(modules.lexically_normal());
    return !relative.empty() && *relative.begin() != "..";
}

static void report(const std::string &file, const Luau::Location &location, const char *type, const std::string &message) {
    printf("%s(%d,%d): %s: %s\n", file.c_str(), location.begin.line + 1, location.begin.column + 1, type, message.c_str());
}

int main(int argc, char **argv) {
    if(argc < 2 || !strcmp(argv[1], "--help")) {
        fprintf(argc < 2 ? stderr : stdout, "Usage: %s <file.luau>...\n", argv[0]);
        return argc < 2;
    }

    FFlag::DebugLuauIfLocalSyntax.value = true;
    FFlag::DebugLuauIfLocalAnalysis.value = true;
    FFlag::DebugLuauUserDefinedClasses.value = true;

    VlmFileResolver files;
    Luau::NullConfigResolver config;
    Luau::FrontendOptions options;
    options.runLintChecks = true;

    Luau::Frontend frontend(Luau::SolverMode::New, &files, &config, options);
    Luau::registerBuiltinGlobals(frontend, frontend.globals);
    frontend.loadDefinitionFile(
        frontend.globals, frontend.globals.globalScope,
        "declare _VLM: string\ndeclare argv: {string}\n", "@vlm", false);
    Luau::freeze(frontend.globals.globalTypes);

    bool failed = false;
    std::vector<std::string> requested;
    for(int i = 1; i < argc; i++) {
        std::string path = fs::path(argv[i]).lexically_normal().string();
        if(!read_file(path)) {
            fprintf(stderr, "Cannot open file [%s]\n", argv[i]);
            failed = true;
            continue;
        }
        requested.push_back(path);
        frontend.queueModuleCheck(path);
    }

    try {
        for(const Luau::ModuleName &name : frontend.checkQueuedModules()) {
            // Errors inside installed modules are noise, unless the user asked for that file
            if(is_installed(files.modules, name) &&
               std::find(requested.begin(), requested.end(), name) == requested.end()) continue;

            std::optional<Luau::CheckResult> result = frontend.getCheckResult(name, false);
            if(!result) continue;

            for(const Luau::TypeError &error : result->errors) {
                bool syntax = Luau::get_if<Luau::SyntaxError>(&error.data);
                report(error.moduleName, error.location, syntax ? "SyntaxError" : "TypeError",
                       Luau::toString(error, Luau::TypeErrorToStringOptions{&files}));
                failed = true;
            }
            for(const Luau::LintWarning &warning : result->lintResult.errors) {
                report(name, warning.location, Luau::LintWarning::getName(warning.code), warning.text);
                failed = true;
            }
            for(const Luau::LintWarning &warning : result->lintResult.warnings)
                report(name, warning.location, Luau::LintWarning::getName(warning.code), warning.text);
        }
    } catch(const Luau::InternalCompilerError &error) {
        fprintf(stderr, "Internal analyzer error: %s\n", error.what());
        return 1;
    }
    return failed;
}
