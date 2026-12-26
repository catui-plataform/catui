// Runs the app's main as a separate executable (self_path in core/platform.cpp).
extern "C" int SDL_main(int argc, char** argv);

int main(int argc, char** argv) { return SDL_main(argc, argv); }
