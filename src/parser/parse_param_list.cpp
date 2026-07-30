//
// Created by dominik on 7/7/25.
//

#include "parser.hpp"

/**
 * Function to parse a single parameter with the following syntax in EBNF:
 * <param> ::= <int-type-specifier> <identifier>
 * <int-type-specifier> ::= "int" | "long" | "long" "int" | "int" "long"
 * @return pointer to the parsed parameter declaration (raw, unresolved name)
 */
ast::Var_decl* Parser::parse_parameter() {
    // <int-type-specifier> ::= "int" | "long" | "long" "int" | "int" "long"
    bool seen_int = false, seen_long = false;
    while (la_type == Token_type::int_ || la_type == Token_type::long_) {
        if (la_type == Token_type::int_) {
            if (seen_int) diag.report_issue(Severity::Error, look_ahead, Error_kind::Duplicate_typename, ", was already declared 'int'");
            seen_int = true;
        } else {
            if (seen_long) diag.report_issue(Severity::Error, look_ahead, Error_kind::Duplicate_typename, ", was already declared 'long'");
            seen_long = true;
        }
        scan();
    }
    if (not seen_int and not seen_long) {
        diag.report_issue(Severity::Error, look_ahead, Error_kind::Typeless_declaration);
    }
    const auto type = seen_long ? type_pool->type_long : type_pool->type_int;

    expect(Token_type::Identifier, Error_kind::Missing_identifier, "in parameter list");

    const auto name = current.val;
    const auto name_view = string_table->intern(name);
    auto* var_decl_ptr = arena->allocate<ast::Var_decl>(name_view, ast::Decl::Storage_class::None, nullptr, current.location);
    var_decl_ptr->type = type.get();

    return var_decl_ptr;
}

/**
 * Function to parse a parameter list with the following syntax in EBNF:
 * <param-list> ::= "" | "void" | <param> { "," <param> }
 * @return std::vector of parameter declarations (raw, unresolved names)
 */
std::vector<ast::Var_decl*> Parser::parse_param_list() {
    std::vector<ast::Var_decl*> param_list;

    // only void
    if (la_type == Token_type::void_) { scan(); return param_list; }

    // list
    if (la_type == Token_type::int_ || la_type == Token_type::long_) {
        param_list.push_back(parse_parameter());

        // { "," <param> }
        while (la_type == Token_type::Comma) {
            scan();
            param_list.push_back(parse_parameter());
        }

    // error
    } else {
        // empty parameter list is now legal in mantis
        //error("unexpected token in parameter list");
    }

    return param_list;
}
