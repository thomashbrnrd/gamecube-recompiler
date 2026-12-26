#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "analysis.hpp"
#include "dol.hpp"
#include "emit_c.hpp"
#include "ppc_decode.hpp"

namespace {

int usage() {
  std::fprintf(stderr,
               "usage (a disc image does for file.dol; with one, any command may end with --module PATH@BASE,BSS,\n"
               "for each .rel module and the addresses where the game loads it, and --loaded DIR, for the code that the runtime\n"
               "saw the game load, kept in DIR):\n"
               "       ppcrecomp opcodes <file.dol>              opcode histogram of the text sections\n"
               "       ppcrecomp disasm <file.dol>               one line per text word: address word op\n"
               "       ppcrecomp functions <file.dol> [out.tsv]  discover functions\n"
               "       ppcrecomp waitloops <file.dol>            heads of the loops that wait for an interrupt\n"
               "       ppcrecomp files <disc> [path out]         list the disc's files, or extract one\n"
               "       ppcrecomp emit <file.dol> <dir>           generate C code, one function per guest function\n");
  return 2;
}

int cmd_opcodes(const ppc::Dol& dol) {
  std::map<std::string, size_t> counts;
  for (const auto& s : dol.sections) {
    if (!s.is_text) continue;
    for (uint32_t a = s.address; a < s.address + s.size; a += 4) counts[ppc::op_name(ppc::decode(*dol.read32(a)))]++;
  }
  for (const auto& [name, n] : counts) std::printf("%s %zu\n", name.c_str(), n);
  return 0;
}

int cmd_disasm(const ppc::Dol& dol) {
  for (const auto& s : dol.sections) {
    if (!s.is_text) continue;
    for (uint32_t a = s.address; a < s.address + s.size; a += 4) {
      const uint32_t w = *dol.read32(a);
      std::printf("%08X %08X %s\n", a, w, ppc::op_name(ppc::decode(w)));
    }
  }
  return 0;
}

int cmd_functions(const ppc::Dol& dol, const char* out_path) {
  const ppc::Analysis an = ppc::analyze(dol);
  std::map<ppc::Origin, size_t> by_origin;
  size_t tables = 0, table_targets = 0, unresolved = 0, invalid = 0;
  for (const auto& [_, f] : an.functions) {
    by_origin[f.origin]++;
    tables += f.jump_tables.size();
    for (const auto& jt : f.jump_tables) table_targets += jt.targets.size();
    unresolved += f.indirect_jumps.size();
    invalid += f.hit_invalid;
  }
  std::printf("functions: %zu\n", an.functions.size());
  for (const auto& [o, n] : by_origin) std::printf("  %-8s %zu\n", ppc::origin_name(o), n);
  std::printf("jump tables: %zu (%zu targets)\n", tables, table_targets);
  std::printf("unresolved indirect jumps (bctr): %zu\n", unresolved);
  std::printf("functions running into invalid code: %zu\n", invalid);
  std::printf("wait loops: %zu\n", an.wait_loops.size());
  std::printf("OSSaveContext %08X, OSLoadContext %08X, setjmp %08X, longjmp %08X\n", an.os.save_context,
              an.os.load_context, an.os.save_jump, an.os.load_jump);
  std::printf("text coverage: %zu / %zu words (%.2f%%)\n", an.covered_words, an.text_words,
              100.0 * double(an.covered_words) / double(an.text_words));

  if (out_path) {
    std::ofstream out(out_path);
    out << "start\tend\torigin\tcalls\tjump_tables\tindirect\tinvalid\n";
    char buf[128];
    for (const auto& [_, f] : an.functions) {
      std::snprintf(buf, sizeof buf, "%08X\t%08X\t%s\t%zu\t%zu\t%zu\t%d\n", f.start, f.end, ppc::origin_name(f.origin),
                    f.calls.size(), f.jump_tables.size(), f.indirect_jumps.size(), int(f.hit_invalid));
      out << buf;
    }
  }
  return 0;
}

// Files named ADDRESS-HASH (runtime/loaded_code.cpp). Those over the executable or its modules bring nothing.
std::vector<ppc::Section> read_loaded(const ppc::Dol& dol, const char* dir) {
  std::set<std::filesystem::path> paths;  // in a fixed order
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) paths.insert(entry.path());
  std::vector<ppc::Section> out;
  for (const auto& path : paths) {
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    const uint32_t address = uint32_t(std::strtoul(path.filename().c_str(), nullptr, 16)), size = uint32_t(bytes.size());
    const bool known = std::any_of(dol.sections.begin(), dol.sections.end(), [&](const ppc::Section& s) {
      return address < s.address + s.size && s.address < address + size;
    });
    if (address && size && !known) out.push_back({true, 0, address, size, std::move(bytes)});
  }
  return out;
}

