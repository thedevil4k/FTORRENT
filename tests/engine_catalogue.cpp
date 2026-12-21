// engines.ini: the catalogue file that can add, replace or disable an engine.
//
// The built-in catalogue is the floor: a missing, empty or broken file must
// leave it exactly as it was, because the search view has no other way to get
// engines. These checks pin that floor, the three things the file can do, and
// the one thing it must never do (leave the user with nothing).
#include "EngineCatalogue.h"
#include "test_support.h"

#include <string>

namespace {

int countEnabled(const EngineCatalogue::Result& result) {
    int enabled = 0;
    for (const EngineCatalogue::Entry& entry : result.engines) {
        if (entry.definition.enabled) ++enabled;
    }
    return enabled;
}

bool hasEngine(const EngineCatalogue::Result& result, const std::string& name) {
    for (const EngineCatalogue::Entry& entry : result.engines) {
        if (entry.definition.name == name) return true;
    }
    return false;
}

const SearchEngine::Definition*
findEngine(const EngineCatalogue::Result& result, const std::string& name) {
    for (const EngineCatalogue::Entry& entry : result.engines) {
        if (entry.definition.name == name) return &entry.definition;
    }
    return nullptr;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    testsupport::section("an empty file leaves the built-ins alone");
    {
        const EngineCatalogue::Result empty =
            EngineCatalogue::applyToBuiltins("");
        const std::size_t builtins = SearchEngine::builtinEngines().size();
        testsupport::ok(empty.engines.size() == builtins,
                        "every built-in engine is present");
        testsupport::ok(empty.problems.empty(),
                        "an empty file reports no problems");

        // Comments and blank lines are not entries.
        const EngineCatalogue::Result comments =
            EngineCatalogue::applyToBuiltins("# a comment\n\n   \n; another\n");
        testsupport::ok(comments.engines.size() == builtins,
                        "comments and blank lines add nothing");
    }

    testsupport::section("the file can add an engine");
    {
        const std::string ini = "[My Site]\n"
                                "url=https://example.test/search?q=%s\n"
                                "tipo=html\n"
                                "fila=<article[\\s\\S]*?</article>\n"
                                "magnet=(magnet:[^\"]+)\n";
        const EngineCatalogue::Result result =
            EngineCatalogue::applyToBuiltins(ini);
        testsupport::ok(hasEngine(result, "My Site"),
                        "a section with a url adds an engine");
        const SearchEngine::Definition* added = findEngine(result, "My Site");
        testsupport::ok(added && added->urlTemplate ==
                                     "https://example.test/search?q=%s",
                        "the address from the section is kept");
        testsupport::ok(added && added->type == "html",
                        "the type from the section is kept");
        testsupport::ok(countEnabled(result) ==
                            countEnabled(EngineCatalogue::applyToBuiltins("")) +
                                1,
                        "the added engine is enabled like a built-in");
    }

    testsupport::section("the file can replace or disable a built-in");
    {
        // Whatever the first built-in is called, the file can find it by name.
        const std::vector<SearchEngine::Definition> builtins =
            SearchEngine::builtinEngines();
        if (builtins.empty()) {
            std::printf("    no built-ins; skipping\n");
        } else {
            const std::string name = builtins.front().name;

            const std::string replaced =
                "[" + name +
                "]\n"
                "url=https://mirror.test/search?q=%s\n";
            const EngineCatalogue::Result withReplacement =
                EngineCatalogue::applyToBuiltins(replaced);
            const SearchEngine::Definition* found =
                findEngine(withReplacement, name);
            testsupport::ok(found && found->urlTemplate ==
                                         "https://mirror.test/search?q=%s",
                            "a section with a built-in's name replaces its "
                            "address");
            testsupport::ok(withReplacement.engines.size() == builtins.size(),
                            "replacing one does not add a second entry");

            const std::string disabled = "[" + name +
                                         "]\n"
                                         "url=https://mirror.test/search?q=%s\n"
                                         "activo=0\n";
            const EngineCatalogue::Result withDisabled =
                EngineCatalogue::applyToBuiltins(disabled);
            found = findEngine(withDisabled, name);
            testsupport::ok(found && !found->enabled,
                            "activo=0 disables the engine");
            testsupport::ok(hasEngine(withDisabled, name),
                            "a disabled engine stays in the list so it can be "
                            "turned back on");
            testsupport::ok(
                countEnabled(withDisabled) ==
                    countEnabled(EngineCatalogue::applyToBuiltins("")) - 1,
                "one fewer engine is enabled");
        }
    }

    testsupport::section("a broken file costs the user nothing");
    {
        // No url: the section cannot work, so it is ignored with a reason.
        const EngineCatalogue::Result noUrl =
            EngineCatalogue::applyToBuiltins("[Broken]\ntipo=html\n");
        testsupport::ok(!hasEngine(noUrl, "Broken"),
                        "a section without a url adds nothing");
        testsupport::ok(noUrl.problems.size() == 1,
                        "the unusable section is reported");
        testsupport::ok(noUrl.problems[0].find("line 1") != std::string::npos,
                        "the problem names the line to look at");

        // A key=value pair before any section is a typo, not an engine.
        const EngineCatalogue::Result stray =
            EngineCatalogue::applyToBuiltins("url=https://example.test\n");
        testsupport::ok(stray.engines.size() ==
                            SearchEngine::builtinEngines().size(),
                        "a stray setting adds no engine");
        testsupport::ok(stray.problems.size() == 1,
                        "the stray setting is reported");

        // The floor: a file cannot leave the view with nothing to search.
        const std::string everythingOff = [&]() {
            std::string text;
            for (const SearchEngine::Definition& builtin :
                 SearchEngine::builtinEngines()) {
                text += "[" + builtin.name + "]\n";
                text += "url=" + builtin.urlTemplate + "\n";
                text += "activo=0\n";
            }
            return text;
        }();
        const EngineCatalogue::Result allOff =
            EngineCatalogue::applyToBuiltins(everythingOff);
        testsupport::ok(countEnabled(allOff) > 0,
                        "disabling every engine brings the built-ins back");
        testsupport::ok(!allOff.problems.empty(),
                        "and says that is what it did");
    }

    return testsupport::report("engine_catalogue");
}
