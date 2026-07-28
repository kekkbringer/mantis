//
// Created by dominik on 7/28/26.
//

#include "semantic_analyzer.hpp"
#include "util.hpp"

/**
 * Analyzes an expression: resolves variable/function references against the current scope (mangling variable
 * names in place), checks function-call argument counts, checks lvalue-ness of assignment/increment/decrement
 * targets, and recurses into all sub-expressions.
 */
void Semantic_analyzer::analyze_expression(ast::Expr* expr) {
    switch (expr->kind) {
        case ast::Expr::Kind::Error: break;

        case ast::Expr::Kind::Constant: break;

        case ast::Expr::Kind::Variable: {
            const auto var = cast<ast::Variable>(expr);

            const auto symbol = current_scope->lookup(var->name);
            if (symbol == nullptr) {
                std::string msg = "with name " + std::string(var->name);
                diag.report_issue(Severity::Error, var->loc, Error_kind::Undeclared_symbol, msg);
            } else {
                if (symbol->kind != Symbol::Kind::Var) {
                    diag.report_issue(Severity::Error, var->loc, Error_kind::Func_used_as_var, "");
                    diag.report_issue(Severity::Note, get_location(symbol), Error_kind::First_defined_here, "");
                } else {
                    var->name = symbol->unique_name;
                }
            }
            break;
        }

        case ast::Expr::Kind::Unary: {
            const auto un = cast<ast::Unary>(expr);
            analyze_expression(un->operand);
            break;
        }

        case ast::Expr::Kind::Binary: {
            const auto bin = cast<ast::Binary>(expr);
            analyze_expression(bin->lhs);
            analyze_expression(bin->rhs);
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
            break;
        }

        case ast::Expr::Kind::Conditional: {
            const auto cond = cast<ast::Conditional>(expr);
            analyze_expression(cond->cond);
            analyze_expression(cond->then);
            analyze_expression(cond->else_);
            break;
        }

        case ast::Expr::Kind::Function_call: {
            const auto call = cast<ast::Function_call>(expr);

            const auto symbol = current_scope->lookup(call->name);
            if (symbol == nullptr) {
                std::string msg = "with name " + std::string(call->name);
                diag.report_issue(Severity::Error, call->loc, Error_kind::Undeclared_function, msg);
            } else {
                if (symbol->kind != Symbol::Kind::Func) {
                    std::string msg = "with name " + std::string(call->name);
                    diag.report_issue(Severity::Error, call->loc, Error_kind::Undeclared_function, msg);
                } else if (call->n_args != symbol->type->params.size()) {
                    std::string msg = "got " + std::to_string(call->n_args) + " but expected " + std::to_string(symbol->type->params.size());
                    diag.report_issue(Severity::Error, call->loc, Error_kind::Wrong_number_of_arguments, msg);
                    msg = "with name " + std::string(call->name);
                    diag.report_issue(Severity::Note, get_location(symbol), Error_kind::First_defined_here, msg);
                }
            }

            // TODO: each argument will actually have to be type checked once more types exist
            for (const auto arg: call->arguments()) analyze_expression(arg);
            break;
        }

        case ast::Expr::Kind::Inc_dec: {
            const auto id_expr = cast<ast::Inc_dec>(expr);
            if (not id_expr->operand->is_lvalue()) {
                const char* where = id_expr->is_prefix ? " after prefix" : (id_expr->is_increment ? " in increment" : " in decrement");
                diag.report_issue(Severity::Error, id_expr->loc, Error_kind::Invalid_lvalue, where);
            }
            analyze_expression(id_expr->operand);
            break;
        }
    }
}
