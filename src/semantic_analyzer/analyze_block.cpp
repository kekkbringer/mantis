//
// Created by dominik on 7/28/26.
//

#include "semantic_analyzer.hpp"

/**
 * Analyzes a block by (optionally) entering a new scope and then analyzing each block item in order.
 * @param block block to analyze
 * @param new_scope whether a new scope should be entered for this block (false for a function body, since its
 *                  scope was already opened to hold the parameter list)
 */
void Semantic_analyzer::analyze_block(ast::Block* block, const bool new_scope) {
    if (new_scope) enter_new_scope();

    for (const auto& item: block->item_span()) {
        if (item.kind == ast::Block_item::Kind::Decl) analyze_declaration(item.decl);
        else analyze_statement(item.stmt);
    }

    if (new_scope) leave_scope();
}
