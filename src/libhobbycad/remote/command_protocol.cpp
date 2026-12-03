// =====================================================================
//  src/libhobbycad/remote/command_protocol.cpp — command access messages
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include <hobbycad/remote/command_protocol.h>

#include <nlohmann/json.hpp>

#include <algorithm>

namespace hobbycad {
namespace remote {

namespace {

using json = nlohmann::json;

/// Serialize as one line. Invalid UTF-8 in command output (a file name in
/// another encoding) is replaced rather than thrown on: a reply must
/// always go out.
std::string line(const json& j)
{
    return j.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
}

/// The id as JSON text, or "null". Only numbers and strings are ids.
std::string idText(const json& j)
{
    auto it = j.find("id");
    if (it == j.end() || !(it->is_number() || it->is_string()))
        return "null";
    return it->dump();
}

/// A member that is a string, else empty: a reply from anywhere must not
/// throw on a wrong type.
std::string stringMember(const json& j, const char* key)
{
    auto it = j.find(key);
    return (it != j.end() && it->is_string()) ? it->get<std::string>() : std::string();
}

/// Nesting depth of JSON text, strings skipped: a line of a million
/// brackets is refused before any parser sees it.
int nestingDepth(const std::string& text)
{
    int depth = 0, deepest = 0;
    bool inString = false, escaped = false;
    for (const char ch : text) {
        if (inString) {
            if (escaped)
                escaped = false;
            else if (ch == '\\')
                escaped = true;
            else if (ch == '"')
                inString = false;
            continue;
        }
        if (ch == '"')
            inString = true;
        else if (ch == '{' || ch == '[')
            deepest = std::max(deepest, ++depth);
        else if (ch == '}' || ch == ']')
            --depth;
    }
    return deepest;
}

json idValue(const std::string& idJson)
{
    json id = json::parse(idJson, nullptr, false);
    return id.is_discarded() ? json(nullptr) : id;
}

}  // namespace

bool parseRequest(const std::string& text, CommandRequest& out, std::string& error)
{
    if (nestingDepth(text) > kMaxJsonDepth) {
        error = "the request is nested too deeply";
        return false;
    }
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        error = "a request is one JSON object per line";
        return false;
    }
    out.idJson = idText(j);
    auto cmd = j.find("command");
    if (cmd == j.end() || !cmd->is_string()) {
        error = "the request has no \"command\" string";
        return false;
    }
    out.command = cmd->get<std::string>();
    auto verbose = j.find("verbose");
    out.verbose = verbose != j.end() && verbose->is_boolean() && verbose->get<bool>();
    if (out.command.size() > kMaxCommandBytes) {
        error = "the command is too long";
        return false;
    }
    if (out.command.find_first_of("\r\n") != std::string::npos) {
        error = "a command is one line; send several requests instead";
        return false;
    }
    for (const unsigned char ch : out.command) {
        if ((ch < 0x20 && ch != '\t') || ch == 0x7f) {
            error = "the command holds a control character";
            return false;
        }
    }
    return true;
}

std::string encodeRequest(const CommandRequest& request)
{
    json j{{"id", idValue(request.idJson)}, {"command", request.command}};
    if (request.verbose)
        j["verbose"] = true;
    return line(j);
}

std::string encodeReply(const CommandReply& reply)
{
    json j{{"id", idValue(reply.idJson)},
           {"ok", reply.ok},
           {"output", reply.output},
           {"error", reply.error}};
    if (!reply.state.empty()) {
        json state = json::object();
        for (const auto& [name, value] : reply.state)
            state[name] = value;
        j["state"] = state;
    }
    if (!reply.hints.empty())
        j["hints"] = reply.hints;
    return line(j);
}

bool parseReply(const std::string& text, CommandReply& out, std::string& error)
{
    if (nestingDepth(text) > kMaxJsonDepth) {
        error = "not a reply";
        return false;
    }
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("ok") || !j["ok"].is_boolean()) {
        error = "not a reply";
        return false;
    }
    out.idJson = idText(j);
    out.ok = j["ok"].get<bool>();
    out.output = stringMember(j, "output");
    out.error = stringMember(j, "error");
    out.state.clear();
    out.hints.clear();
    if (auto st = j.find("state"); st != j.end() && st->is_object()) {
        for (auto it = st->begin(); it != st->end(); ++it)
            if (it->is_string())
                out.state.emplace_back(it.key(), it->get<std::string>());
    }
    if (auto h = j.find("hints"); h != j.end() && h->is_array()) {
        for (const auto& hint : *h)
            if (hint.is_string())
                out.hints.push_back(hint.get<std::string>());
    }
    return true;
}

std::string encodeGreeting(const std::string& programVersion)
{
    return line(json{{"hobbycad", programVersion}, {"protocol", kProtocolVersion}});
}

}  // namespace remote
}  // namespace hobbycad
