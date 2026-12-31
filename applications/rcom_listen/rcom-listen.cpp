/*
  rcom

  Copyright (C) 2019 Sony Computer Science Laboratories
  Author(s) Peter Hanappe

  rcom is light-weight libary for inter-node communication.

  rcom is free software: you can redistribute it and/or modify it
  under the terms of the GNU Lesser General Public License as
  published by the Free Software Foundation, either version 3 of the
  License, or (at your option) any later version.

  This program is distributed in the hope that it will be useful, but
  WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
  General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see
  <http://www.gnu.org/licenses/>.

 */
#include <iostream>
#include <signal.h>
#include <syslog.h>
#include <atomic>
#include <csignal>

#include "rcom/ConsoleLog.h"
#include "rcom/Linux.h"
#include "rcom/util.h"
#include <rcom/MessageLink.h>

std::atomic<bool> quit(false);

void SignalHandler(int signal)
{
        if (signal == SIGSEGV){
                syslog(1, "rcom-registry segmentation fault");
                exit(signal);
        } else if (signal == SIGINT){
                std::cout << "Ctrl-C Quitting Application" << std::endl;
                perror("init_signal_handler");
                quit = true;
        } else {
                std::cout << "Unknown signal, received " << signal << std::endl;
        }
}

// Returns false when the link is gone and listening should stop.
static bool print_data(rcom::IMessageLink& link)
{
        rcom::MemBuffer message;
        if (link.recv(message, 2.0)) {
                std::cout << message.tostring() << std::endl;
                return true;
        }

        rcom::RecvStatus status = link.recv_status();
        if (!link.is_connected() || status == rcom::kRecvClosed) {
                std::cout << "rcom-listen: the connection was closed" << std::endl;
                return false;
        }
        if (status == rcom::kRecvTimeOut) {
                // Nothing was published in the meantime: keep waiting.
                return true;
        }
        std::cout << "rcom-listen: receive failed" << std::endl;
        return false;
}

int main(int argc, const char **argv)
{
        std::signal(SIGINT, SignalHandler);

        if (argc != 2) {
                std::cout << "rcom-listen: missing topic" << std::endl;
                return 1;
        }

        std::string topic = argv[1];
        if (!rcom::is_valid_topic(topic)) {
                std::cout << "rcom-listen: invalid topic" << std::endl;
                return 1;
        }
        
        try {
                rcom::ConsoleLog log;
                rcom::Linux system(log);
                
                auto link = rcom::MessageLink::create(topic, 10.0, log, system);
                
                while (!quit) {
                        if (!print_data(*link))
                                return 1;
                }                
                
        } catch (std::runtime_error& re) {
                std::cout << "rcom-listen: caught runtime_error: " << re.what() << std::endl;
                return 1;
        } catch (...) {
                std::cout << "rcom-listen: caught exception" << std::endl;
                return 1;
        }
        return 0;
}

