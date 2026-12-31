#ifndef PC_CF_CONVERT_HPP
#define PC_CF_CONVERT_HPP

#include <atomic>
#include <filesystem>
#include <string>

/*
 * Makes the museum's upper and lower floor from the player's own disc of Animal Crossing: City Folk. Nothing of that
 * game comes with this one: the pictures, models, lines and music are read from the image they pick, and written to
 * the game's folder in simple formats that pc_cf_room.c and the files next to it read.
 */
namespace acgc::cityfolk {

/* Raise it whenever what is written changes: older files are then ignored until the disc is picked again. */
inline constexpr int DataVersion = 1;

enum class Result {
    Success,
    Canceled,
    CannotOpen,    /* not a disc image, or not readable */
    WrongGame,     /* a disc, but not City Folk for North America */
    NeedsGameDisc, /* the GameCube disc could not be read, and Celeste is fitted to its Blathers */
    CannotWrite,
    Damaged,
};

struct Progress {
    std::atomic<int> percent{ 0 };
    std::atomic<bool> cancelRequested{ false };
};

/* Takes some seconds, so call it from a thread of its own. Any image format works for both discs. */
Result convert(const std::string& cityFolkDisc, const std::string& gameDisc, const std::filesystem::path& outputDir,
               Progress& progress, std::string& message);

/* A finished conversion of this version is there. */
bool is_ready(const std::filesystem::path& dir);

} // namespace acgc::cityfolk

#endif
