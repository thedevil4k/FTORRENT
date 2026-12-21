#include "EngineCatalogue.h"

#include "SystemUtils.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace {

namespace fs = std::filesystem;

std::string trim(const std::string& text) {
    const std::size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const std::size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

// A key that names a section in the file: [Engine Name].
std::string sectionName(const std::string& line) {
    if (line.size() < 3 || line.front() != '[' || line.back() != ']') {
        return {};
    }
    return trim(line.substr(1, line.size() - 2));
}

} // namespace

std::string EngineCatalogue::filePath() {
    return SystemUtils::getConfigDir() +
           (SystemUtils::isWindows() ? "\\engines.ini" : "/engines.ini");
}

EngineCatalogue::Result
EngineCatalogue::applyToBuiltins(const std::string& iniText) {
    Result result;

    // The built-ins first, keyed by name so a file entry can find the one it
    // replaces. The order is the order the view shows, so it is kept.
    for (const SearchEngine::Definition& builtin :
         SearchEngine::builtinEngines()) {
        Entry entry;
        entry.definition = builtin;
        entry.fromFile = false;
        result.engines.push_back(entry);
    }

    std::istringstream stream(iniText);
    std::string line;
    std::string pendingSection;
    std::string pendingBody;
    int sectionStartLine = 0;
    int lineNumber = 0;

    // One section is parsed as a whole, because parseDefinition() expects the
    // key=value lines of a single engine and nothing else.
    auto flushSection = [&]() {
        if (pendingSection.empty()) return;
        SearchEngine::Definition parsed =
            SearchEngine::parseDefinition(pendingBody);
        // A section header names the engine unless the body says otherwise,
        // so [Name] followed by url= is enough to declare one.
        if (parsed.name.empty()) parsed.name = pendingSection;
        if (parsed.name.empty() || parsed.urlTemplate.empty()) {
            result.problems.push_back(
                "line " + std::to_string(sectionStartLine) + ": [" +
                pendingSection + "] has no url=, so it was ignored");
            pendingSection.clear();
            pendingBody.clear();
            return;
        }

        bool replaced = false;
        for (Entry& existing : result.engines) {
            if (existing.definition.name == parsed.name) {
                // enVale=false disables a built-in without deleting it: the
                // entry stays in the list with its address, so turning it back
                // on is one character in the file.
                existing.definition = parsed;
                existing.fromFile = true;
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            Entry entry;
            entry.definition = parsed;
            entry.fromFile = true;
            result.engines.push_back(entry);
        }
        pendingSection.clear();
        pendingBody.clear();
    };

    while (std::getline(stream, line)) {
        ++lineNumber;
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
            continue;
        }
        const std::string name = sectionName(trimmed);
        if (!name.empty()) {
            flushSection();
            pendingSection = name;
            pendingBody.clear();
            sectionStartLine = lineNumber;
            continue;
        }
        // A key=value line outside any section is not an engine: the format
        // requires the header so a stray line cannot silently create one.
        if (pendingSection.empty()) {
            result.problems.push_back("line " + std::to_string(lineNumber) +
                                      ": a setting outside an [Engine] "
                                      "section was ignored");
            continue;
        }
        pendingBody += line + "\n";
    }
    flushSection();

    // A file that disabled everything would leave the search view with no way
    // to search and no obvious way back, so the built-ins come back instead.
    bool anyEnabled = false;
    for (const Entry& entry : result.engines) {
        if (entry.definition.enabled) {
            anyEnabled = true;
            break;
        }
    }
    if (!anyEnabled) {
        result.problems.push_back(
            "every engine was disabled, so the built-in catalogue was kept");
        result.engines.clear();
        for (const SearchEngine::Definition& builtin :
             SearchEngine::builtinEngines()) {
            Entry entry;
            entry.definition = builtin;
            entry.fromFile = false;
            result.engines.push_back(entry);
        }
    }
    return result;
}

EngineCatalogue::Result EngineCatalogue::load() {
    const std::string path = filePath();

    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        return applyToBuiltins(std::string());
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        Result result = applyToBuiltins(std::string());
        result.problems.push_back("engines.ini could not be read, so the "
                                  "built-in catalogue was used");
        return result;
    }
    const std::string text((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    Result result = applyToBuiltins(text);
    result.fileFound = true;
    return result;
}
