// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// binguschat-cli: drives the core from a terminal, for trying it against real servers.
//
//   binguschat-cli [--issuer ORIGIN --login NAME] [--guild ORIGIN] [--invite CODE] [--database PATH]
//                  [--view ORIGIN [--channel ID [--send TEXT] [--attach FILE]]] [--watch SECONDS] [--clock-offset-days DAYS]
//
// With --login it signs in; the password comes from BINGUSCHAT_PASSWORD, or is read from the
// terminal without echo. Without it, it resumes whatever --database holds. Without --database,
// everything stays in memory. --watch keeps printing background events (renewals, revalidations,
// lost sessions, polled activity) for that long. --view makes a joined guild active first, so its
// live events print as they happen (it stays active for 10 minutes). --channel opens one of its
// channels and prints its latest messages; --send sends a message there, --attach with a file,
// and the attachments of messages printed are downloaded beside --database. --clock-offset-days runs the core's session clock that many days
// ahead, to reach deadlines such as the day-20 revalidation now; for development only.

#include <binguschat/core/core.hpp>
#include <binguschat/core/overloaded.hpp>

#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <mutex>
#include <optional>
#include <print>
#include <ranges>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

#if !defined(_WIN32)
    #include <termios.h>
    #include <unistd.h>
#endif

namespace {

using namespace binguschat::core;
using namespace std::chrono_literals;

struct Options {
    std::string issuer;
    std::string login;
    std::optional<std::string> guild;
    std::optional<std::string> invite;
    std::optional<std::string> database;
    std::optional<std::string> view;
    std::optional<std::string> channel;
    std::optional<std::string> send;
    std::optional<std::string> attach;
    std::optional<int> watch_seconds;
    int clock_offset_days = 0;
};

std::optional<Options> parse(std::span<char*> arguments)
{
    Options options;

    for (std::size_t index = 1; index + 1 < arguments.size(); index += 2) {
        std::string_view name = arguments[index];
        std::string value = arguments[index + 1];

        if (name == "--issuer") {
            options.issuer = value;
        } else if (name == "--login") {
            options.login = value;
        } else if (name == "--guild") {
            options.guild = value;
        } else if (name == "--invite") {
            options.invite = value;
        } else if (name == "--database") {
            options.database = value;
        } else if (name == "--view") {
            options.view = value;
        } else if (name == "--channel") {
            options.channel = value;
        } else if (name == "--send") {
            options.send = value;
        } else if (name == "--attach") {
            options.attach = value;
        } else if (name == "--watch" || name == "--clock-offset-days") {
            int number = 0;
            auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);

            if (error != std::errc { } || end != value.data() + value.size() || number < 0) {
                return std::nullopt;
            }

            if (name == "--watch") {
                options.watch_seconds = number;
            } else {
                options.clock_offset_days = number;
            }
        } else {
            return std::nullopt;
        }
    }

    // Signing in needs both; doing nothing at all is a usage error.
    bool signs_in = !options.issuer.empty() || !options.login.empty();

    if (arguments.size() % 2 == 0 || (signs_in && (options.issuer.empty() || options.login.empty()))
        || (!signs_in && !options.guild && !options.watch_seconds)) {
        return std::nullopt;
    }

    return options;
}

std::string read_password()
{
    if (const char* from_environment = std::getenv("BINGUSCHAT_PASSWORD")) { // NOLINT(concurrency-mt-unsafe)
        return from_environment;
    }

    std::print(stderr, "Password: ");
    std::string password;

#if !defined(_WIN32)
    termios saved { };
    bool terminal = tcgetattr(STDIN_FILENO, &saved) == 0;

    if (terminal) {
        termios hidden = saved;
        hidden.c_lflag &= ~static_cast<tcflag_t>(ECHO);
        tcsetattr(STDIN_FILENO, TCSANOW, &hidden);
    }

    std::getline(std::cin, password);

    if (terminal) {
        tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    }
#else
    throw std::logic_error { "not implemented on Windows: hidden password prompt" };
#endif

    std::println(stderr, "");
    return password;
}

