/*

  Copyright (C) 2019 Sony Computer Science Laboratories
  Author(s) Peter Hanappe

 
  Permission to use, copy, modify, and/or distribute this software for
  any purpose with or without fee is hereby granted.

  THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL
  WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED
  WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE
  AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL
  DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA
  OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER
  TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
  PERFORMANCE OF THIS SOFTWARE.

 */
#include <iostream>
#include <signal.h>
#include <syslog.h>
#include <atomic>
#include <csignal>

#include "rcom/ConsoleLog.h"
#include "rcom/Linux.h"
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
static bool print_sensor_value(rcom::IMessageLink& link)
{
        rcom::MemBuffer message;
        if (link.recv(message, 2.0)) {
                std::cout << message.tostring() << std::endl;
                return true;
        }

        rcom::RecvStatus status = link.recv_status();
        if (!link.is_connected() || status == rcom::kRecvClosed) {
                std::cout << "main: the connection was closed" << std::endl;
                return false;
        }
        if (status == rcom::kRecvTimeOut) {
                // No new sensor value yet: keep waiting.
                return true;
        }
        std::cout << "main: receive failed" << std::endl;
        return false;
}

int main()
{
        std::signal(SIGINT, SignalHandler);

        try {
                rcom::ConsoleLog log;
                rcom::Linux system(log);
                
                auto link = rcom::MessageLink::create("sensor", 10.0, log, system);
                
                while (!quit) {
                        if (!print_sensor_value(*link))
                                return 1;
                }                
                
        } catch (std::runtime_error& re) {
                std::cout << "main: caught runtime_error: " << re.what() << std::endl;
                return 1;
        } catch (...) {
                std::cout << "main: caught exception" << std::endl;
                return 1;
        }
        return 0;
}

