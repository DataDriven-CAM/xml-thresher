
#define DOCTEST_CONFIG_TREAT_CHAR_STAR_AS_STRING
#include <cstdio>
#include <doctest/doctest.h>
#include <iostream>
#include <ranges>
#include <string>
#include <string_view>
#include <chrono>
#include <locale>
#include <codecvt>
#include <concepts>
#include <fstream>
#include <regex>
#include <filesystem>

#define protected public

#include "io/xml/Path.h"
#include "io/xml/Binder.h"

#include "parse/G4Reader.h"
#include "primeval/ParserGenerator.h"
#include "primeval/ParserStream.h"

void handle_contract_violation(const std::contracts::contract_violation& violation) noexcept {
    std::fprintf(
        stdout,
        "Contract violation in %s:%u: %s\n",
        violation.location().file_name(),
        violation.location().line(),
        violation.comment()
    );
    std::cout<<"handle_contract_violation: "<<std::endl;
    std::fflush(stdout);
    std::abort();
}

TEST_SUITE("paths"){
TEST_CASE("test path as container")
{
//    static_assert(std::copy_constructible<sylvanmats::io::xml::Path<std::u16string>>);
//    static_assert(std::input_or_output_iterator<sylvanmats::io::xml::Path<std::u16string>>::iterator);
    // std::wstring_convert<deletable_facet<std::codecvt<char16_t, char, std::mbstate_t>>, char16_t> cv;
    sylvanmats::io::xml::Path<std::u16string> path(u"/xsd:schema/xsd:element[@name]");
    CHECK_EQ(path.size(), 2);
    sylvanmats::io::xml::Path<std::u16string>&& path2=u"/xsd:schema/xsd:element[@name]"_xp;
    CHECK_EQ(path2.size(), 2);
    for(sylvanmats::io::xml::Path<std::u16string>::iterator it=path2.begin();it!=path2.end();it++){
        //std::cout<<" "<<cv.to_bytes(*it)<<std::endl;
    }
}

TEST_CASE("test xpath3.1 parsing"){
    std::u8string expr=u8"/pt:elements/pt:element[@symbol='C']";
    static constexpr char8_t g4LexerBuf[] = {
        #embed "XPath31Lexer.g4"
    };
    static constexpr char8_t g4ParserBuf[] = {
        #embed "XPath31Parser.g4"
    };

    static constexpr auto lexerAST  = sylvanmats::antlr4::parse::G4Reader::bake(g4LexerBuf);
    static constexpr auto parserAST = sylvanmats::antlr4::parse::G4Reader::bake(g4ParserBuf);

    static constexpr auto compiledLexer =
        sylvanmats::primeval::LexerGenerator<>::generate(g4LexerBuf, lexerAST);
    static constexpr auto compiledParser =
        sylvanmats::primeval::ParserGenerator<>::generate(
            g4ParserBuf, parserAST, g4LexerBuf, compiledLexer
        );

    constexpr std::u8string_view lexerSrc{g4LexerBuf, sizeof(g4LexerBuf)};
    constexpr std::u8string_view parserSrc{g4ParserBuf, sizeof(g4ParserBuf)};
    static constexpr uint16_t RULE_XPATH = compiledParser.rule_id<"xpath">(parserSrc);

    sylvanmats::primeval::LexerStream lexStream(compiledLexer, lexerSrc, expr);
    sylvanmats::primeval::ParserStream parserStream(compiledParser, lexStream);

    bool ok = false;
    auto cst = parserStream.parse_cst(RULE_XPATH, ok);
if (!ok) {
    auto ft = parserStream.furthest_token();
    std::string_view sv(reinterpret_cast<const char*>(ft.text.data()), ft.text.size());
    MESSAGE("Failed at token index=", parserStream.furthest_token_index(),
            " kind=", ft.kind, " text='", sv, "'");
}
    REQUIRE(ok);

    const auto& vertices = std::get<0>(cst);
    const auto& edges    = std::get<1>(cst);
    CHECK(!vertices.empty());
    CHECK(edges.size() + 1 == vertices.size()); // Tree invariant: E = V - 1

    // Walk the resulting CST directly with cairns::dfs / cairns::graph_printer
    auto rendered = cairns::render_graph<131072>(vertices, edges, 0);
    CHECK(!rendered.empty());

    CHECK_EQ(rendered.size(), 15830);
    CHECK_EQ(vertices.size(), 99);
    CHECK_EQ(edges.size(), 98);
 }

TEST_CASE("test xpath3.1 expressions"){
    static constexpr char8_t g4LexerBuf[] = {
        #embed "XPath31Lexer.g4"
    };
    static constexpr char8_t g4ParserBuf[] = {
        #embed "XPath31Parser.g4"
    };

    static constexpr auto lexerAST  = sylvanmats::antlr4::parse::G4Reader::bake(g4LexerBuf);
    static constexpr auto parserAST = sylvanmats::antlr4::parse::G4Reader::bake(g4ParserBuf);

    static constexpr auto compiledLexer =
        sylvanmats::primeval::LexerGenerator<>::generate(g4LexerBuf, lexerAST);
    static constexpr auto compiledParser =
        sylvanmats::primeval::ParserGenerator<>::generate(
            g4ParserBuf, parserAST, g4LexerBuf, compiledLexer
        );

    constexpr std::u8string_view lexerSrc{g4LexerBuf, sizeof(g4LexerBuf)};
    constexpr std::u8string_view parserSrc{g4ParserBuf, sizeof(g4ParserBuf)};
    static constexpr uint16_t RULE_XPATH = compiledParser.rule_id<"xpath">(parserSrc);
    std::filesystem::path expressionsPath="../cpp_modules/grammars-v4/xpath/xpath31/examples/expressions.txt";
    std::error_code ec;
    const std::uintmax_t file_size = std::filesystem::file_size(expressionsPath, ec);
    if (ec) {
        throw std::filesystem::filesystem_error("Failed to query file size", expressionsPath, ec);
    }
    std::unique_ptr<std::FILE, decltype(&std::fclose)> file(
        std::fopen(expressionsPath.c_str(), "rb"),
        &std::fclose
    );
    if (!file) {
        throw std::runtime_error("Failed to open file: " + expressionsPath.display_string());
    }

    std::u8string content{};
    content.resize_and_overwrite(
        static_cast<std::size_t>(file_size),
        [&](char8_t* buf, std::size_t count) noexcept -> std::size_t {
            // char8_t* converts implicitly to void*—no reinterpret_cast needed
            return std::fread(buf, sizeof(char8_t), count, file.get());
        }
    );

    if (std::ferror(file.get())) {
        throw std::runtime_error("Error reading file: " + expressionsPath.display_string());
    }
    auto start = std::chrono::high_resolution_clock::now();
    size_t count=0;
    size_t successful=0;
    double xpathTime=0.0;
    for (auto line_range : content | std::views::split(u8'\n')) {
        std::u8string_view line(line_range.begin(), line_range.end());
        if (!line.empty() && line.back() == u8'\r') line.remove_suffix(1);
        while (!line.empty() && (line.back() == u8' ' || line.back() == u8'\t')) line.remove_suffix(1);
        if (!line.empty() && line.back() == u8';') line.remove_suffix(1);
        if (line.empty()) continue;
        count++;
        //std::cout << line << '\n';
        try{
            auto startXPath = std::chrono::high_resolution_clock::now();
            sylvanmats::primeval::LexerStream lexStream(compiledLexer, lexerSrc, line);
            sylvanmats::primeval::ParserStream parserStream(compiledParser, lexStream);

            bool ok = false;
            auto cst = parserStream.parse_cst(RULE_XPATH, ok);
            auto endXPath = std::chrono::high_resolution_clock::now();

            if (!ok) {
                auto ft = parserStream.furthest_token();
                std::string_view sv(reinterpret_cast<const char*>(ft.text.data()), ft.text.size());
                std::string_view lineSv(reinterpret_cast<const char*>(line.data()), line.size());
                std::string_view tokSv(reinterpret_cast<const char*>(ft.text.data()), ft.text.size());
                MESSAGE(lineSv, " failed at token index=", parserStream.furthest_token_index(),
                        " kind=", ft.kind, " text='", tokSv, "'");            }
            else{
                successful++;
            }
            xpathTime+=std::chrono::duration_cast<std::chrono::nanoseconds>(endXPath-startXPath).count()*1.0e-9;
        }
        catch(std::exception ex){
            std::cout<<" "<<ex.what()<<std::endl;
        }
    }
    auto end = std::chrono::high_resolution_clock::now();
    std::cout<<successful<<" out of "<<count<<std::endl;
    std::cout << "xpath3.1 expressions time: " << xpathTime<<"s loop time: "<<std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count()*1.0e-9 << "s\n";
}

}