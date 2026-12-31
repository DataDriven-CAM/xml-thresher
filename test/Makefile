
-include build/src/io/xml/Binder.d
-include build/src/io/xml/Path.d
-include build/src/xml_xpath_test.d

MODULE_DIRECTORY ?= ../cpp_modules/
OPT_FLAGS ?= -O3 -fhardened

all: LDFLAGS= -fuse-ld=gold -L../ -lxmlthresher -ldl -pthread 
all: build/src/binding_test.o build/src/metaphrase_test.o build/src/morphing_test.o build/src/path_test.o build/src/xml_xpath_test.o build/src/test.o
	$(CXX) $(LDFLAGS) -o test $(wildcard build/src/*.o) 

build/src/binding_test.o: CXXFLAGS= -DNDEBUG $(OPT_FLAGS) -pthread -std=c++26 -fcontracts -freflection -I../include -I../external/cairns/include -I$(MODULE_DIRECTORY)/doctest -I../src -I../src/parsing -I$(MODULE_DIRECTORY)/mio/include -I$(MODULE_DIRECTORY)/expected/include -I$(MODULE_DIRECTORY)/graph-v3/include -I$(MODULE_DIRECTORY)/fmt/dist/include -I$(MODULE_DIRECTORY)/zlib/dist/include -I$(MODULE_DIRECTORY)/antlr4-thresher/include -MMD -Wl,--allow-multiple-definition
build/src/binding_test.o: src/binding_test.cpp
	$(CXX) $(CXXFLAGS) -c -o build/src/binding_test.o src/binding_test.cpp

build/src/metaphrase_test.o: CXXFLAGS= -DNDEBUG $(OPT_FLAGS) -pthread -std=c++26 -fcontracts -freflection -I../include -I$(MODULE_DIRECTORY)/doctest -I../src -I../src/parsing -I$(MODULE_DIRECTORY)/mio/include -I$(MODULE_DIRECTORY)/expected/include -I$(MODULE_DIRECTORY)/graph-v3/include -I$(MODULE_DIRECTORY)/fmt/dist/include -I$(MODULE_DIRECTORY)/zlib/dist/include -I$(MODULE_DIRECTORY)/antlr4-thresher/include -MMD -Wl,--allow-multiple-definition
build/src/metaphrase_test.o: src/metaphrase_test.cpp
	$(CXX) $(CXXFLAGS) -c -o build/src/metaphrase_test.o src/metaphrase_test.cpp

build/src/morphing_test.o: CXXFLAGS= -DNDEBUG $(OPT_FLAGS) -pthread -std=c++26 -fcontracts -freflection -I../include -I../external/cairns/include -I$(MODULE_DIRECTORY)/doctest -I../src -I../src/parsing -I$(MODULE_DIRECTORY)/mio/include -I$(MODULE_DIRECTORY)/expected/include -I$(MODULE_DIRECTORY)/graph-v3/include -I$(MODULE_DIRECTORY)/fmt/dist/include -I$(MODULE_DIRECTORY)/zlib/dist/include -I$(MODULE_DIRECTORY)/antlr4-thresher/include -MMD -Wl,--allow-multiple-definition
build/src/morphing_test.o: src/morphing_test.cpp
	$(CXX) $(CXXFLAGS) -c -o build/src/morphing_test.o src/morphing_test.cpp

build/src/path_test.o: CXXFLAGS= -fconcepts-diagnostics-depth=2 -DNDEBUG $(OPT_FLAGS) -pthread -std=c++26  -fcontracts -freflection -fconstexpr-ops-limit=134217728 --embed-dir=$(MODULE_DIRECTORY)/grammars-v4/antlr/antlr4 --embed-dir=$(MODULE_DIRECTORY)/grammars-v4/xpath/xpath31 -I../include -I../src -I../include/io/xpath -I../external/cairns/include -I$(MODULE_DIRECTORY)/doctest -I$(MODULE_DIRECTORY)/mio/include -I$(MODULE_DIRECTORY)/expected/include -I$(MODULE_DIRECTORY)/graph-v3/include -I$(MODULE_DIRECTORY)/zlib/dist/include -I$(MODULE_DIRECTORY)/antlr4-thresher/include -MMD -Wl,--allow-multiple-definition
build/src/path_test.o: src/path_test.cpp
	$(CXX) $(CXXFLAGS) -c -o build/src/path_test.o src/path_test.cpp

build/src/xml_xpath_test.o: CXXFLAGS= -fconcepts-diagnostics-depth=2 -DNDEBUG $(OPT_FLAGS) -pthread -std=c++26  -fcontracts -freflection -fconstexpr-ops-limit=134217728 --embed-dir=$(PWD)/examples --embed-dir=$(PWD)/examples/graphml --embed-dir=$(MODULE_DIRECTORY)/crossref-schema/schemas --embed-dir=$(MODULE_DIRECTORY)/openff-forcefields/openforcefields/offxml --embed-dir=$(MODULE_DIRECTORY)/grammars-v4/antlr/antlr4 --embed-dir=$(MODULE_DIRECTORY)/grammars-v4/xpath/xpath31 -I../include -I../src -I../include/io/xpath -I../external/cairns/include -I$(MODULE_DIRECTORY)/doctest -I$(MODULE_DIRECTORY)/mio/include -I$(MODULE_DIRECTORY)/expected/include -I$(MODULE_DIRECTORY)/graph-v3/include -I$(MODULE_DIRECTORY)/zlib/dist/include -I$(MODULE_DIRECTORY)/antlr4-thresher/include -MMD -Wl,--allow-multiple-definition
build/src/xml_xpath_test.o: src/xml_xpath_test.cpp
	$(CXX) $(CXXFLAGS) -c -o build/src/xml_xpath_test.o src/xml_xpath_test.cpp

build/src/test.o: CXXFLAGS= -DNDEBUG $(OPT_FLAGS) -pthread -std=c++26 -fcontracts -freflection -I../include -I../external/cairns/include -I../src -I$(MODULE_DIRECTORY)/doctest -I$(MODULE_DIRECTORY)/mio/include -I$(MODULE_DIRECTORY)/expected/include -I$(MODULE_DIRECTORY)/graph-v3/include -I$(MODULE_DIRECTORY)/zlib/dist/include -MMD -I$(MODULE_DIRECTORY)/antlr4-thresher/include -Wl,--allow-multiple-definition
build/src/test.o: src/test.cpp
	$(CXX) $(CXXFLAGS) -c -o build/src/test.o src/test.cpp 

clean:
