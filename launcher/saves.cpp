#include "saves.h"

#include <ctime>
#include <fstream>
#include <vector>

#include "exi.hpp"
#include "text.h"

namespace fs = std::filesystem;

// ---- GameCube: Dolphin keeps one .gci file per save, our games one memory card per game.

constexpr size_t kBlock = 0x2000, kSystemBlocks = 5, kBlocks = MemoryCard::kSize / kBlock, kEntry = 64;

// The files of this game: a directory entry of the card, which starts with the game's ID, then the blocks.
static std::vector<std::string> gci_files(const fs::path& dolphin, const std::string& id) {
  const char* region = id[3] == 'E' ? "USA" : id[3] == 'J' ? "JAP" : "EUR";
  std::vector<std::string> found;
  std::error_code error;
  for (const auto& file : fs::directory_iterator(dolphin / "GC" / region / "Card A", error)) {
    if (file.path().extension() != ".gci") continue;
    std::string content = read_file(file.path());
    if (content.size() > kEntry && (content.size() - kEntry) % kBlock == 0 && content.starts_with(id)) found.push_back(std::move(content));
  }
  return found;
}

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

static std::string make_card(const std::vector<std::string>& files, const fs::path& to) {
  std::string error;
  fs::remove(to);
  if (!MemoryCard().open(to.string(), &error)) return error;  // makes an empty card
  std::string card = read_file(to);
  size_t next = kSystemBlocks;
  for (size_t i = 0; i < files.size(); ++i) {
    const size_t first = next, blocks = (files[i].size() - kEntry) / kBlock;
    next += blocks;
    if (next > kBlocks) return "This save is too big for the memory card.";
    card.replace(first * kBlock, blocks * kBlock, files[i], kEntry);
    for (size_t copy = 0; copy < 2; ++copy) {
      const size_t entry = (1 + copy) * kBlock + i * kEntry, map = (3 + copy) * kBlock;
      card.replace(entry, kEntry, files[i], 0, kEntry);
      put16(card, entry + 0x36, first);
      put16(card, entry + 0x38, blocks);
      for (size_t block = first; block < next; ++block) put16(card, map + 2 * block, block + 1 < next ? block + 1 : 0xFFFF);
    }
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

static fs::path wii_save(const fs::path& dolphin, const std::string& id) {
  char name[9];
  std::snprintf(name, sizeof name, "%02x%02x%02x%02x", id[0], id[1], id[2], id[3]);
  std::error_code error;
  for (const char* kind : {"00010000", "00010004"})  // a disc, a disc that also installs a channel
    if (const fs::path save = fs::path("title") / kind / name / "data"; !fs::is_empty(dolphin / "Wii" / save, error) && !error) return save;
  return {};
}

// ----

bool Saves::in_dolphin(const std::string& id, bool wii) const {
  return wii ? !wii_save(dolphin, id).empty() : !gci_files(dolphin, id).empty();
}

std::string Saves::bring(const std::string& id, bool wii) const try {
  const fs::path wii_part = wii ? wii_save(dolphin, id) : "";
  const fs::path to = wii ? ours / "nand" / wii_part : ours / id / "MemoryCardA.raw", made = to.string() + ".part";
  fs::create_directories(to.parent_path());
  if (wii) {
    if (wii_part.empty()) return "Dolphin has no save for this game.";
    fs::remove_all(made);
    fs::copy(dolphin / "Wii" / wii_part, made, fs::copy_options::recursive);
  } else {
    const auto files = gci_files(dolphin, id);
    if (files.empty()) return "Dolphin has no save for this game.";
    if (const std::string error = make_card(files, made); !error.empty()) return error;
  }
  if (fs::exists(to)) {
    char date[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(date, sizeof date, " %Y-%m-%d %H.%M.%S", std::localtime(&now));
    const fs::path kept = aside / (id + date);
    fs::create_directories(kept);
    fs::rename(to, kept / to.filename());
  }
  fs::rename(made, to);
  return "";
} catch (const fs::filesystem_error& error) {
  return "The save could not be copied: " + error.code().message() + ".";
}
