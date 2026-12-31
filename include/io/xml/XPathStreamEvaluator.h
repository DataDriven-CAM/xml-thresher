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
    bool rhs_negated{false};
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
    uint16_t tok_MINUS{0};

    uint16_t step_depth{0};
    uint16_t predicate_depth{0};
    bool pending_minus{false};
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
        tok_MINUS          = lexer.template token_id<"MINUS">(lexer_src);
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
                pending_minus = false;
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
            } else if (k != tok_SLASH && k != tok_SS &&
                       current_step.local_name.empty() && !current_step.is_wildcard &&
                       !tok.text.empty() && tok.text != u8"[" && tok.text != u8"]" &&
                       tok.text != u8"(" && tok.text != u8")" && tok.text != u8".") {
                split_qname(tok.text, current_step);
            }
            return;
        }

        if (predicate_depth == 1) {
            if (k == tok_AT) {
                next_is_attr = true;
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
            } else if (k == tok_MINUS) {
                pending_minus = !pending_minus; // handles unary '-' and double negation '--5'
            } else if (k == tok_StringLiteral) {
                current_pred.rhs_text = unquote_literal(tok.text);
            } else if (k == tok_IntegerLiteral || k == tok_DecimalLiteral) {
                current_pred.rhs_text = tok.text;
                current_pred.rhs_negated = pending_minus;
                pending_minus            = false;
            } else if (current_pred.lhs_name.empty() && current_pred.op == PredicateOp::none &&
                       !tok.text.empty() && tok.text != u8"[" && tok.text != u8"]" &&
                       tok.text != u8"(" && tok.text != u8")" && tok.text != u8".") {
                size_t colon = tok.text.find(u8':');
                current_pred.is_attribute = next_is_attr;
                current_pred.lhs_name     = (colon != std::u8string_view::npos) ? tok.text.substr(colon + 1) : tok.text;
                current_pred.op           = PredicateOp::exists;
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

template <size_t MaxQuerySteps = 16, size_t MaxXmlDepth = 64, size_t MaxBufferedMatches = 32, size_t MaxAttrsPerMatch = 16>
class XPathStreamEvaluator {
private:
    const CompiledXPathQuery<MaxQuerySteps>& query_;

    struct DepthState {
        size_t matched_step_count{0};
        uint8_t child_pred_mask{0};      // bit p == 1 when predicate p on this step is satisfied
        uint8_t child_pred_required{0};  // bit p == 1 when predicate p is a child-element predicate
        size_t active_step_idx{MaxQuerySteps};
    };
    cairns::fixed_stack<DepthState, MaxXmlDepth> depth_stack_{};

    struct BufferedMatch {
        size_t gating_depth{0};
        std::u8string_view local_name{};
        std::u8string_view text{};
        cairns::fixed_stack<XmlAttributeView, MaxAttrsPerMatch> attrs{};
    };
    cairns::fixed_stack<BufferedMatch, MaxBufferedMatches> pending_matches_{};

    [[nodiscard]] static constexpr std::u8string_view trim_ws(std::u8string_view sv) noexcept {
        while (!sv.empty() && (sv.front() == u8' ' || sv.front() == u8'\t' || sv.front() == u8'\n' || sv.front() == u8'\r')) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && (sv.back() == u8' ' || sv.back() == u8'\t' || sv.back() == u8'\n' || sv.back() == u8'\r')) {
            sv.remove_suffix(1);
        }
        return sv;
    }

    [[nodiscard]] static constexpr bool try_parse_double(std::u8string_view sv, double& out) noexcept {
        sv = trim_ws(sv);
        if (sv.empty()) return false;

        bool neg = false;
        if (sv.front() == u8'-') {
            neg = true;
            sv.remove_prefix(1);
        } else if (sv.front() == u8'+') {
            sv.remove_prefix(1);
        }
        if (sv.empty()) return false;

        double int_part = 0.0;
        bool has_digits = false;
        while (!sv.empty() && sv.front() >= u8'0' && sv.front() <= u8'9') {
            has_digits = true;
            int_part = int_part * 10.0 + static_cast<double>(sv.front() - u8'0');
            sv.remove_prefix(1);
        }

        double frac_part = 0.0;
        double frac_scale = 0.1;
        if (!sv.empty() && sv.front() == u8'.') {
            sv.remove_prefix(1);
            while (!sv.empty() && sv.front() >= u8'0' && sv.front() <= u8'9') {
                has_digits = true;
                frac_part += static_cast<double>(sv.front() - u8'0') * frac_scale;
                frac_scale *= 0.1;
                sv.remove_prefix(1);
            }
        }

        if (!has_digits) return false;
        double val = int_part + frac_part;

        // Optional scientific notation exponent (e.g., 1.5e-3)
        if (!sv.empty() && (sv.front() == u8'e' || sv.front() == u8'E')) {
            sv.remove_prefix(1);
            bool exp_neg = false;
            if (!sv.empty() && sv.front() == u8'-') {
                exp_neg = true;
                sv.remove_prefix(1);
            } else if (!sv.empty() && sv.front() == u8'+') {
                sv.remove_prefix(1);
            }
            int exp_val = 0;
            bool has_exp_digits = false;
            while (!sv.empty() && sv.front() >= u8'0' && sv.front() <= u8'9') {
                has_exp_digits = true;
                exp_val = exp_val * 10 + static_cast<int>(sv.front() - u8'0');
                sv.remove_prefix(1);
            }
            if (!has_exp_digits) return false;

            double pow10 = 1.0;
            for (int i = 0; i < exp_val; ++i) pow10 *= 10.0;
            val = exp_neg ? (val / pow10) : (val * pow10);
        }

        if (!sv.empty()) return false;
        out = neg ? -val : val;
        return true;
    }

    [[nodiscard]] static constexpr bool eval_op(
        PredicateOp op,
        std::u8string_view actual,
        std::u8string_view expected,
        bool rhs_negated = false
    ) noexcept {
        if (op == PredicateOp::exists) return true;
        double lhs = 0.0, rhs = 0.0;
        if (try_parse_double(actual, lhs) && try_parse_double(expected, rhs)) {
            if (rhs_negated) rhs = -rhs;
            if (op == PredicateOp::eq) return lhs == rhs;
            if (op == PredicateOp::ne) return lhs != rhs;
            if (op == PredicateOp::gt) return lhs >  rhs;
            if (op == PredicateOp::ge) return lhs >= rhs;
            if (op == PredicateOp::lt) return lhs <  rhs;
            if (op == PredicateOp::le) return lhs <= rhs;
        }
        if (op == PredicateOp::eq) return trim_ws(actual) == trim_ws(expected);
        if (op == PredicateOp::ne) return trim_ws(actual) != trim_ws(expected);
        return false;
    }

    [[nodiscard]] static constexpr bool step_matches_element(
        const XPathStep& step,
        std::u8string_view elem_local_name,
        std::span<const XmlAttributeView> attrs,
        uint8_t& out_child_pred_required
    ) noexcept {
        out_child_pred_required = 0;
        if (step.axis == XPathAxis::attribute) return false;
        if (!step.is_wildcard && step.local_name != elem_local_name) return false;

        for (size_t p = 0; p < step.predicates.size(); ++p) {
            const auto& pred = step.predicates[p];
            if (!pred.is_attribute) {
                out_child_pred_required |= static_cast<uint8_t>(1u << p);
                continue;
            }

            bool attr_found = false;
            for (const auto& attr : attrs) {
                if (attr.name == pred.lhs_name) {
                    attr_found = true;
                    if (!eval_op(pred.op, attr.value, pred.rhs_text, pred.rhs_negated)) return false;
                    break;
                }
            }
            if (!attr_found) return false;
        }
        return true;
    }

    [[nodiscard]] constexpr size_t find_unresolved_gating_depth() const noexcept {
        for (size_t d = 0; d < depth_stack_.size(); ++d) {
            if (depth_stack_[d].child_pred_mask != depth_stack_[d].child_pred_required) {
                return d;
            }
        }
        return MaxXmlDepth;
    }

    template <typename OnMatchCallback>
    constexpr void emit_or_buffer(
        std::u8string_view local_name,
        std::span<const XmlAttributeView> attrs,
        std::u8string_view value,
        OnMatchCallback&& on_match
    ) noexcept {
        size_t gating = find_unresolved_gating_depth();
        if (gating == MaxXmlDepth) {
            on_match(local_name, attrs, value);
            return;
        }
        if (pending_matches_.size() < MaxBufferedMatches) {
            BufferedMatch m{
                .gating_depth = gating,
                .local_name = local_name,
                .text = value
            };
            for (size_t a = 0; a < attrs.size() && a < MaxAttrsPerMatch; ++a) {
                m.attrs.push(attrs[a]);
            }
            pending_matches_.push(m);
        }
    }

public:
    constexpr explicit XPathStreamEvaluator(const CompiledXPathQuery<MaxQuerySteps>& query) noexcept
        : query_(query) {}

    template <typename OnMatchCallback>
    constexpr void on_start_element(
        std::u8string_view local_name,
        std::span<const XmlAttributeView> attrs,
        std::u8string_view text,
        OnMatchCallback&& on_match
    ) noexcept {
        // 1. Check if this element satisfies a direct-parent child predicate (e.g. <changefreq>weekly</changefreq>)
        if (!depth_stack_.empty()) {
            auto& parent = depth_stack_.back();
            if (parent.child_pred_required != 0 && parent.active_step_idx < query_.steps.size()) {
                const auto& parent_step = query_.steps[parent.active_step_idx];
                for (size_t p = 0; p < parent_step.predicates.size(); ++p) {
                    const auto& pred = parent_step.predicates[p];
                    if (!pred.is_attribute && pred.lhs_name == local_name && eval_op(pred.op, text, pred.rhs_text)) {
                        parent.child_pred_mask |= static_cast<uint8_t>(1u << p);
                    }
                }
            }
        }

        // 2. Advance step state machine
        size_t prev_matched = depth_stack_.empty() ? 0 : depth_stack_.back().matched_step_count;
        size_t next_matched = 0;
        size_t matched_step_idx = MaxQuerySteps;
        uint8_t req_mask = 0;

        if (prev_matched < query_.steps.size()) {
            const auto& step = query_.steps[prev_matched];
            bool can_match_child =
                (depth_stack_.empty() && prev_matched == 0) ||
                (!depth_stack_.empty() && prev_matched > 0) ||
                (!query_.is_absolute && prev_matched == 0);

            if ((step.axis == XPathAxis::descendant_or_self || can_match_child) &&
                step_matches_element(step, local_name, attrs, req_mask)) {
                next_matched = prev_matched + 1;
                matched_step_idx = prev_matched;
            } else if (!query_.steps.empty() &&
                       query_.steps[0].axis == XPathAxis::descendant_or_self &&
                       step_matches_element(query_.steps[0], local_name, attrs, req_mask)) {
                next_matched = 1;
                matched_step_idx = 0;
            }
        }

        depth_stack_.push(DepthState{
            .matched_step_count = next_matched,
            .child_pred_mask = 0,
            .child_pred_required = req_mask,
            .active_step_idx = matched_step_idx
        });

        // 3. Emit immediately if no ancestor has an unresolved child predicate, else buffer until parent closes
        if (next_matched == query_.steps.size()) {
            emit_or_buffer(local_name, attrs, text, on_match);
        } else if (next_matched + 1 == query_.steps.size() &&
                   query_.steps[next_matched].axis == XPathAxis::attribute) {
            std::u8string_view target_attr = query_.steps[next_matched].local_name;
            for (const auto& attr : attrs) {
                if (attr.name == target_attr) {
                    emit_or_buffer(local_name, attrs, attr.value, on_match);
                }
            }
        }
    }

    template <typename OnMatchCallback>
    constexpr void on_start_element(
        std::u8string_view local_name,
        std::span<const XmlAttributeView> attrs,
        OnMatchCallback&& on_match
    ) noexcept {
        on_start_element(local_name, attrs, std::u8string_view{}, std::forward<OnMatchCallback>(on_match));
    }

    template <typename OnMatchCallback>
    constexpr void on_end_element(OnMatchCallback&& on_match) noexcept {
        if (depth_stack_.empty()) return;

        size_t closing_depth = depth_stack_.size() - 1;
        bool satisfied = (depth_stack_.back().child_pred_mask == depth_stack_.back().child_pred_required);

        // Pop the closing frame first so emit_or_buffer checks only outer unresolved ancestors
        depth_stack_.pop();

        // Find the start of the contiguous tail slice gated on closing_depth
        size_t first_idx = pending_matches_.size();
        while (first_idx > 0 && pending_matches_[first_idx - 1].gating_depth == closing_depth) {
            --first_idx;
        }

        if (first_idx < pending_matches_.size()) {
            if (satisfied) {
                size_t outer_gating = find_unresolved_gating_depth();
                if (outer_gating == MaxXmlDepth) {
                    // No outer unresolved predicates: emit directly in forward document order
                    for (size_t i = first_idx; i < pending_matches_.size(); ++i) {
                        const auto& m = pending_matches_[i];
                        on_match(
                            m.local_name,
                            std::span<const XmlAttributeView>{m.attrs.data(), m.attrs.size()},
                            m.text
                        );
                    }
                    while (pending_matches_.size() > first_idx) {
                        pending_matches_.pop();
                    }
                } else {
                    // Re-gate in place to the outer unresolved ancestor without popping/re-pushing
                    for (size_t i = first_idx; i < pending_matches_.size(); ++i) {
                        pending_matches_[i].gating_depth = outer_gating;
                    }
                }
            } else {
                // Predicate failed: discard all candidate matches in this tail slice
                while (pending_matches_.size() > first_idx) {
                    pending_matches_.pop();
                }
            }
        }
    }

    constexpr void on_end_element() noexcept {
        on_end_element([](auto, auto, auto) noexcept {});
    }
};

}