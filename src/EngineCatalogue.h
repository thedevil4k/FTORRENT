#ifndef ENGINECATALOGUE_H
#define ENGINECATALOGUE_H

#include "SearchEngine.h"

#include <string>
#include <vector>

/**
 * @brief The search engines the session runs, plus the file that can change
 * them.
 *
 * The built-in catalogue is compiled in, and it is what a fresh installation
 * uses. `engines.ini`, next to `settings.ini`, can add an engine, replace one
 * of the built-ins by name, or turn one off. The syntax is the one
 * SearchEngine::parseDefinition() already reads, so there is one parser rather
 * than a second one that can drift.
 *
 * A broken file never costs the user their search: a line that does not parse
 * is skipped, an entry with no name or no URL is ignored, and a file that
 * cannot be read at all leaves the built-in catalogue untouched. The reason is
 * kept so the search view can say why an engine the user expected is missing.
 *
 * The file is read at start-up, not watched: an edit takes effect on the next
 * run, which is the same rule the proxy and the interface binding follow.
 */
class EngineCatalogue {
public:
    struct Entry {
        SearchEngine::Definition definition;
        // True when this entry replaces or disables a built-in rather than
        // adding a new engine. Used by the view to say where it came from.
        bool fromFile = false;
    };

    struct Result {
        std::vector<Entry> engines;
        // Lines that looked like an entry but were not usable, with the line
        // number, so a typo is findable. Ready to display.
        std::vector<std::string> problems;
        // True when the file exists and was read, even if it held nothing.
        bool fileFound = false;
    };

    // The path of engines.ini inside the configuration directory.
    static std::string filePath();

    // The built-in catalogue with the file applied. Never returns an empty
    // list: if the file disables everything, the built-ins come back, because
    // a search view with no engines has no way back.
    static Result load();

    // Applies the text of an engines.ini to the built-in catalogue. Exposed so
    // the rules can be tested without a file on disk.
    static Result applyToBuiltins(const std::string& iniText);
};

#endif // ENGINECATALOGUE_H
