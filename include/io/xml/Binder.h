#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>

#include "mio/mmap.hpp"
#include <cairns/bit_set.h>
#include <cairns/dfs.h>
#include <cairns/fixed_stack.h>
#include <cairns/symbol_table.h>
#include "io/xml/XPathStreamEvaluator.h"

namespace sylvanmats::io::xml {

struct u8_attr_span {
    uint32_t name_start{0};
    uint32_t name_end{0};
    uint32_t val_start{0};
    uint32_t val_end{0};
};

template <size_t MaxAttrsPerTag = 16>
struct tag_indexer {
    size_t index{0};
    size_t angle_start{0};
    size_t forward_slashA{0};
    size_t space{0};
    size_t forward_slashB{0};
    size_t angle_end{0};
    size_t depth{0};
    uint16_t xsd_element_id{0}; // Bound against consteval XsdSchema symbol_table
    cairns::fixed_stack<u8_attr_span, MaxAttrsPerTag> attributes{};

    [[nodiscard]] constexpr std::u8string_view raw_tag_name(std::u8string_view xml) const noexcept {
        size_t start = (forward_slashA > angle_start) ? (forward_slashA + 1) : (angle_start + 1);
        size_t end   = angle_end;
        if (space > start && space < end) end = space;
        if (forward_slashB > start && forward_slashB < end) end = forward_slashB;
        return (end >= start && end <= xml.size()) ? xml.substr(start, end - start) : std::u8string_view{};
    }

    [[nodiscard]] constexpr std::u8string_view local_name(std::u8string_view xml) const noexcept {
        auto full = raw_tag_name(xml);
        size_t colon = full.find(u8':');
        return (colon != std::u8string_view::npos) ? full.substr(colon + 1) : full;
    }

    [[nodiscard]] constexpr std::u8string_view namespace_prefix(std::u8string_view xml) const noexcept {
        auto full = raw_tag_name(xml);
        size_t colon = full.find(u8':');
        return (colon != std::u8string_view::npos) ? full.substr(0, colon) : std::u8string_view{};
    }

    [[nodiscard]] constexpr std::u8string_view find_attribute(
        std::u8string_view xml,
        std::u8string_view attr_name
    ) const noexcept {
        for (size_t i = 0; i < attributes.size(); ++i) {
            const auto& a = attributes[i];
            if (xml.substr(a.name_start, a.name_end - a.name_start) == attr_name) {
                return xml.substr(a.val_start, a.val_end - a.val_start);
            }
        }
        return {};
    }

    [[nodiscard]] constexpr std::u8string_view inner_text(std::u8string_view xml) const noexcept {
        if (forward_slashB > 0) return {}; // Self-closing tag <br/> has no text
        size_t start = angle_end + 1;
        if (start >= xml.size()) return {};
        size_t end = xml.find(u8'<', start);
        if (end == std::u8string_view::npos) end = xml.size();

        std::u8string_view raw = xml.substr(start, end - start);
        while (!raw.empty() && (raw.front() == u8' ' || raw.front() == u8'\n' || raw.front() == u8'\r' || raw.front() == u8'\t')) {
            raw.remove_prefix(1);
        }
        while (!raw.empty() && (raw.back() == u8' ' || raw.back() == u8'\n' || raw.back() == u8'\r' || raw.back() == u8'\t')) {
            raw.remove_suffix(1);
        }
        return raw;
    }

};

struct xml_edge {
    size_t source{0};
    size_t target{0};
};

// --- Compile-Time XSD Schema Representation (.rodata) ---

template <size_t MaxElements = 256, size_t MaxTypes = 256>
struct CompiledXsdSchema {
    cairns::symbol_table<MaxElements, uint16_t> elements{};
    cairns::symbol_table<MaxTypes, uint16_t> types{};
    // Adjacency bitmask: allowed_children[parent_elem_id][child_elem_id] == true
    std::array<cairns::bit_set<MaxElements>, MaxElements> allowed_children{};
    std::u8string_view target_namespace{};

    [[nodiscard]] constexpr uint16_t resolve_element(std::u8string_view local_name) const noexcept {
        return elements.find(xsd_source_, local_name);
    }

    [[nodiscard]] constexpr bool is_valid_child(uint16_t parent_id, uint16_t child_id) const noexcept {
        if (parent_id == 0 || child_id == 0 || parent_id >= MaxElements || child_id >= MaxElements) {
            return true; // Unconstrained / xsd:any fallback
        }
        return allowed_children[parent_id][child_id];
    }

