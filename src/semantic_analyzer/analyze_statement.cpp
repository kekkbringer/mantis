//
// Created by dominik on 7/28/26.
//

#include <ranges>

#include "semantic_analyzer.hpp"
#include "util.hpp"

/**
 * Analyzes a for-loop initialization clause: either a variable declaration or an expression (or nothing).
 */
void Semantic_analyzer::analyze_for_init(ast::For_init& init) {
    switch (init.kind) {
        case ast::For_init::Kind::None: break;
        case ast::For_init::Kind::Decl: analyze_declaration(init.var_decl); break;
        case ast::For_init::Kind::Expr: if (init.expr != nullptr) analyze_expression(init.expr); break;
    }
}

/**
 * Analyzes a statement: resolves labels/goto targets, tags loops and switch statements for break/continue/case
 * resolution, validates break/continue/case/default placement, and recurses into nested statements/expressions.
 */
void Semantic_analyzer::analyze_statement(ast::Stmt* stmt) {
    switch (stmt->kind) {
        case ast::Stmt::Kind::Error: break;

        case ast::Stmt::Kind::Null: break;

        case ast::Stmt::Kind::Return: {
            const auto ret_stmt = cast<ast::Return>(stmt);
            analyze_expression(ret_stmt->expr);
            ret_stmt->expr = convert_to(ret_stmt->expr, current_return_type);
            break;
        }

        case ast::Stmt::Kind::Expr: {
            const auto expr_stmt = cast<ast::Expr_stmt>(stmt);
            analyze_expression(expr_stmt->expr);
            break;
        }

        case ast::Stmt::Kind::If: {
            const auto if_stmt = cast<ast::If>(stmt);
            analyze_expression(if_stmt->condition);
            analyze_statement(if_stmt->then);
            if (if_stmt->else_ != nullptr) analyze_statement(if_stmt->else_);
            break;
        }

        case ast::Stmt::Kind::Compound: {
            const auto compound_stmt = cast<ast::Compound>(stmt);
            analyze_block(compound_stmt->block, true);
            break;
        }

        case ast::Stmt::Kind::While: {
            const auto while_stmt = cast<ast::While>(stmt);
            analyze_expression(while_stmt->condition);

            const std::string tag = "while_" + std::to_string(mangle_counter++);
            control_stack.emplace_back(Control_target(Control_target::Kind::Loop, tag));
            analyze_statement(while_stmt->body);
            control_stack.pop_back();

            while_stmt->tag = string_table->intern(tag);
            break;
        }

        case ast::Stmt::Kind::Do_while: {
            const auto do_while_stmt = cast<ast::Do_while>(stmt);

            const std::string tag = "do_while_" + std::to_string(mangle_counter++);
            control_stack.emplace_back(Control_target(Control_target::Kind::Loop, tag));
            analyze_statement(do_while_stmt->body);
            control_stack.pop_back();

            analyze_expression(do_while_stmt->condition);

            do_while_stmt->tag = string_table->intern(tag);
            break;
        }

        case ast::Stmt::Kind::For: {
            const auto for_stmt = cast<ast::For>(stmt);

            // for loop header introduces a new scope, tag for loop and push to control target stack
            enter_new_scope();
            const std::string tag = "for_" + std::to_string(mangle_counter++);
            control_stack.emplace_back(Control_target(Control_target::Kind::Loop, tag));

            analyze_for_init(for_stmt->init);
            if (for_stmt->condition != nullptr) analyze_expression(for_stmt->condition);
            if (for_stmt->post != nullptr) analyze_expression(for_stmt->post);
            analyze_statement(for_stmt->body);

            // leave scope introduced by for loop header and pop it from the control target stack
            leave_scope();
            control_stack.pop_back();

            for_stmt->tag = string_table->intern(tag);
            break;
        }

        case ast::Stmt::Kind::Break: {
            const auto break_stmt = cast<ast::Break>(stmt);
            const std::string tag = (control_stack.empty() ? "" : control_stack.back().tag);
            if (tag.empty()) diag.report_issue(Severity::Error, break_stmt->loc, Error_kind::Break_outside_control_target);
            break_stmt->tag = string_table->intern(tag);
            break;
        }

        case ast::Stmt::Kind::Continue: {
            const auto continue_stmt = cast<ast::Continue>(stmt);
            std::string tag;
            for (const auto& it: std::ranges::reverse_view(control_stack)) {
                if (it.kind == Control_target::Kind::Loop) { tag = it.tag; break; }
            }
            if (tag.empty()) diag.report_issue(Severity::Error, continue_stmt->loc, Error_kind::Continue_outside_loop);
            continue_stmt->tag = string_table->intern(tag);
            break;
        }

        case ast::Stmt::Kind::Switch: {
            const auto switch_stmt = cast<ast::Switch>(stmt);
            analyze_expression(switch_stmt->expr);

            // tag switch and push to control target stack
            const std::string tag = "switch_" + std::to_string(mangle_counter++);
            control_stack.emplace_back(Control_target(Control_target::Kind::Switch, tag));

            // prepare new switch cases; the type of the controlling expression has to be remembered because every
            // case constant in the body is converted to it before the labels are compared for duplicates
            current_switch_cases.emplace_back();
            current_switch_has_default.emplace_back(false);
            current_switch_types.emplace_back(switch_stmt->expr->type);

            analyze_statement(switch_stmt->body);

            // transfer all cases to AST node
            const bool has_def = current_switch_has_default.back();
            const size_t n_case = current_switch_cases.back().size();
            int64_t* cases = arena->allocate_array<int64_t>(n_case);
            std::ranges::copy(current_switch_cases.back(), cases);

            current_switch_cases.pop_back();
            current_switch_has_default.pop_back();
            current_switch_types.pop_back();
            control_stack.pop_back();

            switch_stmt->has_default = has_def;
            switch_stmt->cases = cases;
            switch_stmt->n_cases = n_case;
            switch_stmt->tag = string_table->intern(tag);
            break;
        }

        case ast::Stmt::Kind::Switch_label: {
            const auto label_stmt = cast<ast::Switch_label>(stmt);

            // fetch tag of innermost switch
            std::string tag;
            for (const auto& it: std::ranges::reverse_view(control_stack)) {
                if (it.kind == Control_target::Kind::Switch) { tag = it.tag; break; }
            }

            if (label_stmt->is_default) {
                if (tag.empty()) diag.report_issue(Severity::Error, label_stmt->loc, Error_kind::Default_outside_switch);
                if (not current_switch_cases.empty()) {
                    if (current_switch_has_default.back())
                        diag.report_issue(Severity::Error, label_stmt->loc, Error_kind::Duplicate_default, "");
                    current_switch_has_default.back() = true;
                }
                label_stmt->tag = string_table->intern(".default." + tag);
            } else {
                if (tag.empty()) diag.report_issue(Severity::Error, label_stmt->loc, Error_kind::Case_outside_switch);

                // C converts each case constant to the type of the controlling expression, and only then are the
                // labels compared: in a switch on an 'int', 'case 8589934592l' (2^33) truncates to 'case 0' and
                // therefore collides with an actual 'case 0'. Converting here (rather than in the parser, which
                // doesn't know any types) also means the value stored in the AST is the one the generated code has
                // to compare against, so TAC generation can keep using it as is.
                if (not current_switch_types.empty() and current_switch_types.back() != nullptr)
                    label_stmt->value = to_static_init(current_switch_types.back()->kind, label_stmt->value).value();

                if (not current_switch_cases.empty()) {
                    if (current_switch_cases.back().contains(label_stmt->value)) {
                        const std::string msg = "with value " + std::to_string(label_stmt->value);
                        diag.report_issue(Severity::Error, label_stmt->loc, Error_kind::Duplicate_case, msg);
                    }
                    current_switch_cases.back().insert(label_stmt->value);
                }
                label_stmt->tag = string_table->intern(".case." + case_label_value(label_stmt->value) + "." + tag);
            }

            analyze_statement(label_stmt->stmt);
            break;
        }

        case ast::Stmt::Kind::Goto: {
            const auto goto_stmt = cast<ast::Goto>(stmt);
            const std::string label = std::string(goto_stmt->label) + "." + current_func;

            // save in label table that label is used
            if (const auto it = label_table.find(label); it == label_table.end()) {
                label_table[label] = Label_info{
                    .defined = false,
                    .used = true,
                    .loc = goto_stmt->loc
                };
            } else {
                it->second.used = true;
            }

            goto_stmt->label = string_table->intern(label);
            break;
        }

        case ast::Stmt::Kind::Labeled: {
            const auto labeled_stmt = cast<ast::Labeled>(stmt);
            const std::string label = std::string(labeled_stmt->label) + "." + current_func;

            // add label to label table and check if it's a duplicate
            if (const auto it = label_table.find(label); it == label_table.end()) {
                label_table[label] = Label_info{
                    .defined = true,
                    .used = false,
                    .loc = labeled_stmt->loc
                };
            } else {
                // already in table, might be from a goto that was seen first
                if (not it->second.defined) {
                    it->second.defined = true;
                // already defined
                } else {
                    std::string msg = "with name " + label;
                    diag.report_issue(Severity::Error, labeled_stmt->loc, Error_kind::Duplicate_label, msg);
                    diag.report_issue(Severity::Note, it->second.loc, Error_kind::First_defined_here, "");
                }
            }

            labeled_stmt->label = string_table->intern(label);
            analyze_statement(labeled_stmt->stmt);
            break;
        }
    }
}
