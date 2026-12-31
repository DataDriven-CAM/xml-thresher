#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include <cairns/dfs.h>
#include <cairns/fixed_stack.h>
#include "io/xml/Binder.h"

namespace sylvanmats::io::xml {

template <
    size_t MaxXsdNodes = 4096,
    size_t MaxXsdEdges = 4096,
    size_t MaxElements = 256,
    size_t MaxTypes = 256
>
class XsdCompiler {
private:
    using XsdBinderType = Binder<MaxXsdNodes, MaxXsdEdges, 16, 64>;
    using TagVertex     = typename XsdBinderType::VertexType;

    struct TypeRelationTable {
        std::array<uint16_t, MaxElements> element_type{};
        std::array<uint16_t, MaxTypes> type_base{};
        std::array<std::array<bool, MaxElements>, MaxTypes> type_allowed_children{};
    };

    static constexpr std::u8string_view strip_prefix(std::u8string_view qname) noexcept {
        size_t colon = qname.find(u8':');
        return (colon != std::u8string_view::npos) ? qname.substr(colon + 1) : qname;
    }

    struct DfsXsdEmitter {
        std::u8string_view xsd_src;
        CompiledXsdSchema<MaxElements, MaxTypes>& schema;
        TypeRelationTable& relations;
        cairns::fixed_stack<uint16_t, 64> enclosing_element_stack{};
        cairns::fixed_stack<uint16_t, 64> enclosing_type_stack{};

        constexpr uint16_t intern_clean(auto& sym_table, std::u8string_view raw) noexcept {
            std::u8string_view clean = strip_prefix(raw);
            if (clean.empty()) return 0;
            size_t offset = static_cast<size_t>(clean.data() - xsd_src.data());
            return sym_table.intern(xsd_src, offset, offset + clean.size());
        }

        constexpr void on_enter(size_t /*u*/, const TagVertex& tag, size_t /*child_count*/) noexcept {
            std::u8string_view local = tag.local_name(xsd_src);

            if (local == u8"schema") {
                schema.target_namespace = tag.find_attribute(xsd_src, u8"targetNamespace");
            } else if (local == u8"element") {
                std::u8string_view name_attr = tag.find_attribute(xsd_src, u8"name");
                std::u8string_view ref_attr  = tag.find_attribute(xsd_src, u8"ref");
                std::u8string_view raw_name  = !name_attr.empty() ? name_attr : ref_attr;

                if (!raw_name.empty()) {
                    uint16_t elem_id = intern_clean(schema.elements, raw_name);

                    if (!enclosing_element_stack.empty()) {
                        uint16_t parent_id = enclosing_element_stack.back();
                        if (parent_id > 0 && parent_id < MaxElements && elem_id < MaxElements) {
                            schema.allowed_children[parent_id][elem_id] = true;
                        }
                    } else if (!enclosing_type_stack.empty()) {
                        uint16_t parent_type_id = enclosing_type_stack.back();
                        if (parent_type_id > 0 && parent_type_id < MaxTypes && elem_id < MaxElements) {
                            relations.type_allowed_children[parent_type_id][elem_id] = true;
                        }
                    }

                    std::u8string_view type_attr = tag.find_attribute(xsd_src, u8"type");
                    if (!type_attr.empty() && elem_id > 0 && elem_id < MaxElements) {
                        relations.element_type[elem_id] = intern_clean(schema.types, type_attr);
                    }

                    enclosing_element_stack.push(elem_id);
                }
            } else if (local == u8"complexType" || local == u8"simpleType") {
                std::u8string_view type_name = tag.find_attribute(xsd_src, u8"name");
                if (!type_name.empty()) {
                    uint16_t type_id = intern_clean(schema.types, type_name);
                    enclosing_type_stack.push(type_id);
                }
            } else if (local == u8"extension") {
                std::u8string_view base_attr = tag.find_attribute(xsd_src, u8"base");
                if (!base_attr.empty() && !enclosing_type_stack.empty()) {
                    uint16_t derived_id = enclosing_type_stack.back();
                    if (derived_id > 0 && derived_id < MaxTypes) {
                        relations.type_base[derived_id] = intern_clean(schema.types, base_attr);
                    }
                }
            }
        }

        constexpr void on_exit(size_t /*u*/, const TagVertex& tag, size_t /*child_count*/) noexcept {
            std::u8string_view local = tag.local_name(xsd_src);
            if (local == u8"element") {
                std::u8string_view name_attr = tag.find_attribute(xsd_src, u8"name");
                std::u8string_view ref_attr  = tag.find_attribute(xsd_src, u8"ref");
                if ((!name_attr.empty() || !ref_attr.empty()) && !enclosing_element_stack.empty()) {
                    enclosing_element_stack.pop();
                }
            } else if (local == u8"complexType" || local == u8"simpleType") {
                std::u8string_view type_name = tag.find_attribute(xsd_src, u8"name");
                if (!type_name.empty() && !enclosing_type_stack.empty()) {
                    enclosing_type_stack.pop();
                }
            }
        }
    };

public:
    template <size_t N>
    [[nodiscard]] static consteval auto bake(const char8_t (&xsd_buf)[N]) noexcept {
        const size_t len = (N > 0 && xsd_buf[N - 1] == u8'\0') ? (N - 1) : N;
        return bake(std::u8string_view{xsd_buf, len});
    }

    [[nodiscard]] static consteval auto bake(std::u8string_view xsd_src) noexcept {
        CompiledXsdSchema<MaxElements, MaxTypes> schema{};
        schema.xsd_source_ = xsd_src;

        auto xsd_graph = XsdBinderType::build_dag(xsd_src);
        const auto& verts = std::get<0>(xsd_graph);
        const auto& edgs  = std::get<1>(xsd_graph);

        if (!verts.empty()) {
            TypeRelationTable relations{};
            DfsXsdEmitter emitter{
                .xsd_src = xsd_src,
                .schema = schema,
                .relations = relations
            };
            cairns::dfs(verts, edgs, emitter, 0);

            // Propagate <xs:extension base="..."> child elements up the type hierarchy
            bool changed = true;
            while (changed) {
                changed = false;
                for (size_t tid = 1; tid < MaxTypes; ++tid) {
                    uint16_t base_id = relations.type_base[tid];
                    if (base_id > 0 && base_id < MaxTypes) {
                        for (size_t cid = 1; cid < MaxElements; ++cid) {
                            if (relations.type_allowed_children[base_id][cid] &&
                                !relations.type_allowed_children[tid][cid]) {
                                relations.type_allowed_children[tid][cid] = true;
                                changed = true;
                            }
                        }
                    }
                }
            }

            // Link element -> named complexType -> allowed child elements
            for (size_t eid = 1; eid < MaxElements; ++eid) {
                uint16_t tid = relations.element_type[eid];
                if (tid > 0 && tid < MaxTypes) {
                    for (size_t cid = 1; cid < MaxElements; ++cid) {
                        if (relations.type_allowed_children[tid][cid]) {
                            schema.allowed_children[eid][cid] = true;
                        }
                    }
                }
            }
        }
        return schema;
    }
};

} // namespace sylvanmats::io::xml
