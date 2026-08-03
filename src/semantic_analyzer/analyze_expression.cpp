//
// Created by dominik on 7/28/26.
//

#include "semantic_analyzer.hpp"
#include "util.hpp"

Type* Semantic_analyzer::get_common_type(Type* a, Type* b) {
    if (a == b) return a;
    return type_pool->type_long.get();
}

ast::Expr* Semantic_analyzer::convert_to(ast::Expr* e, Type* t) {
    if (e->type == t) return e;
    const auto cast_expr = arena->allocate<ast::Cast>(t, e, e->loc);
    cast_expr->type = t;
    return cast_expr;
}

/**
 * Analyzes an expression: resolves variable/function references against the current scope (mangling variable
 * names in place), checks function-call argument counts, checks lvalue-ness of assignment/increment/decrement
 * targets, and recurses into all sub-expressions.
 */
void Semantic_analyzer::analyze_expression(ast::Expr* expr) {
    switch (expr->kind) {
        case ast::Expr::Kind::Error: break;

        case ast::Expr::Kind::Constant: {
            const auto con = cast<ast::Constant>(expr);
            con->type = (con->const_kind == ast::Constant::Const_kind::Long ? type_pool->type_long : type_pool->type_int).get();
            break;
        }

        case ast::Expr::Kind::Variable: {
            const auto var = cast<ast::Variable>(expr);

            const auto symbol = current_scope->lookup(var->name);
            if (symbol == nullptr) {
                std::string msg = "with name " + std::string(var->name);
                diag.report_issue(Severity::Error, var->loc, Error_kind::Undeclared_symbol, msg);
            } else {
                if (symbol->type->kind == Type_kind::Function) {
                    diag.report_issue(Severity::Error, var->loc, Error_kind::Func_used_as_var, "");
                    diag.report_issue(Severity::Note, get_location(symbol), Error_kind::First_defined_here, "");
                } else {
                    var->name = symbol->unique_name;
                    var->type = symbol->type.get();
                }
            }
            break;
        }

        case ast::Expr::Kind::Unary: {
            const auto un = cast<ast::Unary>(expr);
            analyze_expression(un->operand);
            // '!' yields a 0/1 result and is always 'int'; '-' and '~' preserve their operand's type
            un->type = (un->op == ast::Unary_operator::Not) ? type_pool->type_int.get() : un->operand->type;
            break;
        }

        case ast::Expr::Kind::Binary: {
            const auto bin = cast<ast::Binary>(expr);
            analyze_expression(bin->lhs);
            analyze_expression(bin->rhs);

            // '&&'/'||' don't undergo the usual arithmetic conversions: each operand is just tested against zero
            if (bin->op == ast::Binary_operator::And or bin->op == ast::Binary_operator::Or) {
                bin->type = type_pool->type_int.get();
                break;
            }

            const auto common_type = get_common_type(bin->lhs->type, bin->rhs->type);
            bin->lhs = convert_to(bin->lhs, common_type);
            bin->rhs = convert_to(bin->rhs, common_type);

            switch (bin->op) {
                case ast::Binary_operator::Add:
                case ast::Binary_operator::Subtract:
                case ast::Binary_operator::Multiply:
                case ast::Binary_operator::Divide:
                case ast::Binary_operator::Remainder:
                    bin->type = common_type;
                    break;
                default:
                    bin->type = type_pool->type_int.get();
                    break;
            }
            break;
        }

        case ast::Expr::Kind::Assignment: {
            const auto ass = cast<ast::Assignment>(expr);
            // Assignment nodes don't carry a meaningful loc of their own (parser builds them with a default
            // Source_location), so point at the lhs sub-expression instead, which does have a real location.
            if (not ass->lhs->is_lvalue())
                diag.report_issue(Severity::Error, ass->lhs->loc, Error_kind::Invalid_lvalue, "in assignment");
            analyze_expression(ass->lhs);
            analyze_expression(ass->rhs);

            ass->rhs = convert_to(ass->rhs, ass->lhs->type);
            ass->type = ass->lhs->type;
            break;
        }

        case ast::Expr::Kind::Conditional: {
            const auto cond = cast<ast::Conditional>(expr);
            analyze_expression(cond->cond);
            analyze_expression(cond->then);
            analyze_expression(cond->else_);

            // the condition itself is just tested against zero; 'then'/'else' undergo the usual arithmetic
            // conversions against each other, same as a Binary expression's operands
            const auto common_type = get_common_type(cond->then->type, cond->else_->type);
            cond->then = convert_to(cond->then, common_type);
            cond->else_ = convert_to(cond->else_, common_type);
            cond->type = common_type;
            break;
        }

        case ast::Expr::Kind::Function_call: {
            const auto call = cast<ast::Function_call>(expr);

            const auto symbol = current_scope->lookup(call->name);
            bool valid_call = false;
            if (symbol == nullptr) {
                std::string msg = "with name " + std::string(call->name);
                diag.report_issue(Severity::Error, call->loc, Error_kind::Undeclared_function, msg);
            } else if (symbol->type->kind != Type_kind::Function) {
                std::string msg = "with name " + std::string(call->name);
                diag.report_issue(Severity::Error, call->loc, Error_kind::Undeclared_function, msg);
            } else if (call->n_args != symbol->type->params.size()) {
                std::string msg = "got " + std::to_string(call->n_args) + " but expected " + std::to_string(symbol->type->params.size());
                diag.report_issue(Severity::Error, call->loc, Error_kind::Wrong_number_of_arguments, msg);
                msg = "with name " + std::string(call->name);
                diag.report_issue(Severity::Note, get_location(symbol), Error_kind::First_defined_here, msg);
            } else {
                valid_call = true;
            }

            for (size_t i = 0; i < call->n_args; i++) {
                analyze_expression(call->args[i]);
                if (valid_call) call->args[i] = convert_to(call->args[i], symbol->type->params[i].get());
            }

            call->type = valid_call ? symbol->type->return_type.get() : nullptr;
            break;
        }

        case ast::Expr::Kind::Inc_dec: {
            const auto id_expr = cast<ast::Inc_dec>(expr);
            if (not id_expr->operand->is_lvalue()) {
                const char* where = id_expr->is_prefix ? " after prefix" : (id_expr->is_increment ? " in increment" : " in decrement");
                diag.report_issue(Severity::Error, id_expr->loc, Error_kind::Invalid_lvalue, where);
            }
            analyze_expression(id_expr->operand);
            // increment/decrement preserves its operand's type, same as unary '-'/'~'
            id_expr->type = id_expr->operand->type;
            break;
        }

        case ast::Expr::Kind::Cast: {
            const auto cast_expr = cast<ast::Cast>(expr);
            analyze_expression(cast_expr->expression);
            cast_expr->type = cast_expr->target_type;
            break;
        }
    }
}
