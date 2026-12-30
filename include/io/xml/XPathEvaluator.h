#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <cairns/fixed_stack.h>
#include "primeval/LexerStream.h"
#include "primeval/ParserGenerator.h"
#include "primeval/ParserStream.h"

namespace sylvanmats::xml {

enum class XPathAxis : unsigned char {
    child = 0,       // /step
    descendant_or_self, // //step
    attribute,       // @attr
    self             // .
};

enum class PredicateOp : unsigned char {
    none = 0,
    exists,          // [@attr]
    eq,              // [@attr = 'val'] or [child = 'val']
    ne,              // [@attr != 'val']
    gt,              // [@attr > 10]
    ge,              // [@attr >= 10]
    lt,              // [@attr < 10]
    le               // [@attr <= 10]
};

struct XPathPredicate {
    PredicateOp op{PredicateOp::none};
    bool is_attribute{true};
    std::u8string_view lhs_name{}; // Attribute or child element name
    std::u8string_view rhs_text{}; // Unquoted literal or numeric slice
};

struct XPathStep {
    XPathAxis axis{XPathAxis::child};
    bool is_wildcard{false};       // '*'
    std::u8string_view prefix{};   // Optional namespace prefix (e.g., "pt" or "xsd")
    std::u8string_view local_name{};
    cairns::fixed_stack<XPathPredicate, 4> predicates{};
};

template <size_t MaxSteps = 16>
struct CompiledXPathQuery {
    bool is_absolute{false};
    cairns::fixed_stack<XPathStep, MaxSteps> steps{};
};

template <typename CompiledParserType, typename CompiledLexerType, size_t MaxSteps = 16>
struct XPathCompiler {
    const CompiledParserType& parser;
    const CompiledLexerType& lexer;
    std::u8string_view parser_src;
    std::u8string_view lexer_src;

    CompiledXPathQuery<MaxSteps> query{};

    uint16_t id_stepExpr{0};
    uint16_t id_predicate{0};

    uint16_t tok_SLASH{0};
    uint16_t tok_SS{0};
    uint16_t tok_AT{0};
    uint16_t tok_STAR{0};
    uint16_t tok_QName{0};
    uint16_t tok_StringLiteral{0};
    uint16_t tok_IntegerLiteral{0};
    uint16_t tok_DecimalLiteral{0};
    uint16_t tok_EQ{0};
    uint16_t tok_NE{0};
    uint16_t tok_GT{0};
    uint16_t tok_GE{0};
    uint16_t tok_LT{0};
    uint16_t tok_LE{0};

    uint16_t step_depth{0};
    uint16_t predicate_depth{0};
    bool next_is_attr{false};
    XPathAxis pending_axis{XPathAxis::child};
    XPathStep current_step{};
    XPathPredicate current_pred{};


    consteval XPathCompiler(
        const CompiledParserType& p,
        const CompiledLexerType& l,
        std::u8string_view p_src,
        std::u8string_view l_src
    ) noexcept : parser(p), lexer(l), parser_src(p_src), lexer_src(l_src) {
        id_stepExpr  = parser.template rule_id<"stepexpr">(parser_src);
        id_predicate = parser.template rule_id<"predicate">(parser_src);

        tok_SLASH          = lexer.template token_id<"SLASH">(lexer_src);
        tok_SS             = lexer.template token_id<"SS">(lexer_src);
        tok_AT             = lexer.template token_id<"AT">(lexer_src);
        tok_STAR           = lexer.template token_id<"STAR">(lexer_src);
        tok_QName          = lexer.template token_id<"QName">(lexer_src);
        tok_StringLiteral  = lexer.template token_id<"StringLiteral">(lexer_src);
        tok_IntegerLiteral = lexer.template token_id<"IntegerLiteral">(lexer_src);
        tok_DecimalLiteral = lexer.template token_id<"DecimalLiteral">(lexer_src);
        tok_EQ             = lexer.template token_id<"EQ">(lexer_src);
        tok_NE             = lexer.template token_id<"NE">(lexer_src);
        tok_GT             = lexer.template token_id<"GT">(lexer_src);
        tok_GE             = lexer.template token_id<"GE">(lexer_src);
        tok_LT             = lexer.template token_id<"LT">(lexer_src);
        tok_LE             = lexer.template token_id<"LE">(lexer_src);
    }

