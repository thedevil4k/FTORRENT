# The FTorrent test programs.
#
# Each one links ftorrent_core, so it exercises the same objects the app is built
# from: there is no second copy of the code here that could drift away from the
# shipping binary.
#
# The suites are:
#   toolbar_layout  every window width from 400 to 1920, against the policy's own
#                   arithmetic, plus the level thresholds at each boundary
#   toolbar_clicks  every toolbar button clicked at 720px, the narrowest width
#                   size_range() allows
#   icons           the toolbar icons and the level/width/padding/centring rules,
#                   in both the assets-present and assets-missing variants
#   flows           the user journeys end to end; needs the network
#   file_hash       the SHA-256 vectors and the VirusTotal URL validation
#   http_client     the Windows proxy rule: manual proxy and PAC are kept,
#                   automatic discovery is dropped
#   archive_inspector
#                   read-only listing inside a generated ZIP, the RAR5/ZIP
#                   fixtures and the refusals for bad input (only when
#                   libarchive is found)
#   archive_local   a downloaded archive read in place through
#                   ArchiveCheckTask: a plain ZIP lists, a password-protected
#                   RAR reports the lock instead of an empty listing
#   security_analyzer
#                   the metadata heuristics: file families, hostile names,
#                   symlinks, torrent-level counts and the non-verdict wording
#   security_badge  risk labels/palette, name sanitising and the rendered shield
#   security_keys   the key store: round trip, removal and the stored bytes
#   security_dialog the window that stores the provider keys, one per provider
#   quarantine      the no-execute download folder: create, read, remove,
#                   and a nested file that must inherit the rule
#   protected_download
#                   the preferred download folder: only a new or empty one is
#                   accepted, the rule reaches files written later, and a
#                   deleted folder is recreated and sealed before use
#   folder_access   the OS's answer for a path (read/write/execute): a real
#                   folder, a sealed file that stays readable, a missing path
#   peer_latency    how peer round-trip samples become one number: unusable
#                   samples ignored, the median chosen, no sample reported as -1
#   settings_manager
#                   one configuration directory, an atomic save that leaves no
#                   truncated file, and 0700/0600 permissions on POSIX
#   antivirus_exclusion
#                   the exclusion match (whole components, separators, case)
#                   and the platform probe's honest "not available"
#   elite_torrent   EliteTorrent's ad-shortener bypass: base64 layers + ROT13,
#                   the page link search and the Semillas/Clientes counts
#   ram_mode        ECO/NORMAL/TURBO decide buffering only: no connection,
#                   active-slot or rate limit is ever part of the pack
#   peer_encryption Off/Prefer/Require map to the libtorrent encryption
#                   settings, unknown values fall back to Prefer, and the
#                   choice round-trips through settings.ini
#   proxy_config    SOCKS5/HTTP proxy mapping, the kill switch turning discovery
#                   off, and the password stored outside settings.ini
#   ip_blocklist    CIDR/range/eMule/PeerGuardian parsing, the file and rule
#                   caps, the settings round-trip and the fail-closed filter
#   network_binding interface validation, the settings round-trip, the
#                   libtorrent listen/outgoing mapping, the fail-closed filter
#                   and the OS adapter list
#   public_ip       the ipinfo/ipapi answer parser keeps a plausible address
#                   and a two-letter country, and nothing from markup
#   single_instance one process per configuration directory: the first gets
#                   the lock, the second is refused with a reason
#   torrent_session a real session adds a torrent and saves its resume data
#                   on shutdown (no peers, no network)
#   engine_benchmark the engine tick measured against the status() sweep it
#                   replaced: one tick costs no more than the sweep, and the
#                   scaling ratio is printed for the record
#   torrent_manager the manager's engine list: one torrent listed once, rates
#                   from one snapshot, a removal reflected by the next sync
#   queue_policy    the download queue's limits and seed limits: the defaults,
#                   the libtorrent mapping, zero as unlimited, the hard-stop
#                   boundary and the settings round-trip
#   open_folder     the POSIX opener gets the path as one argument, not as a
#                   shell command (skipped where the opener is not xdg-open)
#   preferences_dialog
#                   the General tab: permissions of the path in the field, the
#                   protected folder shown by default, and the button/OK rules
#                   that switch to it or away from it
#   quarantine_download
#                   the flags a quarantine download must clear, and the archive
#                   read in place: extraction, digests, hostile names
#   reputation      provider parsing, the service's states and wording, and the
#                   exact no-hash sentence (fake providers, no network)
#   virustotal_live a real key and a real upload, run by hand: it reads
#                   Desktop/apikeyVT.txt, uploads a generated probe and the
#                   file named by FTORRENT_VT_UPLOAD_FILE, prints each verdict
#                   and skips (exit 77) without a key
#   archive_preflight
#                   piece arithmetic and a real ZIP/RAR5 listing rebuilt from
#                   only its first and last piece
#   archive_preflight_network
#                   the same check against a loopback seeder: a RAR 1.5-4.x
#                   lists its entries from a swarm and the seeder's upload
#                   counter proves the archive was never downloaded
#   security_events the engine event log: order, cap and what it drops
#   quality_gates   not a program: it reads the source tree and checks the
#                   promises that are about its shape and its wording rather
#                   than about behaviour - the size limit, the exact no-hash
#                   sentence, the badge order, the shield on all four
#                   surfaces, the providers asked only from a click
#   ui_workers      the work that must stay off the UI thread: the resume
#                   writer's own thread, the public-IP and peer-latency
#                   answers delivered there, a hash download cancelled while
#                   in flight, and the cancel-then-join path they share
#
# Sources are listed by hand rather than globbed, so adding a file is a decision
# someone makes rather than something that happens.

# FLTK opens a window per test, so on a Wayland-only session it needs to be told
# there is no compositor to reach. Kept in one place so every test is run the
# same way, and so it can be overridden where a display genuinely exists.
#
# The fake WAYLAND_DISPLAY is what keeps FLTK on the X11 path, but the X display
# itself is never invented: hardcoding DISPLAY=:0 pointed the tests at a server
# that only exists on a desktop, and left the CI run -- where ctest is wrapped in
# xvfb-run and its server lands on :99 -- with no display at all. So the display
# is forwarded when this configure step can see one, and otherwise left to the
# test process to inherit, which is where xvfb-run's DISPLAY comes from.
if(UNIX AND NOT APPLE AND NOT DEFINED ENV{WAYLAND_DISPLAY})
    set(FTORRENT_TEST_ENV
        "XDG_RUNTIME_DIR=/tmp/ftorrent-test-runtime"
        "WAYLAND_DISPLAY=wayland-fortorrent-tests")
    if(DEFINED ENV{DISPLAY} AND NOT "$ENV{DISPLAY}" STREQUAL "")
        list(APPEND FTORRENT_TEST_ENV "DISPLAY=$ENV{DISPLAY}")
    endif()
else()
    set(FTORRENT_TEST_ENV "")
endif()

# icons is run twice: once with the real assets/ directory beside the binary, and
# once from a directory that has none, so the compiled-in fallback glyphs are the
# ones that get exercised. AssetLoader resolves assets/ from the running
# executable (its own /proc/self/exe on Linux), which is why the second variant is
# a copy of the binary sitting somewhere else rather than a flag.
function(ftorrent_add_test name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE ftorrent_core)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
endfunction()

