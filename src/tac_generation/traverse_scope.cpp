//
// Created by dominik on 2/13/26.
//

#include "tac_generator.hpp"

/**
 * Walks the symbol table and emits a TAC static variable for every symbol with static storage duration that this
 * translation unit has to define. The initializer value itself is not re-derived from the AST here: the semantic
 * analyzer already validated that a static initializer is a constant expression and converted it to a Static_init
 * of the variable's declared type (see Semantic_analyzer::analyze_var_decl), so this pass only has to decide
 * *whether* a definition is emitted, not what value it holds.
 */
void Tac_generator::traverse_scope(Scope* scope, std::vector<tac::Top_level>& tac_tl) {
    if (scope == nullptr) return;

    // loop over all symbols
    for (const auto& [name, sym]: scope->symbols) {
        if (sym.kind == Symbol::Kind::Var) {
            if (sym.storage_duration == Symbol::Storage_duration::Static) {
                const auto unique_name_view = string_table->intern(sym.unique_name);
                const bool global = sym.linkage == Symbol::Linkage::External;

                // actual initialization: the semantic analyzer already converted the initializer to the declared
                // type of the variable, so an 'int' initializer of a 'long' variable is sign-extended (and vice
                // versa truncated) at this point and can be baked into the object file as is
                if (sym.init == Symbol::Init::Initial) {
                    auto* ptr = arena->allocate<tac::Static_variable>(unique_name_view, global, sym.static_init_value);
                    tac_tl.emplace_back(ptr);

                // tentative init: value is zero, but the *type* still decides how much storage is reserved, so the
                // zero has to be built from the symbol's declared type rather than defaulted to an 'int' zero
                } else if (sym.init == Symbol::Init::Tentative) {
                    assert(sym.type != nullptr && "static variable symbol without a resolved type");
                    const auto zero_init = to_static_init(sym.type->kind, 0);
                    auto* ptr = arena->allocate<tac::Static_variable>(unique_name_view, global, zero_init);
                    tac_tl.emplace_back(ptr);
                }
            }
        }
    }

    // visit all children
    for (const auto& child: scope->children) {
        traverse_scope(child.get(), tac_tl);
    }
}
