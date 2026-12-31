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
#include <chrono>
#include <stdexcept>
#include "rcom/MessageLink.h"
#include "rcom/WebSocketServer.h"
#include "rcom/ConsoleLog.h"
#include "rcom/Log.h"
#include "rcom/RcomClient.h"
#include "rcom/MessageFields.h"

namespace rcom {
        
        // std::unique_ptr<IRPCClient> RcomClient::create(const std::string& topic,
        //                                                double timeout_seconds)
        // {
        //         std::shared_ptr<ILog> log = std::make_shared<ConsoleLog>();
        //         return create(topic, timeout_seconds, log);
        // }
        
        std::unique_ptr<IRPCClient> RcomClient::create(const std::string& topic,
                                                       double timeout_seconds,
                                                       ILog& log, ISystem& system)
        {
                auto link = MessageLink::create(topic, timeout_seconds, log, system);
                return std::make_unique<RcomClient>(link, timeout_seconds, log);
        }
        
        RcomClient::RcomClient(std::unique_ptr<IMessageLink>& link,
                               double timeout_seconds,
                               ILog& log)
                : link_(std::move(link)),
                  log_(log),
                  buffer_(),
                  timeout_(timeout_seconds),
                  next_seq_(1),
                  unanswered_()
        {
        }

        RcomClient::~RcomClient()
        {
                // r_debug("RcomClient::destruct");
        }

        void RcomClient::execute(const std::string& id,
                                 const std::string& method,
                                 nlohmann::json &params,
                                 nlohmann::json &result,
                                 RPCError &error)
        {
                //r_debug("RcomClient::execute");

                try {

                        try_execute(id, method, params, result, error);
                        
                } catch (std::exception& e) {
                        error.code = RPCError::kInternalError;
                        error.message = e.what();                        
                }
        }
        
        void RcomClient::try_execute(const std::string& id,
                                     const std::string& method,
                                     nlohmann::json &params,
                                     nlohmann::json &result,
                                     RPCError &error)
        { 
                //r_debug("RcomClient::try_execute");
                nlohmann::json response;
                uint64_t seq = make_request(id, method, params);
                if (send_request(kTextMessage, error)
                    && receive_response(seq, kTextMessage, buffer_, response, error)) {
                        parse_response(response, result, error);
                }
        }

        uint64_t RcomClient::make_request(const std::string& id,
                                          const std::string& method,
                                          nlohmann::json &params)
        {
                //r_debug("RcomClient::make_request");
                uint64_t seq = next_seq_++;
                nlohmann::json request;
                request[kID] = id;
                request[kSeq] = seq;
                request[kMethod] = method;
                request[kParams] = params;

                buffer_.clear();
                buffer_.append(request.dump());
                return seq;
        }

        bool RcomClient::send_request(MessageType type, RPCError &error)
        {
                //r_debug("RcomClient::send_request");
                bool success = false;
                if (link_->send(buffer_, type)) {
                        success = true;
                } else {
                        error.code = RPCError::kSendError;
                        error.message = "RcomClient: Sending failed";
                }
                return success;
        }

        /* Waits for the reply to request 'seq', skipping stale
         * replies to earlier requests that timed out (and other
         * unrelated messages). The whole wait is bounded by
         * timeout_. */
        bool RcomClient::receive_response(uint64_t seq, MessageType expected_type,
                                          MemBuffer& buffer, nlohmann::json& response,
                                          RPCError &error)
        {
                using clock = std::chrono::steady_clock;
                auto deadline = clock::now() + std::chrono::duration<double>(timeout_);
                double remaining = timeout_;
                
                while (true) {
                        if (!link_->recv(buffer, remaining)) {
                                set_error(error);
                                if (link_->recv_status() == kRecvTimeOut)
                                        remember_unanswered(seq);
                                return false;
                        }
                        if (is_reply(seq, expected_type, buffer, response))
                                return true;
                        
                        remaining = std::chrono::duration<double>(
                                deadline - clock::now()).count();
                        if (remaining < 0.0)
                                remaining = 0.0;
                }
        }