ftorrent_add_test(toolbar_layout toolbar_layout.cpp)
ftorrent_add_test(toolbar_clicks toolbar_clicks.cpp)
ftorrent_add_test(add_torrent_dialog add_torrent_dialog.cpp)
ftorrent_add_test(add_torrent_dialog_hash add_torrent_dialog_hash.cpp)
ftorrent_add_test(torrent_details torrent_details.cpp)
ftorrent_add_test(security_dialog security_dialog.cpp)
ftorrent_add_test(quarantine quarantine.cpp)
ftorrent_add_test(protected_download protected_download.cpp)
ftorrent_add_test(folder_access folder_access.cpp)
ftorrent_add_test(peer_latency peer_latency.cpp)
ftorrent_add_test(settings_manager settings_manager.cpp)
ftorrent_add_test(antivirus_exclusion antivirus_exclusion.cpp)
ftorrent_add_test(elite_torrent elite_torrent.cpp)
ftorrent_add_test(favorites favorites.cpp)
ftorrent_add_test(engine_benchmark engine_benchmark.cpp)
ftorrent_add_test(ram_mode ram_mode.cpp)
ftorrent_add_test(peer_encryption peer_encryption.cpp)
ftorrent_add_test(proxy_config proxy_config.cpp)
ftorrent_add_test(ip_blocklist ip_blocklist.cpp)
ftorrent_add_test(network_binding network_binding.cpp)
ftorrent_add_test(authenticode authenticode.cpp)
ftorrent_add_test(archive_sandbox archive_sandbox.cpp)
ftorrent_add_test(engine_catalogue engine_catalogue.cpp)
ftorrent_add_test(queue_policy queue_policy.cpp)
ftorrent_add_test(public_ip public_ip.cpp)
ftorrent_add_test(single_instance single_instance.cpp)
ftorrent_add_test(torrent_session torrent_session.cpp)
ftorrent_add_test(torrent_manager torrent_manager.cpp)
ftorrent_add_test(open_folder open_folder.cpp)
ftorrent_add_test(preferences_dialog preferences_dialog.cpp)
ftorrent_add_test(flows flows.cpp)
ftorrent_add_test(icons icons.cpp icons_geometry.cpp)
ftorrent_add_test(file_hash file_hash.cpp)
ftorrent_add_test(http_client http_client.cpp)
ftorrent_add_test(security_analyzer security_analyzer.cpp)
ftorrent_add_test(security_badge security_badge.cpp)
ftorrent_add_test(security_keys security_keys.cpp)
ftorrent_add_test(reputation reputation.cpp)
ftorrent_add_test(virustotal_live virustotal_live.cpp)
ftorrent_add_test(archive_preflight archive_preflight.cpp)
ftorrent_add_test(archive_preflight_network archive_preflight_network.cpp)
ftorrent_add_test(security_events security_events.cpp)
ftorrent_add_test(elevated_seal elevated_seal.cpp)
add_dependencies(elevated_seal FTorrent)
target_compile_definitions(elevated_seal PRIVATE
    FTORRENT_APP_PATH="$<TARGET_FILE:FTorrent>")
ftorrent_add_test(search_results search_results.cpp)
ftorrent_add_test(search_scope search_scope.cpp)
ftorrent_add_test(search_parse search_parse.cpp)
ftorrent_add_test(filelist filelist.cpp)
ftorrent_add_test(filelist_network filelist_network.cpp)
ftorrent_add_test(format format.cpp)
ftorrent_add_test(ui_workers ui_workers.cpp)
ftorrent_add_test(ui_lifecycle ui_lifecycle.cpp)
if(WIN32)
    target_link_libraries(ui_lifecycle PRIVATE psapi)
endif()
ftorrent_add_test(button_audit button_audit.cpp)

