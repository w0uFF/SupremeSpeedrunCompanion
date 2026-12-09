#include "src/engine_bridge/unavailable.hpp"
#include "src/modules/diagnostics/controller/controller.hpp"
#include "src/modules/diagnostics/controller/race_fixture.hpp"
#include "src/modules/diagnostics/view/text.hpp"
#include <iostream>

#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--race-fixture") {
#ifdef _WIN32
        if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
            std::cerr << "Cannot read race fixture in binary mode\n";
            return 1;
        }
#endif
        return supreme::diagnostics::replay_race_fixture(std::cin, std::cout, std::cerr);
    }
    if (argc != 1) {
        std::cerr << "Usage: supreme_diagnostic [--race-fixture < synthetic-trace.txt]\n";
        return 2;
    }
    supreme::UnavailableEngine source;
    supreme::diagnostics::Query query(source);
    supreme::diagnostics::Controller controller(query);
    std::cout << "Offline P0 diagnostic; no game access\n"
              << supreme::diagnostics::render(controller.refresh());
}
