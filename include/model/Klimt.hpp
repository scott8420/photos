#pragma once
// model/Klimt -- s023. Where is the klimt program?
//
// s016 looked only on PATH. Started from the desktop (the dock, the app
// grid) Photos gets the session's PATH, which often lacks ~/.local/bin --
// where Klimt's install.sh puts it -- so Photos said "not installed" while
// `which klimt` in a terminal found it. Now, in order:
//
//   0. s024: the path Scott chose with "Locate Klimt..." (saved in
//      ~/.config/photos/klimt-path), when it is still there and runnable;
//   1. $PHOTOS_KLIMT (a full path, to point at a build tree);
//   2. PATH;
//   3. ~/.local/bin/klimt, ~/bin/klimt, /usr/local/bin/klimt, /usr/bin/klimt;
//   4. the Exec= of Klimt's desktop file (io.github.scott8420.Klimt.desktop)
//      in ~/.local/share/applications, the XDG data dirs, and the Flatpak
//      export folders.
//
// GTK-free: the caller passes the environment and how to test a file, so
// the selftest can try every step.

#include <functional>
#include <string>
#include <vector>

namespace photos::model::klimt {

inline constexpr const char* kAppId = "io.github.scott8420.Klimt";

struct Env {
    std::string saved;           // s024: ~/.config/photos/klimt-path's line
    std::string override_path;   // $PHOTOS_KLIMT
    std::string path;            // $PATH
    std::string home;            // $HOME
    std::string data_home;       // $XDG_DATA_HOME ("" = ~/.local/share)
    std::string data_dirs;       // $XDG_DATA_DIRS ("" = /usr/local/share:/usr/share)
};

// true when `path` is a file we may run.
using Runnable = std::function<bool(const std::string& path)>;
// The text of a file, or "" when there is none.
using ReadFile = std::function<std::string(const std::string& path)>;

// The program from a desktop file's text: the Exec= line of [Desktop Entry],
// its first word (quotes honoured), "" when none. A bare name ("klimt") is
// returned as is; the caller resolves it.
std::string exec_of(const std::string& desktop_text);

// Every place looked, in order (for the "not found" message and the tests).
std::vector<std::string> candidates(const Env& env);

// The full path of klimt, or "" when it is nowhere.
std::string find(const Env& env, const Runnable& runnable, const ReadFile& read);

// The real thing: the process environment, access(X_OK), the files on disk.
std::string find();
std::vector<std::string> places_looked();

// s024: the path the user located by hand. "" = none saved.
std::string saved_file();                     // ~/.config/photos/klimt-path
std::string load_saved(const std::string& file);
bool save(const std::string& file, const std::string& path);   // "" forgets it

// s024: the last lines of Klimt's stderr log (for "Klimt stopped with an error").
std::string tail(const std::string& text, int lines);

}  // namespace photos::model::klimt
