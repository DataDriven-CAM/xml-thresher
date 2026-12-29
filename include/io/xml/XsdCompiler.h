#pragma once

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

    struct DfsXsdEmitter {
        std::u8string_view xsd_src;
        CompiledXsdSchema<MaxElements, MaxTypes>& schema;
        cairns::fixed_stack<uint16_t, 64> enclosing_element_stack{};

        // In DfsXsdEmitter (include/io/xml/XsdCompiler.h):
        constexpr void on_enter(size_t /*u*/, const TagVertex& tag, size_t /*child_count*/) noexcept {
            std::u8string_view local = tag.local_name(xsd_src);

            if (local == u8"schema") {
                schema.target_namespace = tag.find_attribute(xsd_src, u8"targetNamespace");
            } else if (local == u8"element") {
                std::u8string_view name_attr = tag.find_attribute(xsd_src, u8"name");
                std::u8string_view ref_attr  = tag.find_attribute(xsd_src, u8"ref");
                std::u8string_view raw_name  = !name_attr.empty() ? name_attr : ref_attr;

                if (!raw_name.empty()) {
                    size_t colon = raw_name.find(u8':');
                    std::u8string_view clean_name = (colon != std::u8string_view::npos)
                        ? raw_name.substr(colon + 1) : raw_name;

                    size_t name_offset = static_cast<size_t>(clean_name.data() - xsd_src.data());
                    uint16_t elem_id = schema.elements.intern(
                        xsd_src, name_offset, name_offset + clean_name.size()
                    );

                    if (!enclosing_element_stack.empty()) {
                        uint16_t parent_id = enclosing_element_stack.back();
                        if (parent_id > 0 && parent_id < MaxElements && elem_id < MaxElements) {
                            schema.allowed_children[parent_id][elem_id] = true;
                        }
                    }
                    enclosing_element_stack.push(elem_id);
                }
            } else if (local == u8"complexType" || local == u8"simpleType") {
                std::u8string_view type_name = tag.find_attribute(xsd_src, u8"name");
                if (!type_name.empty()) {
                    size_t type_offset = static_cast<size_t>(type_name.data() - xsd_src.data());
                    schema.types.intern(xsd_src, type_offset, type_offset + type_name.size());
                }
            }
        }

        constexpr void on_exit(size_t /*u*/, const TagVertex& tag, size_t /*child_count*/) noexcept {
            if (tag.local_name(xsd_src) == u8"element") {
                std::u8string_view name_attr = tag.find_attribute(xsd_src, u8"name");
                std::u8string_view ref_attr  = tag.find_attribute(xsd_src, u8"ref");
                if ((!name_attr.empty() || !ref_attr.empty()) && !enclosing_element_stack.empty()) {
                    enclosing_element_stack.pop();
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
            DfsXsdEmitter emitter{.xsd_src = xsd_src, .schema = schema};
            cairns::dfs(verts, edgs, emitter, 0);
        }
        return schema;
    }
};

} // namespace sylvanmats::io::xml
