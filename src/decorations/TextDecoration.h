#pragma once

enum class DecorationSource {
    Syntax,
    Search,
    Diagnostics
};

enum class DecorationKind {
    SyntaxCommand,
    SyntaxAddress,
    SyntaxNumber,
    SyntaxComment,
    SearchMatch,
    CurrentSearchMatch,
    DiagnosticWarning,
    DiagnosticError
};

struct TextDecoration {
    int offset = 0;
    int length = 0;
    DecorationKind kind = DecorationKind::SyntaxCommand;
};
