// Media shown on a home tile (ui/media_edit): an image, or an animation such as a GIF or video.
// ffmpeg runs once per file in a separate process (`catui animate`) and the resulting frames are
// stored in the data folder (animations/), limited by kSide, kFps and kSeconds. Playback uses a
// memory mapped file, read ahead by a thread. We only use the ffmpeg from the CATui
// store, never the system's, to get the same results everywhere.
#pragma once
#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

#include "core/json.hpp"
#include "core/worker.hpp"
#include "gfx/canvas.hpp"
#include "library/library.hpp"

namespace catui {

inline constexpr const char* kFfmpeg = "ffmpeg";
// Extensions accepted for media: images we can decode, plus what ffmpeg handles.
inline constexpr const char* kSeenKinds = "png;jpg;jpeg;bmp;gif;webp;apng;mp4;webm;mkv;mov;avi;m4v;mpg;mpeg;ogv;flv;wmv;3gp";
fs::path ffmpeg_program();  // Empty if not installed.
// Implements `catui animate`. Returns 0 on success.
int make_animation(const fs::path& ffmpeg, const fs::path& file, const fs::path& out);
// Makes a small mp4 with the size, speed and length that make_animation keeps, so nothing seen is lost.
std::vector<std::string> small_video_command(const fs::path& ffmpeg, const fs::path& file, const fs::path& out, size_t most);

// Playback settings: loop or ping-pong, how it fits its area, and speed.
struct Motion {
    enum Loop { Forward, PingPong } loop = Forward;
    // Fill crops, Fit adds bars, Stretch ignores the aspect ratio.
    enum Filling { Fill, Fit, Stretch } fit = Fill;
    float speed = 1;
    bool operator==(const Motion&) const = default;
};
inline constexpr float kSpeeds[] = {0.5f, 1, 1.5f, 2};
inline constexpr Color kClear = 0;
inline constexpr int kSlideSeconds[] = {3, 5, 8, 12, 20};

// Files shown on a tile. More than one makes a slideshow, with each shown for `seconds`.
struct Media {
    std::vector<fs::path> files;
    Motion motion;
    int seconds = 5;
    bool operator==(const Media&) const = default;
    // Returns the file to show at `time`, when it started and its progress from 0 to 1.
    int slide(double time, double& since, float& gone) const;
};
void write_media(Json& j, const Media& m);  // "files", "loop", "fit", "speed", "seconds"
Media media_of(const Json& j);

// Current frame of an animation, scaled for one place. Owned by whoever draws it.
struct Showing {
    std::shared_ptr<const Image> fine;
    Image small;
    int frame = -1, w = 0, h = 0;
    Motion motion;
    Color back = 0;
    const void* clip = nullptr;
};

class Animations {
public:
    enum State { NoTool, Working, Reading, Ready, Failed };
    State state(const fs::path& file);
    // Gets the frame at `time` for an area of w x h over `back`. Use kClear to keep the
    // transparency. Returns false if there is no frame yet.
    bool show(Showing& s, const fs::path& file, double time, const Motion& motion, int w, int h, Color back);
    // Same for a still image (ArtBook::image). Does nothing if it's null.
    void show_still(Showing& s, const std::shared_ptr<const Image>& picture, const Motion& motion, int w, int h, Color back);
    void changed(const fs::path& file) { failed_.erase(file.string()), tried_.erase(file.string()); }  // It was missing before.
    void update();
    bool has_tool() { return !tool().empty(); }
    void look_for_tool();  // Looks for ffmpeg again, after the store installs it.
    // Convert in the background. Off without a window, so scripts always give the same image.
    void make_apart(bool on);

    // An animation that is Ready, to read its frames from another thread. Keeps the file open.
    class Reel;
    std::shared_ptr<const Reel> reel(const fs::path& file);

private:
    struct Clip {
        MappedFile map;
        int w = 0, h = 0, count = 0;
        std::vector<uint32_t> ends;
        uint64_t used = 0;
        // ms, 0 if never
        std::vector<uint64_t> asked;
        std::vector<std::atomic<uint64_t>> read;
        const uint8_t* frame(int i) const;
    };
    using ClipPtr = std::shared_ptr<Clip>;
    static ClipPtr open(const fs::path& file);
    ClipPtr clip(const fs::path& file);
    void keep(const std::string& key, ClipPtr clip);
    void take_opened();
    void read_ahead(const ClipPtr& clip, int frame);
    void start();
    static int frame_at(const Clip& c, double time, const Motion& motion);
    // A frame as it fits an area of w x h, before cropping it.
    static Image fitted(const Color* from, int cw, int ch, const Motion& motion, int w, int h, Color back);
    // Does nothing if the frame in `s` is already the right one.
    void make(Showing& s, const void* clip, int frame, const Color* from, int cw, int ch, const Motion& motion, int w, int h, Color back);
    const fs::path& tool();
    // up to 16, more only if all are on screen
    std::map<std::string, ClipPtr> clips_;
    std::map<std::string, bool> failed_;
    std::set<std::string> tried_, opening_;
    fs::path tool_;
    bool tool_known_ = false;
    std::deque<fs::path> waiting_;
    fs::path doing_;
    Job job_;
    bool apart_ = false;
    std::mutex lock_;
    std::vector<std::pair<std::string, ClipPtr>> opened_;
    Worker reader_;  // last, its jobs use the members above
};

class Animations::Reel {
public:
    explicit Reel(std::shared_ptr<const Clip> clip) : clip_(std::move(clip)) {}
    double seconds(const Motion& motion) const;  // Until it repeats.
    Image frame(double time, const Motion& motion, int w, int h, Color back, const Crop& crop = {}) const;
    Image whole(double time) const;  // As it is in the file, with its transparency.

private:
    std::shared_ptr<const Clip> clip_;
};

}  // namespace catui
