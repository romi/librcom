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
#include <algorithm>
#include <iostream>
#include "rcom/Log.h"
#include "rcom/RegistryProxy.h"
#include "rcom/util.h"

namespace rcom {

        RegistryProxy::RegistryProxy(std::unique_ptr<IWebSocket>& websocket,
                                     ISystem& system,
                                     ILog& log)
                : websocket_(),
                  system_(system),
                  log_(log)
        {
                websocket_ = std::move(websocket);
        }

        RegistryProxy::~RegistryProxy()
        {
                websocket_->close(kCloseNormal);
        }
        
        void RegistryProxy::set(const std::string& topic, IAddress& address,
                                const std::string& type)
        {
                MemBuffer request;
                make_register_request(request, topic, address, type);
                send_request(request);
                response_assert_success();
        }

        void RegistryProxy::make_register_request(MemBuffer& request,
                                                  const std::string& topic,
                                                  IAddress& address,
                                                  const std::string& type)
        {
                std::string address_string = address.tostring();
                request.printf("{\"request\": \"register\", "
                               "\"topic\": \"%s\", "
                               "\"address\": \"%s\", "
                               "\"type\": \"%s\"}",
                               topic.c_str(),
                               address_string.c_str(),
                               type.c_str());
        }
        
        bool RegistryProxy::get(const std::string& topic, IAddress& address, double timeout)
        {
                bool found = false;
                bool timed_out = false;
                MemBuffer request;
                double start_time = system_.time();

                make_get_request(request, topic);
                
                while (!found && !timed_out) {
                        
                        send_request(request);
                        found = read_address(address, timeout);
                        
                        double now = system_.time();
                        double time_passed = now - start_time;
                        timed_out = (time_passed >= timeout);
                        
                        if (!found && !timed_out) {
                                double duration = std::min(0.5, timeout - time_passed);
                                system_.sleep(duration);
                        }
                }
                if (!found) {
                        log_warn(log_, "rcom::RegistryProxy: topic '%s' not found",
                                 topic.c_str());
                }
                return found;
        }
        
        void RegistryProxy::make_get_request(MemBuffer& request,
                                             const std::string& topic)
        {
                request.printf("{\"request\": \"get\", \"topic\": \"%s\"}",
                               topic.c_str());
        }
        
        void RegistryProxy::remove(const std::string& topic)
        {
                MemBuffer request;
                make_unregister_request(request, topic);
                send_request(request);
                response_assert_success();
        }

        void RegistryProxy::make_unregister_request(MemBuffer& request,
                                                    const std::string& topic)
        {
                request.printf("{\"request\": \"unregister\", \"topic\": \"%s\"}",
                               topic.c_str());
        }

        void RegistryProxy::make_list_request(MemBuffer& request)
        {
                request.printf("{\"request\": \"list\"}");
        }

        void RegistryProxy::list(std::vector<RegistryEntry>& vector)
        {
                MemBuffer request;
                MemBuffer response;
                make_list_request(request);
                send_request(request);
                read_response(response, 10.0);
                nlohmann::json json = parse_response(response);
                assert_success(json);
                nlohmann::json list = json["list"];
                
                for (size_t i = 0; i < list.size(); i++) {
                        nlohmann::json entry = list[i];
                        if (entry.contains("topic")
                            && entry.contains("address")
                            && entry.contains("type")) {
                                std::string topic = entry["topic"];
                                std::string a = entry["address"];
                                Address address(a);
                                std::string type = entry["type"];
                                vector.emplace_back(topic, address, type);
                        }
                }
        }

        void RegistryProxy::send_request(MemBuffer& request)
        {
                bool success = websocket_->send(request, kTextMessage);
                if (!success) {
                        log_err(log_, "rcom::RegistryProxy: send_request failed");
                        throw std::runtime_error("RegistryProxy::send_request failed");
                }
        }

        void RegistryProxy::response_assert_success()
        {
                MemBuffer response;
                read_response(response, 10.0);
                nlohmann::json json = parse_response(response);
                assert_success(json);
        }

        void RegistryProxy::read_response(MemBuffer& response, double timeout)
        {
                RecvStatus status = websocket_->recv(response, timeout);
                if (status == kRecvTimeOut) {
                        log_err(log_, "rcom::RegistryProxy: recv timed out");
                        throw std::runtime_error("RegistryProxy::read_response: Time-out");
                } else if (status == kRecvError) {
                        log_err(log_, "rcom::RegistryProxy: recv failed");
                        throw std::runtime_error("RegistryProxy::read_response: Error");
                }
        }
        
        nlohmann::json RegistryProxy::parse_response(MemBuffer& response)
        {
                nlohmann::json json;
                std::string text = response.tostring();
                try {
                        json = nlohmann::json::parse(text.c_str());
                } catch (nlohmann::json::exception& jerr) {
                        log_err(log_, "rcom::RegistryProxy: %s", jerr.what());
                        throw std::runtime_error("RegistryProxy::parse_response failed");
                }
                return json;
        }
        
        bool RegistryProxy::is_success(nlohmann::json& jsonobj)
        {
                bool retval = false;
                try {
                        retval = jsonobj["success"];
                } catch (nlohmann::json::exception& jerr) {
                        log_err(log_, "rcom::RegistryProxy::is_success %s", jerr.what());
                        throw std::runtime_error("RegistryProxy: invalid response");
                }
                return retval;
        }
        
        void RegistryProxy::assert_success(nlohmann::json& jsonobj)
        {
                bool success = false;
                try {
                        success = jsonobj["success"];
                        if (!success) {
                                log_err(log_, "rcom::RegistryProxy: request returned "
                                        "success=false");
                        }
                } catch (nlohmann::json::exception& jerr) {
                        log_err(log_, "rcom::RegistryProxy: %s", jerr.what());
                }
                if (!success) {
                        throw std::runtime_error("RegistryProxy::assert_success failed");
                }
        }
                                        
        bool RegistryProxy::read_address(IAddress& address, double timeout)
        {
                bool found = false;
                MemBuffer response;
                read_response(response, timeout);
                
                nlohmann::json jsonobj = parse_response(response);
                if (is_success(jsonobj)) {
                        std::string address_string;
                        found = get_address(jsonobj, address_string);
                        if (found) {
                                address.set(address_string);
                        }
                }
                return found;
        }
        
        bool RegistryProxy::get_address(nlohmann::json& jsonobj,
                                        std::string& address_string)
        {
                bool found = false;
                try {
                        if (jsonobj.contains("address")) {
                                address_string = jsonobj["address"];
                                found = true;
                        }
                } catch (nlohmann::json::exception& jerr) {
                        log_err(log_, "rcom::RegistryProxy::get_address %s", jerr.what());
                        throw std::runtime_error("RegistryProxy: invalid response");
                }
                return found;
        }
}