std::string_view kind_name(FailureKind kind)
{
    switch (kind) {
    case FailureKind::INVALID_INPUT:
        return "invalid input";
    case FailureKind::NOT_SIGNED_IN:
        return "not signed in";
    case FailureKind::NETWORK:
        return "network";
    case FailureKind::TLS:
        return "TLS";
    case FailureKind::TIMEOUT:
        return "timeout";
    case FailureKind::SERVER:
        return "server";
    case FailureKind::PROTOCOL:
        return "protocol";
    case FailureKind::DECLINED:
        return "declined";
    case FailureKind::EXPIRED:
        return "expired";
    }

    return "unknown";
}

std::string describe(const Failure& failure)
{
    return std::format("{} failure ({}): {}", kind_name(failure.kind), failure.code, failure.message);
}

std::string flags(const ChannelPermissions& permissions)
{
    return std::format("{}{}{}{}", permissions.view_channel ? 'v' : '-', permissions.read_history ? 'r' : '-',
        permissions.send_messages ? 's' : '-', permissions.manage_messages ? 'm' : '-');
}

std::string member_name(const Member& member)
{
    return member.display_name.value_or(member.username.value_or(member.id));
}

void print_state(const GuildState& state)
{
    std::println("guild {} ({}), {} membership, cursor {}", state.name, state.origin, state.membership_mode, state.cursor);
    std::println("  you: {}{}, top role position {}, manage channels: {}", member_name(state.self),
        state.self.is_owner ? " (owner)" : "", state.top_role_position, state.permissions.manage_channels ? "yes" : "no");

    std::println("  channels (view/read/send/manage):");

    for (const auto& channel : state.channels) {
        std::println("    #{} [{}]{}{}", channel.name, flags(channel.permissions),
            channel.slowmode_seconds > 0 ? std::format(" slowmode {}s", channel.slowmode_seconds) : "",
            channel.topic ? " - " + *channel.topic : "");
    }

    std::println("  roles:");

    for (const auto& role : state.roles) {
        std::println("    {} (position {})", role.name, role.position);
    }

    std::println("  members: {}{}", state.members.size(), state.members_complete ? "" : " (partial)");

    for (const auto& member : state.members | std::views::take(10)) {
        std::println("    {}{}", member_name(member), member.is_owner ? " (owner)" : "");
    }
}

std::string describe(const Guild& guild)
{
    return std::format("{} (guild {}, member {}), idle until {:%F %R}, revalidate at {:%F %R}, hard deadline {:%F %R}",
        guild.origin, guild.id, guild.member_id, guild.idle_expires_at, guild.identity_revalidate_at,
        guild.identity_hard_expires_at);
}

class Terminal {
public:
    explicit Terminal(Config config)
        : core_ { std::move(config), [this] {
                     std::scoped_lock lock { mutex_ };
                     woken_ = true;
                     changed_.notify_one();
                 } }
    {
    }

    Core& core()
    {
        return core_;
    }

    // Prints events until `done` says the awaited one arrived. Answers origin-change prompts on stdin.
    // Prints every event for this long, whatever happens.
    void watch(std::chrono::seconds duration)
    {
        auto deadline = std::chrono::steady_clock::now() + duration;

        while (true) {
            {
                std::unique_lock lock { mutex_ };

                if (!changed_.wait_until(lock, deadline, [this] { return woken_; })) {
                    return;
                }

                woken_ = false;
            }

            for (auto& event : core_.drain()) {
                static_cast<void>(show(event));
            }
        }
    }

