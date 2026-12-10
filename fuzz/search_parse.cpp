// Fuzzes the HTML/JSON listing parser with arbitrary bodies.
//
// The parser turns untrusted pages into rows with std::regex selectors, so a
// crafted page must not crash, hang or overflow. Every built-in engine is
// tried, which also exercises each selector the catalogue ships.
#include "SearchEngine.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data,
                                      std::size_t size) {
    // The real client caps a response at 5 MiB; keeping the fuzz inputs much
    // smaller makes each execution fast enough to explore.
    if (size > 256 * 1024) return 0;
    const std::string body(reinterpret_cast<const char*>(data), size);

    static const std::vector<SearchEngine::Definition> engines =
        SearchEngine::builtinEngines();
    for (const SearchEngine::Definition& def : engines) {
        std::vector<SearchResult> rows;
        SearchEngine engine(def);
        engine.parse(body, rows);
    }
    return 0;
}
