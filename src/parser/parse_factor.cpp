//
// Created by dominik on 7/31/25.
//

#include <limits>
#include <stdexcept>

#include "parser.hpp"

/**
 * Determines value and type of an already consumed integer literal token. The lexer hands over the digits in the
 * token's value and records a trailing 'l'/'L' in the token type, so the C typing rules can be applied here
 * (C17 6.4.4.1): a suffixed literal is a 'long', an unsuffixed one is an 'int' if its value fits into an 'int' and a
 * 'long' otherwise. That is why e.g. '2147483648' is a 'long' even without a suffix, and why the type of a literal
 * cannot be decided by the lexer alone -- it depends on the value, not just on the spelling.
 * mantis has no 'long long' (yet), so a literal that does not even fit into 64 bits has no valid type and is reported.
 * @param token integer literal token, must already have been consumed
 * @return value of the literal together with the type it gets
 */
Parser::Integer_constant Parser::parse_integer_constant(const Token& token) {
    int64_t value = 0;

    // the lexer only ever puts digits into the token value, so the sole conversion failure left to handle is a
    // literal that overflows 64 bits; std::stoll signals that by throwing
    try {
        value = std::stoll(token.val);
    } catch (const std::out_of_range&) {
        diag.report_issue(Severity::Error, token, Error_kind::Constant_too_large, "");
        // keep parsing with a saturated value: the error above already fails the compilation, and a well-formed
        // AST node lets the parser continue and report further, independent errors in the same run
        value = std::numeric_limits<int64_t>::max();
    }

    // an 'l'/'L' suffix forces 'long', otherwise the value range decides
    const bool fits_in_int = value >= std::numeric_limits<int32_t>::min()
                         and value <= std::numeric_limits<int32_t>::max();
    const auto kind = (token.type == Token_type::Long_constant or not fits_in_int)
                    ? ast::Constant::Const_kind::Long
                    : ast::Constant::Const_kind::Int;

    return {value, kind};
}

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

    // integer constant, either unsuffixed or with an 'l'/'L' suffix
    if (la_type == Token_type::Int_constant or la_type == Token_type::Long_constant) {
        scan();
        const auto [value, const_kind] = parse_integer_constant(current);
        factor = arena->allocate<ast::Constant>(value, const_kind, loc);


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
