#pragma once

#ifdef __cplusplus
#include "Luau/Ast.h"

#include <string>
#include <vector>

// Collects replacements by position in the original source, then applies them all at once
class SourceEditor {
public:
    explicit SourceEditor(const std::string &source);

    void replace(const Luau::Location &location, const std::string &text);
    void insert(const Luau::Position &position, const std::string &text);

    // Drops the function body. Parts of signature without a type become any
    void strip_function(Luau::AstExprFunction *func);

    std::string apply();

private:
    struct Edit {
        size_t begin;
        size_t end;
        std::string text;
    };

    size_t offset(const Luau::Position &position) const;

    const std::string &source;
    std::vector<size_t> lines{0};
    std::vector<Edit> edits;
};

extern "C" {
#endif

// Returns source without function bodies and comments, or NULL and message in *error.
// Both strings must be freed by caller
char *luau_headers(const char *source, size_t size, char **error);

#ifdef __cplusplus
}
#endif