int cmd_emit(const ppc::Dol& dol, const std::vector<ppc::Section>& loaded, const char* dir) {
  const ppc::Analysis an = ppc::analyze(dol);
  ppc::EmitStats st;
  std::string error;
  if (!ppc::emit_c(dol, an, loaded, dir, &st, &error)) {
    std::fprintf(stderr, "error: %s\n", error.c_str());
    return 1;
  }
  std::printf("%zu functions, %zu more loaded by the game, %zu instructions in %zu files; %zu dynamic transfers\n", st.functions,
              st.loaded_functions, st.instructions, st.files, st.dynamic_transfers);
  return 0;
}

int cmd_files(const char* disc_path, const char* path, const char* out_path) {
  ppc::Disc disc;
  std::string error;
  if (!disc.open(disc_path, &error)) {
    std::fprintf(stderr, "error: %s\n", error.c_str());
    return 1;
  }
  for (const auto& f : disc.files()) {
    if (!path) std::printf("%10u  %s\n", f.size, f.path.c_str());
    else if (f.path == path) {
      std::vector<char> data(f.size);
      return disc.read(f.offset, data.data(), f.size) && std::ofstream(out_path, std::ios::binary).write(data.data(), f.size) ? 0 : 1;
    }
  }
  return path ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return usage();
  if (!std::strcmp(argv[1], "files")) return cmd_files(argv[2], argc > 4 ? argv[3] : nullptr, argc > 4 ? argv[4] : nullptr);
  std::string error;
  auto dol = ppc::Dol::load(argv[2], &error);
  bool linked = dol.has_value();
  const char* loaded = "";
  for (; linked && argc > 4 && !std::strncmp(argv[argc - 2], "--", 2); argc -= 2) {
    if (!std::strcmp(argv[argc - 2], "--loaded")) {
      loaded = argv[argc - 1];
      continue;
    }
    if (std::strcmp(argv[argc - 2], "--module")) return usage();
    ppc::Disc disc;
    linked = disc.open(argv[2], &error) && dol->add_module(disc, argv[argc - 1], &error);
  }
  if (!linked) {
    std::fprintf(stderr, "error: %s\n", error.c_str());
    return 1;
  }
  if (!std::strcmp(argv[1], "opcodes")) return cmd_opcodes(*dol);
  if (!std::strcmp(argv[1], "disasm")) return cmd_disasm(*dol);
  if (!std::strcmp(argv[1], "waitloops")) {
    for (const auto& [head, wait] : ppc::analyze(*dol).wait_loops)
      std::printf("%08X%s\n", head, wait == PPC_WAIT_IDLE ? " idle" : wait == PPC_WAIT_ENDLESS ? " endless" : "");
    return 0;
  }
  if (!std::strcmp(argv[1], "emit") && argc > 3) return cmd_emit(*dol, read_loaded(*dol, loaded), argv[3]);
  if (!std::strcmp(argv[1], "functions")) return cmd_functions(*dol, argc > 3 ? argv[3] : nullptr);
  return usage();
}
