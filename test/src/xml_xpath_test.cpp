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

#include "io/xml/XPathStreamEvaluator.h"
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

TEST_CASE("Compile-time XSD binding and XPath 3.1 evaluation for Sitemap, Siteindex, GPX, and GraphML") {
    static constexpr char8_t g4LexerBuf[] = {
        #embed "XPath31Lexer.g4"
    };
    static constexpr char8_t g4ParserBuf[] = {
        #embed "XPath31Parser.g4"
    };
    static constexpr char8_t sitemapXsdBuf[] = {
        #embed "sitemap.xsd"
    };
    static constexpr char8_t siteindexXsdBuf[] = {
        #embed "siteindex.xsd"
    };
    static constexpr char8_t gpxXsdBuf[] = {
        #embed "gpx.xsd"
    };
    static constexpr char8_t graphmlXsdBuf[] = {
        #embed "graphml-structure.xsd"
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

    // 2. Bake the four compact XSDs into .rodata at consteval time
    static constexpr auto sitemapSchema =
        sylvanmats::io::xml::XsdCompiler<512, 512, 64, 64>::bake(sitemapXsdBuf);
    static constexpr auto siteindexSchema =
        sylvanmats::io::xml::XsdCompiler<256, 256, 32, 32>::bake(siteindexXsdBuf);
    static constexpr auto gpxSchema =
        sylvanmats::io::xml::XsdCompiler<1024, 1024, 128, 128>::bake(gpxXsdBuf);
    static constexpr auto graphmlSchema =
        sylvanmats::io::xml::XsdCompiler<1024, 1024, 128, 128>::bake(graphmlXsdBuf);

        auto to_str = [](std::u8string_view sv) {
            return std::string(reinterpret_cast<const char*>(sv.data()), sv.size());
        };
    STATIC_CHECK(sitemapSchema.target_namespace == u8"http://www.sitemaps.org/schemas/sitemap/0.9");
    STATIC_CHECK(siteindexSchema.target_namespace == u8"http://www.sitemaps.org/schemas/sitemap/0.9");
    STATIC_CHECK(gpxSchema.target_namespace == u8"http://www.topografix.com/GPX/1/1");
    STATIC_CHECK(graphmlSchema.target_namespace == u8"http://graphml.graphdrawing.org/xmlns");

    SUBCASE("sitemap.xsd - compile-time hierarchy and XPath 3.1 URL extraction") {
        static constexpr uint16_t ID_URLSET     = sitemapSchema.elements.id_of<"urlset">(sitemapSchema.xsd_source_);
        static constexpr uint16_t ID_URL        = sitemapSchema.elements.id_of<"url">(sitemapSchema.xsd_source_);
        static constexpr uint16_t ID_LOC        = sitemapSchema.elements.id_of<"loc">(sitemapSchema.xsd_source_);
        static constexpr uint16_t ID_CHANGEFREQ = sitemapSchema.elements.id_of<"changefreq">(sitemapSchema.xsd_source_);
        static constexpr uint16_t ID_PRIORITY   = sitemapSchema.elements.id_of<"priority">(sitemapSchema.xsd_source_);

        STATIC_CHECK(ID_URLSET != 0);
        STATIC_CHECK(sitemapSchema.is_valid_child(ID_URLSET, ID_URL));
        STATIC_CHECK(sitemapSchema.is_valid_child(ID_URL, ID_LOC));
        STATIC_CHECK(sitemapSchema.is_valid_child(ID_URL, ID_CHANGEFREQ));
        STATIC_CHECK(sitemapSchema.is_valid_child(ID_URL, ID_PRIORITY));

        static constexpr auto q_weekly_loc = bake_xpath_query(
            u8"//url[changefreq='weekly']/loc",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );
        static constexpr auto q_priority = bake_xpath_query(
            u8"//url/priority",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );

        constexpr std::u8string_view sampleSitemap =
            u8R"(<?xml version="1.0" encoding="UTF-8"?>
<urlset xmlns="http://sitemaps.org">
  <url>
    <loc>https://example.org</loc>
    <lastmod>2026-12-30</lastmod>
    <changefreq>weekly</changefreq>
    <priority>0.8</priority>
  </url>
  <url>
    <loc>https://example.org</loc>
    <changefreq>yearly</changefreq>
    <priority>0.2</priority>
  </url>
</urlset>)";

        sylvanmats::io::xml::Binder<64, 64, 8, 16> binder(sampleSitemap, &sitemapSchema);
        REQUIRE(binder.vertices().size() >= 9);
        CHECK(binder.vertices()[0].xsd_element_id == ID_URLSET);
        CHECK(binder.vertices()[1].xsd_element_id == ID_URL);

        cairns::fixed_stack<std::u8string_view, 4> weeklyLocs{};
        binder.query(q_weekly_loc, [&](auto, auto, std::u8string_view txt) {
            weeklyLocs.push(txt);
        });
        REQUIRE(weeklyLocs.size() == 1);
        CHECK(weeklyLocs[0] == u8"https://example.org");

        cairns::fixed_stack<std::u8string_view, 4> priorities{};
        binder.query(q_priority, [&](auto, auto, std::u8string_view txt) {
            priorities.push(txt);
        });
        REQUIRE(priorities.size() == 2);
        CHECK(priorities[0] == u8"0.8");
        CHECK(priorities[1] == u8"0.2");
    }

    SUBCASE("siteindex.xsd - xs:all unordered children and XPath 3.1 child sitemap lookup") {
        static constexpr uint16_t ID_SITEMAPINDEX = siteindexSchema.elements.id_of<"sitemapindex">(siteindexSchema.xsd_source_);
        static constexpr uint16_t ID_SITEMAP      = siteindexSchema.elements.id_of<"sitemap">(siteindexSchema.xsd_source_);
        static constexpr uint16_t ID_LOC          = siteindexSchema.elements.id_of<"loc">(siteindexSchema.xsd_source_);
        static constexpr uint16_t ID_LASTMOD      = siteindexSchema.elements.id_of<"lastmod">(siteindexSchema.xsd_source_);

        STATIC_CHECK(ID_SITEMAPINDEX != 0);
        STATIC_CHECK(siteindexSchema.is_valid_child(ID_SITEMAPINDEX, ID_SITEMAP));
        STATIC_CHECK(siteindexSchema.is_valid_child(ID_SITEMAP, ID_LOC));
        STATIC_CHECK(siteindexSchema.is_valid_child(ID_SITEMAP, ID_LASTMOD));

        static constexpr auto q_locs = bake_xpath_query(
            u8"//sitemapindex/sitemap/loc",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );

        // Intentionally reversed <lastmod> / <loc> order to exercise xs:all
        constexpr std::u8string_view sampleSiteindex =
            u8R"(<?xml version="1.0" encoding="UTF-8"?>
<sitemapindex xmlns="http://sitemaps.org">
  <sitemap>
    <lastmod>2026-12-01T00:00:00+00:00</lastmod>
    <loc>https://example.org</loc>
  </sitemap>
  <sitemap>
    <loc>https://example.org</loc>
    <lastmod>2026-12-30T12:00:00+00:00</lastmod>
  </sitemap>
</sitemapindex>)";

        sylvanmats::io::xml::Binder<64, 64, 8, 16> binder(sampleSiteindex, &siteindexSchema);
        REQUIRE(binder.vertices().size() >= 7);
        CHECK(binder.vertices()[0].xsd_element_id == ID_SITEMAPINDEX);

        cairns::fixed_stack<std::u8string_view, 4> locs{};
        binder.query(q_locs, [&](auto, auto, std::u8string_view txt) {
            locs.push(txt);
        });
        REQUIRE(locs.size() == 2);
        CHECK(locs[0] == u8"https://example.org");
        CHECK(locs[1] == u8"https://example.org");
    }

    SUBCASE("gpx.xsd - attribute predicates and waypoint elevation extraction") {
        static constexpr uint16_t ID_GPX  = gpxSchema.elements.id_of<"gpx">(gpxSchema.xsd_source_);
        static constexpr uint16_t ID_WPT  = gpxSchema.elements.id_of<"wpt">(gpxSchema.xsd_source_);
        static constexpr uint16_t ID_ELE  = gpxSchema.elements.id_of<"ele">(gpxSchema.xsd_source_);
        static constexpr uint16_t ID_NAME = gpxSchema.elements.id_of<"name">(gpxSchema.xsd_source_);

        STATIC_CHECK(ID_GPX != 0);
        STATIC_CHECK(gpxSchema.is_valid_child(ID_GPX, ID_WPT));
        STATIC_CHECK(gpxSchema.is_valid_child(ID_WPT, ID_ELE));
        STATIC_CHECK(gpxSchema.is_valid_child(ID_WPT, ID_NAME));

        static constexpr auto q_summit_wpt = bake_xpath_query(
            u8"//gpx/wpt[@lat='40.7934']",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );
        static constexpr auto q_summit_ele = bake_xpath_query(
            u8"//gpx/wpt[@lat='40.7934']/ele",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );

        constexpr std::u8string_view sampleGpx =
            u8R"(<?xml version="1.0" encoding="UTF-8"?>
<gpx xmlns="http://topografix.com" version="1.1" creator="xml-thresher">
  <wpt lat="40.7934" lon="-77.8600">
    <ele>352.0</ele>
    <name>State College</name>
  </wpt>
  <wpt lat="40.8210" lon="-77.9012">
    <ele>510.5</ele>
    <name>Ridge Overlook</name>
  </wpt>
</gpx>)";

        sylvanmats::io::xml::Binder<64, 64, 8, 16> binder(sampleGpx, &gpxSchema);
        REQUIRE(binder.vertices().size() >= 7);
        CHECK(binder.vertices()[0].xsd_element_id == ID_GPX);

        std::u8string_view matchedLon{};
        binder.query(q_summit_wpt, [&](auto, std::span<const sylvanmats::xml::XmlAttributeView> attrs, auto) {
            for (const auto& a : attrs) {
                if (a.name == u8"lon") matchedLon = a.value;
            }
        });
        CHECK(matchedLon == u8"-77.8600");

        std::u8string_view matchedEle{};
        binder.query(q_summit_ele, [&](auto, auto, std::u8string_view txt) {
            matchedEle = txt;
        });
        CHECK(matchedEle == u8"352.0");
    }

    SUBCASE("graphml-structure.xsd - graph nodes, edges, and typed data attributes") {
        static constexpr uint16_t ID_GRAPHML = graphmlSchema.elements.id_of<"graphml">(graphmlSchema.xsd_source_);
        static constexpr uint16_t ID_GRAPH   = graphmlSchema.elements.id_of<"graph">(graphmlSchema.xsd_source_);
        static constexpr uint16_t ID_NODE    = graphmlSchema.elements.id_of<"node">(graphmlSchema.xsd_source_);
        static constexpr uint16_t ID_EDGE    = graphmlSchema.elements.id_of<"edge">(graphmlSchema.xsd_source_);
        static constexpr uint16_t ID_DATA    = graphmlSchema.elements.id_of<"data">(graphmlSchema.xsd_source_);

        STATIC_CHECK(ID_GRAPHML != 0);
        STATIC_CHECK(graphmlSchema.is_valid_child(ID_GRAPHML, ID_GRAPH));
        STATIC_CHECK(graphmlSchema.is_valid_child(ID_GRAPH, ID_NODE));
        STATIC_CHECK(graphmlSchema.is_valid_child(ID_GRAPH, ID_EDGE));
        STATIC_CHECK(graphmlSchema.is_valid_child(ID_NODE, ID_DATA));

        static constexpr auto q_directed_edges = bake_xpath_query(
            u8"//graph[@edgedefault='directed']/edge",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );
        static constexpr auto q_node_weight = bake_xpath_query(
            u8"//graph/node[@id='n1']/data[@key='d0']",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );

        constexpr std::u8string_view sampleGraphml =
            u8R"(<?xml version="1.0" encoding="UTF-8"?>
<graphml xmlns="http://graphdrawing.org">
  <key id="d0" for="node" attr.name="weight" attr.type="double"/>
  <graph id="G" edgedefault="directed">
    <node id="n0">
      <data key="d0">1.0</data>
    </node>
    <node id="n1">
      <data key="d0">2.5</data>
    </node>
    <edge id="e0" source="n0" target="n1"/>
  </graph>
</graphml>)";

        sylvanmats::io::xml::Binder<64, 64, 8, 16> binder(sampleGraphml, &graphmlSchema);
        REQUIRE(binder.vertices().size() >= 7);
        CHECK(binder.vertices()[0].xsd_element_id == ID_GRAPHML);
        CHECK(binder.vertices()[2].xsd_element_id == ID_GRAPH);

        std::u8string_view edgeSource{};
        std::u8string_view edgeTarget{};
        binder.query(q_directed_edges, [&](auto, std::span<const sylvanmats::xml::XmlAttributeView> attrs, auto) {
            for (const auto& a : attrs) {
                if (a.name == u8"source") edgeSource = a.value;
                if (a.name == u8"target") edgeTarget = a.value;
            }
        });
        CHECK(edgeSource == u8"n0");
        CHECK(edgeTarget == u8"n1");

        std::u8string_view n1Weight{};
        binder.query(q_node_weight, [&](auto, auto, std::u8string_view txt) {
            n1Weight = txt;
        });
        CHECK(n1Weight == u8"2.5");
    }

    SUBCASE("Negative validation - is_valid_child rejects invalid parent/child pairs at consteval time") {
        // Sitemap element IDs
        static constexpr uint16_t SM_URLSET   = sitemapSchema.elements.id_of<"urlset">(sitemapSchema.xsd_source_);
        static constexpr uint16_t SM_URL      = sitemapSchema.elements.id_of<"url">(sitemapSchema.xsd_source_);
        static constexpr uint16_t SM_LOC      = sitemapSchema.elements.id_of<"loc">(sitemapSchema.xsd_source_);
        static constexpr uint16_t SM_PRIORITY = sitemapSchema.elements.id_of<"priority">(sitemapSchema.xsd_source_);

        STATIC_CHECK(!sitemapSchema.is_valid_child(SM_URLSET, SM_LOC));      // <loc> cannot sit directly under <urlset>
        STATIC_CHECK(!sitemapSchema.is_valid_child(SM_URLSET, SM_PRIORITY)); // <priority> cannot sit directly under <urlset>
        STATIC_CHECK(!sitemapSchema.is_valid_child(SM_URL, SM_URLSET));      // inverted root/child hierarchy
        STATIC_CHECK(!sitemapSchema.is_valid_child(SM_LOC, SM_PRIORITY));    // simpleType leaf <loc> cannot contain children
        STATIC_CHECK(!sitemapSchema.is_valid_child(SM_URL, SM_URL));         // <url> is not recursive

        // Siteindex element IDs
        static constexpr uint16_t SI_INDEX   = siteindexSchema.elements.id_of<"sitemapindex">(siteindexSchema.xsd_source_);
        static constexpr uint16_t SI_SITEMAP = siteindexSchema.elements.id_of<"sitemap">(siteindexSchema.xsd_source_);
        static constexpr uint16_t SI_LOC     = siteindexSchema.elements.id_of<"loc">(siteindexSchema.xsd_source_);
        static constexpr uint16_t SI_LASTMOD = siteindexSchema.elements.id_of<"lastmod">(siteindexSchema.xsd_source_);

        STATIC_CHECK(!siteindexSchema.is_valid_child(SI_INDEX, SI_LOC));     // <loc> must be wrapped in <sitemap>
        STATIC_CHECK(!siteindexSchema.is_valid_child(SI_INDEX, SI_LASTMOD)); // <lastmod> must be wrapped in <sitemap>
        STATIC_CHECK(!siteindexSchema.is_valid_child(SI_LOC, SI_LASTMOD));   // leaf elements cannot nest

        // GPX 1.1 element IDs
        static constexpr uint16_t GPX_ROOT = gpxSchema.elements.id_of<"gpx">(gpxSchema.xsd_source_);
        static constexpr uint16_t GPX_WPT  = gpxSchema.elements.id_of<"wpt">(gpxSchema.xsd_source_);
        static constexpr uint16_t GPX_ELE  = gpxSchema.elements.id_of<"ele">(gpxSchema.xsd_source_);
        static constexpr uint16_t GPX_TRK  = gpxSchema.elements.id_of<"trk">(gpxSchema.xsd_source_);

        STATIC_CHECK(!gpxSchema.is_valid_child(GPX_ROOT, GPX_ELE));          // <ele> belongs under <wpt>/<trkpt>, not <gpx>
        STATIC_CHECK(!gpxSchema.is_valid_child(GPX_WPT, GPX_TRK));           // <trk> cannot nest inside <wpt>
        STATIC_CHECK(!gpxSchema.is_valid_child(GPX_ELE, GPX_WPT));           // scalar <ele> cannot contain <wpt>

        // GraphML element IDs
        static constexpr uint16_t GML_ROOT  = graphmlSchema.elements.id_of<"graphml">(graphmlSchema.xsd_source_);
        static constexpr uint16_t GML_GRAPH = graphmlSchema.elements.id_of<"graph">(graphmlSchema.xsd_source_);
        static constexpr uint16_t GML_NODE  = graphmlSchema.elements.id_of<"node">(graphmlSchema.xsd_source_);
        static constexpr uint16_t GML_EDGE  = graphmlSchema.elements.id_of<"edge">(graphmlSchema.xsd_source_);
        static constexpr uint16_t GML_DATA  = graphmlSchema.elements.id_of<"data">(graphmlSchema.xsd_source_);

        STATIC_CHECK(!graphmlSchema.is_valid_child(GML_NODE, GML_ROOT));     // <graphml> cannot nest inside <node>
        STATIC_CHECK(!graphmlSchema.is_valid_child(GML_NODE, GML_EDGE));     // <edge> cannot nest inside <node>
        STATIC_CHECK(!graphmlSchema.is_valid_child(GML_DATA, GML_NODE));     // <node> cannot nest inside <data>
        STATIC_CHECK(graphmlSchema.is_valid_child(GML_NODE, GML_GRAPH));     // nested subgraphs (<node><graph>...</graph></node>) are valid in GraphML!
        STATIC_CHECK(graphmlSchema.is_valid_child(0, GML_GRAPH));            // ID 0 is the unconstrained/xs:any wildcard
        STATIC_CHECK(graphmlSchema.is_valid_child(9999, GML_GRAPH));         // out-of-range ID safely falls back to true without OOB read
    }

    SUBCASE("Numeric range predicates (>, >=, <, <=, !=) on child elements and attributes") {
        // 1. Sitemap child-element decimal comparisons
        static constexpr auto q_high_priority = bake_xpath_query(
            u8"//url[priority >= 0.5]/loc",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );
        static constexpr auto q_low_priority = bake_xpath_query(
            u8"//url[priority < 0.5]/loc",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );
        static constexpr auto q_not_default_priority = bake_xpath_query(
            u8"//url[priority != 0.5]/loc",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );

        constexpr std::u8string_view numericSitemap =
            u8R"(<?xml version="1.0" encoding="UTF-8"?>
<urlset xmlns="http://sitemaps.org">
  <url>
    <loc>https://example.org</loc>
    <priority>0.9</priority>
  </url>
  <url>
    <loc>https://example.org</loc>
    <priority>0.5</priority>
  </url>
  <url>
    <loc>https://example.org</loc>
    <priority>0.2</priority>
  </url>
</urlset>)";

        sylvanmats::io::xml::Binder<64, 64, 8, 16> smBinder(numericSitemap, &sitemapSchema);

        cairns::fixed_stack<std::u8string_view, 4> highLocs{};
        smBinder.query(q_high_priority, [&](auto, auto, std::u8string_view txt) { highLocs.push(txt); });
        REQUIRE(highLocs.size() == 2);
        CHECK(highLocs[0] == u8"https://example.org");
        CHECK(highLocs[1] == u8"https://example.org");

        cairns::fixed_stack<std::u8string_view, 4> lowLocs{};
        smBinder.query(q_low_priority, [&](auto, auto, std::u8string_view txt) { lowLocs.push(txt); });
        REQUIRE(lowLocs.size() == 1);
        CHECK(lowLocs[0] == u8"https://example.org");

        cairns::fixed_stack<std::u8string_view, 4> nonDefaultLocs{};
        smBinder.query(q_not_default_priority, [&](auto, auto, std::u8string_view txt) { nonDefaultLocs.push(txt); });
        REQUIRE(nonDefaultLocs.size() == 2);
        CHECK(nonDefaultLocs[0] == u8"https://example.org");
        CHECK(nonDefaultLocs[1] == u8"https://example.org");

        // 2. GPX elevation (>) and attribute latitude (<=) comparisons
        static constexpr auto q_high_ele = bake_xpath_query(
            u8"//gpx/wpt[ele > 400]/name",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );
        static constexpr auto q_south_wpt = bake_xpath_query(
            u8"//gpx/wpt[@lat <= 40.80]/name",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );

        constexpr std::u8string_view numericGpx =
            u8R"(<?xml version="1.0" encoding="UTF-8"?>