    static constexpr std::u8string_view unquote_literal(std::u8string_view sv) noexcept {
        if (sv.size() >= 2 &&
            ((sv.front() == u8'\'' && sv.back() == u8'\'') ||
             (sv.front() == u8'"' && sv.back() == u8'"'))) {
            return sv.substr(1, sv.size() - 2);
        }
        return sv;
    }

    static constexpr void split_qname(std::u8string_view qname, XPathStep& step) noexcept {
        size_t colon = qname.find(u8':');
        if (colon != std::u8string_view::npos) {
            step.prefix     = qname.substr(0, colon);
            step.local_name = qname.substr(colon + 1);
        } else {
            step.prefix     = {};
            step.local_name = qname;
        }
    }

    template <typename TokenKind>
    constexpr void on_enter_rule(uint16_t rule_id, const sylvanmats::primeval::LexerToken<TokenKind>&) noexcept {
        if (rule_id == id_predicate) {
            ++predicate_depth;
            if (predicate_depth == 1) {
                next_is_attr = false;
                current_pred = XPathPredicate{};
            }
        } else if (rule_id == id_stepExpr && predicate_depth == 0) {
            ++step_depth;
            if (step_depth == 1) {
                current_step = XPathStep{.axis = pending_axis};
                pending_axis = XPathAxis::child;
            }
        }
    }

    template <typename TokenKind>
    constexpr void on_token(const sylvanmats::primeval::LexerToken<TokenKind>& tok) noexcept {
        uint16_t k = static_cast<uint16_t>(tok.kind);

        if (step_depth == 0 && predicate_depth == 0) {
            if (k == tok_SLASH) {
                if (query.steps.empty()) query.is_absolute = true;
                pending_axis = XPathAxis::child;
            } else if (k == tok_SS) {
                if (query.steps.empty()) query.is_absolute = true;
                pending_axis = XPathAxis::descendant_or_self;
            }
            return;
        }

        if (step_depth > 0 && predicate_depth == 0) {
            if (k == tok_AT) {
                current_step.axis = XPathAxis::attribute;
            } else if (k == tok_STAR) {
                current_step.is_wildcard = true;
            } else if (k == tok_QName) {
                split_qname(tok.text, current_step);
            }
            return;
        }

        if (predicate_depth == 1) {
            if (k == tok_AT) {
                next_is_attr = true;
            } else if (k == tok_QName && current_pred.lhs_name.empty()) {
                current_pred.is_attribute = next_is_attr;
                current_pred.lhs_name     = tok.text;
                if (current_pred.op == PredicateOp::none) {
                    current_pred.op = PredicateOp::exists;
                }
            } else if (k == tok_EQ) {
                current_pred.op = PredicateOp::eq;
            } else if (k == tok_NE) {
                current_pred.op = PredicateOp::ne;
            } else if (k == tok_GT) {
                current_pred.op = PredicateOp::gt;
            } else if (k == tok_GE) {
                current_pred.op = PredicateOp::ge;
            } else if (k == tok_LT) {
                current_pred.op = PredicateOp::lt;
            } else if (k == tok_LE) {
                current_pred.op = PredicateOp::le;
            } else if (k == tok_StringLiteral) {
                current_pred.rhs_text = unquote_literal(tok.text);
            } else if (k == tok_IntegerLiteral || k == tok_DecimalLiteral) {
                current_pred.rhs_text = tok.text;
            }
        }
    }

