#pragma once
// model/LibraryFolders -- s007. The folders Photos scans: a list Scott adds to
// and removes from (s003 had one chosen folder). GTK-free.
//
// The rules the list keeps, so a photo is never counted twice:
//   - no duplicates ("/a" and "/a/" are the same folder);
//   - no folder inside another listed one: adding ~/Pictures/Trip while
//     ~/Pictures is listed changes nothing (it is already in), and adding
//     ~/Pictures while ~/Pictures/Trip is listed takes Trip's place.
// A listed folder that is missing (an unplugged drive) stays listed; the scan
// skips it and the page says "not found".
//
// Kept between runs as one path per line. s003's file held one line, so it
// reads as a list of one; no migration step needed.

#include "model/FolderSource.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model {

// "/a/b/" -> "/a/b" (the root "/" stays "/").
std::string clean_folder(std::string_view path);

// Is `path` the folder `root` or somewhere under it? (Whole components:
// "/a/bc" is not under "/a/b".)
bool is_within(std::string_view path, std::string_view root);

struct AddRoot {
    enum class Result { Added, Already, Covered, Absorbed } result = Result::Added;
    std::string covered_by;              // Covered: the listed folder it is in
    std::vector<std::string> absorbed;   // Absorbed: the listed folders it replaced
};
AddRoot add_root(std::vector<std::string>& roots, std::string_view path);
bool remove_root(std::vector<std::string>& roots, std::string_view path);

// nullopt when there is no file yet (first start: the UI picks a default);
// an empty list is a real answer (Scott removed them all).
std::optional<std::vector<std::string>> load_roots(const std::string& file);
bool save_roots(const std::string& file, const std::vector<std::string>& roots,
                const std::vector<std::string>& hidden = {});

// s008 -- hidden folders: a folder card's x. Exactly that folder's photos
// leave (its subfolders have cards of their own); kept in the same file as
// lines starting with "-". Bring them back with unhide / unhide all.
std::vector<std::string> load_hidden(const std::string& file);
bool hide_folder(std::vector<std::string>& hidden, std::string_view path);    // false: already hidden
bool unhide_folder(std::vector<std::string>& hidden, std::string_view path);
// Drop the photos whose folder is hidden.
void drop_hidden(std::vector<Photo>& photos, const std::vector<std::string>& hidden);

// Every listed folder through FolderSource, as one source. Photos are unique
// by path (the list rules make overlap impossible; this is the belt).
class FoldersSource : public PhotoSource {
public:
    FoldersSource(std::vector<std::string> roots, ScanOptions opt = {}, std::string home = {});
    std::string describe() const override;   // "~/Pictures", "~/Pictures + 2 more", "No folders"
    std::vector<Photo> photos() const override;

private:
    std::vector<std::string> m_roots;
    std::string m_home;
    ScanOptions m_opt;
};

// How many of `photos` live under `root` (for the folder chips).
int count_within(const std::vector<Photo>& photos, std::string_view root);

}  // namespace photos::model
