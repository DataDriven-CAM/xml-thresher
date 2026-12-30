#define DOCTEST_CONFIG_TREAT_CHAR_STAR_AS_STRING
#include <doctest/doctest.h>

#ifndef DOCTEST_RUNTIME_STATIC_ASSERT
    #define STATIC_CHECK(...) \
        do { static_assert(__VA_ARGS__); CHECK(__VA_ARGS__); } while (false)
    #define STATIC_REQUIRE(...) \
        do { static_assert(__VA_ARGS__); REQUIRE(__VA_ARGS__); } while (false)
#else
    // Useful when debugging: lets the binary compile so doctest prints actual vs. expected values!
    #define STATIC_CHECK(...)   CHECK(__VA_ARGS__)
    #define STATIC_REQUIRE(...) REQUIRE(__VA_ARGS__)
#endif

#include <cstdint>
#include <span>
#include <string_view>

#include "parse/G4Reader.h"
#include "primeval/LexerGenerator.h"
#include "primeval/LexerStream.h"
#include "primeval/ParserGenerator.h"
#include "primeval/ParserStream.h"

#include "io/xml/XPathEvaluator.h"
#include "io/xml/Binder.h"
#include "io/xml/XsdCompiler.h"

namespace {

struct ExtractedBondParam {
    std::u8string_view id{};
    std::u8string_view smirks{};
    std::u8string_view length{};
    std::u8string_view k{};
};

template <size_t MaxSteps = 16, typename CompiledParserType, typename CompiledLexerType>
consteval auto bake_xpath_query(
    std::u8string_view xpath_expr,
    const CompiledParserType& compiled_parser,
    std::u8string_view parser_src,
    const CompiledLexerType& compiled_lexer,
    std::u8string_view lexer_src
) {
    uint16_t rule_xpath = compiled_parser.symbols.find(parser_src, std::u8string_view{u8"xpath"});
    sylvanmats::primeval::LexerStream lex(compiled_lexer, lexer_src, xpath_expr);
    sylvanmats::primeval::ParserStream parser(compiled_parser, lex);

    sylvanmats::xml::XPathCompiler<CompiledParserType, CompiledLexerType, MaxSteps> compiler(
        compiled_parser, compiled_lexer, parser_src, lexer_src
    );
    if (!parser.parse(rule_xpath, compiler)) {
        throw "Failed to compile XPath 3.1 expression at consteval time";
    }
    return compiler.query;
}

struct citation {
    std::string id{};
    std::string type{};
    std::string publisher{};
    std::string publisher_place{};
    std::string volume{};
    std::string edition{};
    std::string title{};
    std::vector<std::string> author{};
    struct {
        std::string date_parts{};
        std::string season{};
        std::string circa{};
        std::string literal{};
        std::string raw{};
    } issued{};
    std::string journalAbbreviation{};
    std::variant<int, std::string> number_of_pages{};
};

} // namespace