    std::u8string_view xsd_source_{};
};

// --- Zero-Copy u8string_view / mmap Binder ---

template <
    size_t MaxNodes = 4096,
    size_t MaxEdges = 4096,
    size_t MaxAttrsPerTag = 16,
    size_t MaxDepth = 64
>
class Binder {
public:
    using VertexType = tag_indexer<MaxAttrsPerTag>;
    using GraphType  = std::tuple<
        cairns::fixed_stack<VertexType, MaxNodes>,
        cairns::fixed_stack<xml_edge, MaxEdges>
    >;

private:
    std::u8string_view xml_view_{};
    mio::mmap_source mmap_{};
    GraphType dag_{};

    [[nodiscard]] static constexpr bool is_name_char(char8_t c) noexcept {
        return (c >= u8'a' && c <= u8'z') ||
               (c >= u8'A' && c <= u8'Z') ||
               (c >= u8'0' && c <= u8'9') ||
               c == u8'_' || c == u8'-' || c == u8'.' || c == u8':';
    }

    static constexpr void skip_ws(std::u8string_view xml, size_t& pos) noexcept {
        while (pos < xml.size() &&
               (xml[pos] == u8' ' || xml[pos] == u8'\t' || xml[pos] == u8'\r' || xml[pos] == u8'\n')) {
            ++pos;
        }
    }

public:
    constexpr Binder() noexcept = default;

    // 1. Zero-copy constructor over #embed .rodata buffer or std::u8string_view
    template <typename XsdSchemaType = void>
    constexpr explicit Binder(std::u8string_view xml_content, const XsdSchemaType* xsd = nullptr) noexcept
        : xml_view_(xml_content) {
        dag_ = build_dag(xml_view_, xsd);
    }

    // 2. Zero-copy memory-mapped file constructor (no UTF-16 conversion!)
    template <typename XsdSchemaType = void>
    explicit Binder(const std::filesystem::path& xml_path, const XsdSchemaType* xsd = nullptr) {
        std::error_code ec;
        mmap_.map(xml_path.string(), ec);
        if (!ec && mmap_.is_mapped()) {
            xml_view_ = std::u8string_view(
                reinterpret_cast<const char8_t*>(mmap_.data()),
                mmap_.size()
            );
            dag_ = build_dag(xml_view_, xsd);
        }
    }

    [[nodiscard]] constexpr std::u8string_view xml() const noexcept { return xml_view_; }
    [[nodiscard]] constexpr const GraphType& graph() const noexcept { return dag_; }
    [[nodiscard]] constexpr const auto& vertices() const noexcept { return std::get<0>(dag_); }
    [[nodiscard]] constexpr const auto& edges() const noexcept { return std::get<1>(dag_); }

    // Apply any cairns::dfs visitor over the indexed XML DAG
    template <typename Visitor>
    constexpr void traverse(Visitor& visitor, size_t root = 0) const noexcept {
        if (!vertices().empty()) {
            cairns::dfs(vertices(), edges(), visitor, root);
        }
    }

    // Evaluate a compiled XPath 3.1 query directly over the XML DAG via cairns::dfs
    // (O(V) linear pre-order walk, zero dfs stack limit):
    template <size_t MaxQuerySteps, typename OnMatchCallback>
    constexpr void query(
        const sylvanmats::xml::CompiledXPathQuery<MaxQuerySteps>& xp,
        OnMatchCallback&& on_match
    ) const noexcept {
        const auto& verts = vertices();
        if (verts.empty()) return;

        sylvanmats::xml::XPathStreamEvaluator<MaxQuerySteps, MaxDepth> eval(xp);
        size_t open_depth = 0;

        for (size_t i = 0; i < verts.size(); ++i) {
            const auto& tag = verts[i];
            if (tag.forward_slashA > 0) continue; // Closing tag already handled via tag.depth unwinding
            while (open_depth > tag.depth) {
                eval.on_end_element(on_match);
                --open_depth;
            }

            cairns::fixed_stack<sylvanmats::xml::XmlAttributeView, MaxAttrsPerTag> attrs{};
            for (size_t a = 0; a < tag.attributes.size(); ++a) {
                const auto& attr = tag.attributes[a];
                attrs.push(sylvanmats::xml::XmlAttributeView{
                    .name  = xml_view_.substr(attr.name_start, attr.name_end - attr.name_start),
                    .value = xml_view_.substr(attr.val_start, attr.val_end - attr.val_start)
                });
            }

            eval.on_start_element(
                tag.local_name(xml_view_),
                std::span<const sylvanmats::xml::XmlAttributeView>{attrs.data(), attrs.size()},
                tag.inner_text(xml_view_),
                on_match
            );
            open_depth = tag.depth + 1;
        }

        while (open_depth > 0) {
            eval.on_end_element(on_match);
            --open_depth;
        }
    }

