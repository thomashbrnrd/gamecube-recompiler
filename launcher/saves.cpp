#include "saves.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <vector>

#include "exi.hpp"
#include "text.h"

namespace fs = std::filesystem;

// ---- GameCube: Dolphin keeps one .gci file per save, our games one memory card per game.

constexpr size_t kBlock = 0x2000, kSystemBlocks = 5, kBlocks = MemoryCard::kSize / kBlock, kEntry = 64;

// The files of a game: for the GameCube, as in a .gci, a directory entry of the card, which starts with the game's ID, then the blocks.
using Files = std::map<std::string, std::string>;

static fs::path gci_folder(const fs::path& dolphin, const std::string& id) {
  return dolphin / "GC" / (id[3] == 'E' ? "USA" : id[3] == 'J' ? "JAP" : "EUR") / "Card A";
}

static Files gci_files(const fs::path& dolphin, const std::string& id) {
  Files found;
  std::error_code error;
  for (const auto& file : fs::directory_iterator(gci_folder(dolphin, id), error)) {
    if (file.path().extension() != ".gci") continue;
    std::string content = read_file(file.path());
    if (content.size() > kEntry && (content.size() - kEntry) % kBlock == 0 && content.starts_with(id))
      found[file.path().filename().string()] = std::move(content);
  }
  return found;
}

static size_t get16(const std::string& card, size_t at) { return uint8_t(card[at]) << 8 | uint8_t(card[at + 1]); }

static void put16(std::string& card, size_t at, size_t value) { card[at] = char(value >> 8), card[at + 1] = char(value); }

static void checksum(std::string& card, size_t from, size_t to, size_t at) {
  uint32_t sum = 0, inverse = 0;
  for (; from < to; from += 2) {
    const uint32_t value = uint32_t(uint8_t(card[from]) << 8 | uint8_t(card[from + 1]));
    sum += value, inverse += value ^ 0xFFFF;
  }
  put16(card, at, (sum & 0xFFFF) == 0xFFFF ? 0 : sum);
  put16(card, at + 2, (inverse & 0xFFFF) == 0xFFFF ? 0 : inverse);
}

// Of the two copies of a table, the last one written whole.
static size_t newer(const std::string& card, size_t block, size_t from, size_t to, size_t sum, size_t count) {
  size_t best = 0;
  for (size_t at = block * kBlock; at <= (block + 1) * kBlock; at += kBlock) {
    std::string copy = card.substr(at, kBlock);
    checksum(copy, from, to, sum);
    if (copy == card.substr(at, kBlock) && (!best || int16_t(get16(card, at + count) - get16(card, best + count)) > 0)) best = at;
  }
  return best;
}

static Files card_files(const fs::path& from, const std::string& id) {
  const std::string card = read_file(from);
  Files found;
  if (card.size() < kSystemBlocks * kBlock) return found;
  const size_t directory = newer(card, 1, 0, 0x1FFC, 0x1FFC, 0x1FFA), map = newer(card, 3, 4, kBlock, 0, 4);
  if (!directory || !map) return found;
  for (size_t entry = directory; entry < directory + 127 * kEntry; entry += kEntry) {
    std::string file = card.substr(entry, kEntry);
    if (!file.starts_with(id)) continue;
    size_t block = get16(file, 0x36);
    for (size_t left = get16(file, 0x38); left; --left, block = get16(card, map + 2 * block)) {
      if (block < kSystemBlocks || (block + 1) * kBlock > card.size()) return {};  // damaged: not to be copied over a good one
      file.append(card, block * kBlock, kBlock);
    }
    std::string name = id.substr(4, 2) + "-" + id.substr(0, 4) + "-" + file.substr(8, 32).c_str();
    for (char& letter : name)
      if (uint8_t(letter) < 32 || std::strchr("\"*/:<>?\\|\x7f", letter)) letter = '_';
    found[name + ".gci"] = std::move(file);
  }
  return found;
}

static std::string make_card(const Files& files, const fs::path& to) {
  std::string error;
  fs::remove(to);
  if (!MemoryCard().open(to.string(), &error)) return error;  // makes an empty card
  std::string card = read_file(to);
  size_t next = kSystemBlocks, i = 0;
  for (const auto& [name, file] : files) {
    const size_t first = next, blocks = (file.size() - kEntry) / kBlock;
    next += blocks;
    if (next > kBlocks) return "This save is too big for the memory card.";
    card.replace(first * kBlock, blocks * kBlock, file, kEntry);
    for (size_t copy = 0; copy < 2; ++copy) {
      const size_t entry = (1 + copy) * kBlock + i * kEntry, map = (3 + copy) * kBlock;
      card.replace(entry, kEntry, file, 0, kEntry);
      put16(card, entry + 0x36, first);
      put16(card, entry + 0x38, blocks);
      for (size_t block = first; block < next; ++block) put16(card, map + 2 * block, block + 1 < next ? block + 1 : 0xFFFF);
    }
    ++i;
  }
  for (size_t copy = 0; copy < 2; ++copy) {
    const size_t directory = (1 + copy) * kBlock, map = (3 + copy) * kBlock;
    put16(card, map + 6, kBlocks - next);
    put16(card, map + 8, next - 1);
    checksum(card, directory, directory + 0x1FFC, directory + 0x1FFC);
    checksum(card, map + 4, map + kBlock, map);
  }
  return std::ofstream(to, std::ios::binary) << card ? "" : "The save could not be written.";
}

// ---- Wii: the same files on both sides, in a folder named after the game's ID in hexadecimal.

