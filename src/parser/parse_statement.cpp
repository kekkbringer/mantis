//
// Created by dominik on 7/7/25.
//

#include "parser.hpp"

/**
 * This function is called after a catastrophic error, usually a non-trivial syntax error, is encountered to
 * synchronize the incoming token stream to a safe reentry point. The save point should represent a place where parsing
 * a statement can be started again.
 */
void Parser::synchronize_stmt() {
    scan(); // consume bad token, prevent infinite loops

    while (la_type != Token_type::EOF_) {
        // reentry after a semicolon should always be safe
        if (current.type == Token_type::Semicolon) {
            in_error_recovery = false;
            return;
        }

        // check for initial tokens of statements
        switch (current.type) {
            case Token_type::if_:
            case Token_type::do_:
            case Token_type::while_:
            case Token_type::for_:
            case Token_type::return_:
            case Token_type::Open_brace:
            case Token_type::int_:
            case Token_type::void_:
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
 * This is the wrapper routine for the actual statement parsing function. This wrapper handles recovery from error mode
 * after a catastrophic error was encountered by resynchronizing the incoming token stream to a safe reentry point. The
 * parsing routine indicates a catastrophic error by returning an ErrorStmt. In this case we try to recover and return a
 * pointer to an ErrorStmt node ourselves.
 * @return
 */
ast::Stmt* Parser::parse_statement() {
    // if we are already in error recovery mode -> synchronize
    if (in_error_recovery) {
        synchronize_stmt();
        return arena->allocate<ast::Error_stmt>(Source_location());
    }

    // call actual parsing function
    const auto stmt_ptr = parse_statement_inner();

    // check if catastrophic error was encountered
    if (stmt_ptr->kind == ast::Stmt::Kind::Error) {
        synchronize_stmt();
        return stmt_ptr;
    }

    return stmt_ptr;
}

/**
 * Parses an initialization in a for loop header
 * <for-init> ::= <declaration> | [ <exp> ] ";"
 * @return for init
 */
ast::For_init Parser::parse_for_init() {
    // variable declaration
    if (look_ahead.is_specifier()) {
        // var init in for loop my not be 'static' or 'extern'
        if (la_type == Token_type::static_ or la_type == Token_type::extern_) {
            diag.report_issue(Severity::Error, current, Error_kind::Invalid_storage_class,
                                                    ", 'static' in for loop init not legal");
        }

        auto decl = parse_declaration();
        if (decl->kind != ast::Decl::Kind::Var) {
            diag.report_issue(Severity::Error, current, Error_kind::Expected_statement, "in for loop initialization");
            return ast::For_init();
        } else {
            const auto var_decl = cast<ast::Var_decl>(decl);
            return ast::For_init(var_decl);
        }

    // empty
    } else if (la_type == Token_type::Semicolon) {
        scan();
        return ast::For_init();

    // expression
    } else {
        auto expr = parse_expression(0);
        if (expr->kind == ast::Expr::Kind::Error) return ast::For_init();
        if (la_type != Token_type::Semicolon) {
            report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_semicolon, "after expression in for loop initialization");
            return ast::For_init();
        } else scan();
        return ast::For_init(expr);
    }
}

/**
* Note: This function contains the actual parsing logic but should be called only from within its wrapper function
* for error recovery by synchronization. If this function encounters a catastrophic error and wishes to enter error
* recovery mode, it returns an ErrorStmt_ptr to indicate its intent to the wrapper.
* Function to parse a statement with the following syntax in EBNF:
* <statement> ::= "return" <exp> ";" | <exp> ";" | ";"
*               | "if" "(" <exp> ")" <statement> [ "else" <statement> ]
*               | <label> ":" <statement>
*               | <block>
* This function is purely syntactic. Loop/switch/break/continue tags and goto/label names are built as empty/raw
* placeholders here and are resolved (tagged, mangled, validated) later by the Semantic_analyzer.
* @return unique_ptr to a statement node
*/
ast::Stmt* Parser::parse_statement_inner() {
    const auto loc = current.location;

    switch (la_type) {
        // return statement
        case Token_type::return_: {
            scan(); // return token
            auto expr = parse_expression(0);
            if (expr->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_stmt>(Source_location());
            if (la_type != Token_type::Semicolon) {
                // check if it's just a stray token
                if (lexer.peek(0).type == Token_type::Semicolon) {
                    // try to keep on parsing
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in return statement");
                    scan(); scan();
                // not just a stray token -> enter recovery mode
                } else {
                    report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_semicolon, "at end of return statement");
                    return arena->allocate<ast::Error_stmt>(Source_location());
                }
            } else scan();
            return arena->allocate<ast::Return>(expr, loc);
        }

        // case label
        case Token_type::case_: {
            scan(); // 'case' token

            // a case label accepts the same integer literals as an expression does, suffixed or not
            const auto is_int_literal = [](const Token_type t) {
                return t == Token_type::Int_constant or t == Token_type::Long_constant;
            };

            int64_t val = 0;
            if (not is_int_literal(la_type)) {
                // check if it's just a stray token
                if (is_int_literal(lexer.peek(0).type)) {
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in case labeled statement");
                    scan(); scan(); // skip the stray token, then consume the literal it hid
                    val = parse_integer_constant(current).value;
                // not just a stray token -> enter recovery mode
                } else {
                    report_syntax_error(Severity::Error, look_ahead, Error_kind::Case_without_case);
                    return arena->allocate<ast::Error_stmt>(Source_location());
                }

            } else {
                scan();
                val = parse_integer_constant(current).value;
            }

            if (la_type != Token_type::Colon) {
                // check if it's just a stray token
                if (lexer.peek(0).type == Token_type::Colon) {
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in case labeled statement");
                    scan(); scan();
                // not just a stray token -> enter recovery mode
                } else {
                    report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_colon, "after case label");
                    return arena->allocate<ast::Error_stmt>(Source_location());
                }
            } else scan();
            auto stmt = parse_statement();

            // tag is resolved later, once the enclosing switch is known
            return arena->allocate<ast::Switch_label>(val, stmt, std::string_view(), loc);
        }

        // default label
        case Token_type::default_: {
            scan(); // 'default' token

            expect(Token_type::Colon, Error_kind::Missing_colon, "after default keyword");
            auto stmt = parse_statement();

            // tag is resolved later, once the enclosing switch is known
            return arena->allocate<ast::Switch_label>(stmt, std::string_view(), loc);
        }

        // switch statement
        case Token_type::switch_: {
            scan(); // 'switch' token
            expect(Token_type::Open_parenthesis, Error_kind::Missing_open_parenthesis, "after switch keyword");
            auto expr = parse_expression(0);
            if (expr->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_stmt>(loc);
            expect(Token_type::Close_parenthesis, Error_kind::Missing_closing_parenthesis, "after expression in switch statement");

            auto stmt = parse_statement();

            // case list, default flag and tag are computed later by the Semantic_analyzer
            return arena->allocate<ast::Switch>(false, nullptr, 0, expr, stmt, std::string_view(), loc);
        }


        // do while loop
        case Token_type::do_: {
            scan();

            auto stmt = parse_statement();

            expect(Token_type::while_, Error_kind::Missing_while, "after do-while loop statement");
            expect(Token_type::Open_parenthesis, Error_kind::Missing_open_parenthesis, "after while keyword in do-while loop");

            auto cond = parse_expression(0);
            if (cond->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_stmt>(loc);

            expect(Token_type::Close_parenthesis, Error_kind::Missing_closing_parenthesis, "after statement in do-while loop");
            expect(Token_type::Semicolon, Error_kind::Missing_semicolon, "at end of do-while loop");

            return arena->allocate<ast::Do_while>(cond, stmt, std::string_view(), loc);
        }

        // while loop
        case Token_type::while_: {
            scan(); // 'while' token
            expect(Token_type::Open_parenthesis, Error_kind::Missing_open_parenthesis, "after while keyword");
            auto cond = parse_expression(0);
            if (cond->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_stmt>(loc);
            expect(Token_type::Close_parenthesis, Error_kind::Missing_closing_parenthesis, "after condition in while statement");

            auto stmt = parse_statement();

            return arena->allocate<ast::While>(cond, stmt, std::string_view(), loc);
        }

        // for loop
        case Token_type::for_: {
            scan(); // 'for' token

            if (la_type != Token_type::Open_parenthesis) {
                // check if it's just a stray token
                if (lexer.peek(0).type == Token_type::Open_parenthesis) {
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in for loop");
                    scan(); scan();
                // not just a stray token -> enter recovery mode
                } else {
                    report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_open_parenthesis, "at beginning of for loop header");
                    return arena->allocate<ast::Error_stmt>(loc);
                }
            } else scan();

            // for init
            auto init = parse_for_init();

            // [ <exp> ] ";"
            ast::Expr* cond = nullptr;
            if (la_type == Token_type::Semicolon) scan();
            else {
                cond = parse_expression(0);
                if (cond->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_stmt>(loc);
                if (la_type != Token_type::Semicolon) {
                    // check if it's just a stray token
                    if (lexer.peek(0).type == Token_type::Semicolon) {
                        diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in for loop");
                        scan(); scan();
                    // not just a stray token -> enter recovery mode
                    } else {
                        report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_semicolon, "after condition in for loop header");
                        return arena->allocate<ast::Error_stmt>(loc);
                    }
                } else scan();
            }

            // [ <exp> ] ")"
            ast::Expr* post = nullptr;
            if (la_type != Token_type::Close_parenthesis) {
                post = parse_expression(0);
                if (post->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_stmt>(loc);
            }
            if (la_type != Token_type::Close_parenthesis) {
                // check if it's just a stray token
                if (lexer.peek(0).type == Token_type::Close_parenthesis) {
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in for loop");
                    scan(); scan();
                // not just a stray token -> enter recovery mode
                } else {
                    report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_closing_parenthesis, "after for loop header");
                    return arena->allocate<ast::Error_stmt>(loc);
                }
            } else scan();

            // <statement>
            auto stmt = parse_statement();

            return arena->allocate<ast::For>(init, cond, post, stmt, std::string_view(), loc);
        }

        // continue statement
        case Token_type::continue_: {
            scan();
            expect(Token_type::Semicolon, Error_kind::Missing_semicolon, "after continue statement");
            // target loop tag is resolved later by the Semantic_analyzer
            return arena->allocate<ast::Continue>(std::string_view(), loc);
        }

        // break statement
        case Token_type::break_: {
            scan();
            expect(Token_type::Semicolon, Error_kind::Missing_semicolon, "after break statement");
            // target loop/switch tag is resolved later by the Semantic_analyzer
            return arena->allocate<ast::Break>(std::string_view(), loc);
        }

        // block statement
        case Token_type::Open_brace: {
            ast::Block* block = parse_block();
            return arena->allocate<ast::Compound>(block, loc);
        }

        // if statement
        case Token_type::if_: {
            scan(); // "if" token
            expect(Token_type::Open_parenthesis, Error_kind::Missing_open_parenthesis, " after 'if'");
            auto cond = parse_expression(0);
            if (cond->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_stmt>(loc);
            expect(Token_type::Close_parenthesis, Error_kind::Missing_closing_parenthesis, " after condition in if-statement");
            auto then = parse_statement();
            if (then->kind == ast::Stmt::Kind::Error) return arena->allocate<ast::Error_stmt>(loc);

            if (la_type == Token_type::else_) {
                scan(); // "else" token
                auto else_ = parse_statement();
                return arena->allocate<ast::If>(cond, then, else_, loc);
            } else {
                return arena->allocate<ast::If>(cond, then, nullptr, loc);
            }
        }

        // null statement
        case Token_type::Semicolon: {
            scan();
            return arena->allocate<ast::Null>(loc);
        }

        // goto statement
        case Token_type::goto_: {
            scan(); // 'goto' token
            const std::string label = look_ahead.val;

            expect(Token_type::Identifier, Error_kind::Missing_label, "after goto");
            expect(Token_type::Semicolon, Error_kind::Missing_semicolon, "at end of goto statement");

            const auto label_view = string_table->intern(label);
            return arena->allocate<ast::Goto>(ast::Goto(label_view, loc));
        }

        // labeled statement
        case Token_type::Identifier: {
            // might be a labeled statement
            if (lexer.peek(0).type == Token_type::Colon) {
                scan(); // label
                const auto label = current.val;

                scan(); // colon

                auto stmt = parse_statement();
                const auto label_view = string_table->intern(label);
                return arena->allocate<ast::Labeled>(label_view, stmt, loc);
            }
            // if not a labeled statement, it's an expression statement, so just fallthrough to default case
        }

        // assume everything else to be an expression statement
        [[fallthrough]];
        default: {
            auto expr = parse_expression(0);
            if (expr->kind == ast::Expr::Kind::Error) return arena->allocate<ast::Error_stmt>(loc);
            if (la_type != Token_type::Semicolon) {
                // check if it's just a stray token
                if (lexer.peek(0).type == Token_type::Semicolon) {
                    diag.report_issue(Severity::Error, look_ahead, Error_kind::Stray_token, "in expression statement");
                    scan(); scan();
                // not just a stray token -> enter recovery mode
                } else {
                    report_syntax_error(Severity::Error, look_ahead, Error_kind::Missing_semicolon, "at end of expression statement");
                    return arena->allocate<ast::Error_stmt>(loc);
                }
            } else scan();
            return arena->allocate<ast::Expr_stmt>(expr, loc);
        }
    }
}