    template <typename Done>
    bool run_until(Done done)
    {
        while (true) {
            {
                std::unique_lock lock { mutex_ };

                if (!changed_.wait_for(lock, 60s, [this] { return woken_; })) {
                    std::println(stderr, "no answer within a minute");
                    return false;
                }

                woken_ = false;
            }

            for (auto& event : core_.drain()) {
                if (auto result = show(event); result.has_value()) {
                    return *result;
                }

                if (done(event)) {
                    return true;
                }
            }
        }
    }

private:
    // Prints the event; returns false for failures that end the run.
    std::optional<bool> show(Event& event)
    {
        return std::visit(Overloaded {
                              [](Restored& restored) -> std::optional<bool> {
                                  std::println("restored: {} account, {} guild(s), {} setting(s)",
                                      restored.account ? restored.account->username : "no", restored.guilds.size(),
                                      restored.settings.size());
                                  return std::nullopt;
                              },
                              [](StorageFailed& failed) -> std::optional<bool> {
                                  std::println("storage failed: {}", failed.message);
                                  return std::nullopt;
                              },
                              [](SignedIn& signed_in) -> std::optional<bool> {
                                  std::println("signed in as {} ({}) at {}, session until {:%F %R}", signed_in.account.username,
                                      signed_in.account.display_name, signed_in.account.issuer, signed_in.session_expires_at);
                                  return std::nullopt;
                              },
                              [](SignInFailed& failed) -> std::optional<bool> {
                                  std::println("sign-in failed: {}", describe(failed.failure));
                                  return false;
                              },
                              [this](ConfirmOriginChange& prompt) -> std::optional<bool> {
                                  std::print("{} says its canonical origin is {}. Continue there? [y/N] ", prompt.from, prompt.to);
                                  std::string answer;
                                  std::getline(std::cin, answer);

                                  static_cast<void>(core_.submit(AnswerOriginChange { prompt.request, answer == "y" || answer == "Y" }));
                                  return std::nullopt;
                              },
                              [](GuildJoined& joined) -> std::optional<bool> {
                                  std::println("joined {}", describe(joined.guild));
                                  return std::nullopt;
                              },
                              [](GuildJoinFailed& failed) -> std::optional<bool> {
                                  std::println("join failed: {}", describe(failed.failure));
                                  return false;
                              },
                              [](GuildUpdated& updated) -> std::optional<bool> {
                                  std::println("guild updated: {}", describe(updated.guild));
                                  return std::nullopt;
                              },
                              [](GuildSessionLost& lost) -> std::optional<bool> {
                                  std::println("guild session lost at {}: {}", lost.origin, describe(lost.reason));
                                  return std::nullopt;
                              },
                              [](AccountUpdated& updated) -> std::optional<bool> {
                                  std::println("ID session refreshed, until {:%F %R}", updated.session_expires_at);
                                  return std::nullopt;
                              },
                              [](GuildActivity& activity) -> std::optional<bool> {
                                  std::println("activity at {}: {} event(s), {} channel(s) with new messages, {} notice(s)",
                                      activity.origin, activity.events, activity.channels.size(), activity.notices.size());

                                  for (const auto& notice : activity.notices) {
                                      std::println("  {} {} in {}: {}", notice.cursor, notice.type, notice.channel_id.value_or("-"), notice.data);
                                  }

                                  return std::nullopt;
                              },
                              [this](ChannelMessagesChanged& changed) -> std::optional<bool> {
                                  const auto& messages = changed.messages->messages;

                                  // Fetch every attachment shown, once each.
                                  for (const auto& message : messages) {
                                      for (const auto& file : message->attachments) {
                                          if (fetched_.insert(file.id).second) {
                                              static_cast<void>(core_.submit(FetchAttachment { core_.next_request_id(), changed.messages->origin, file.id }));
                                          }
                                      }
                                  }

                                  std::println("channel {}: {} message(s){}, {} unsent{}", changed.messages->channel_id, messages.size(),
                                      changed.messages->has_older ? " and older ones" : "", changed.messages->pending.size(),
                                      changed.messages->cached ? " (from the cache)" : "");

                                  for (const auto& message : messages | std::views::drop(messages.size() > 5 ? messages.size() - 5 : 0)) {
                                      std::println("  {} {}: {}{}", message->cursor, message->author_member_id,
                                          message->deleted ? "(deleted)" : message->content.value_or(""),
                                          message->attachments.empty() ? "" : std::format(" [{} file(s)]", message->attachments.size()));
                                  }

                                  return std::nullopt;
                              },
                              [](ChannelMessagesFailed& failed) -> std::optional<bool> {
                                  std::println("channel {} failed: {}", failed.channel_id, describe(failed.failure));
                                  return std::nullopt;
                              },
                              [](AttachmentReady& ready) -> std::optional<bool> {
                                  std::println("attachment {} saved at {}", ready.attachment_id, ready.path.string());
                                  return std::nullopt;
                              },
                              [](AttachmentFailed& failed) -> std::optional<bool> {
                                  std::println("attachment {} failed: {}", failed.attachment_id, describe(failed.failure));
                                  return std::nullopt;
                              },
                              [](MessageQueued& queued) -> std::optional<bool> {
                                  std::println("queued {}", queued.message.client_message_id);
                                  return std::nullopt;
                              },
                              [](MessageSent& sent) -> std::optional<bool> {
                                  std::println("sent {} as {} at cursor {}", sent.client_message_id, sent.message.id, sent.message.cursor);
                                  return std::nullopt;
                              },
                              [](MessageSendFailed& failed) -> std::optional<bool> {
                                  std::println("send failed after {} attempt(s): {} {}", failed.message.attempts, failed.message.failure_code,
                                      failed.message.failure_message);
                                  return std::nullopt;
                              },
                              [](MessageActionFailed& failed) -> std::optional<bool> {
                                  std::println("message action failed: {}", describe(failed.failure));
                                  return std::nullopt;
                              },
                              [](GuildLiveEvent& live) -> std::optional<bool> {
                                  std::println("live at {}: {} {} in {}: {}", live.origin, live.event.cursor, live.event.type,
                                      live.event.channel_id.value_or("-"), live.event.data);
                                  return std::nullopt;
                              },
                              [](GuildStateChanged& changed) -> std::optional<bool> {
                                  print_state(*changed.state);
                                  return std::nullopt;
                              },
                              [](GuildLoadFailed& failed) -> std::optional<bool> {
                                  std::println("loading {} failed: {}", failed.origin, describe(failed.failure));
                                  return std::nullopt;
                              },
                              [](SignedOut& signed_out) -> std::optional<bool> {
                                  std::println("signed out: {}", describe(signed_out.reason));
                                  return std::nullopt;
                              },
                              [](auto&) -> std::optional<bool> { return std::nullopt; },
                          },
            event);
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    bool woken_ = false;

    std::set<std::string> fetched_;

    // Last: its threads stop before the members its wake callback uses.
    Core core_;
};

} // namespace