# The archive reader is optional, so its test is only built when the reader is.
# FTORRENT_HAVE_LIBARCHIVE is set by the parent CMakeLists.txt and also reaches
# this test through ftorrent_core's PUBLIC compile definition.
if(FTORRENT_HAVE_LIBARCHIVE)
    ftorrent_add_test(archive_inspector archive_inspector.cpp)
    ftorrent_add_test(archive_local archive_local.cpp)
    ftorrent_add_test(quarantine_download quarantine_download.cpp)
    # The quarantine download of an archive, end to end: download the pieces,
    # hash the file, extract the runnable entries and accompanying opaque data
    # inside the quarantine folder. A loopback swarm (LocalSeeder in the same
    # process).
    ftorrent_add_test(torrent_file_hash torrent_file_hash.cpp)
    # Real RAR5 and hostile-name ZIP fixtures. The paths are compiled in so the
    # tests can run from any working directory, including a multi-config IDE.
    foreach(archive_test archive_inspector quarantine_download torrent_file_hash archive_local archive_sandbox)
        target_compile_definitions(${archive_test} PRIVATE
            FTORRENT_ARCHIVE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/archives")
    endforeach()
endif()

# The assets-present variants need src/assets/ beside the binary, because
# AssetLoader resolves that directory from the running executable rather than
# from any path the app was given. The old out-of-tree harness kept a copy there
# by hand; here the build stages it, so a fresh checkout needs no setup step.
# icons_full asserts those PNGs are the ones on the buttons, so without this it
# would fail on a clean tree and pass only on a machine that had been set up.
#
# One target rather than a command per test, because they all copy into the SAME
# directory and `cmake -E copy_directory` recreates that directory while it
# copies: under -j the copies deleted each other's half-written tree and the
# build died with "No such file or directory". One command, one destination.
add_custom_target(ftorrent_test_assets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/src/assets ${CMAKE_CURRENT_BINARY_DIR}/assets
    COMMENT "Staging src/assets beside the test binaries for AssetLoader"
)
foreach(stage icons toolbar_layout toolbar_clicks add_torrent_dialog flows
        security_dialog button_audit)
    add_dependencies(${stage} ftorrent_test_assets)
endforeach()

add_test(NAME toolbar_layout COMMAND toolbar_layout)
add_test(NAME toolbar_clicks COMMAND toolbar_clicks)
add_test(NAME add_torrent_dialog COMMAND add_torrent_dialog)
add_test(NAME add_torrent_dialog_hash COMMAND add_torrent_dialog_hash)
add_test(NAME torrent_details COMMAND torrent_details)
add_test(NAME security_dialog COMMAND security_dialog)
add_test(NAME quarantine COMMAND quarantine)
add_test(NAME protected_download COMMAND protected_download)
add_test(NAME folder_access COMMAND folder_access)
add_test(NAME peer_latency COMMAND peer_latency)
add_test(NAME settings_manager COMMAND settings_manager)
add_test(NAME antivirus_exclusion COMMAND antivirus_exclusion)
add_test(NAME elite_torrent COMMAND elite_torrent)
add_test(NAME favorites COMMAND favorites)
add_test(NAME engine_benchmark COMMAND engine_benchmark)
add_test(NAME ram_mode COMMAND ram_mode)
add_test(NAME peer_encryption COMMAND peer_encryption)
add_test(NAME proxy_config COMMAND proxy_config)
add_test(NAME ip_blocklist COMMAND ip_blocklist)
add_test(NAME network_binding COMMAND network_binding)
add_test(NAME authenticode COMMAND authenticode)
add_test(NAME archive_sandbox COMMAND archive_sandbox)
add_test(NAME engine_catalogue COMMAND engine_catalogue)
add_test(NAME queue_policy COMMAND queue_policy)
add_test(NAME public_ip COMMAND public_ip)
add_test(NAME single_instance COMMAND single_instance)
add_test(NAME torrent_session COMMAND torrent_session)
add_test(NAME torrent_manager COMMAND torrent_manager)
add_test(NAME open_folder COMMAND open_folder)
add_test(NAME preferences_dialog COMMAND preferences_dialog)
add_test(NAME icons_full COMMAND icons full)
add_test(NAME flows COMMAND flows)
add_test(NAME file_hash COMMAND file_hash)
add_test(NAME http_client COMMAND http_client)
add_test(NAME security_analyzer COMMAND security_analyzer)
add_test(NAME security_badge COMMAND security_badge)
add_test(NAME security_keys COMMAND security_keys)
add_test(NAME reputation COMMAND reputation)
add_test(NAME virustotal_live COMMAND virustotal_live)
add_test(NAME archive_preflight COMMAND archive_preflight)
add_test(NAME archive_preflight_network COMMAND archive_preflight_network)
add_test(NAME security_events COMMAND security_events)
add_test(NAME elevated_seal COMMAND elevated_seal)
add_test(NAME search_results COMMAND search_results)
add_test(NAME search_scope COMMAND search_scope)
add_test(NAME search_parse COMMAND search_parse)
add_test(NAME filelist COMMAND filelist)
add_test(NAME filelist_network COMMAND filelist_network)
add_test(NAME format COMMAND format)
add_test(NAME ui_workers COMMAND ui_workers)
add_test(NAME ui_lifecycle COMMAND ui_lifecycle)
add_test(NAME button_audit COMMAND button_audit)

# quality_gates is not a program: it reads the source tree and checks the
# product invariants that are about its shape and its wording rather than about
# behaviour - a file that outgrew the size limit, a badge drawn in the wrong
# order, a verdict that starts saying "safe", a provider asked from a fourth
# place. The other suites check behaviour; this one checks the promises.
#
# It needs Python, which every machine that builds the project has, but a
# missing interpreter must not break the configure step: the test is simply
# not registered and the checker can still be run by hand.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(NOT Python3_EXECUTABLE)
    find_package(PythonInterp QUIET)
endif()
if(Python3_EXECUTABLE OR PYTHON_EXECUTABLE)
    if(Python3_EXECUTABLE)
        set(FTORRENT_PYTHON ${Python3_EXECUTABLE})
    else()
        set(FTORRENT_PYTHON ${PYTHON_EXECUTABLE})
    endif()
    add_test(NAME quality_gates
        COMMAND ${FTORRENT_PYTHON}
                ${CMAKE_SOURCE_DIR}/scripts/quality/check_invariants.py
                --root ${CMAKE_SOURCE_DIR})
    set(FTORRENT_QUALITY_GATES TRUE)
else()
    message(STATUS
        "Python not found: the quality_gates test is not registered. "
        "Run scripts/quality/check_invariants.py by hand instead.")
endif()

set(FTORRENT_TESTS toolbar_layout toolbar_clicks add_torrent_dialog
    add_torrent_dialog_hash torrent_details security_dialog quarantine
    protected_download folder_access peer_latency settings_manager
    antivirus_exclusion elite_torrent favorites ram_mode peer_encryption proxy_config
    ip_blocklist network_binding authenticode archive_sandbox engine_catalogue public_ip single_instance torrent_session
    torrent_manager queue_policy engine_benchmark open_folder preferences_dialog
    icons_full flows file_hash http_client
    security_analyzer security_badge security_keys reputation archive_preflight
    archive_preflight_network security_events elevated_seal search_results search_scope
    search_parse filelist filelist_network format ui_workers ui_lifecycle
    button_audit)
if(FTORRENT_QUALITY_GATES)
    list(APPEND FTORRENT_TESTS quality_gates)
endif()
if(FTORRENT_HAVE_LIBARCHIVE)
    add_test(NAME archive_inspector COMMAND archive_inspector)
    add_test(NAME archive_local COMMAND archive_local)
    add_test(NAME quarantine_download COMMAND quarantine_download)
    add_test(NAME torrent_file_hash COMMAND torrent_file_hash)
    list(APPEND FTORRENT_TESTS archive_inspector archive_local quarantine_download torrent_file_hash)
endif()

foreach(t ${FTORRENT_TESTS})
    set_tests_properties(${t} PROPERTIES
        ENVIRONMENT "${FTORRENT_TEST_ENV}"
        # A test that opens a session and talks to a tracker is slower than a
        # geometry sweep; the default 1500s would hide a hang rather than report.
        TIMEOUT 600
    )
endforeach()
set_tests_properties(toolbar_layout PROPERTIES TIMEOUT 300)
# The one test that clicks a button which starts a real quarantine download.
# Its worker is joined before exit now, but when that path did hang it sat on
# the 600 s ceiling, and ten minutes is not what a hang should cost the suite.
set_tests_properties(add_torrent_dialog_hash PROPERTIES TIMEOUT 120)

# Labels let CI choose a subset without naming tests one by one: `unit` is
# headless and offline, `ui` needs FLTK but not the network, and `network`
# covers the end-to-end journeys that talk to search engines and trackers.
set_tests_properties(toolbar_layout toolbar_clicks add_torrent_dialog
    add_torrent_dialog_hash torrent_details security_dialog icons_full
    security_badge search_results preferences_dialog button_audit
    PROPERTIES LABELS "ui")
set_tests_properties(file_hash http_client security_analyzer security_keys
    quarantine protected_download folder_access peer_latency settings_manager
    antivirus_exclusion elite_torrent favorites ram_mode peer_encryption proxy_config
    ip_blocklist network_binding authenticode archive_sandbox engine_catalogue public_ip single_instance torrent_session
    torrent_manager queue_policy engine_benchmark open_folder PROPERTIES LABELS "unit")
set_tests_properties(search_parse filelist format search_scope
    PROPERTIES LABELS "unit")
# The swarm probe: real trackers, real DHT, real .torrent downloads.
set_tests_properties(filelist_network PROPERTIES LABELS "network")
# The loopback archive check: a real libtorrent session and a real peer, but
# both on this machine, so nothing leaves it.
set_tests_properties(archive_preflight_network PROPERTIES LABELS "network")
# The quarantine download: the pieces are fetched from a loopback peer, so it
# too is "network" by the same rule.
set_tests_properties(torrent_file_hash PROPERTIES LABELS "network")
# reputation drives Fl::awake() delivery, so it needs the FLTK event loop even
# though nothing is drawn and no network is touched.
set_tests_properties(reputation ui_lifecycle PROPERTIES LABELS "ui")
# ui_workers pumps Fl::awake() deliveries the way the app does, so it needs the
# FLTK event loop even though nothing is drawn and no network is touched.
set_tests_properties(ui_workers PROPERTIES LABELS "ui")
set_tests_properties(archive_preflight security_events elevated_seal
    PROPERTIES LABELS "unit")
# Fast, deterministic contract subset: UI buttons/lifecycle, provider hash-only
# flow, quarantine flags and folder sealing. Run with `ctest -L fast`; the full
# offline suite is still the release gate.
set_property(TEST button_audit ui_lifecycle elevated_seal
    add_torrent_dialog_hash security_dialog reputation elite_torrent
    toolbar_clicks preferences_dialog protected_download folder_access
    APPEND PROPERTY LABELS fast)
if(FTORRENT_QUALITY_GATES)
    set_tests_properties(quality_gates PROPERTIES LABELS "unit")
endif()
if(FTORRENT_HAVE_LIBARCHIVE)
    target_compile_definitions(archive_preflight PRIVATE
        FTORRENT_ARCHIVE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/archives")
    # The loopback swarm test reads the same fixtures and needs the same path.
    target_compile_definitions(archive_preflight_network PRIVATE
        FTORRENT_ARCHIVE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/archives")
endif()
set_tests_properties(flows PROPERTIES LABELS "network")
# The live VirusTotal round trip: a real key and a real upload, so it never
# runs with the rest. Two files, each with up to a 180 s upload and a 100 s
# wait, fit in the timeout. A missing key file exits 77, which ctest reports as
# skipped rather than failed. No display is needed: it opens no window.
set_tests_properties(virustotal_live PROPERTIES
    TIMEOUT 1200
    LABELS "network"
    SKIP_RETURN_CODE 77)
if(FTORRENT_HAVE_LIBARCHIVE)
    set_tests_properties(archive_inspector quarantine_download
        PROPERTIES LABELS "unit")
    set_property(TEST quarantine_download APPEND PROPERTY LABELS fast)
    # The local archive read is delivered through Fl::awake(), so it needs the
    # FLTK event loop even though it opens no window.
    set_tests_properties(archive_local PROPERTIES LABELS "ui")
endif()

# The assets-missing variant: a copy of the binary in a directory of its own, with
# no assets/ next to it.
set(NOASSETS_DIR ${CMAKE_CURRENT_BINARY_DIR}/noassets)
file(MAKE_DIRECTORY ${NOASSETS_DIR})
add_custom_command(TARGET icons POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            $<TARGET_FILE:icons> ${NOASSETS_DIR}/icons${CMAKE_EXECUTABLE_SUFFIX}
    COMMENT "Copying icons to a directory with no assets/ for the fallback variant"
)
add_test(NAME icons_missing COMMAND ${NOASSETS_DIR}/icons${CMAKE_EXECUTABLE_SUFFIX} missing)
set_tests_properties(icons_missing PROPERTIES
    ENVIRONMENT "${FTORRENT_TEST_ENV}"
    TIMEOUT 600
    LABELS "ui"
)
