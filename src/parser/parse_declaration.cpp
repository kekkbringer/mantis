//
// Created by dominik on 7/5/25.
//

#include "parser.hpp"

/**
 * This function is called after a catastrophic error, usually a non-trivial syntax error, is encountered to
 * synchronize the incoming token stream to a safe reentry point. The save point should represent a place where parsing
 * a declaration can be started again.
 */
void Parser::synchronize_declaration() {
    scan(); // consume bad token, prevent infinite loops

    while (la_type != Token_type::EOF_) {
        // reentry after a semicolon should always be safe
        if (current.type == Token_type::Semicolon) {
            in_error_recovery = false;
            return;
        }

        // always resume with a specifier
        if (look_ahead.is_specifier()) {
            in_error_recovery = false;
            return;
        }

        // check for initial tokens of declarations
        switch (current.type) {
            case Token_type::int_:
                in_error_recovery = false;
                return;
            case Token_type::Close_brace:
                // might be a special case because you could get to the file scope here
                in_error_recovery = false;
                return;
            default:;
        }

        // token was not safe, continue looking
        scan();
    }

    // if we reach end of file we can just leave error recovery mode
    in_error_recovery = false;
}

/**
 * This is the wrapper routine for the actual declaration parsing function. This wrapper handles recovery from error
 * mode after a catastrophic error was encountered by resynchronizing the incoming token stream to a safe reentry point.
 * The parsing routine indicates a catastrophic error by returning an ErrorDecl. In this case we try to recover and
 * return a pointer to an ErrorDecl node ourselves.
 * @return
 */
ast::Decl* Parser::parse_declaration() {
    // if we are already in error recovery mode -> synchronize
    if (in_error_recovery) {
        synchronize_declaration();
        return arena->allocate<ast::Error_decl>(Source_location());
    }

    // call actual parsing function
    const auto decl_ptr = parse_declaration_inner();

    // check if catastrophic error was encountered
    if (decl_ptr->kind == ast::Decl::Kind::Error) {
        synchronize_declaration();
        return arena->allocate<ast::Error_decl>(Source_location());
    }

    return decl_ptr;
}

/**
 * Function to parse a declaration with the following syntax in EBNF:
 * <declaration> ::= <variable-declaration> | <function-declaration>
 * <variable-declaration> ::= { <specifier> }+ <identifier> [ "=" <exp> ] ";"
 * <function-declaration> ::= { <specifier> }+ <identifier> "(" <param-list> ")" ( <block> | ";" )
 * This function is purely syntactic: it builds the declaration node with its raw (un-mangled) name and, for
 * variables, its raw initializer expression. All symbol table interaction, redeclaration/linkage checks and name
 * mangling are performed later by the Semantic_analyzer.
 * @return unique_ptr to a declaration node
 */
