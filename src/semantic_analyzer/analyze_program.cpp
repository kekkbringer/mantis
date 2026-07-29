//
// Created by dominik on 7/28/26.
//

#include "semantic_analyzer.hpp"

/**
 * Analyzes a full translation unit by analyzing each top-level declaration in source order. Order matters: file
 * scope redeclaration and tentative-definition rules depend on declarations being processed sequentially, exactly
 * as they were when this logic ran inline during parsing.
 */
void Semantic_analyzer::analyze(ast::Program* prog) {
    // global scope already exists, passed in on construction -> no need to enter a new scope here
    for (const auto decl: prog->declarations()) {
        if (decl != nullptr) analyze_declaration(decl);
    }
}
