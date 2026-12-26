// Exposes the commands in api.cpp as MCP tools, using JSON-RPC over stdin and stdout with one
// message per line. The same Host is used until the client disconnects, so its state is kept
// between calls.
#include <cstdio>
#include <iostream>
#include <memory>

#include "api/api.hpp"

namespace catui {

static Json tools() {
    Json list = Json::array();
    for (const Command& c : commands()) {
        Json t = Json::object(), schema = Json::object(), required = Json::array();
        t["name"] = c.name;
        t["description"] = c.about;
        schema["type"] = "object";
        schema["properties"] = Json::object();
        for (const Param& p : c.params) {
            schema["properties"][p.name]["type"] = p.type;
            if (*p.about) schema["properties"][p.name]["description"] = p.about;
            if (p.required) required.push(p.name);
        }
        schema["required"] = required;
        t["inputSchema"] = schema;
        list.push(t);
    }
    Json restart = Json::object();
    restart["name"] = "restart";
    restart["description"] = "Starts the app again, from the boot, as a new player would see it (the settings and the home on the disk stay).";
    restart["inputSchema"]["type"] = "object";
    list.push(restart);
    return list;
}

int mcp_server() {
    // Reserve stdout for the protocol. Anything printed by a core goes to stderr.
    std::FILE* out = take_stdout();
    auto host = std::make_unique<Host>();
    auto send = [&](const Json& message) {
        std::string line = message.dump() + "\n";
        std::fwrite(line.data(), 1, line.size(), out);
        std::fflush(out);
    };
    for (std::string line; std::getline(std::cin, line);) {
        if (line.find_first_not_of(" \r\t") == std::string::npos) continue;
        Json m, reply = Json::object();
        try {
            m = Json::parse(line);
        } catch (const std::exception& e) {
            reply["jsonrpc"] = "2.0", reply["id"] = nullptr, reply["error"]["code"] = -32700, reply["error"]["message"] = e.what();
            send(reply);
            continue;
        }
        if (!m.has("id")) continue;
        const std::string method = m["method"].str_or("");
        reply["jsonrpc"] = "2.0";
        reply["id"] = m["id"];
        Json& result = reply["result"];
        if (method == "initialize") {
            result["protocolVersion"] = m["params"]["protocolVersion"].str_or("2025-06-18");
            result["capabilities"]["tools"] = Json::object();
            result["serverInfo"]["name"] = "catui";
            result["serverInfo"]["title"] = "CATui Runtime";
            result["serverInfo"]["version"] = CATUI_VERSION;
            result["instructions"] =
                "CATui without a window, kept between calls. `script` with words like \"home right ok 2\" does many things and returns a "
                "picture; `look` is the picture alone. Positions are in pixels of the canvas (about 640x360), not of the window.";
        } else if (method == "tools/list") {
            result["tools"] = tools();
        } else if (method == "tools/call") {
            const std::string name = m["params"]["name"].str_or("");
            Reply r;
            if (name == "restart") host = std::make_unique<Host>(), r = {true, "started again", {}};
            else r = host->call(name, m["params"]["arguments"].is_object() ? m["params"]["arguments"] : Json::object());
            Json content = Json::array(), text = Json::object();
            if (!r.picture.empty()) {
                Json image = Json::object();
                image["type"] = "image", image["mimeType"] = "image/png", image["data"] = base64(png_bytes(r.picture));
                content.push(image);
            }
            text["type"] = "text", text["text"] = r.text;
            content.push(text);
            result["content"] = content;
            result["isError"] = !r.ok;
        } else if (method == "ping") {
            result = Json::object();
        } else {
            reply.obj().erase("result");
            reply["error"]["code"] = -32601, reply["error"]["message"] = "no method " + method;
        }
        send(reply);
    }
    return 0;
}

}  // namespace catui