TEST_SUITE("xpaths"){
TEST_CASE("Compile-time XSD binding (Crossref 3.0) and XPath 3.1 extraction (OpenFF 2.3.0)") {
    static constexpr char8_t g4LexerBuf[] = {
        #embed "XPath31Lexer.g4"
    };
    static constexpr char8_t g4ParserBuf[] = {
        #embed "XPath31Parser.g4"
    };
    static constexpr char8_t crossrefXsdBuf[] = {
        #embed "crossref_query_output3.0.xsd"
    };
    static constexpr char8_t openffXmlBuf[] = {
        #embed "openff-2.3.0.offxml"
    };

    // 1. Bake ANTLR4 XPath 3.1 lexer & parser into .rodata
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

    // 2. Bake Crossref 3.0 XSD schema into .rodata at consteval time
    static constexpr auto crossrefSchema =
        sylvanmats::io::xml::XsdCompiler<2048, 2048, 256, 256>::bake(crossrefXsdBuf);

    static_assert(crossrefSchema.target_namespace == u8"http://www.crossref.org/qrschema/3.0");
    static constexpr uint16_t ID_CROSSREF_RESULT = crossrefSchema.elements.id_of<"crossref_result">(crossrefSchema.xsd_source_);
    static constexpr uint16_t ID_QUERY_RESULT    = crossrefSchema.elements.id_of<"query_result">(crossrefSchema.xsd_source_);
    static constexpr uint16_t ID_HEAD            = crossrefSchema.elements.id_of<"head">(crossrefSchema.xsd_source_);
    static constexpr uint16_t ID_BODY            = crossrefSchema.elements.id_of<"body">(crossrefSchema.xsd_source_);

    static_assert(ID_CROSSREF_RESULT != 0);
    static_assert(crossrefSchema.is_valid_child(ID_CROSSREF_RESULT, ID_QUERY_RESULT));
    static_assert(crossrefSchema.is_valid_child(ID_QUERY_RESULT, ID_HEAD));
    static_assert(crossrefSchema.is_valid_child(ID_QUERY_RESULT, ID_BODY));

    SUBCASE("Bind sample Crossref XML against compile-time XSD") {
        constexpr std::u8string_view sampleCrossrefXml =
            u8R"(<?xml version="1.0" encoding="UTF-8"?>
<crossref_result xmlns="http://crossref.org" version="3.0">
  <query_result>
    <head><doi_batch_id>batch_001</doi_batch_id></head>
    <body>
      <query status="resolved"><doi type="journal_article">10.1021/jacs.0c00001</doi></query>
    </body>
  </query_result>
</crossref_result>)";

        sylvanmats::io::xml::Binder<64, 64, 8, 16> crossrefBinder(sampleCrossrefXml, &crossrefSchema);
        REQUIRE(crossrefBinder.vertices().size() >= 6);
        CHECK(crossrefBinder.vertices()[0].xsd_element_id == ID_CROSSREF_RESULT);
        CHECK(crossrefBinder.vertices()[1].xsd_element_id == ID_QUERY_RESULT);
        CHECK(crossrefBinder.vertices()[2].xsd_element_id == ID_HEAD);
    }

    SUBCASE("Extract Crossref <journal_cite> fields into citation struct via consteval XPath 3.1") {
        static constexpr auto q_doi     = bake_xpath_query(u8"//journal_cite/doi", compiledParser, parserSrc, compiledLexer, lexerSrc);
        static constexpr auto q_title   = bake_xpath_query(u8"//journal_cite/article_title", compiledParser, parserSrc, compiledLexer, lexerSrc);
        static constexpr auto q_year    = bake_xpath_query(u8"//journal_cite/year", compiledParser, parserSrc, compiledLexer, lexerSrc);
        static constexpr auto q_volume  = bake_xpath_query(u8"//journal_cite/volume", compiledParser, parserSrc, compiledLexer, lexerSrc);
        static constexpr auto q_jabbr   = bake_xpath_query(u8"//journal_cite/journal_abbreviation", compiledParser, parserSrc, compiledLexer, lexerSrc);
        static constexpr auto q_surname = bake_xpath_query(u8"//journal_cite/contributors/contributor/surname", compiledParser, parserSrc, compiledLexer, lexerSrc);

        constexpr std::u8string_view crossrefCiteXml =
            u8R"(<?xml version="1.0" encoding="UTF-8"?>
    <crossref_result xmlns="http://crossref.org" version="3.0" xmlns:xsi="http://w3.org">
    <query_result>
        <head><doi_batch_id>batch_2026_12</doi_batch_id></head>
        <body>
        <forward_link doi="10.1021/jacs.0c00001">
            <journal_cite fl_count="12">
            <issn type="print">0002-7863</issn>
            <journal_title>Journal of the American Chemical Society</journal_title>
            <journal_abbreviation>J. Am. Chem. Soc.</journal_abbreviation>
            <article_title>Compile-Time XSD and XPath 3.1 Evaluation in C++26</article_title>
            <contributors>
                <contributor sequence="first" contributor_role="author">
                <given_name>Roger</given_name>
                <surname>Mats</surname>
                </contributor>
                <contributor sequence="additional" contributor_role="author">
                <given_name>Ada</given_name>
                <surname>Lovelace</surname>
                </contributor>
            </contributors>
            <volume>148</volume>
            <issue>4</issue>
            <first_page>1024</first_page>
            <year>2026</year>
            <publication_type>full_text</publication_type>
            <doi>10.1021/jacs.6c01024</doi>
            </journal_cite>
        </forward_link>
        </body>
    </query_result>
    </crossref_result>)";

        auto to_str = [](std::u8string_view sv) {
            return std::string(reinterpret_cast<const char*>(sv.data()), sv.size());
        };

        sylvanmats::io::xml::Binder<128, 128, 8, 16> citeBinder(crossrefCiteXml, &crossrefSchema);
        REQUIRE(!citeBinder.vertices().empty());

        citation csl{.type = "article-journal"};

        citeBinder.query(q_doi,     [&](auto, auto, std::u8string_view txt) { csl.id = to_str(txt); });
        citeBinder.query(q_title,   [&](auto, auto, std::u8string_view txt) { csl.title = to_str(txt); });
        citeBinder.query(q_year,    [&](auto, auto, std::u8string_view txt) { csl.issued.date_parts = "[[" + to_str(txt) + "]]"; });
        citeBinder.query(q_volume,  [&](auto, auto, std::u8string_view txt) { csl.volume = to_str(txt); });
        citeBinder.query(q_jabbr,   [&](auto, auto, std::u8string_view txt) { csl.journalAbbreviation = to_str(txt); });
        citeBinder.query(q_surname, [&](auto, auto, std::u8string_view txt) { csl.author.push_back(to_str(txt)); });

        CHECK(csl.id == "10.1021/jacs.6c01024");
        CHECK(csl.title == "Compile-Time XSD and XPath 3.1 Evaluation in C++26");
        CHECK(csl.issued.date_parts == "[[2026]]");
        CHECK(csl.volume == "148");
        CHECK(csl.journalAbbreviation == "J. Am. Chem. Soc.");
        REQUIRE(csl.author.size() == 2);
        CHECK(csl.author[0] == "Mats");
        CHECK(csl.author[1] == "Lovelace");
    }
    SUBCASE("Extract benzene bond parameters from openff-2.3.0.offxml via consteval XPath 3.1") {
        static constexpr auto q_cc = bake_xpath_query(
            u8"//Bonds/Bond[@smirks='[#6X3:1]:[#6X3:2]']",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );
        STATIC_CHECK(q_cc.steps.size() == 2);
        STATIC_CHECK(q_cc.steps[0].local_name == u8"Bonds");
        STATIC_CHECK(q_cc.steps[1].local_name == u8"Bond");
        STATIC_CHECK(q_cc.steps[1].predicates.size() == 1);
        STATIC_CHECK(q_cc.steps[1].predicates[0].lhs_name == u8"smirks");
        STATIC_CHECK(q_cc.steps[1].predicates[0].rhs_text == u8"[#6X3:1]:[#6X3:2]");
        static constexpr auto q_ch = bake_xpath_query(
            u8"//Bonds/Bond[@smirks='[#6X3:1]-[#1:2]']",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );

        constexpr std::u8string_view openffXml{openffXmlBuf, sizeof(openffXmlBuf)};
        sylvanmats::io::xml::Binder<4096, 4096, 32, 32> openffBinder(openffXml);
        REQUIRE(!openffBinder.vertices().empty());

        cairns::fixed_stack<ExtractedBondParam, 16> benzeneBonds{};
        auto collect_bond = [&](std::u8string_view /*elem*/,
                                std::span<const sylvanmats::xml::XmlAttributeView> attrs,
                                std::u8string_view /*attr_val*/) {
            ExtractedBondParam param{};
            for (const auto& a : attrs) {
                if (a.name == u8"id")     param.id     = a.value;
                if (a.name == u8"smirks") param.smirks = a.value;
                if (a.name == u8"length") param.length = a.value;
                if (a.name == u8"k")      param.k      = a.value;
            }
            benzeneBonds.push(param);
        };

        openffBinder.query(q_cc, collect_bond);
        openffBinder.query(q_ch, collect_bond);

        REQUIRE(benzeneBonds.size() == 2);

        // Aromatic C:C bond (b5)
        CHECK(benzeneBonds[0].id     == u8"b5");
        CHECK(benzeneBonds[0].smirks == u8"[#6X3:1]:[#6X3:2]");
        CHECK(!benzeneBonds[0].length.empty());
        CHECK(!benzeneBonds[0].k.empty());

        // Aromatic C-H bond (b85)
        CHECK(benzeneBonds[1].id     == u8"b85");
        CHECK(benzeneBonds[1].smirks == u8"[#6X3:1]-[#1:2]");
        CHECK(!benzeneBonds[1].length.empty());
        CHECK(!benzeneBonds[1].k.empty());
    }
}
}
