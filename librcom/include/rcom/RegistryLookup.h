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
#ifndef _LIBRCOM_REGISTRYLOOKUP_H_
#define _LIBRCOM_REGISTRYLOOKUP_H_

#include <functional>
#include "rcom/IRegistryLookup.h"

namespace rcom {
        
        class RegistryLookup : public IRegistryLookup
        {
        protected:
                uint16_t port_;
                int socket_;
                std::string address_;
                
                static constexpr int kAttempts = 8;
                static constexpr double kAttemptTimeout = 15.0; // seconds
                static constexpr int kPollInterval = 250;       // milliseconds

                void create_socket();
                void close_socket();
                void send_message();
                void get_response();
                void wait_for_response(const std::function<bool()>& cancelled);

        public:
                RegistryLookup(uint16_t port);
                ~RegistryLookup() override;

                std::string lookup() override;

                /* Same as lookup(), but gives up, by throwing
                 * std::runtime_error, soon after cancelled()
                 * returns true. */
                std::string lookup(const std::function<bool()>& cancelled);
        };
}

#endif // _LIBRCOM_REGISTRYLOOKUP_H_
