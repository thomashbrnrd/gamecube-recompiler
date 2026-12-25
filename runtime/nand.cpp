#include "nand.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

Nand::Nand(fs::path root) : root_(std::move(root)) { fs::create_directories(root_); }

// Names are the game's: nothing in them may lead out of the folder.
fs::path Nand::host(const std::string& path) const {
  fs::path out = root_;
  for (const fs::path& part : fs::path(path).relative_path())
    if (part != ".." && part != "." && !part.empty()) out /= part;
  return out;
}

bool Nand::exists(const std::string& path) const { return fs::exists(host(path)); }

int32_t Nand::create_dir(const std::string& path) {
  if (exists(path)) return kExists;
  std::error_code e;
  return fs::create_directory(host(path), e) ? kOk : kNoEntry;
}

int32_t Nand::create_file(const std::string& path) {
  if (exists(path)) return kExists;
  return std::ofstream(host(path)) ? kOk : kNoEntry;
}

int32_t Nand::remove(const std::string& path) {
  if (!exists(path)) return kNoEntry;
  if (host(path) == root_) return kInvalid;
  std::error_code e;
  fs::remove_all(host(path), e);
  return e ? kInvalid : kOk;
}

int32_t Nand::rename(const std::string& from, const std::string& to) {
  if (!exists(from)) return kNoEntry;
  std::error_code e;
  fs::rename(host(from), host(to), e);
  return e ? kInvalid : kOk;
}

int32_t Nand::list(const std::string& path, std::vector<std::string>* names) const {
  if (!fs::is_directory(host(path))) return exists(path) ? kInvalid : kNoEntry;
  for (const auto& entry : fs::directory_iterator(host(path))) names->push_back(entry.path().filename().string());
  std::sort(names->begin(), names->end());
  return kOk;
}

int32_t Nand::usage(const std::string& path, uint32_t* blocks, uint32_t* entries) const {
  if (!exists(path)) return kNoEntry;
  *blocks = 0;
  *entries = 1;
  for (const auto& entry : fs::recursive_directory_iterator(host(path))) {
    ++*entries;
    if (entry.is_regular_file()) *blocks += uint32_t((entry.file_size() + 0x3FFF) / 0x4000);
  }
  return kOk;
}

bool Nand::read(const std::string& path, std::vector<uint8_t>* out) const {
  if (!fs::is_regular_file(host(path))) return false;
  std::ifstream in(host(path), std::ios::binary);
  out->assign(std::istreambuf_iterator<char>(in), {});
  return true;
}

// Through a second file: a stop midway leaves the save as it was.
bool Nand::write(const std::string& path, const std::vector<uint8_t>& data) {
  const fs::path to = host(path), part = to.string() + ".part";
  {
    std::ofstream out(part, std::ios::binary);
    if (!out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()))) return false;
  }
  std::error_code e;
  fs::rename(part, to, e);
  return !e;
}

std::vector<uint8_t> console_region(bool pal) {
  const std::string region = pal ? "EUR" : "USA", text = "AREA=" + region + "\r\nMODEL=RVL-001(" + region +
                                                         ")\r\nDVD=0\r\nMPCH=0x7FFE\r\nCODE=" + (pal ? "LEH" : "LU") +
                                                         "\r\nSERNO=100000000\r\nVIDEO=" + (pal ? "PAL" : "NTSC") +
                                                         "\r\nGAME=" + (pal ? "EU" : "US") + "\r\n";
  std::vector<uint8_t> out(0x100);
  uint32_t key = 0x73B5DBFA;
  for (size_t i = 0; i < out.size(); ++i, key = key << 1 | key >> 31)
    out[i] = uint8_t((i < text.size() ? uint8_t(text[i]) : 0) ^ key);
  return out;
}

namespace {

// SYSCONF: "SCv0", the number of items, where each starts and where they end, the items, and "SCed" at the end of the
// file. An item: its type and the length of its name, the name, its value.
struct Sysconf {
  std::vector<std::vector<uint8_t>> items;

  void add(uint8_t type, const std::string& name, std::initializer_list<uint8_t> value) {
    std::vector<uint8_t> item{uint8_t(type << 5 | (name.size() - 1))};
    item.insert(item.end(), name.begin(), name.end());
    item.insert(item.end(), value);
    items.push_back(std::move(item));
  }

