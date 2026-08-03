//
// Created by dominik on 7/28/26.
//

#ifndef SEMANTIC_ANALYZER_HPP
#define SEMANTIC_ANALYZER_HPP

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "arena_allocator.hpp"
#include "ast.hpp"
#include "diagnostics_engine.hpp"
#include "source_manager.hpp"
#include "string_table.hpp"
#include "symbol_table.hpp"
#include "type_system.hpp"

/**
 * The Semantic_analyzer walks the AST produced by the Parser exactly once, after parsing has fully completed. It
 * builds the scope/symbol table, resolves and mangles identifiers, validates labels/goto targets, tags loops and
 * switch statements for break/continue/case resolution, and performs the (currently very small) set of type checks
 * mantis supports. This mirrors what the parser used to do inline while consuming tokens, just relocated to run as a
 * separate pass over the already-built AST so that parsing stays purely syntactic.
 */
class Semantic_analyzer {
private:
    Source_manager& source_manager; ///< manages the source code for diagnostics
    Diagnostics_engine& diag;       ///< responsible for error, warning and note reporting
    StringTable* string_table;      ///< string table to intern all identifiers
    ArenaAllocator* arena;          ///< arena allocator, shared with the AST produced by the parser
    Type_pool* type_pool;           ///< allocator for different types, shared with the Parser

    size_t mangle_counter = 0; ///< for unique variable names
    std::string current_func; ///< name of the function currently being analyzed
    Type* current_return_type = nullptr; ///< return type of the function currently being analyzed

    struct Label_info {
        bool defined;
        bool used;
        Source_location loc;
    };
    std::map<std::string, Label_info> label_table; ///< function scope table of all labels

    struct Control_target {
        enum class Kind {Loop, Switch} kind;
        std::string tag;
    };
    std::vector<Control_target> control_stack; ///< keeps track of loops and switches for labeling purposes

    using switch_cases = std::set<int64_t>;
    std::vector<switch_cases> current_switch_cases;
    std::vector<bool> current_switch_has_default;
    std::vector<Type*> current_switch_types; ///< type of the controlling expression of each currently open switch

    Scope* current_scope = nullptr; ///< symbol table of the current scope (contains older scopes as parents)

    /**
     * Enters a new scope by creating a new scope, setting its parent to the current scope and then moving the
     * current scope pointer to the newly created one.
     */
    void enter_new_scope() {
        auto new_scope = std::make_unique<Scope>(current_scope, string_table);
        current_scope->children.push_back(std::move(new_scope));
        current_scope = current_scope->children.back().get();
    }

    /**
     * Leaves the current scope by moving the current scope pointer to the parent of the current scope.
     */
    void leave_scope() {
        current_scope = current_scope->parent;
    }

    // methods to analyze each AST layer
    void analyze_declaration(ast::Decl* decl);
    void analyze_func_decl(ast::Func_decl* func_decl);
    void analyze_var_decl(ast::Var_decl* var_decl);
    void analyze_block(ast::Block* block, bool new_scope);
    void analyze_statement(ast::Stmt* stmt);
    void analyze_for_init(ast::For_init& init);
    void analyze_expression(ast::Expr* expr);

    /**
     * Computes the 'common type' of two operand types per the (currently very small) subset of the C standard's
     * usual arithmetic conversions mantis supports: if both types are identical, that is the common type; otherwise
     * (the only other case possible while 'int' and 'long' are the only arithmetic types) the common type is 'long'.
     */
    Type* get_common_type(Type* a, Type* b);

    /**
     * Returns 'e' unchanged if it already has type 't'; otherwise wraps it in a new Cast node targeting 't'.
     */
    ast::Expr* convert_to(ast::Expr* e, Type* t);

    /**
     * Checks the current function's label table for undefined (used but never defined) and unused labels. Called
     * once a function definition has been fully analyzed.
     */
    void check_label_table();

public:
    /**
     * @param sm source manager that keeps the source code
     * @param de diagnostics engine to report notes, warnings and errors
     * @param fs pointer to the global/file scope
     * @param st string table to intern all strings
     * @param aa arena allocator shared with the AST
     * @param tp type pool used to resolve types, shared with the Parser
     */
    explicit Semantic_analyzer(Source_manager& sm, Diagnostics_engine& de, Scope* fs, StringTable* st, ArenaAllocator* aa, Type_pool* tp)
        : source_manager(sm), diag(de), string_table(st), arena(aa), type_pool(tp), current_scope(fs) {}

    /**
     * The main entry point, analyzes a full translation unit.
     */
    void analyze(ast::Program* prog);
};

#endif //SEMANTIC_ANALYZER_HPP
