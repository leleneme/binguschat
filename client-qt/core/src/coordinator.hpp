// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/actor.hpp"
#include "binguschat/core/core.hpp"
#include "net/api.hpp"
#include "net/http_client.hpp"
#include "net/origin.hpp"
#include "net/protocol.hpp"
#include "outbox.hpp"
#include "storage/storage.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>

namespace binguschat::core::detail {

// An HTTP exchange started by the coordinator has finished.
struct HttpDone {
    RequestId request;
    net::HttpResult result;
};

using CoordinatorMessage = std::variant<Command, HttpDone>;

// The coordinator's behavior: it owns all client state and is only ever touched by its own thread.
// It never performs I/O; the network thread does that and reports back through its inbox.
//
// Multi-step commands (sign-in, joining a guild) are flows keyed by their request ID. Each step
// starts at most one HTTP request; its HttpDone advances the flow.
class Coordinator {
public:
    // Starts from what storage restored, and sends every change back to it.
    Coordinator(std::shared_ptr<Outbox> outbox, net::HttpClient& http, net::OriginPolicy policy,
        Address<storage::StorageMessage> storage, storage::StoredState restored);

    void on_start(Address<CoordinatorMessage> self);
    void handle(CoordinatorMessage&& message);

private:
    struct SignInFlow {
        enum class Step {
            LOGIN,
            ME,
        };

        Step step = Step::LOGIN;
        std::string issuer;
        std::string token;
    };

    struct JoinFlow {
        enum class Step {
            DISCOVER,
            AWAIT_CONFIRM,
            DISCOVER_HOP,
            CHALLENGE,
            PROOF,
            SESSION,
        };

        Step step = Step::DISCOVER;

        // As the user gave it, normalized.
        std::string requested;

        // The origin every later step uses: `requested`, or the one hop the user confirmed.
        std::string canonical;

        std::optional<std::string> invite;
        net::guild_api::Discovery discovery;
    };

    using Flow = std::variant<SignInFlow, JoinFlow>;

    void handle_ping(Ping&& ping);
    void handle_sign_in(SignIn&& command);
    void handle_join(JoinGuild&& command);
    void handle_answer(AnswerOriginChange&& answer);
    void handle_setting(SetSetting&& command);
    void handle_http(HttpDone&& done);

    void advance(RequestId request, SignInFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, JoinFlow& flow, net::HttpResult&& result);

    void discovered(RequestId request, JoinFlow& flow, net::guild_api::Discovery&& discovery);
    void request_challenge(RequestId request, JoinFlow& flow);

    // Starts an HTTP request whose result comes back as HttpDone for this request. Returns false,
    // after failing the flow, if the network thread cannot take it.
    bool send(RequestId request, net::HttpRequest http_request);

    // Ends the flow with its failure event.
    void fail(RequestId request, Failure failure);

    void save(storage::StorageMessage message);

    std::shared_ptr<Outbox> outbox_;
    net::HttpClient* http_;
    net::OriginPolicy policy_;
    Address<storage::StorageMessage> storage_;
    std::optional<Address<CoordinatorMessage>> self_;
    std::unordered_map<std::uint64_t, Flow> flows_;
    std::optional<storage::IdSessionRecord> id_session_;

    // By canonical origin.
    std::unordered_map<std::string, storage::GuildRecord> guilds_;

    std::uint64_t handled_ = 0;
};

} // namespace binguschat::core::detail
