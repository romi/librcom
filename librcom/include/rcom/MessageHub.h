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
#ifndef _LIBRCOM_MESSAGEHUB_H_
#define _LIBRCOM_MESSAGEHUB_H_

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <memory>
#include <thread>
#include "rcom/ISystem.h"
#include "rcom/WebSocketFactory.h"
#include "rcom/IMessageHub.h"
#include "rcom/IWebSocketServer.h"
#include "rcom/IMessageListener.h"

namespace rcom {

        class MessageHub : public IMessageHub
        {
        protected:
                std::unique_ptr<IWebSocketServer> server_;
                std::shared_ptr<IWebSocketFactory> socket_factory_;
                std::string topic_;
                std::string type_;
                ILog& log_;
                ISystem& system_;
                std::thread thread_;
                std::atomic<bool> done_;
                // Used to wake up the register thread when stopping.
                std::mutex done_mutex_;
                std::condition_variable done_cv_;
                
                void stop_register_thread();
                void update_register();
                
        public:
                
                static std::unique_ptr<IMessageHub> create(const std::string& topic,
                                                           const std::string& type,
                                                           IMessageListener& listener,
                                                           ILog& log, ISystem& system,
                                                           uint16_t port, bool standalone);
                
                static std::unique_ptr<IMessageHub> create(const std::string& topic,
                                                           const std::string& type,
                                                           IMessageListener& listener,
                                                           ILog& log, ISystem& system);
                
                MessageHub(const std::string& topic,
                           const std::string& type,
                           std::unique_ptr<IWebSocketServer>& server_socket,
                           const std::shared_ptr<IWebSocketFactory>& socket_factory,
                           ILog& log, ISystem& system);

                ~MessageHub() override;
                
                std::string& topic() override;
                void handle_events() override;
                void broadcast(MemBuffer &message, MessageType type,
                               IWebSocket *exclude) override;
                void register_topic();
                void start_register_thread();
        };
}

#endif // _LIBRCOM_MESSAGEHUB_H_

