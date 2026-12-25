#include "headers.h"

#include "Luau/Parser.h"

#include <algorithm>
#include <cstring>

SourceEditor::SourceEditor(const std::string &source) : source(source) {
    for(size_t i = 0; i < source.size(); i++)
        if(source[i] == '\n') lines.push_back(i + 1);
}

size_t SourceEditor::offset(const Luau::Position &position) const {
    return std::min(lines[position.line] + position.column, source.size());
}

void SourceEditor::replace(const Luau::Location &location, const std::string &text) {
    edits.push_back({offset(location.begin), offset(location.end), text});
}

void SourceEditor::insert(const Luau::Position &position, const std::string &text) {
    replace({position, position}, text);
}

void SourceEditor::strip_function(Luau::AstExprFunction *func) {
    if(!func->argLocation) return;

    // C function stub without parameters says nothing about its real ones
    if(func->body->body.size == 0 && func->args.size == 0 && !func->vararg && !func->returnAnnotation)
        replace(*func->argLocation, "(...: any)");

    for(Luau::AstLocal *arg : func->args)
        if(!arg->annotation) insert(arg->location.end, ": any");

    // error() never returns, so it satisfies any return type
    replace(func->body->location, std::string(func->returnAnnotation ? "" : ": ...any") + " error('') ");
}

std::string SourceEditor::apply() {
    std::stable_sort(edits.begin(), edits.end(), [](const Edit &a, const Edit &b) { return a.begin < b.begin; });

    std::string result;
    size_t position = 0;
    for(const Edit &edit : edits) {
        if(edit.begin < position) continue; // inside of already replaced text
        result.append(source, position, edit.begin - position);
        result += edit.text;
        position = edit.end;
    }
    return result.append(source, position);
}

struct FunctionVisitor : Luau::AstVisitor {
    SourceEditor &editor;
    explicit FunctionVisitor(SourceEditor &editor) : editor(editor) {}

    bool visit(Luau::AstExprFunction *func) override {
        editor.strip_function(func);
        return false; // nested functions are gone with the body
    }
};

static std::string drop_blank_lines(const std::string &source) {
    std::string result;
    for(size_t begin = 0; begin < source.size();) {
        size_t end = std::min(source.find('\n', begin), source.size() - 1) + 1;
        if(source.find_first_not_of(" \t\r\n", begin) < end) result.append(source, begin, end - begin);
        begin = end;
    }
    return result;
}

extern "C" char *luau_headers(const char *text, size_t size, char **error) {
    std::string source(text, size);
    Luau::Allocator allocator;
    Luau::AstNameTable names(allocator);
    Luau::ParseOptions options;
    options.captureComments = true;

    Luau::ParseResult parsed = Luau::Parser::parse(source.data(), source.size(), names, allocator, options);
    if(!parsed.errors.empty()) {
        const Luau::ParseError &first = parsed.errors.front();
        *error = strdup((std::to_string(first.getLocation().begin.line + 1) + ": " + first.what()).c_str());
        return nullptr;
    }

    SourceEditor editor(source);
    FunctionVisitor visitor(editor);
    parsed.root->visit(&visitor);
    for(const Luau::Comment &comment : parsed.commentLocations) {
        bool mode = std::any_of(parsed.hotcomments.begin(), parsed.hotcomments.end(),
            [&](const Luau::HotComment &hot) { return hot.location == comment.location; });
        if(!mode) editor.replace(comment.location, " "); // space separates tokens around a block comment
    }
    return strdup(drop_blank_lines(editor.apply()).c_str());
}
