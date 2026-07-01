#include "server.hpp"
#include "store.hpp"
#include <iostream>
#include <stdexcept>
#include <cstdlib>

int main(int argc, char* argv[]) {
    int port = 6379;
    if (argc > 1) {
        try { port = std::stoi(argv[1]); }
        catch (...) {
            std::cerr << "Usage: " << argv[0] << " [port]" << std::endl;
            return 1;
        }
    }

    try {
        Store store;
        Server server(port, store);
        server.run();
    } catch (const std::exception& ex) {
        std::cerr << "Fatal: " << ex.what() << std::endl;
        return 1;
    }
    return 0;
}