        /* Returns true if the message in 'buffer' is the reply to
         * request 'seq'. For text messages, 'response' holds the
         * parsed JSON (or a discarded value if parsing failed). */
        bool RcomClient::is_reply(uint64_t seq, MessageType expected_type,
                                  MemBuffer& buffer, nlohmann::json& response)
        {
                if (link_->recv_status() == kRecvBinary) {
                        // Binary replies carry no sequence number. The
                        // server answers in order, so a binary message
                        // that arrives while earlier requests are
                        // unanswered is the late reply to the oldest one.
                        if (!unanswered_.empty()) {
                                log_warn(log_, "RcomClient: Skipping late binary reply "
                                         "to request %llu",
                                         (unsigned long long) unanswered_.front());
                                unanswered_.pop_front();
                                return false;
                        }
                        // A binary message can't be the reply to a JSON request.
                        return expected_type == kBinaryMessage;
                }

                response = nlohmann::json::parse(buffer.tostring(), nullptr, false);
                if (!response.is_object() || !response.contains(kSeq)) {
                        // Server that does not echo the sequence number
                        // (older versions): accept the message, as before.
                        return true;
                }

                const nlohmann::json& reply_seq = response.at(kSeq);
                if (reply_seq.is_number_unsigned()
                    && reply_seq.get<uint64_t>() == seq) {
                        // Replies arrive in order, so all earlier
                        // requests have been answered by now.
                        unanswered_.clear();
                        return true;
                }

                log_warn(log_, "RcomClient: Skipping reply with seq %s, expected %llu",
                         reply_seq.dump().c_str(), (unsigned long long) seq);
                forget_unanswered_up_to(reply_seq);
                return false;
        }

        void RcomClient::remember_unanswered(uint64_t seq)
        {
                unanswered_.push_back(seq);
                if (unanswered_.size() > kMaxUnanswered)
                        unanswered_.pop_front();
        }

        void RcomClient::forget_unanswered_up_to(const nlohmann::json& seq)
        {
                if (seq.is_number_unsigned()) {
                        uint64_t value = seq.get<uint64_t>();
                        while (!unanswered_.empty() && unanswered_.front() <= value)
                                unanswered_.pop_front();
                }
        }

        void RcomClient::parse_response(nlohmann::json& response,
                                        nlohmann::json &result,
                                        RPCError &error)
        {
                //r_debug("RcomClient::parse_response");
                if (response.is_discarded()) {
                        error.code = RPCError::kParseError;
                        error.message = "RcomClient: Parsing response failed";
                        return;
                }
                try {
                        if (response.contains(kResult)) {
                                result = response[kResult]; 
                        }
                        if (response.contains(kError)) {
                                nlohmann::json e = response[kError];
                                error.code = e[kErrorCode]; 
                                error.message = e[kErrorMessage]; 
                        }
                        
                } catch (std::exception& e) {
                        error.code = RPCError::kParseError;
                        error.message = "RcomClient: Parsing response failed";
                }
        }
        
        void RcomClient::set_error(RPCError &error)
        {
                //r_debug("RcomClient::set_error");
                switch (link_->recv_status()) {
                case kRecvError:
                        error.code = RPCError::kReceiveError;
                        error.message = "RcomClient: Receive failed";
                        break;
                case kRecvClosed:
                        error.code = RPCError::kLinkClosed;
                        error.message = "RcomClient: Link closed";
                        break;
                case kRecvTimeOut:
                        error.code = RPCError::kReceiveTimeout;
                        error.message = "RcomClient: Timeout";
                        break;
                case kRecvText:
                case kRecvBinary:
                default:
                        error.code = 0;
                        break;
                }
        }

        void RcomClient::execute(const std::string& id,
                                 const std::string& method,
                                 nlohmann::json &params,
                                 MemBuffer& result,
                                 RPCError &error)
        {
                //r_debug("RcomClient::execute");

                try {

                        try_execute(id, method, params, result, error);
                        
                } catch (std::exception& e) {
                        error.code = RPCError::kInternalError;
                        error.message = e.what();                        
                }
        }
        
        void RcomClient::try_execute(const std::string& id,
                                     const std::string& method,
                                     nlohmann::json &params,
                                     MemBuffer& result,
                                     RPCError &error)
        { 
                nlohmann::json response;
                uint64_t seq = make_request(id, method, params);
                if (send_request(kBinaryMessage, error)
                    && receive_response(seq, kBinaryMessage, result, response, error)
                    && link_->recv_status() == kRecvText) {
                        // The server only replies with text to report an error.
                        result.clear();
                        nlohmann::json ignored;
                        parse_response(response, ignored, error);
                        if (error.code == 0) {
                                error.code = RPCError::kInvalidResponse;
                                error.message = "RcomClient: Expected a binary response";
                        }
                }
        }

        bool RcomClient::is_connected()
        {
                return link_->is_connected();
        }

        ILog& RcomClient::log()
        {
                return log_;
        }
}
