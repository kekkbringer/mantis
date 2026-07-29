//
// Created by dominik on 7/7/25.
//

#include "parser.hpp"

/**
 * Function to parse a parameter list with the following syntax in EBNF:
 * <param-list> ::= "" | "void" | "int" <identifier> { "," "int" <identifier> }
 * @return std::vector of parameter declarations (raw, unresolved names)
 */
std::vector<ast::Var_decl*> Parser::parse_param_list() {
    std::vector<ast::Var_decl*> param_list;

    // only void
    if (la_type == Token_type::void_) { scan(); return param_list; }

    // list
    if (la_type == Token_type::int_) {
        scan();
        expect(Token_type::Identifier, Error_kind::Missing_identifier, "after 'int' in parameter list");

        const auto name = current.val;
        const auto name_view = string_table->intern(name);
        auto var_decl_ptr = arena->allocate<ast::Var_decl>(name_view, ast::Decl::Storage_class::None, nullptr, current.location);

        param_list.push_back(var_decl_ptr);

        // { "," "int" <identifier> }
        while (la_type == Token_type::Comma) {
            scan();
            expect(Token_type::int_, Error_kind::Missing_keyword, "int", "after ',' in parameter list");
            expect(Token_type::Identifier, Error_kind::Missing_identifier, "after 'int' in parameter list");

            auto name2 = current.val;
            auto name2_view = string_table->intern(name2);
            auto var_decl_ptr2 = arena->allocate<ast::Var_decl>(name2_view, ast::Decl::Storage_class::None, nullptr, current.location);

            param_list.push_back(var_decl_ptr2);
        }


    // error
    } else {
        // empty parameter list is now legal in mantis
        //error("unexpected token in parameter list");
    }

    return param_list;
}
