#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// The Wii's internal storage (saves, settings), as IOS's /dev/fs shows it, kept in a folder of the host.
class Nand {
 public:
  // Results, below zero, as IOS returns them.
  enum : int32_t { kOk = 0, kInvalid = -101, kExists = -105, kNoEntry = -106, kNotEmpty = -115 };

  explicit Nand(std::filesystem::path root);

  int32_t create_dir(const std::string& path);
  int32_t create_file(const std::string& path);
  int32_t remove(const std::string& path);
  int32_t rename(const std::string& from, const std::string& to);
  bool exists(const std::string& path) const;
  // Names in a directory.
  int32_t list(const std::string& path, std::vector<std::string>* names) const;
  // Blocks of 16 KiB and entries used under a directory.
  int32_t usage(const std::string& path, uint32_t* blocks, uint32_t* entries) const;

  bool read(const std::string& path, std::vector<uint8_t>* out) const;
  bool write(const std::string& path, const std::vector<uint8_t>& data);

 private:
  std::filesystem::path host(const std::string& path) const;

  std::filesystem::path root_;
};

// What the console's menu leaves there: language, sound, screen; and the console's region.
void write_system_settings(Nand& nand, bool pal);
// The region as the menu copies it to 0x80003800: enciphered text.
std::vector<uint8_t> console_region(bool pal);