static fs::path wii_save(const fs::path& console, const std::string& id) {
  char name[9];
  std::snprintf(name, sizeof name, "%02x%02x%02x%02x", id[0], id[1], id[2], id[3]);
  std::error_code error;
  for (const char* kind : {"00010000", "00010004"})  // a disc, a disc that also installs a channel
    if (const fs::path save = fs::path("title") / kind / name / "data"; !fs::is_empty(console / save, error) && !error) return save;
  return {};
}

static Files wii_files(const fs::path& console, const std::string& id) {
  Files found;
  const fs::path save = wii_save(console, id);
  if (save.empty()) return found;
  for (const auto& file : fs::recursive_directory_iterator(console / save))
    if (file.is_regular_file()) found[fs::relative(file, console / save).generic_string()] = read_file(file);
  return found;
}

// ---- Both

// The same for the same save, whatever its files are called and wherever a card had them.
static std::string mark(const Files& files, bool wii) {
  std::vector<std::string> parts;
  for (const auto& [name, content] : files) {
    parts.push_back(wii ? name + '\0' + content : content);
    if (!wii) put16(parts.back(), 0x36, 0);
  }
  std::sort(parts.begin(), parts.end());
  uint64_t hash = 0xCBF29CE484222325;  // FNV-1a
  for (const auto& part : parts)
    for (const char letter : part + '\0') hash = (hash ^ uint8_t(letter)) * 0x100000001B3;
  return files.empty() ? "" : std::to_string(hash);
}

// Replaces what is there, which goes in `kept`; the new save is whole before anything moves.
static void replace(const fs::path& made, const fs::path& to, const fs::path& kept) {
  if (fs::exists(to)) {
    fs::create_directories(kept);
    fs::rename(to, kept / to.filename());
  }
  fs::rename(made, to);
}

static fs::path part(const fs::path& to) {
  fs::create_directories(to.parent_path());
  const fs::path made = to.string() + ".part";
  fs::remove_all(made);
  return made;
}

static bool give_folder(const fs::path& from, const fs::path& to, const std::string& id, const fs::path& kept) {
  const fs::path there = wii_save(to, id), save = to / (there.empty() ? wii_save(from, id) : there), made = part(save);
  fs::copy(from / wii_save(from, id), made, fs::copy_options::recursive);
  replace(made, save, kept);
  return true;
}

static bool give_card(const Files& files, const fs::path& card, const fs::path& kept) {
  const fs::path made = part(card);
  if (!make_card(files, made).empty()) return false;
  replace(made, card, kept);
  return true;
}

static bool give_gci(const Files& files, const Files& before, const fs::path& folder, const fs::path& kept) {
  std::map<fs::path, fs::path> made;
  for (const auto& [name, content] : files) {
    fs::path to = folder / name;
    for (const auto& [old, was] : before)  // the same file of the card, under the name that Dolphin gave it
      if (was.compare(8, 32, content, 8, 32) == 0) to = folder / old;
    made[to] = part(to);
    if (!(std::ofstream(made[to], std::ios::binary) << content).flush()) return false;
  }
  for (const auto& [to, from] : made) replace(from, to, kept);
  return true;
}

bool Saves::share(const std::string& id, bool wii, Side keep) const try {
  if (!fs::exists(dolphin)) return true;
  const fs::path card = ours / id / "MemoryCardA.raw", folder = gci_folder(dolphin, id);
  const Files theirs = wii ? wii_files(dolphin / "Wii", id) : gci_files(dolphin, id);
  const Files here = wii ? wii_files(ours / "nand", id) : card_files(card, id);
  const std::string a = mark(theirs, wii), b = mark(here, wii), last = read_file(known / id);
  if (a != b) {
    if (a.empty() || b.empty())  // no save never replaces one
      keep = a.empty() ? Side::Ours : Side::Dolphin;
    else if (keep == Side::None && (a == last || b == last))
      keep = a == last ? Side::Ours : Side::Dolphin;
    if (keep == Side::None) return false;
    char date[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(date, sizeof date, " %Y-%m-%d %H.%M.%S", std::localtime(&now));
    const fs::path kept = aside / (id + date);
    const bool given = keep == Side::Dolphin
                           ? (wii ? give_folder(dolphin / "Wii", ours / "nand", id, kept) : give_card(theirs, card, kept))
                           : (wii ? give_folder(ours / "nand", dolphin / "Wii", id, kept) : give_gci(here, theirs, folder, kept));
    if (!given) return true;
  }
  fs::create_directories(known);
  std::ofstream(known / id) << (keep == Side::Ours ? b : a);
  return true;
} catch (const fs::filesystem_error&) {
  return true;  // both stay as they were, for the next time
}

int64_t Saves::date(const std::string& id, bool wii, Side side) const {
  const bool theirs = side == Side::Dolphin;
  const fs::path console = theirs ? dolphin / "Wii" : ours / "nand", card = ours / id / "MemoryCardA.raw";
  std::vector<fs::path> files;
  if (wii)
    for (const auto& [name, content] : wii_files(console, id)) files.push_back(console / wii_save(console, id) / name);
  else if (theirs)
    for (const auto& [name, content] : gci_files(dolphin, id)) files.push_back(gci_folder(dolphin, id) / name);
  else
    files.push_back(card);
  int64_t last = 0;
  std::error_code error;
  for (const auto& file : files) {
    const auto ago = fs::file_time_type::clock::now() - fs::last_write_time(file, error);
    if (!error) last = std::max<int64_t>(last, std::time(nullptr) - std::chrono::duration_cast<std::chrono::seconds>(ago).count());
  }
  return last;
}