  std::vector<uint8_t> file() const {
    std::vector<uint8_t> out{'S', 'C', 'v', '0', uint8_t(items.size() >> 8), uint8_t(items.size())};
    size_t at = out.size() + 2 * (items.size() + 1);
    auto put_offset = [&] {
      out.push_back(uint8_t(at >> 8));
      out.push_back(uint8_t(at));
    };
    for (const auto& item : items) {
      put_offset();
      at += item.size();
    }
    put_offset();
    for (const auto& item : items) out.insert(out.end(), item.begin(), item.end());
    out.resize(0x4000);
    std::copy_n("SCed", 4, out.end() - 4);
    return out;
  }
};

// The files of WiiConnect24, the console's mail, as on one that never went online: headers and no entry. A game that
// cannot read them (Mario Kart Wii) reports a broken console.
void write_connect24_files(Nand& nand) {
  constexpr uint32_t kDir = 0x57630000;  // "Wc", then what each file is
  auto file = [&](const char* name, size_t size, std::initializer_list<uint32_t> header) {
    std::vector<uint8_t> data(size);
    uint32_t sum = 0;
    auto put = [&](size_t at, uint32_t v) {
      for (int i = 0; i < 4; ++i) data[at + i] = uint8_t(v >> (24 - 8 * i));
    };
    size_t at = 0;
    for (uint32_t v : header) put(at, v), at += 4, sum += v;
    if (size == 0x400) put(size - 4, sum);  // the settings end with the sum of their words
    if (!nand.exists(name)) nand.write(name, data);
  };
  nand.create_dir("/shared2/wc24");
  nand.create_dir("/shared2/wc24/mbox");
  for (const char* settings : {"/shared2/wc24/nwc24msg.cfg", "/shared2/wc24/nwc24msg.cbk"}) file(settings, 0x400, {kDir | 0x4366, 8});
  file("/shared2/wc24/nwc24fl.bin", 0x40 + 100 * (8 + 0x140), {kDir | 0x466C, 2, 100, 0});  // friends: at most, now
  file("/shared2/wc24/nwc24fls.bin", 0x4000, {kDir | 0x4673, 2});
  file("/shared2/wc24/nwc24dl.bin", 0x80 + 120 * (16 + 512), {kDir | 0x446C, 1, 0, 0, 0x00200008, 120u << 16});
  file("/shared2/wc24/mbox/wc24send.ctl", 0x4000, {kDir | 0x5466, 4, 0, 127, 0, 0, 1, 0x80});  // messages: now, at most
  file("/shared2/wc24/mbox/wc24recv.ctl", 0x8000, {kDir | 0x5466, 4, 0, 255, 0, 0, 1, 0x80});
  for (const char* box : {"/shared2/wc24/mbox/wc24send.mbx", "/shared2/wc24/mbox/wc24recv.mbx"}) file(box, 0, {});
}

}  // namespace

void write_system_settings(Nand& nand, bool pal) {
  for (const char* dir : {"/shared2", "/shared2/sys", "/title", "/title/00000001", "/title/00000001/00000002",
                          "/title/00000001/00000002/data", "/title/00010000", "/title/00010001", "/title/00010002",
                          "/title/00010003", "/title/00010004", "/title/00010005", "/title/00010006", "/title/00010007",
                          "/shared2/title", "/shared2/menu", "/shared2/menu/FaceLib", "/meta", "/ticket", "/import",
                          "/shared1", "/sys", "/tmp"})  // games add up the space each of them takes
    nand.create_dir(dir);
  nand.write("/title/00000001/00000002/data/setting.txt", console_region(pal));
  write_connect24_files(nand);
  if (nand.exists("/shared2/sys/SYSCONF")) return;
  enum : uint8_t { kByte = 3, kLong = 5 };
  Sysconf conf;
  conf.add(kByte, "IPL.AR", {1});                 // 16:9
  conf.add(kByte, "IPL.E60", {1});                // 60 Hz on European consoles
  conf.add(kByte, "IPL.PGS", {1});                // progressive scan
  conf.add(kByte, "IPL.SSV", {0});                // no screen saver
  conf.add(kByte, "IPL.LNG", {uint8_t(1)});       // English
  conf.add(kByte, "IPL.SND", {1});                // stereo
  conf.add(kByte, "IPL.DH", {0});                 // horizontal offset
  conf.add(kLong, "IPL.CB", {0, 0, 0, 0});        // clock bias
  conf.add(kByte, "BT.SENS", {0});
  conf.add(kByte, "BT.BAR", {1});                 // sensor bar on top
  conf.add(kByte, "BT.SPKV", {0x58});             // remote speaker volume
  conf.add(kByte, "BT.MOT", {1});                 // rumble
  nand.write("/shared2/sys/SYSCONF", conf.file());
}