<gpx xmlns="http://topografix.com" version="1.1" creator="xml-thresher">
  <wpt lat="40.7934" lon="-77.8600">
    <ele>352.0</ele>
    <name>Valley Floor</name>
  </wpt>
  <wpt lat="40.8000" lon="-77.8800">
    <ele>400.0</ele>
    <name>Mid Bench</name>
  </wpt>
  <wpt lat="40.8210" lon="-77.9012">
    <ele>510.5</ele>
    <name>Ridge Overlook</name>
  </wpt>
</gpx>)";

        sylvanmats::io::xml::Binder<64, 64, 8, 16> gpxBinder(numericGpx, &gpxSchema);

        cairns::fixed_stack<std::u8string_view, 4> above400{};
        gpxBinder.query(q_high_ele, [&](auto, auto, std::u8string_view txt) { above400.push(txt); });
        REQUIRE(above400.size() == 1);
        CHECK(above400[0] == u8"Ridge Overlook"); // 400.0 is strictly excluded by '>'

        cairns::fixed_stack<std::u8string_view, 4> southNames{};
        gpxBinder.query(q_south_wpt, [&](auto, auto, std::u8string_view txt) { southNames.push(txt); });
        REQUIRE(southNames.size() == 2);
        CHECK(southNames[0] == u8"Valley Floor");
        CHECK(southNames[1] == u8"Mid Bench");     // 40.8000 is included by '<='
        static constexpr auto q_west_wpt = bake_xpath_query(
            u8"//gpx/wpt[@lon < -77.87]/name",
            compiledParser, parserSrc, compiledLexer, lexerSrc
        );
        STATIC_CHECK(q_west_wpt.steps[1].predicates[0].rhs_negated);

        cairns::fixed_stack<std::u8string_view, 4> westNames{};
        gpxBinder.query(q_west_wpt, [&](auto, auto, std::u8string_view txt) { westNames.push(txt); });
        REQUIRE(westNames.size() == 2);
        CHECK(westNames[0] == u8"Mid Bench");
        CHECK(westNames[1] == u8"Ridge Overlook");
    }
}

}
