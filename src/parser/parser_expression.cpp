//
// Created by dominik on 7/7/25.
//

#include "parser.hpp"
#include "tac_binary_operator.hpp"

/**
 * Return the precedence of the operator given as a string
 */
int binop_prec(const Token_type& tt) {
    switch (tt) {
        // * / %
        case Token_type::Times: case Token_type::Slash: case Token_type::Remainder: return 50;
        // + -
        case Token_type::Plus: case Token_type::Minus: return 45;
        // << >>
        case Token_type::Shift_left: case Token_type::Shift_right: return 40;
        // < > <= >=
        case Token_type::Less: case Token_type::Greater: case Token_type::Less_equal: case Token_type::Greater_equal: return 35;
        // == !=
        case Token_type::Equal: case Token_type::Not_equal: return 30;
        // &
        case Token_type::Bit_and: return 25;
        // ^
        case Token_type::Bit_xor: return 20;
        // |
        case Token_type::Bit_or: return 15;
        // &&
        case Token_type::And: return 10;
        // ||
        case Token_type::Or: return 5;
        // ?
        case Token_type::Question_mark: return 3;
        // = and compound binary operations
        case Token_type::Assign:
        case Token_type::Compound_add: case Token_type::Compound_subtract:
        case Token_type::Compound_multiply: case Token_type::Compound_divide: case Token_type::Compound_remainder:
        case Token_type::Compound_and: case Token_type::Compound_or: case Token_type::Compound_xor:
        case Token_type::Compound_shiftl: case Token_type::Compound_shiftr: return 2;
        default: return -100;
    }
}