ast::Decl* Parser::parse_declaration_inner() {

    // <declaration> ::= <variable-declaration> | <function-declaration>
    // <variable-declaration> ::= { <specifier> }+ <identifier> [ "=" <exp> ] ";"
    // <function-declaration> ::= { <specifier> }+ <identifier> "(" <param-list> ")" ( <block> | ";" )

    Source_location loc;

    // there must be at minimum one type specifier, either 'int' or 'long' (or both, combined)
    bool seen_int = false, seen_long = false;
    auto sc = ast::Decl::Storage_class::None;
    while (look_ahead.is_specifier()) {
        switch (la_type) {
            // data types
            case Token_type::int_: {
                if (seen_int) diag.report_issue(Severity::Error, look_ahead, Error_kind::Duplicate_typename, ", was already declared 'int'");
                seen_int = true;
                scan();
                break;
            }
            case Token_type::long_: {
                if (seen_long) diag.report_issue(Severity::Error, look_ahead, Error_kind::Duplicate_typename, ", was already declared 'long'");
                seen_long = true;
                scan();
                break;
            }

            // storage classifier
            case Token_type::static_: {
                if (sc == ast::Decl::Storage_class::None) {
                    sc = ast::Decl::Storage_class::Static;
                } else {
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Conflicting_storage_class, "");
                }
                scan();
                break;
            }

            case Token_type::extern_: {
                if (sc == ast::Decl::Storage_class::None) {
                    sc = ast::Decl::Storage_class::Extern;
                } else {
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Conflicting_storage_class, "");
                }
                scan();
                break;
            }

            default:
                diag.report_issue(Severity::Error, look_ahead, Error_kind::Unknown, " storage class specifier");
        }
    }

    // all specifier have been read, check if a data type ('int' and/or 'long') is present
    if (not seen_int and not seen_long) {
        // TODO: this might better be handled as a catastrophic error
        diag.report_issue(Severity::Error, look_ahead, Error_kind::Typeless_declaration);
    }
    const auto decl_type = seen_long ? type_pool->type_long : type_pool->type_int;

    // identifier must be next
    std::string name;
    if (la_type == Token_type::Identifier) {
        scan();
        name = current.val;
        loc = current.location;
    } else {
        if (lexer.peek(0).type == Token_type::Identifier) {
            diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "before identifier");
            scan(); scan();
        } else {
            report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_identifier, "after specifier in declaration");
            return arena->allocate<ast::Error_decl>(loc);
        }
    }

    // intern string
    const auto name_view = string_table->intern(name);


    // <variable-declaration> ::= { <specifier> }+ <identifier> [ "=" <exp> ] ";"
    // <function-declaration> ::= { <specifier> }+ <identifier> "(" <param-list> ")" ( <block> | ";" )

    // function declaration
    if (la_type == Token_type::Open_parenthesis) {
        scan();

        // parse parameter list
        std::vector<ast::Var_decl*> param_list = parse_param_list();
        if (la_type != Token_type::Close_parenthesis) {
            // just a stray token?
            if (lexer.peek(0).type == Token_type::Close_parenthesis) {
                diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in function parameter list");
                scan(); scan();
            } else {
                report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_closing_parenthesis, "after parameter list in function declaration");
                return arena->allocate<ast::Error_decl>(loc);
            }
        } else scan();

        // copy params into arena
        auto** params = arena->allocate_array<ast::Var_decl*>(param_list.size());
        std::ranges::copy(param_list, params);

        // construct function declaration node
        auto* func_decl = arena->allocate<ast::Func_decl>(name_view,sc, params, param_list.size(), nullptr, loc);
        func_decl->loc = loc;

        // build the function's type from the return type and each parameter's already-resolved type
        std::vector<std::shared_ptr<Type>> param_types;
        param_types.reserve(param_list.size());
        for (const auto* param: param_list) {
            param_types.push_back(param->type == type_pool->type_long.get() ? type_pool->type_long : type_pool->type_int);
        }
        func_decl->type = type_pool->get_function(decl_type, param_types).get();

        // declaration, no body
        if (la_type == Token_type::Semicolon) {
            scan(); // ';'
            return func_decl;

        //definition, body is present, if and only if we encounter a open brace
        } else if (la_type == Token_type::Open_brace) {
            auto body = parse_block();
            func_decl->body = body;
            func_decl->loc = loc;
            return func_decl;

        // no semicolon (declaration) and no open brace (definition)
        } else {
            report_syntax_error(Severity::Error, look_ahead, Error_kind::Invalid_function_declaration);
        }


    // variable
    } else if (la_type == Token_type::Semicolon or la_type == Token_type::Assign) {
        // prepare return
        auto* var_decl_ptr = arena->allocate<ast::Var_decl>(name_view, sc, nullptr, loc);
        var_decl_ptr->type = decl_type.get();

        const bool has_init = la_type == Token_type::Assign;
        scan();

        // if present, parse init expression
        if (has_init) {
            auto expr = parse_expression(0);
            // check for error in expression parsing
            if (expr->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_decl>(loc);
            if (la_type != Token_type::Semicolon) {
                // check for stray token
                if (lexer.peek(0).type == Token_type::Semicolon) {
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in variable initialization");
                    scan(); scan();
                } else {
                    report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_semicolon,  "after variable initialization");
                    return arena->allocate<ast::Error_decl>(loc);
                }
            } else scan();
            var_decl_ptr->init = expr;
        }

        var_decl_ptr->loc = loc;
        return var_decl_ptr;

    } else {
        report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_declaration, "");
    }

    auto* func_decl = arena->allocate<ast::Func_decl>(name_view,sc, nullptr, 0, nullptr, loc);
    return func_decl;
}
