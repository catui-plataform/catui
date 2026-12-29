// API to control CATui without a window or a player. Used by `catui shot`, `catui call` and `catui
// mcp`. Each Command in api.cpp is available as a CLI command, a script word and an MCP tool.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "ui/app.hpp"

namespace catui {

struct Reply {
    bool ok = true;
    std::string text;
    Image picture;  // Set by commands that return a screenshot.
};

class Host;
struct Param {
    const char* name;
    const char* type;  // JSON Schema type: "string", "number", "integer" or "boolean".
    const char* about;
    bool required = true;
};
struct Command {
    const char* name;
    const char* about;
    std::vector<Param> params;
    std::function<Reply(Host&, const Json& args)> run;
};
const std::vector<Command>& commands();

// App without a window. Time only advances when requested, at 60 fps, so the same commands always
// give the same image.
class Host {
public:
    Host();
    Reply call(const std::string& command, const Json& args);
    // Runs one word of a script, like "right", "2.5", "1280x720" or "drag:10,10:50,10".
    Reply word(const std::string& word);
    Reply script(const std::vector<std::string>& words);
    Image look();  // Screenshot of the window, including the cursor.

    void play(double seconds);
    // Fingers held on the screen, in canvas pixels. Those missing are lifted.
    void put_fingers(const std::vector<std::pair<int, int>>& at);
    void put_mouse(int x, int y, bool down, int clicked = 0, int wheel = 0, bool touch = false);
    App app{false};
    int w = 1920, h = 1080;
    int mouse_x = -1, mouse_y = -1;
    bool mouse_down = false;
};

// Finds a game by path or by part of its name, ignoring case. Returns nullptr if there is none.
const Game* find_game(const Library& library, const std::string& query);

int mcp_server();  // Implements catui mcp: JSON-RPC on stdin and stdout, until stdin is closed.

}  // namespace catui
