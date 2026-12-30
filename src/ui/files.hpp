// File manager: the screen in the settings (system), and the picker opened by choose_file and
// choose_folder over any other screen.
#pragma once
#include "core/files.hpp"
#include "ui/app.hpp"

namespace catui {

std::unique_ptr<Screen> make_files(App& app, const fs::path& folder = {}, const fs::path& focus = {});
std::unique_ptr<Screen> make_file_picker(App& app, const FileWanted& wanted);
std::string file_result_text(const FileResult& r);  // "copiado: 3 itens"

}  // namespace catui