/**
* Function to parse an expression with the following syntax in EBNF:
* <exp> ::= <factor> | <exp> <binop> <exp> | <exp> "?" <exp> ":" <exp>
* <factor> ::= <int> | <unop> <factor> | "(" <exp> ")" | <exp>
* <binop> ::= "-" | "+" | "*" | "/" | "%"
* This is purely syntactic: lvalue-ness of assignment/compound-assignment targets is checked later by the
* Semantic_analyzer, once the full expression tree exists.
* @param min_prec minimum precedence of the next operator required for nesting
* @return unique_ptr to an expression node
*/
ast::Expr* Parser::parse_expression(const int min_prec) {
    // left associativity
    auto lhs = parse_factor();
    // check for catastrophic error from parse_factor
    if (lhs->kind == ast::Expr::Kind::Error) return lhs;

    // binary operator
    while (look_ahead.is_binary() and binop_prec(la_type) >= min_prec) {
        // save operator type and advance token stream
        const auto op_token = look_ahead;
        const auto& op = op_token.type;

        // assign is right associative
        if (op == Token_type::Assign) {
            scan();

            auto rhs = parse_expression(binop_prec(current.type));
            // check for catastrophic error from parse_factor
            if (rhs->kind == ast::Expr::Kind::Error) return rhs;
            lhs = arena->allocate<ast::Assignment>(lhs, rhs, lhs->loc);

        // conditional expression ? :
        } else if (op == Token_type::Question_mark) {
            scan();
            auto mhs = parse_expression(0);
            // check for catastrophic error from parse_factor
            if (mhs->kind == ast::Expr::Kind::Error) return mhs;
            scan(); // ':' token
            auto rhs = parse_expression(binop_prec(Token_type::Question_mark));
            // check for catastrophic error from parse_factor
            if (rhs->kind == ast::Expr::Kind::Error) return rhs;
            lhs = arena->allocate<ast::Conditional>(lhs, mhs, rhs, lhs->loc);

        // compound and true binary
        } else {
            // compound operator like '+=' or '<<='?
            if (op_token.is_compound()) {
                scan();

                // parse rhs of binary expression (right associative)
                auto rhs = parse_expression(binop_prec(current.type));
                // check for catastrophic error from parse_factor
                if (rhs->kind == ast::Expr::Kind::Error) return rhs;

                // first, make operational expression
                ast::Binary_operator ast_op;
                switch (op) {
                    case Token_type::Compound_add:       ast_op = ast::Binary_operator::Add;         break;
                    case Token_type::Compound_subtract:  ast_op = ast::Binary_operator::Subtract;    break;
                    case Token_type::Compound_multiply:  ast_op = ast::Binary_operator::Multiply;    break;
                    case Token_type::Compound_divide:    ast_op = ast::Binary_operator::Divide;      break;
                    case Token_type::Compound_remainder: ast_op = ast::Binary_operator::Remainder;   break;
                    case Token_type::Compound_and:       ast_op = ast::Binary_operator::Bit_and;     break;
                    case Token_type::Compound_or:        ast_op = ast::Binary_operator::Bit_or;      break;
                    case Token_type::Compound_xor:       ast_op = ast::Binary_operator::Bit_xor;     break;
                    case Token_type::Compound_shiftl:    ast_op = ast::Binary_operator::Shift_left;  break;
                    case Token_type::Compound_shiftr:    ast_op = ast::Binary_operator::Shift_right; break;
                    default:
                        diag.report_issue(Severity::Error, current, Error_kind::Unknown, "binary compound operator");
                }
                // 'lhs' is duplicated here to serve as the read side of the desugared 'lhs = lhs op rhs'.
                // For a Variable this must be a fresh node (not 'lhs' itself), since the Semantic_analyzer
                // mutates a Variable's name in place when resolving it, and 'lhs' is visited separately as the
                // Assignment's own lhs. When 'lhs' isn't a Variable, it isn't a valid lvalue anyway (the
                // Semantic_analyzer reports this via is_lvalue() on the Assignment's lhs); an Error_expr stands
                // in as a harmless placeholder instead of reusing/duplicating an arbitrary subexpression.
                ast::Expr* var_copy;
                if (lhs->kind == ast::Expr::Kind::Variable) {
                    const auto vdecl = cast<ast::Variable const>(lhs);
                    var_copy = arena->allocate<ast::Variable>(vdecl->name, vdecl->loc);
                } else {
                    var_copy = arena->allocate<ast::Error_expr>(lhs->loc);
                }
                rhs = arena->allocate<ast::Binary>(ast_op, var_copy, rhs, lhs->loc);
                lhs = arena->allocate<ast::Assignment>(lhs, rhs, lhs->loc);

            // normal binary operation (non-compound, non-assignment)
            } else {
                scan(); // operator
                // parse rhs of binary expression (left associative, hence prec+1)
                auto rhs = parse_expression(binop_prec(current.type) + 1);
                // check for catastrophic error from parse_factor
                if (rhs->kind == ast::Expr::Kind::Error) return rhs;

                ast::Binary_operator ast_op;
                switch (op) {
                    case Token_type::Plus:          ast_op = ast::Binary_operator::Add;              break;
                    case Token_type::Minus:         ast_op = ast::Binary_operator::Subtract;         break;
                    case Token_type::Times:         ast_op = ast::Binary_operator::Multiply;         break;
                    case Token_type::Slash:         ast_op = ast::Binary_operator::Divide;           break;
                    case Token_type::Remainder:     ast_op = ast::Binary_operator::Remainder;        break;
                    case Token_type::Bit_and:       ast_op = ast::Binary_operator::Bit_and;          break;
                    case Token_type::Bit_or:        ast_op = ast::Binary_operator::Bit_or;           break;
                    case Token_type::Bit_xor:       ast_op = ast::Binary_operator::Bit_xor;          break;
                    case Token_type::Shift_left:    ast_op = ast::Binary_operator::Shift_left;       break;
                    case Token_type::Shift_right:   ast_op = ast::Binary_operator::Shift_right;      break;
                    case Token_type::And:           ast_op = ast::Binary_operator::And;              break;
                    case Token_type::Or:            ast_op = ast::Binary_operator::Or;               break;
                    case Token_type::Equal:         ast_op = ast::Binary_operator::Equal;            break;
                    case Token_type::Not_equal:     ast_op = ast::Binary_operator::Not_equal;        break;
                    case Token_type::Less:          ast_op = ast::Binary_operator::Less_than;        break;
                    case Token_type::Less_equal:    ast_op = ast::Binary_operator::Less_or_equal;    break;
                    case Token_type::Greater:       ast_op = ast::Binary_operator::Greater_than;     break;
                    case Token_type::Greater_equal: ast_op = ast::Binary_operator::Greater_or_equal; break;
                    case Token_type::Assign:        ast_op = ast::Binary_operator::Assign;           break;
                    default:
                        diag.report_issue(Severity::Error, current, Error_kind::Unknown, "binary operator");
                }

                // put lhs and rhs together
                lhs = arena->allocate<ast::Binary>(ast_op, lhs, rhs, lhs->loc);
            }
        }
    }

    // return final expression that may be nested
    return lhs;
}
