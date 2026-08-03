//
// Created by dominik on 7/28/26.
//

#include "semantic_analyzer.hpp"
#include "util.hpp"

/**
 * Dispatches to the appropriate analysis routine based on the declaration's kind.
 */
void Semantic_analyzer::analyze_declaration(ast::Decl* decl) {
    switch (decl->kind) {
        case ast::Decl::Kind::Func: analyze_func_decl(cast<ast::Func_decl>(decl)); break;
        case ast::Decl::Kind::Var:  analyze_var_decl(cast<ast::Var_decl>(decl));   break;
        case ast::Decl::Kind::Error: break; // parser already gave up on this node
    }
}

/**
 * Analyzes a function declaration or definition: builds its symbol (including its function type), validates
 * redeclarations/redefinitions/linkage, declares its parameters (mangling their names), and, if a body is present,
 * recurses into it and then validates the function's label table.
 */
void Semantic_analyzer::analyze_func_decl(ast::Func_decl* func_decl) {
    const auto name = func_decl->name;
    const auto loc = func_decl->loc;
    const auto sc = func_decl->storage_class;

    // construct symbol, using the return/parameter types the parser already resolved
    Symbol sym;
    sym.name = name;
    sym.decl = func_decl;
    sym.kind = Symbol::Kind::Func;
    sym.linkage = Symbol::Linkage::External;
    sym.type = type_pool->get_function(func_decl->type->return_type, func_decl->type->params);

    // block scope 'static' function is not valid
    if (not current_scope->is_global_scope()) {
        if (sc == ast::Decl::Storage_class::Static) {
            std::string msg = "of function " + std::string(sym.name);
            diag.report_issue(Severity::Error, loc, Error_kind::Invalid_storage_class, msg);
        }
    }

    // parameter list introduces a new scope that persists through the function body
    enter_new_scope();
    for (const auto param: func_decl->parameters()) {
        Symbol psym;
        psym.name = param->name;
        psym.decl = param;
        psym.kind = Symbol::Kind::Var;
        psym.type = (param->type == type_pool->type_long.get()) ? type_pool->type_long : type_pool->type_int;

        // declare parameter in current scope (automatically check for duplicate declaration)
        if (not current_scope->declare(psym, mangle_counter)) {
            std::string msg = "with name " + std::string(psym.name);
            diag.report_issue(Severity::Error, param->loc, Error_kind::Duplicate_variable_decl, msg);
            diag.report_issue(Severity::Note, get_location(current_scope->lookup(param->name)), Error_kind::First_defined_here, "");
        }

        // use mangled name in AST
        param->name = string_table->intern(psym.unique_name);
    }

    // check if function is already in symbol table
    const Symbol* lookup_sym = current_scope->find_global(name);
    if (lookup_sym != nullptr) {
        if (lookup_sym->kind == Symbol::Kind::Func) {
            // check for mismatched types
            if (*lookup_sym->type != *sym.type) {
                std::string msg = "with name " + std::string(sym.name);
                diag.report_issue(Severity::Error, loc, Error_kind::Incompatible_function_redeclaration, msg);
                diag.report_issue(Severity::Note, get_location(lookup_sym), Error_kind::First_defined_here, "");
            }

            // check if a static function declaration follows a non-static declaration
            if (lookup_sym->linkage == Symbol::Linkage::External and sc == ast::Decl::Storage_class::Static) {
                std::string msg = "with name " + std::string(sym.name) + ". First defined non-static, now static.";
                diag.report_issue(Severity::Error, loc, Error_kind::Incompatible_function_redeclaration, msg);
                diag.report_issue(Severity::Note, get_location(lookup_sym), Error_kind::First_defined_here, "");
            }

            // carry over global status from previous declaration (function redeclarations behave as though they
            // had the 'extern' keyword in this sense)
            sym.linkage = lookup_sym->linkage;

        // was already defined as non-function
        // previous declaration will not be shadowed if it had linkage
        } else if (lookup_sym->linkage == Symbol::Linkage::Internal or lookup_sym->linkage == Symbol::Linkage::External) {
            diag.report_issue(Severity::Error, loc, Error_kind::Redeclaration_different_type, "found function");
            diag.report_issue(Severity::Note, get_location(lookup_sym), Error_kind::First_defined_here, "");
        }
    }

    // check if variable is being redeclared as a function
    const auto upper_sym = current_scope->parent->lookup(name);
    if (current_scope->parent->symbols.contains(name)) {
        if (upper_sym->kind == Symbol::Kind::Var) {
            std::string msg = ", variable " + std::string(name) + " is redeclared as function";
            diag.report_issue(Severity::Error, loc, Error_kind::Illegal_declaration, msg);
            diag.report_issue(Severity::Note, get_location(current_scope->parent->lookup(name)), Error_kind::First_defined_here, "");
        }
    }

    // declaration only, no body
    if (func_decl->body == nullptr) {
        leave_scope();
        current_scope->declare(sym);
        return;
    }

    // definition: body is present

    // check for function redefinition
    if (upper_sym != nullptr) {
        const auto* fdecl = cast<ast::Func_decl const>(upper_sym->decl);
        if (fdecl->body != nullptr) {
            std::string msg = "with name " + std::string(name);
            diag.report_issue(Severity::Error, loc, Error_kind::Redefinition_of_function, msg);
            diag.report_issue(Severity::Note, get_location(upper_sym), Error_kind::First_defined_here, "");
        }
    }

    // test for nested function definitions and remember current function
    if (not current_func.empty()) {
        std::string msg = "of function " + current_func + " within function " + std::string(name);
        diag.report_issue(Severity::Error, loc, Error_kind::Nested_function_definitions, msg);
    }
    current_func = std::string(name);
    current_return_type = sym.type->return_type.get();

    // in new function, clear function scope label table
    label_table.clear();

    current_scope->parent->declare(sym);

    // analyze body without entering a new scope, the scope begins with the parameter list
    analyze_block(func_decl->body, false);

    leave_scope();

    check_label_table();

    current_func = "";
    current_return_type = nullptr;
}