    template <typename XsdSchemaType = void>
    [[nodiscard]] static constexpr GraphType build_dag(
        std::u8string_view xml,
        const XsdSchemaType* xsd = nullptr
    ) noexcept {
        cairns::fixed_stack<VertexType, MaxNodes> verts{};
        cairns::fixed_stack<xml_edge, MaxEdges> edgs{};
        cairns::fixed_stack<size_t, MaxDepth> parent_stack{};

        size_t pos = 0;
        while (pos < xml.size()) {
            size_t lt = xml.find(u8'<', pos);
            if (lt == std::u8string_view::npos) break;
            pos = lt + 1;
            if (pos >= xml.size()) break;

            if (xml[pos] == u8'?') {
                size_t end_pi = xml.find(u8"?>", pos + 1);
                if (end_pi == std::u8string_view::npos) break;
                pos = end_pi + 2;
                continue;
            }
            if (xml[pos] == u8'!') {
                if (xml.substr(pos).starts_with(u8"!--")) {
                    size_t end_cmt = xml.find(u8"-->", pos + 3);
                    if (end_cmt == std::u8string_view::npos) break;
                    pos = end_cmt + 3;
                } else {
                    size_t end_decl = xml.find(u8'>', pos + 1);
                    if (end_decl == std::u8string_view::npos) break;
                    pos = end_decl + 1;
                }
                continue;
            }

            if (xml[pos] == u8'/') {
                size_t gt = xml.find(u8'>', pos + 1);
                if (gt == std::u8string_view::npos) break;
                if (!parent_stack.empty()) parent_stack.pop();
                pos = gt + 1;
                continue;
            }

            VertexType node{};
            node.index       = verts.size();
            node.angle_start = lt;
            node.depth       = parent_stack.size();

            while (pos < xml.size() && is_name_char(xml[pos])) ++pos;
            if (pos < xml.size() &&
                (xml[pos] == u8' ' || xml[pos] == u8'\t' || xml[pos] == u8'\r' || xml[pos] == u8'\n')) {
                node.space = pos;
            }

            bool self_closing = false;
            while (pos < xml.size()) {
                skip_ws(xml, pos);
                if (pos >= xml.size()) break;
                if (xml[pos] == u8'/' && pos + 1 < xml.size() && xml[pos + 1] == u8'>') {
                node.forward_slashB = pos;
                node.angle_end      = pos + 1;
                self_closing        = true;
                pos += 2;
                break;
                }
                if (xml[pos] == u8'>') {
                node.angle_end = pos;
                ++pos;
                break;
                }
                size_t a_start = pos;
                while (pos < xml.size() && is_name_char(xml[pos])) ++pos;
                size_t a_end = pos;
                if (a_start == a_end) { ++pos; continue; }
                skip_ws(xml, pos);
                if (pos < xml.size() && xml[pos] == u8'=') {
                ++pos;
                skip_ws(xml, pos);
                if (pos < xml.size() && (xml[pos] == u8'"' || xml[pos] == u8'\'')) {
                char8_t q = xml[pos++];
                size_t v_start = pos;
                while (pos < xml.size() && xml[pos] != q) ++pos;
                size_t v_end = pos;
                if (pos < xml.size()) ++pos;
                node.attributes.push(u8_attr_span{a_start, a_end, v_start, v_end});
                }
                }
            }
            if constexpr (!std::is_void_v<XsdSchemaType>) {
                if (xsd != nullptr) {
                node.xsd_element_id = xsd->resolve_element(node.local_name(xml));
                }
            }
            if (!parent_stack.empty()) {
                edgs.push(xml_edge{.source = parent_stack.back(), .target = node.index});
            }
            verts.push(node);
            if (!self_closing) {
                parent_stack.push(node.index);
            }
        }
        return GraphType{verts, edgs};
    }
};
} // namespace sylvanmats::io::xml
