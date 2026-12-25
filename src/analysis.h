#pragma once

#include "Luau/Config.h"
#include "Luau/FileResolver.h"
#include "Luau/Frontend.h"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>

std::optional<std::string> read_file(const std::filesystem::path &path);

// Resolves modules the same way vlm_require() in stdlib.c does
struct VlmFileResolver : Luau::FileResolver {
    std::filesystem::path modules;
    std::unordered_map<std::string, std::string> opened; // unsaved text from editor, by path

    VlmFileResolver();
    std::optional<std::string> find_module(const std::string &requirer, const std::string &name) const;
    std::optional<Luau::SourceCode> readSource(const Luau::ModuleName &name) override;
    std::optional<Luau::ModuleInfo> resolveModule(
        const Luau::ModuleInfo *context, Luau::AstExpr *expr, const Luau::TypeCheckLimits &) override;
};

struct Analysis {
    VlmFileResolver files;
    Luau::NullConfigResolver config;
    Luau::Frontend frontend;

    // keep_types is needed to query types after the check
    explicit Analysis(bool keep_types);
};

// Language server on stdin and stdout, returns exit code
int run_lsp();