/**
 * Analyzes a variable declaration (file or block scope): builds its symbol, applies linkage/storage-duration rules,
 * merges/validates redeclarations, mangles its name and analyzes its initializer (if any).
 */
void Semantic_analyzer::analyze_var_decl(ast::Var_decl* var_decl) {
    const auto name = var_decl->name;
    const auto loc = var_decl->loc;
    const auto sc = var_decl->storage_class;
    const bool has_init = var_decl->init != nullptr;

    // create general part of the symbol
    Symbol sym;
    sym.name = name;
    sym.decl = var_decl;
    sym.kind = Symbol::Kind::Var;
    sym.type = (var_decl->type == type_pool->type_long.get()) ? type_pool->type_long : type_pool->type_int;

    // check full/true init of variable, might be: None, Initial or Tentative
    if (has_init) sym.init = Symbol::Init::Initial;
    else sym.init = (sc == ast::Decl::Storage_class::Extern ? Symbol::Init::None : Symbol::Init::Tentative);

    // distinguish between file scope or block scope
    const bool at_file_scope = current_scope->is_global_scope();

    // deal with linkage and storage duration first
    if (at_file_scope) {
        sym.unique_name = sym.name;
        sym.storage_duration = Symbol::Storage_duration::Static;
        sym.linkage = (sc == ast::Decl::Storage_class::Static) ? Symbol::Linkage::Internal : Symbol::Linkage::External;

        // warn about file scope 'extern' with init
        if (has_init and sym.linkage == Symbol::Linkage::External)
            diag.report_issue(Severity::Warning, loc, Error_kind::Extern_with_init, "");

    // block scope linkage and storage duration
    } else {
        // 'static' block scope
        if (sc == ast::Decl::Storage_class::Static) {
            sym.linkage = Symbol::Linkage::None;
            sym.storage_duration = Symbol::Storage_duration::Static;
            if (not has_init) {
                sym.init = Symbol::Init::Initial;
                var_decl->init = arena->allocate<ast::Constant>(0, ast::Constant::Const_kind::Int, loc);
                sym.static_init_value = to_static_init(sym.type->kind, 0);
            }
        // 'extern' block scope
        } else if (sc == ast::Decl::Storage_class::Extern) {
            sym.unique_name = sym.name; // resolves to file scope variable
            sym.linkage = Symbol::Linkage::External;
            sym.storage_duration = Symbol::Storage_duration::Static;
            if (has_init) diag.report_issue(Severity::Error, loc, Error_kind::Extern_with_init, "");
        // automatic storage duration block scope variable
        } else {
            sym.linkage = Symbol::Linkage::None;
            sym.storage_duration = Symbol::Storage_duration::Automatic;
        }
    }

    // static/file-scope initializers must be a constant expression; convert it directly to a Static_init now
    // (before the symbol is inserted into scope below), rather than through the general expression type-checker,
    // since a static initializer is baked into the object file at compile time, not evaluated at runtime
    if (has_init and (at_file_scope or sc == ast::Decl::Storage_class::Static)) {
        if (var_decl->init->kind != ast::Expr::Kind::Constant) {
            const char* where = at_file_scope ? "of file scope variable" : "of 'static' block scope variable";
            diag.report_issue(Severity::Error, loc, Error_kind::Non_const_init, where);
        } else {
            const auto con = cast<ast::Constant>(var_decl->init);
            sym.static_init_value = to_static_init(sym.type->kind, con->val);
        }
    }

    // check for redeclaration and insert
    if (at_file_scope) {
        auto it = current_scope->symbols.find(sym.name);
        if (it != current_scope->symbols.end()) {
            Symbol& prev = it->second;
            // redeclaration must have the same type
            if (prev.type != sym.type) {
                diag.report_issue(Severity::Error, loc, Error_kind::Redeclaration_different_type, "");
                diag.report_issue(Severity::Note, get_location(&prev), Error_kind::First_defined_here, "");
            }
            // redeclaration must have the same linkage
            // or this one must have the 'extern' keyword, in which case the previous linkage is adopted
            if (prev.linkage != sym.linkage) {
                if (sc == ast::Decl::Storage_class::Extern) sym.linkage = prev.linkage;
                else {
                    diag.report_issue(Severity::Error, loc, Error_kind::Conflicting_linkage);
                    diag.report_issue(Severity::Note, get_location(&prev), Error_kind::First_defined_here, "");
                }
            }
            // may not have a second initializer
            if (prev.init == Symbol::Init::Initial) {
                if (sym.init == Symbol::Init::Initial) {
                    diag.report_issue(Severity::Error, loc, Error_kind::Conflicting_file_scope_definition);
                    diag.report_issue(Severity::Note, get_location(&prev), Error_kind::First_defined_here, "");
                }
                // prev had the init, keep it, don't overwrite, just update linkage if needed
                it->second.linkage = sym.linkage;
            } else {
                // safe to overwrite, prev had no real initializer
                if (prev.init == Symbol::Init::Tentative and sym.init != Symbol::Init::Initial) {
                    sym.init = Symbol::Init::Tentative;
                }
                it->second = sym;
            }
        // not known from current scope -> declare
        } else {
            current_scope->declare(sym);
        }

        // an 'extern' block scope variable might have brought something into scope
        if (sym.linkage == Symbol::Linkage::Internal) {
            const Symbol* extern_sym = current_scope->get_file_scope()->any_external_linkage(name);
            if (extern_sym != nullptr) {
                diag.report_issue(Severity::Error, loc, Error_kind::Conflicting_linkage, "");
                diag.report_issue(Severity::Note, get_location(extern_sym), Error_kind::First_defined_here, "");
            }
        }

    // block scope
    } else {
        // block scope 'extern'
        if (sc == ast::Decl::Storage_class::Extern) {
            // check if name is already known in the current scope with no linkage
            const auto it = current_scope->symbols.find(sym.name);
            if (it != current_scope->symbols.end()) {
                if (it->second.linkage == Symbol::Linkage::None) {
                    diag.report_issue(Severity::Error, loc, Error_kind::Conflicting_linkage);
                    diag.report_issue(Severity::Note, get_location(&it->second), Error_kind::First_defined_here, "");
                }
            }

            // find the file-scope symbol, no need to create a new one
            const Symbol* file_sym = current_scope->lookup_file_scope(sym.name);
            if (file_sym != nullptr) {
                // local redeclaration must have the same type
                if (file_sym->type != sym.type) {
                    diag.report_issue(Severity::Error, loc, Error_kind::Redeclaration_different_type, "");
                    diag.report_issue(Severity::Note, get_location(file_sym), Error_kind::First_defined_here, "");
                }
                // file scope declaration must have had external linkage
                if (file_sym->linkage == Symbol::Linkage::None) {
                    diag.report_issue(Severity::Error, loc, Error_kind::Conflicting_linkage);
                    diag.report_issue(Severity::Note, get_location(file_sym), Error_kind::First_defined_here, "");
                }
            }
            // declare in current scope to 'bring back into scope'
            current_scope->declare(sym);

        // block scope 'static'
        } else if (sc == ast::Decl::Storage_class::Static) {
            // check for redeclaration
            if (current_scope->symbols.contains(sym.name)) {
                const std::string msg = "with name " + std::string(sym.name);
                diag.report_issue(Severity::Error, loc, Error_kind::Duplicate_variable_decl, msg);
                diag.report_issue(Severity::Note, get_location(current_scope->lookup(name)), Error_kind::First_defined_here, "");
            }
            // declare while mangling name
            current_scope->declare(sym, mangle_counter);

        // block scope automatic storage duration variable
        } else {
            // declare variable in current scope (automatically check for duplicate declaration)
            if (not current_scope->declare(sym, mangle_counter)) {
                const std::string msg = "with name " + std::string(sym.name);
                diag.report_issue(Severity::Error, loc, Error_kind::Duplicate_variable_decl, msg);
                diag.report_issue(Severity::Note, get_location(current_scope->lookup(name)), Error_kind::First_defined_here, "");
            }
        }
    }

    // automatic (block scope, non-'static') variable: type check and convert the initializer to the variable's
    // own type. Static/file-scope initializers were already handled above, directly, without going through the
    // general expression type-checker; important that the variable was already added to the symbol table above,
    // as it is in scope in its own init, e.g. int a = a = 5;    or     int a = sizeof(a);
    if (has_init and not at_file_scope and sc != ast::Decl::Storage_class::Static) {
        analyze_expression(var_decl->init);
        var_decl->init = convert_to(var_decl->init, var_decl->type);
    }

    // use (potentially) mangled name in AST
    var_decl->name = string_table->intern(sym.unique_name);
}

/**
 * Checks the current function's label table for undefined (used but never defined) and unused labels. Must be
 * called while 'current_func' still holds the name of the function that was just analyzed.
 */
void Semantic_analyzer::check_label_table() {
    for (const auto& label_info: label_table) {
        if (label_info.second.used and not label_info.second.defined) {
            std::string msg = "in function " + current_func + " with name " + label_info.first;
            diag.report_issue(Severity::Error, label_info.second.loc, Error_kind::Undefined_label, msg);
        }
        if (not label_info.second.used) {
            std::string msg = "in function " + current_func;
            diag.report_issue(Severity::Warning, label_info.second.loc, Error_kind::Unused_label, msg);
        }
    }
}
