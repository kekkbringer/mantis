//
// Created by dominik on 7/31/25.
//

#include "parser.hpp"

/**
* Function to parse an argument list with the following syntax in EBNF:
* <arg-list> ::= <exp> { "," <exp> }
* @return vector of arguments
*/
std::vector<ast::Expr*> Parser::parse_argument_list() {
    std::vector<ast::Expr*> args;
    args.emplace_back(parse_expression(0));
    while (la_type == Token_type::Comma) {
        scan();
        args.emplace_back(parse_expression(0));
    }
    return args;
}

/**
* Function to parse a factor with the following syntax in EBNF:
* <factor> ::= <int> | <unop> <factor> | "(" <exp> ")" | <identifier>
*            | <identifier> "(" [ <arg-list> ] ")"
* <arg-list> ::= <exp> { "," <exp> }
* <exp> ::= <factor> | <exp> <binop> <exp>
* <unop> ::= "-" | "~" | "!"
* This is purely syntactic: variable/function name resolution, mangling, argument-count checks and lvalue checks
* for increment/decrement are all performed later by the Semantic_analyzer.
* @return unique_ptr to a statement node
*/
ast::Expr* Parser::parse_factor() {
    ast::Expr* factor = nullptr;

    const auto loc = current.location;

    // check if prefix is present
    Token_type prefix = Token_type::None;
    if (la_type == Token_type::Increment) { prefix = Token_type::Increment; scan(); }
    else if (la_type == Token_type::Decrement) { prefix = Token_type::Decrement; scan(); }

    // integer constant
    if (la_type == Token_type::Int_constant) {
        scan();
        factor = arena->allocate<ast::Constant>(std::stoi(current.val), ast::Constant::Const_kind::Int, loc);


    // identifier
    } else if (la_type == Token_type::Identifier) {
        scan();
        const std::string name = current.val;
        const auto name_view = string_table->intern(name);


        // function call
        if (la_type == Token_type::Open_parenthesis) {
            scan(); // '(' token

            // argument list empty
            if (la_type == Token_type::Close_parenthesis) {
                scan();
                factor = arena->allocate<ast::Function_call>(name_view, nullptr, 0, loc);
            // non-empty argument list
            } else {
                auto arglist = parse_argument_list();
                if (la_type != Token_type::Close_parenthesis) {
                    report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_closing_parenthesis, "at end of argument list in function call");
                    return arena->allocate<ast::Error_expr>(loc);
                } else scan();

                // copy args into arena and construct function call node
                ast::Expr** args = arena->allocate_array<ast::Expr*>(arglist.size());
                std::ranges::copy(arglist, args);
                factor = arena->allocate<ast::Function_call>(name_view, args, arglist.size(), loc);
            }


        // variable
        } else {
            factor = arena->allocate<ast::Variable>(name_view, loc);
        } // end of variable section

    // unary operator
    } else if (look_ahead.is_unary()) {
        scan();
        switch (current.type) {
            case Token_type::Minus:
                factor = arena->allocate<ast::Unary>(ast::Unary_operator::Negate, parse_factor(), loc); break;
            case Token_type::Complement:
                factor = arena->allocate<ast::Unary>(ast::Unary_operator::Complement, parse_factor(), loc); break;
            case Token_type::Not:
                factor = arena->allocate<ast::Unary>(ast::Unary_operator::Not, parse_factor(), loc); break;
            default:
                diag.report_issue(Severity::Error, current, Error_kind::Unknown, " unary operator");
        }

    // expression in parentheses
    } else if (la_type == Token_type::Open_parenthesis) {
        scan();
        factor = parse_expression(0);
        if (la_type != Token_type::Close_parenthesis) {
            report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_closing_parenthesis, "after expression");
            return arena->allocate<ast::Error_expr>(loc);
        } else scan();

    // error
    } else {
        report_syntax_error(Severity::Error, look_ahead, Error_kind::Invalid_expression, "");
        return arena->allocate<ast::Error_expr>(loc);
        // TODO: apparently this is unreachable?
        scan(); // go to next token, otherwise an infinite loop is possible if no beginning matches with an expression
        // check if end of file was reached
        if (current.type == Token_type::EOF_) {
            diag.report_issue(Severity::Error, current, Error_kind::Reached_eof, "in expression");
        }
    }

    // check for suffixes
    // increment
    if (match(Token_type::Increment)) {
        factor = arena->allocate<ast::Inc_dec>(factor, true, false, loc);
    }
    // decrement
    else if (match(Token_type::Decrement)) {
        factor = arena->allocate<ast::Inc_dec>(factor, false, false, loc);
    }

    // apply prefix (if present) before return
    switch (prefix) {
        case Token_type::Increment: factor = arena->allocate<ast::Inc_dec>(factor, true, true, loc); break;
        case Token_type::Decrement: factor = arena->allocate<ast::Inc_dec>(factor, false, true, loc); break;
        default: break;
    }

    if (factor == nullptr) scan();
    return factor;
}