    template <typename TokenKind>
    constexpr void on_exit_rule(uint16_t rule_id, const sylvanmats::primeval::LexerToken<TokenKind>&) noexcept {
        if (rule_id == id_predicate && predicate_depth > 0) {
            if (predicate_depth == 1 && current_pred.op != PredicateOp::none) {
                current_step.predicates.push(current_pred);
            }
            --predicate_depth;
        } else if (rule_id == id_stepExpr && predicate_depth == 0 && step_depth > 0) {
            if (step_depth == 1) {
                query.steps.push(current_step);
            }
            --step_depth;
        }
    }
};

struct XmlAttributeView {
    std::u8string_view name;
    std::u8string_view value;
};

template <size_t MaxQuerySteps = 16, size_t MaxXmlDepth = 64>
class XPathStreamEvaluator {
private:
    const CompiledXPathQuery<MaxQuerySteps>& query_;

    struct DepthState {
        size_t matched_step_count{0};
    };
    cairns::fixed_stack<DepthState, MaxXmlDepth> depth_stack_{};

    [[nodiscard]] static constexpr bool step_matches_element(
        const XPathStep& step,
        std::u8string_view elem_local_name,
        std::span<const XmlAttributeView> attrs
    ) noexcept {
        if (step.axis == XPathAxis::attribute) return false;
        if (!step.is_wildcard && step.local_name != elem_local_name) return false;

        for (size_t p = 0; p < step.predicates.size(); ++p) {
            const auto& pred = step.predicates[p];
            if (!pred.is_attribute) continue;

            bool attr_found = false;
            for (const auto& attr : attrs) {
                if (attr.name == pred.lhs_name) {
                    attr_found = true;
                    if (pred.op == PredicateOp::eq && attr.value != pred.rhs_text) return false;
                    if (pred.op == PredicateOp::ne && attr.value == pred.rhs_text) return false;
                    break;
                }
            }
            if (!attr_found) return false;
        }
        return true;
    }

public:
    constexpr explicit XPathStreamEvaluator(const CompiledXPathQuery<MaxQuerySteps>& query) noexcept
        : query_(query) {}

    // 1. Primary 4-argument overload (forwards `text` to `on_match` when an element step matches)
    template <typename OnMatchCallback>
    constexpr void on_start_element(
        std::u8string_view local_name,
        std::span<const XmlAttributeView> attrs,
        std::u8string_view text,
        OnMatchCallback&& on_match
    ) noexcept {
        size_t prev_matched = depth_stack_.empty() ? 0 : depth_stack_.back().matched_step_count;
        size_t next_matched = 0;

        if (prev_matched < query_.steps.size()) {
            const auto& step = query_.steps[prev_matched];
            bool can_match_child =
                (depth_stack_.empty() && prev_matched == 0) ||
                (!depth_stack_.empty() && prev_matched > 0) ||
                (!query_.is_absolute && prev_matched == 0);

            if ((step.axis == XPathAxis::descendant_or_self || can_match_child) &&
                step_matches_element(step, local_name, attrs)) {
                next_matched = prev_matched + 1;
            } else if (!query_.steps.empty() &&
                    query_.steps[0].axis == XPathAxis::descendant_or_self &&
                    step_matches_element(query_.steps[0], local_name, attrs)) {
                next_matched = 1;
            }
        }

        depth_stack_.push(DepthState{.matched_step_count = next_matched});

        if (next_matched == query_.steps.size()) {
            on_match(local_name, attrs, text);
        } else if (next_matched + 1 == query_.steps.size() &&
                query_.steps[next_matched].axis == XPathAxis::attribute) {
            std::u8string_view target_attr = query_.steps[next_matched].local_name;
            for (const auto& attr : attrs) {
                if (attr.name == target_attr) {
                    on_match(local_name, attrs, attr.value);
                }
            }
        }
    }

    // 2. Backwards-compatible 3-argument wrapper
    template <typename OnMatchCallback>
    constexpr void on_start_element(
        std::u8string_view local_name,
        std::span<const XmlAttributeView> attrs,
        OnMatchCallback&& on_match
    ) noexcept {
        on_start_element(local_name, attrs, std::u8string_view{}, std::forward<OnMatchCallback>(on_match));
    }

    constexpr void on_end_element() noexcept {
        if (!depth_stack_.empty()) {
            depth_stack_.pop();
        }
    }
};

} // namespace sylvanmats::xml
