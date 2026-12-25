// vlm-analyzer: Luau type checker and language server that understand vlm modules
#include "analysis.h"

#include "Luau/Error.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace fs = std::filesystem;

static bool is_installed(const fs::path &modules, const std::string &name) {
    fs::path relative = fs::path(name).lexically_relative(modules.lexically_normal());
    return !relative.empty() && *relative.begin() != "..";
}

static void report(const std::string &file, const Luau::Location &location, const char *type, const std::string &message) {
    printf("%s(%d,%d): %s: %s\n", file.c_str(), location.begin.line + 1, location.begin.column + 1, type, message.c_str());
}

int main(int argc, char **argv) {
    if(argc < 2 || !strcmp(argv[1], "--help")) {
        fprintf(argc < 2 ? stderr : stdout, "Usage: %s <file.luau>...\n       %s --lsp\n", argv[0], argv[0]);
        return argc < 2;
    }

    if(!strcmp(argv[1], "--lsp")) return run_lsp();

    Analysis analysis(false);
    Luau::Frontend &frontend = analysis.frontend;
    VlmFileResolver &files = analysis.files;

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
