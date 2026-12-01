/*
 * ProfaneDB - A Protocol Buffers database.
 * Copyright (C) 2017  "Giorgio Azzinnaro" <giorgio.azzinnaro@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "server.h"

#include <csignal>
#include <pthread.h>

int main(int argc, char* argv[]) {
    // Blocked before RocksDB and gRPC start their threads, which inherit the mask,
    // so they are left for sigwait below rather than killing the process
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);

    try {
        profanedb::server::Config config(argc, argv);

        // If help message was requested stop execution here
        if (config.ShowHelp())
            return 0;

        profanedb::server::Server server(config);
        server.Start();

        int signal;
        sigwait(&signals, &signal);
        // A second one, while a stuck request holds up shutdown, kills the process
        pthread_sigmask(SIG_UNBLOCK, &signals, nullptr);
        BOOST_LOG_TRIVIAL(info) << "Shutting down on signal " << signal;
        // ~Server waits for requests in progress, then RocksDB is closed
    } catch (const boost::program_options::error & e) {
        std::cerr << e.what() << std::endl << "Run with --help for usage" << std::endl;
        return 2;
    } catch (const std::exception & e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}