int main(int argc, char* argv[])
{
    auto options = parse(std::span { argv, static_cast<std::size_t>(argc) });

    if (!options) {
        std::println(stderr,
            "usage: binguschat-cli [--issuer ORIGIN --login NAME] [--guild ORIGIN] [--invite CODE] [--database PATH]\n"
            "                      [--view ORIGIN [--channel ID [--send TEXT] [--attach FILE]]] [--watch SECONDS] [--clock-offset-days DAYS]");
        return 2;
    }

    Config config;

    // Downloads go beside the database, so one --database keeps a run's files together.
    if (options->database) {
        config.database_path = *options->database;
        config.cache_directory = std::filesystem::path { *options->database }.parent_path() / "cache";
    }

    if (options->clock_offset_days > 0) {
        std::chrono::days offset { options->clock_offset_days };
        std::println(stderr, "session clock runs {} days ahead", options->clock_offset_days);

        config.wall_clock = [offset] {
            return std::chrono::time_point_cast<std::chrono::milliseconds>(std::chrono::system_clock::now()) + offset;
        };
    }

    Terminal terminal { std::move(config) };

    if (!options->login.empty()) {
        std::string password = read_password();
        auto request = terminal.core().next_request_id();
        static_cast<void>(terminal.core().submit(SignIn { request, options->issuer, options->login, std::move(password) }));

        if (!terminal.run_until([](const Event& event) { return std::holds_alternative<SignedIn>(event); })) {
            return 1;
        }
    }

    if (options->guild) {
        static_cast<void>(terminal.core().submit(JoinGuild { terminal.core().next_request_id(), *options->guild, options->invite }));

        if (!terminal.run_until([](const Event& event) { return std::holds_alternative<GuildJoined>(event); })) {
            return 1;
        }
    }

    if (options->view) {
        static_cast<void>(terminal.core().submit(ViewGuild { terminal.core().next_request_id(), *options->view }));

        if (options->channel) {
            static_cast<void>(terminal.core().submit(OpenChannel { terminal.core().next_request_id(), *options->view, *options->channel, 1 }));
        }

        if (options->channel && (options->send || options->attach)) {
            SendMessage send { terminal.core().next_request_id(), *options->view, *options->channel, options->send.value_or("") };

            if (options->attach) {
                send.files.push_back(std::filesystem::absolute(*options->attach));
            }

            static_cast<void>(terminal.core().submit(std::move(send)));
        }
    }

    if (options->watch_seconds) {
        terminal.watch(std::chrono::seconds { *options->watch_seconds });
    }

    return 0;
}
