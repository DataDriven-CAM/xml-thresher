
#pragma once

#include <cstdio>
#include <string>
#include <string_view>
#include <functional>

#include <cairns/bit_set.h>

#include "io/xml/Binder.h"

namespace sylvanmats::io::xslt{
    class Morpher{
    protected:
        xml::Binder<64, 64, 8, 16> xmlBinder;
        xml::Binder<64, 64, 8, 16> xsltBinder;
    public:
        Morpher() = delete;
        template <typename XsdSchemaType = void>
        Morpher(std::string xmlPath, std::string xsltPath, const XsdSchemaType* xsd = nullptr) : xmlBinder (xml::Binder<64, 64, 8, 16>(xmlPath, xsd)), xsltBinder(xml::Binder<64, 64, 8, 16>(xsltPath, xsd)) {
        };
        Morpher(const Morpher& orig) = delete;
        virtual ~Morpher() = default;

        void operator()(std::function<void(std::u16string& utf16)> apply);
    };
}