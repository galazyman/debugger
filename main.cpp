#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

static_assert(sizeof(void*) == 8, "build this as x64");

namespace color {
    inline bool enabled = true;

    constexpr const char* reset = "\033[0m";
    constexpr const char* bold = "\033[1m";
    constexpr const char* dim = "\033[2m";
    constexpr const char* red = "\033[31m";
    constexpr const char* green = "\033[32m";
    constexpr const char* yellow = "\033[33m";
    constexpr const char* cyan = "\033[36m";
    constexpr const char* white = "\033[37m";
    constexpr const char* bright_green = "\033[92m";
    constexpr const char* bright_yellow = "\033[93m";
    constexpr const char* bright_cyan = "\033[96m";
    constexpr const char* bright_white = "\033[97m";

    inline const char* use(const char* s) {
        return enabled ? s : "";
    }
}

namespace util {
    std::string narrow(const std::wstring& ws) {
        if (ws.empty()) return {};
        int n = WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), nullptr, 0, nullptr, nullptr);
        std::string out((size_t)n, '\0');
        WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), out.data(), n, nullptr, nullptr);
        return out;
    }

    std::string trim(std::string s) {
        auto ns = [](unsigned char c) { return !std::isspace(c); };
        s.erase(s.begin(), std::find_if(s.begin(), s.end(), ns));
        s.erase(std::find_if(s.rbegin(), s.rend(), ns).base(), s.end());
        return s;
    }

    std::string lower(std::string s) {
        for (char& c : s) c = (char)std::tolower((unsigned char)c);
        return s;
    }

    bool printable(uint8_t b) {
        return b >= 0x20 && b <= 0x7e;
    }

    std::string hex(uint64_t v, int width = 0) {
        std::ostringstream ss;
        ss << "0x" << std::hex << std::uppercase << std::setfill('0');
        if (width > 0) ss << std::setw(width);
        ss << v;
        return ss.str();
    }

    std::string hex_byte(uint8_t b) {
        std::ostringstream ss;
        ss << std::hex << std::uppercase << std::setw(2) << std::setfill('0') << (unsigned)b;
        return ss.str();
    }

    std::optional<uint64_t> parse_u64(const std::string& s) {
        try {
            size_t idx = 0;
            uint64_t v = std::stoull(s, &idx, 0);
            if (idx != s.size()) return std::nullopt;
            return v;
        }
        catch (...) {
            return std::nullopt;
        }
    }

    std::vector<std::string> split_args(const std::string& line) {
        std::vector<std::string> out;
        std::string cur;
        bool quote = false;
        char quote_char = 0;

        for (char c : line) {
            if (!quote && (c == '"' || c == '\'')) {
                quote = true;
                quote_char = c;
                continue;
            }

            if (quote && c == quote_char) {
                quote = false;
                continue;
            }

            if (!quote && std::isspace((unsigned char)c)) {
                if (!cur.empty()) {
                    out.push_back(cur);
                    cur.clear();
                }
                continue;
            }

            cur.push_back(c);
        }

        if (!cur.empty()) out.push_back(cur);
        return out;
    }

    std::vector<uint8_t> read_file(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("could not open file: " + path);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
    }

    void header(const std::string& title) {
        std::cout << "\n"
            << color::use(color::bold)
            << color::use(color::bright_cyan)
            << "== " << title << " =="
            << color::use(color::reset)
            << "\n";
    }

    void error(const std::string& s) {
        std::cerr << color::use(color::red) << "error: "
            << color::use(color::reset) << s << "\n";
    }

    void ok(const std::string& s) {
        std::cout << color::use(color::green) << "ok: "
            << color::use(color::reset) << s << "\n";
    }

    void enable_ansi() {
        SetConsoleOutputCP(CP_UTF8);
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        if (GetConsoleMode(out, &mode)) {
            SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
}

struct AppConfig {
    std::string prompt = "oslab> ";
    bool use_color = true;
    size_t hex_width = 16;
    size_t hex_count = 256;
    size_t dis_count = 64;
    std::string path = "oslab.cfg";

    void load(const std::string& p = "oslab.cfg") {
        path = p;
        std::ifstream f(path);
        if (!f) return;

        std::string line;
        while (std::getline(f, line)) {
            line = util::trim(line);
            if (line.empty() || line[0] == '#') continue;

            auto eq = line.find('=');
            if (eq == std::string::npos) continue;

            std::string k = util::lower(util::trim(line.substr(0, eq)));
            std::string v = util::trim(line.substr(eq + 1));

            if (k == "prompt") prompt = v;
            else if (k == "color") {
                auto lv = util::lower(v);
                use_color = lv == "1" || lv == "true" || lv == "yes" || lv == "on";
            }
            else if (k == "hex_width") {
                if (auto n = util::parse_u64(v)) hex_width = std::clamp<size_t>((size_t)*n, 4, 64);
            }
            else if (k == "hex_count") {
                if (auto n = util::parse_u64(v)) hex_count = std::clamp<size_t>((size_t)*n, 1, 8192);
            }
            else if (k == "dis_count") {
                if (auto n = util::parse_u64(v)) dis_count = std::clamp<size_t>((size_t)*n, 1, 512);
            }
        }

        color::enabled = use_color;
    }

    bool save(const std::string& p = "") const {
        std::string out = p.empty() ? path : p;
        std::ofstream f(out);
        if (!f) return false;

        f << "prompt=" << prompt << "\n";
        f << "color=" << (use_color ? "true" : "false") << "\n";
        f << "hex_width=" << hex_width << "\n";
        f << "hex_count=" << hex_count << "\n";
        f << "dis_count=" << dis_count << "\n";
        return true;
    }

    void show() const {
        util::header("config");
        std::cout << "  prompt    = " << prompt << "\n";
        std::cout << "  color     = " << (use_color ? "true" : "false") << "\n";
        std::cout << "  hex_width = " << hex_width << "\n";
        std::cout << "  hex_count = " << hex_count << "\n";
        std::cout << "  dis_count = " << dis_count << "\n";
    }

    bool set(const std::string& key_raw, const std::string& value) {
        std::string key = util::lower(key_raw);

        if (key == "prompt") prompt = value;
        else if (key == "color") {
            auto v = util::lower(value);
            use_color = v == "1" || v == "true" || v == "yes" || v == "on";
            color::enabled = use_color;
        }
        else if (key == "hex_width") {
            auto n = util::parse_u64(value);
            if (!n) return false;
            hex_width = std::clamp<size_t>((size_t)*n, 4, 64);
        }
        else if (key == "hex_count") {
            auto n = util::parse_u64(value);
            if (!n) return false;
            hex_count = std::clamp<size_t>((size_t)*n, 1, 8192);
        }
        else if (key == "dis_count") {
            auto n = util::parse_u64(value);
            if (!n) return false;
            dis_count = std::clamp<size_t>((size_t)*n, 1, 512);
        }
        else {
            return false;
        }

        return true;
    }
};

void print_hex_block(const uint8_t* data, size_t len, uint64_t base, size_t width, bool ascii = true) {
    for (size_t i = 0; i < len; i += width) {
        size_t row = std::min(width, len - i);

        std::cout << color::use(color::dim)
            << util::hex(base + i, 8)
            << color::use(color::reset)
            << "  ";

        for (size_t j = 0; j < width; ++j) {
            if (j < row) {
                uint8_t b = data[i + j];
                std::cout << (util::printable(b) ? color::use(color::white) : color::use(color::dim))
                    << util::hex_byte(b)
                    << color::use(color::reset)
                    << " ";
            }
            else {
                std::cout << "   ";
            }

            if (j == 7) std::cout << " ";
        }

        if (ascii) {
            std::cout << " |";
            for (size_t j = 0; j < row; ++j) {
                uint8_t b = data[i + j];
                std::cout << (util::printable(b) ? (char)b : '.');
            }
            std::cout << "|";
        }

        std::cout << "\n";
    }
}

class HexViewer {
    std::vector<uint8_t> data_;

public:
    bool load(const std::string& path) {
        try {
            data_ = util::read_file(path);
            return true;
        }
        catch (const std::exception& e) {
            util::error(e.what());
            return false;
        }
    }

    const uint8_t* raw() const { return data_.data(); }
    size_t size() const { return data_.size(); }

    void dump(size_t off, size_t count, size_t width) const {
        if (data_.empty()) {
            util::error("no data loaded");
            return;
        }

        if (off >= data_.size()) {
            util::error("offset past eof");
            return;
        }

        count = std::min(count, data_.size() - off);
        print_hex_block(data_.data() + off, count, off, width, true);
    }

    void strings(size_t min_len = 4) const {
        util::header("strings");

        std::string cur;
        size_t start = 0;
        size_t found = 0;

        for (size_t i = 0; i <= data_.size(); ++i) {
            uint8_t b = i < data_.size() ? data_[i] : 0;

            if (util::printable(b)) {
                if (cur.empty()) start = i;
                cur.push_back((char)b);
            }
            else {
                if (cur.size() >= min_len) {
                    std::cout << "  "
                        << color::use(color::dim)
                        << util::hex(start, 8)
                        << color::use(color::reset)
                        << "  "
                        << cur
                        << "\n";
                    ++found;
                }
                cur.clear();
            }
        }

        std::cout << "\n  " << found << " strings found\n";
    }
};

class PEParser {
    std::vector<uint8_t> data_;
    std::string path_;

    template <class T>
    const T* at(size_t off) const {
        if (off > data_.size() || sizeof(T) > data_.size() - off) return nullptr;
        return reinterpret_cast<const T*>(data_.data() + off);
    }

    static const char* machine_name(WORD m) {
        switch (m) {
        case IMAGE_FILE_MACHINE_I386: return "x86";
        case IMAGE_FILE_MACHINE_AMD64: return "x86-64";
        case IMAGE_FILE_MACHINE_ARM64: return "arm64";
        default: return "unknown";
        }
    }

    static const char* subsystem_name(WORD s) {
        switch (s) {
        case IMAGE_SUBSYSTEM_WINDOWS_GUI: return "windows gui";
        case IMAGE_SUBSYSTEM_WINDOWS_CUI: return "windows console";
        case IMAGE_SUBSYSTEM_NATIVE: return "native";
        case IMAGE_SUBSYSTEM_EFI_APPLICATION: return "efi application";
        default: return "unknown";
        }
    }

    bool headers(size_t& nt, const IMAGE_FILE_HEADER*& fh, size_t& opt_off) const {
        auto* dos = at<IMAGE_DOS_HEADER>(0);
        if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE) return false;

        nt = (size_t)dos->e_lfanew;

        auto* sig = at<DWORD>(nt);
        if (!sig || *sig != IMAGE_NT_SIGNATURE) return false;

        fh = at<IMAGE_FILE_HEADER>(nt + sizeof(DWORD));
        if (!fh) return false;

        opt_off = nt + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
        return true;
    }

    std::optional<size_t> rva_to_file(uint32_t rva) const {
        size_t nt = 0, opt_off = 0;
        const IMAGE_FILE_HEADER* fh = nullptr;
        if (!headers(nt, fh, opt_off)) return std::nullopt;

        uint32_t size_headers = 0;
        auto* magic = at<WORD>(opt_off);

        if (magic && *magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
            auto* opt = at<IMAGE_OPTIONAL_HEADER64>(opt_off);
            if (opt) size_headers = opt->SizeOfHeaders;
        }
        else if (magic && *magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
            auto* opt = at<IMAGE_OPTIONAL_HEADER32>(opt_off);
            if (opt) size_headers = opt->SizeOfHeaders;
        }

        if (rva < size_headers && rva < data_.size()) return (size_t)rva;

        size_t sec_off = opt_off + fh->SizeOfOptionalHeader;

        for (WORD i = 0; i < fh->NumberOfSections; ++i) {
            auto* s = at<IMAGE_SECTION_HEADER>(sec_off + (size_t)i * sizeof(IMAGE_SECTION_HEADER));
            if (!s) break;

            uint32_t start = s->VirtualAddress;
            uint32_t size = std::max(s->Misc.VirtualSize, s->SizeOfRawData);
            uint32_t end = start + size;

            if (rva >= start && rva < end) {
                size_t file_off = (size_t)s->PointerToRawData + (rva - start);
                if (file_off < data_.size()) return file_off;
            }
        }

        return std::nullopt;
    }

    bool data_dir(int index, uint32_t& rva, uint32_t& size) const {
        size_t nt = 0, opt_off = 0;
        const IMAGE_FILE_HEADER* fh = nullptr;
        if (!headers(nt, fh, opt_off)) return false;

        auto* magic = at<WORD>(opt_off);
        if (!magic) return false;

        if (*magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
            auto* opt = at<IMAGE_OPTIONAL_HEADER64>(opt_off);
            if (!opt || index >= (int)opt->NumberOfRvaAndSizes) return false;
            rva = opt->DataDirectory[index].VirtualAddress;
            size = opt->DataDirectory[index].Size;
            return true;
        }

        if (*magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
            auto* opt = at<IMAGE_OPTIONAL_HEADER32>(opt_off);
            if (!opt || index >= (int)opt->NumberOfRvaAndSizes) return false;
            rva = opt->DataDirectory[index].VirtualAddress;
            size = opt->DataDirectory[index].Size;
            return true;
        }

        return false;
    }

public:
    bool load(const std::string& path) {
        path_ = path;

        try {
            data_ = util::read_file(path);
            return true;
        }
        catch (const std::exception& e) {
            util::error(e.what());
            return false;
        }
    }

    void parse(bool imports, bool exports) const {
        size_t nt = 0, opt_off = 0;
        const IMAGE_FILE_HEADER* fh = nullptr;

        if (!headers(nt, fh, opt_off)) {
            util::error("not a valid pe file");
            return;
        }

        auto* magic = at<WORD>(opt_off);
        if (!magic) {
            util::error("truncated optional header");
            return;
        }

        bool is64 = *magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
        bool is32 = *magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC;

        if (!is64 && !is32) {
            util::error("unknown optional header magic");
            return;
        }

        uint32_t entry = 0;
        uint64_t image_base = 0;
        uint32_t image_size = 0;
        uint32_t headers_size = 0;
        WORD subsystem = 0;
        uint32_t import_rva = 0, import_size = 0;
        uint32_t export_rva = 0, export_size = 0;

        if (is64) {
            auto* opt = at<IMAGE_OPTIONAL_HEADER64>(opt_off);
            if (!opt) {
                util::error("truncated pe32+ optional header");
                return;
            }

            entry = opt->AddressOfEntryPoint;
            image_base = opt->ImageBase;
            image_size = opt->SizeOfImage;
            headers_size = opt->SizeOfHeaders;
            subsystem = opt->Subsystem;
            import_rva = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
            import_size = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
            export_rva = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
            export_size = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
        }
        else {
            auto* opt = at<IMAGE_OPTIONAL_HEADER32>(opt_off);
            if (!opt) {
                util::error("truncated pe32 optional header");
                return;
            }

            entry = opt->AddressOfEntryPoint;
            image_base = opt->ImageBase;
            image_size = opt->SizeOfImage;
            headers_size = opt->SizeOfHeaders;
            subsystem = opt->Subsystem;
            import_rva = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
            import_size = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
            export_rva = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
            export_size = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
        }

        util::header("pe header");

        std::cout << "  file:        " << path_ << "\n";
        std::cout << "  size:        " << data_.size() << " bytes\n";
        std::cout << "  format:      " << (is64 ? "pe32+ / 64-bit" : "pe32 / 32-bit") << "\n";
        std::cout << "  machine:     " << machine_name(fh->Machine) << " (" << util::hex(fh->Machine) << ")\n";
        std::cout << "  sections:    " << fh->NumberOfSections << "\n";
        std::cout << "  pe offset:   " << util::hex(nt) << "\n";
        std::cout << "  timestamp:   " << util::hex(fh->TimeDateStamp) << "\n";
        std::cout << "  entry rva:   " << util::hex(entry) << "\n";
        std::cout << "  image base:  " << util::hex(image_base, is64 ? 16 : 8) << "\n";
        std::cout << "  image size:  " << util::hex(image_size) << "\n";
        std::cout << "  headers:     " << util::hex(headers_size) << "\n";
        std::cout << "  subsystem:   " << subsystem_name(subsystem) << "\n";
        std::cout << "  imports:     rva=" << util::hex(import_rva) << " size=" << util::hex(import_size) << "\n";
        std::cout << "  exports:     rva=" << util::hex(export_rva) << " size=" << util::hex(export_size) << "\n";

        util::header("sections");

        std::cout << "  "
            << std::left << std::setw(10) << "name"
            << std::right << std::setw(12) << "rva"
            << std::setw(12) << "rawptr"
            << std::setw(12) << "rawsize"
            << std::setw(12) << "vsize"
            << std::setw(12) << "chars"
            << "\n";

        size_t sec_off = opt_off + fh->SizeOfOptionalHeader;

        for (WORD i = 0; i < fh->NumberOfSections; ++i) {
            auto* s = at<IMAGE_SECTION_HEADER>(sec_off + (size_t)i * sizeof(IMAGE_SECTION_HEADER));
            if (!s) break;

            char name[9]{};
            std::memcpy(name, s->Name, 8);

            std::cout << "  "
                << std::left << std::setw(10) << name
                << std::right << std::setw(12) << util::hex(s->VirtualAddress)
                << std::setw(12) << util::hex(s->PointerToRawData)
                << std::setw(12) << util::hex(s->SizeOfRawData)
                << std::setw(12) << util::hex(s->Misc.VirtualSize)
                << std::setw(12) << util::hex(s->Characteristics)
                << "\n";
        }

        if (imports) print_imports(is64, import_rva);
        if (exports) print_exports(export_rva);
    }

    void print_imports(bool is64, uint32_t import_rva) const {
        if (!import_rva) {
            util::error("no import directory");
            return;
        }

        auto off = rva_to_file(import_rva);
        if (!off) {
            util::error("could not map import rva to file offset");
            return;
        }

        util::header("imports");

        for (size_t i = 0; i < 4096; ++i) {
            auto* desc = at<IMAGE_IMPORT_DESCRIPTOR>(*off + i * sizeof(IMAGE_IMPORT_DESCRIPTOR));
            if (!desc) break;

            if (desc->OriginalFirstThunk == 0 && desc->FirstThunk == 0 && desc->Name == 0) break;

            auto name_off = rva_to_file(desc->Name);
            std::string dll = name_off ? reinterpret_cast<const char*>(data_.data() + *name_off) : "?";

            std::cout << "  "
                << color::use(color::bright_yellow)
                << dll
                << color::use(color::reset)
                << "\n";

            uint32_t thunk_rva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;
            auto thunk_off = rva_to_file(thunk_rva);
            if (!thunk_off) continue;

            for (size_t t = 0; t < 2048; ++t) {
                uint64_t thunk = 0;

                if (is64) {
                    auto* v = at<uint64_t>(*thunk_off + t * 8);
                    if (!v || *v == 0) break;
                    thunk = *v;

                    if (thunk & IMAGE_ORDINAL_FLAG64) {
                        std::cout << "    ordinal " << (thunk & 0xffff) << "\n";
                        continue;
                    }
                }
                else {
                    auto* v = at<uint32_t>(*thunk_off + t * 4);
                    if (!v || *v == 0) break;
                    thunk = *v;

                    if (thunk & IMAGE_ORDINAL_FLAG32) {
                        std::cout << "    ordinal " << (thunk & 0xffff) << "\n";
                        continue;
                    }
                }

                auto imp_name_off = rva_to_file((uint32_t)thunk);
                if (!imp_name_off || *imp_name_off + 2 >= data_.size()) continue;

                auto* hint = at<uint16_t>(*imp_name_off);
                const char* fn = reinterpret_cast<const char*>(data_.data() + *imp_name_off + 2);

                std::cout << "    "
                    << fn
                    << color::use(color::dim)
                    << "  hint=" << (hint ? *hint : 0)
                    << color::use(color::reset)
                    << "\n";
            }
        }
    }

    void print_exports(uint32_t export_rva) const {
        if (!export_rva) {
            util::error("no export directory");
            return;
        }

        auto off = rva_to_file(export_rva);
        if (!off) {
            util::error("could not map export rva to file offset");
            return;
        }

        auto* ed = at<IMAGE_EXPORT_DIRECTORY>(*off);
        if (!ed) {
            util::error("truncated export directory");
            return;
        }

        util::header("exports");

        auto name_off = rva_to_file(ed->Name);
        std::string dll = name_off ? reinterpret_cast<const char*>(data_.data() + *name_off) : "?";

        std::cout << "  dll:        " << dll << "\n";
        std::cout << "  base:       " << ed->Base << "\n";
        std::cout << "  functions:  " << ed->NumberOfFunctions << "\n";
        std::cout << "  names:      " << ed->NumberOfNames << "\n\n";

        auto names_off = rva_to_file(ed->AddressOfNames);
        auto ords_off = rva_to_file(ed->AddressOfNameOrdinals);
        auto funcs_off = rva_to_file(ed->AddressOfFunctions);

        if (!names_off || !ords_off || !funcs_off) {
            util::error("could not map export tables");
            return;
        }

        uint32_t max_names = std::min<uint32_t>(ed->NumberOfNames, 500);

        for (uint32_t i = 0; i < max_names; ++i) {
            auto* name_rva = at<uint32_t>(*names_off + i * 4);
            auto* ord_idx = at<uint16_t>(*ords_off + i * 2);
            if (!name_rva || !ord_idx) break;

            auto str_off = rva_to_file(*name_rva);
            if (!str_off) continue;

            uint32_t func_rva = 0;
            auto* frva = at<uint32_t>(*funcs_off + (size_t)(*ord_idx) * 4);
            if (frva) func_rva = *frva;

            const char* name = reinterpret_cast<const char*>(data_.data() + *str_off);

            std::cout << "  "
                << std::setw(6) << (ed->Base + *ord_idx)
                << "  "
                << std::setw(12) << util::hex(func_rva)
                << "  "
                << name
                << "\n";
        }
    }
};

struct Instruction {
    uint64_t address = 0;
    std::vector<uint8_t> bytes;
    std::string mnemonic = "db";
    std::string operands;
    std::string comment;
};

class MiniDisasm {
    const uint8_t* data_ = nullptr;
    size_t len_ = 0;
    uint64_t base_ = 0;

    static constexpr const char* reg64_[16] = {
        "rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi",
        "r8","r9","r10","r11","r12","r13","r14","r15"
    };

    static constexpr const char* reg32_[16] = {
        "eax","ecx","edx","ebx","esp","ebp","esi","edi",
        "r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"
    };

    bool can(size_t off, size_t n) const {
        return off <= len_ && n <= len_ - off;
    }

    uint8_t u8(size_t off) const { return data_[off]; }
    int8_t i8(size_t off) const { return (int8_t)data_[off]; }

    int32_t i32(size_t off) const {
        return (int32_t)(
            ((uint32_t)data_[off]) |
            ((uint32_t)data_[off + 1] << 8) |
            ((uint32_t)data_[off + 2] << 16) |
            ((uint32_t)data_[off + 3] << 24)
            );
    }

    std::string reg(int r, bool ext, int bits) const {
        int idx = r | (ext ? 8 : 0);
        return bits == 64 ? reg64_[idx] : reg32_[idx];
    }

    struct ModRM {
        uint8_t byte = 0;
        int mod = 0;
        int reg_field = 0;
        int rm = 0;
        size_t consumed = 1;
        std::string regop;
        std::string rmop;
    };

    ModRM decode_modrm(size_t off, uint8_t rex, int bits) const {
        ModRM m;
        m.byte = u8(off);
        m.mod = (m.byte >> 6) & 3;
        m.reg_field = (m.byte >> 3) & 7;
        m.rm = m.byte & 7;

        bool rex_r = (rex & 4) != 0;
        bool rex_b = (rex & 1) != 0;
        bool rex_x = (rex & 2) != 0;

        m.regop = reg(m.reg_field, rex_r, bits);

        if (m.mod == 3) {
            m.rmop = reg(m.rm, rex_b, bits);
            return m;
        }

        std::string expr;

        if (m.rm == 4) {
            if (!can(off + m.consumed, 1)) {
                m.rmop = "[?]";
                return m;
            }

            uint8_t sib = u8(off + m.consumed++);
            int scale = 1 << ((sib >> 6) & 3);
            int idx = (sib >> 3) & 7;
            int base = sib & 7;

            if (base == 5 && m.mod == 0 && can(off + m.consumed, 4)) {
                int32_t d = i32(off + m.consumed);
                m.consumed += 4;
                expr = util::hex((uint32_t)d);
            }
            else {
                expr = reg(base, rex_b, 64);
            }

            if (idx != 4) {
                expr += "+" + reg(idx, rex_x, 64);
                if (scale > 1) expr += "*" + std::to_string(scale);
            }
        }
        else if (m.rm == 5 && m.mod == 0 && can(off + m.consumed, 4)) {
            int32_t disp = i32(off + m.consumed);
            m.consumed += 4;

            uint64_t rip = base_ + off + m.consumed;
            expr = "rip" + std::string(disp >= 0 ? "+" : "") + std::to_string(disp);
            expr += " ; " + util::hex(rip + disp, 16);
        }
        else {
            expr = reg(m.rm, rex_b, 64);
        }

        if (m.mod == 1 && can(off + m.consumed, 1)) {
            int8_t d = i8(off + m.consumed++);
            if (d) expr += std::string(d >= 0 ? "+" : "") + std::to_string(d);
        }
        else if (m.mod == 2 && can(off + m.consumed, 4)) {
            int32_t d = i32(off + m.consumed);
            m.consumed += 4;
            if (d) expr += std::string(d >= 0 ? "+" : "") + std::to_string(d);
        }

        m.rmop = std::string(bits == 64 ? "qword" : "dword") + " ptr [" + expr + "]";
        return m;
    }

public:
    MiniDisasm(const uint8_t* data, size_t len, uint64_t base)
        : data_(data), len_(len), base_(base) {
    }

    Instruction decode(size_t off) const {
        Instruction ins;
        ins.address = base_ + off;

        size_t start = off;

        if (!can(off, 1)) return ins;

        uint8_t rex = 0;
        bool p66 = false;
        bool pf3 = false;

        while (can(off, 1)) {
            uint8_t b = u8(off);

            if (b == 0x66) {
                p66 = true;
                ++off;
            }
            else if (b == 0xF3) {
                pf3 = true;
                ++off;
            }
            else if (b >= 0x40 && b <= 0x4F) {
                rex = b;
                ++off;
            }
            else {
                break;
            }
        }

        if (!can(off, 1)) return ins;

        bool rex_w = (rex & 8) != 0;
        int bits = rex_w ? 64 : (p66 ? 16 : 32);
        if (bits == 16) bits = 32;

        uint8_t op = u8(off++);

        auto finish = [&]() {
            ins.bytes.assign(data_ + start, data_ + std::min(len_, off));
            return ins;
            };

        if (op >= 0x50 && op <= 0x57) {
            ins.mnemonic = "push";
            ins.operands = reg(op & 7, rex & 1, 64);
            return finish();
        }

        if (op >= 0x58 && op <= 0x5F) {
            ins.mnemonic = "pop";
            ins.operands = reg(op & 7, rex & 1, 64);
            return finish();
        }

        if (op >= 0xB8 && op <= 0xBF) {
            ins.mnemonic = "mov";
            ins.operands = reg(op & 7, rex & 1, bits) + ", ";

            if (rex_w && can(off, 8)) {
                uint64_t v = 0;
                for (int i = 0; i < 8; ++i) v |= (uint64_t)u8(off + i) << (i * 8);
                off += 8;
                ins.operands += util::hex(v, 16);
            }
            else if (can(off, 4)) {
                uint32_t v = (uint32_t)i32(off);
                off += 4;
                ins.operands += util::hex(v);
            }

            return finish();
        }

        switch (op) {
        case 0x90:
            ins.mnemonic = pf3 ? "pause" : "nop";
            return finish();

        case 0xC3:
            ins.mnemonic = "ret";
            return finish();

        case 0xCC:
            ins.mnemonic = "int3";
            ins.comment = "breakpoint";
            return finish();

        case 0x68:
            if (can(off, 4)) {
                int32_t imm = i32(off);
                off += 4;
                ins.mnemonic = "push";
                ins.operands = util::hex((uint32_t)imm);
            }
            return finish();

        case 0x6A:
            if (can(off, 1)) {
                int8_t imm = i8(off++);
                ins.mnemonic = "push";
                ins.operands = std::to_string(imm);
            }
            return finish();

        case 0xE8:
            if (can(off, 4)) {
                int32_t rel = i32(off);
                off += 4;
                ins.mnemonic = "call";
                ins.operands = util::hex(base_ + off + rel, 16);
            }
            return finish();

        case 0xE9:
            if (can(off, 4)) {
                int32_t rel = i32(off);
                off += 4;
                ins.mnemonic = "jmp";
                ins.operands = util::hex(base_ + off + rel, 16);
            }
            return finish();

        case 0xEB:
            if (can(off, 1)) {
                int8_t rel = i8(off);
                off += 1;
                ins.mnemonic = "jmp";
                ins.operands = util::hex(base_ + off + rel, 16);
            }
            return finish();

        case 0x89: case 0x8B:
        case 0x01: case 0x03:
        case 0x29: case 0x2B:
        case 0x31: case 0x33:
        case 0x39: case 0x3B:
        case 0x85: {
            if (!can(off, 1)) return finish();

            auto m = decode_modrm(off, rex, bits);
            off += m.consumed;

            switch (op) {
            case 0x89: ins.mnemonic = "mov";  ins.operands = m.rmop + ", " + m.regop; break;
            case 0x8B: ins.mnemonic = "mov";  ins.operands = m.regop + ", " + m.rmop; break;
            case 0x01: ins.mnemonic = "add";  ins.operands = m.rmop + ", " + m.regop; break;
            case 0x03: ins.mnemonic = "add";  ins.operands = m.regop + ", " + m.rmop; break;
            case 0x29: ins.mnemonic = "sub";  ins.operands = m.rmop + ", " + m.regop; break;
            case 0x2B: ins.mnemonic = "sub";  ins.operands = m.regop + ", " + m.rmop; break;
            case 0x31: ins.mnemonic = "xor";  ins.operands = m.rmop + ", " + m.regop; break;
            case 0x33: ins.mnemonic = "xor";  ins.operands = m.regop + ", " + m.rmop; break;
            case 0x39: ins.mnemonic = "cmp";  ins.operands = m.rmop + ", " + m.regop; break;
            case 0x3B: ins.mnemonic = "cmp";  ins.operands = m.regop + ", " + m.rmop; break;
            case 0x85: ins.mnemonic = "test"; ins.operands = m.rmop + ", " + m.regop; break;
            }

            return finish();
        }

        case 0x8D: {
            if (!can(off, 1)) return finish();

            auto m = decode_modrm(off, rex, bits);
            off += m.consumed;

            ins.mnemonic = "lea";

            auto mem = m.rmop;
            auto p = mem.find('[');
            if (p != std::string::npos) mem = mem.substr(p);

            ins.operands = m.regop + ", " + mem;
            return finish();
        }

        case 0x81:
        case 0x83: {
            if (!can(off, 1)) return finish();

            auto m = decode_modrm(off, rex, bits);
            off += m.consumed;

            static const char* grp[] = {
                "add", "or", "adc", "sbb", "and", "sub", "xor", "cmp"
            };

            ins.mnemonic = grp[m.reg_field];

            if (op == 0x81 && can(off, 4)) {
                int32_t imm = i32(off);
                off += 4;
                ins.operands = m.rmop + ", " + util::hex((uint32_t)imm);
            }
            else if (op == 0x83 && can(off, 1)) {
                int8_t imm = i8(off++);
                ins.operands = m.rmop + ", " + std::to_string(imm);
            }

            return finish();
        }

        case 0xFF: {
            if (!can(off, 1)) return finish();

            auto m = decode_modrm(off, rex, bits);
            off += m.consumed;

            static const char* grp[] = {
                "inc", "dec", "call", "callf", "jmp", "jmpf", "push", "db"
            };

            ins.mnemonic = grp[m.reg_field];
            ins.operands = m.rmop;

            if (m.reg_field == 2 || m.reg_field == 4) ins.comment = "indirect";
            return finish();
        }

        case 0xF7: {
            if (!can(off, 1)) return finish();

            auto m = decode_modrm(off, rex, bits);
            off += m.consumed;

            static const char* grp[] = {
                "test", "db", "not", "neg", "mul", "imul", "div", "idiv"
            };

            ins.mnemonic = grp[m.reg_field];

            if (m.reg_field == 0 && can(off, 4)) {
                int32_t imm = i32(off);
                off += 4;
                ins.operands = m.rmop + ", " + util::hex((uint32_t)imm);
            }
            else {
                ins.operands = m.rmop;
            }

            return finish();
        }

        case 0x0F: {
            if (!can(off, 1)) return finish();

            uint8_t op2 = u8(off++);

            if (op2 == 0x05) {
                ins.mnemonic = "syscall";
                return finish();
            }

            if (op2 == 0x0B) {
                ins.mnemonic = "ud2";
                return finish();
            }

            if (op2 >= 0x80 && op2 <= 0x8F && can(off, 4)) {
                static const char* jcc[] = {
                    "jo","jno","jb","jae","je","jne","jbe","ja",
                    "js","jns","jp","jnp","jl","jge","jle","jg"
                };

                int32_t rel = i32(off);
                off += 4;

                ins.mnemonic = jcc[op2 & 0xF];
                ins.operands = util::hex(base_ + off + rel, 16);
                return finish();
            }

            ins.mnemonic = "db";
            ins.operands = util::hex(op2, 2);
            return finish();
        }

        default:
            if (op >= 0x70 && op <= 0x7F && can(off, 1)) {
                static const char* jcc[] = {
                    "jo","jno","jb","jae","je","jne","jbe","ja",
                    "js","jns","jp","jnp","jl","jge","jle","jg"
                };

                int8_t rel = i8(off);
                off += 1;

                ins.mnemonic = jcc[op & 0xF];
                ins.operands = util::hex(base_ + off + rel, 16);
                return finish();
            }

            ins.mnemonic = "db";
            ins.operands = util::hex(op, 2);
            return finish();
        }
    }

    std::vector<Instruction> disassemble(size_t offset, size_t count) const {
        std::vector<Instruction> out;

        size_t off = offset;

        while (off < len_ && out.size() < count) {
            auto ins = decode(off);
            size_t step = ins.bytes.empty() ? 1 : ins.bytes.size();

            out.push_back(std::move(ins));
            off += step;
        }

        return out;
    }

    static void print(const std::vector<Instruction>& xs) {
        util::header("disassembly");

        for (const auto& ins : xs) {
            std::ostringstream bytes;

            for (auto b : ins.bytes) {
                bytes << util::hex_byte(b) << " ";
            }

            std::cout << "  "
                << color::use(color::dim)
                << util::hex(ins.address, 16)
                << color::use(color::reset)
                << "  "
                << std::left
                << std::setw(28)
                << bytes.str()
                << color::use(color::bright_green)
                << std::setw(8)
                << ins.mnemonic
                << color::use(color::reset)
                << ins.operands;

            if (!ins.comment.empty()) {
                std::cout << color::use(color::dim)
                    << " ; "
                    << ins.comment
                    << color::use(color::reset);
            }

            std::cout << "\n";
        }
    }
};

class ProcessTools {
public:
    static void list_processes(const std::string& filter = "") {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);

        if (snap == INVALID_HANDLE_VALUE) {
            util::error("CreateToolhelp32Snapshot failed");
            return;
        }

        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);

        util::header("processes");

        std::cout << "  "
            << std::left
            << std::setw(9)
            << "pid"
            << std::setw(9)
            << "ppid"
            << "name\n";

        size_t count = 0;

        if (Process32FirstW(snap, &pe)) {
            do {
                std::string name = util::narrow(pe.szExeFile);
                std::string pid = std::to_string(pe.th32ProcessID);

                if (!filter.empty() &&
                    name.find(filter) == std::string::npos &&
                    pid.find(filter) == std::string::npos) {
                    continue;
                }

                std::cout << "  "
                    << std::left
                    << std::setw(9)
                    << pe.th32ProcessID
                    << std::setw(9)
                    << pe.th32ParentProcessID
                    << name
                    << "\n";

                ++count;
            } while (Process32NextW(snap, &pe));
        }

        CloseHandle(snap);

        std::cout << "\n  " << count << " processes\n";
    }

    static void modules(DWORD pid) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);

        if (snap == INVALID_HANDLE_VALUE) {
            util::error("module snapshot failed; try admin or another pid");
            return;
        }

        MODULEENTRY32W me{};
        me.dwSize = sizeof(me);

        util::header("modules " + std::to_string(pid));

        std::cout << "  "
            << std::left
            << std::setw(20)
            << "base"
            << std::setw(12)
            << "size"
            << std::setw(28)
            << "name"
            << "path\n";

        if (Module32FirstW(snap, &me)) {
            do {
                uint64_t base = (uint64_t)(uintptr_t)me.modBaseAddr;

                std::cout << "  "
                    << std::left
                    << std::setw(20)
                    << util::hex(base, 16)
                    << std::setw(12)
                    << me.modBaseSize
                    << std::setw(28)
                    << util::narrow(me.szModule)
                    << util::narrow(me.szExePath)
                    << "\n";
            } while (Module32NextW(snap, &me));
        }

        CloseHandle(snap);
    }

    static void info(DWORD pid) {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);

        if (!h) {
            util::error("OpenProcess failed: " + std::to_string(GetLastError()));
            return;
        }

        wchar_t path[MAX_PATH]{};
        DWORD len = MAX_PATH;

        std::string exe = QueryFullProcessImageNameW(h, 0, path, &len)
            ? util::narrow(std::wstring(path, len))
            : "(unknown)";

        PROCESS_MEMORY_COUNTERS pmc{};
        bool got_mem = GetProcessMemoryInfo(h, &pmc, sizeof(pmc)) != 0;

        util::header("process " + std::to_string(pid));

        std::cout << "  exe: " << exe << "\n";

        if (got_mem) {
            std::cout << "  working set: " << (pmc.WorkingSetSize / 1024) << " kb\n";
            std::cout << "  pagefile:    " << (pmc.PagefileUsage / 1024) << " kb\n";
        }

        CloseHandle(h);
    }

    static void mem(DWORD pid, uint64_t address, size_t count, size_t width) {
        HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);

        if (!h) {
            util::error("OpenProcess failed: " + std::to_string(GetLastError()));
            return;
        }

        std::vector<uint8_t> buf(count);
        SIZE_T got = 0;

        BOOL ok = ReadProcessMemory(
            h,
            (LPCVOID)(uintptr_t)address,
            buf.data(),
            buf.size(),
            &got
        );

        if (!ok && got == 0) {
            util::error("ReadProcessMemory failed: " + std::to_string(GetLastError()));
            CloseHandle(h);
            return;
        }

        print_hex_block(buf.data(), got, address, width, true);
        CloseHandle(h);
    }
};

struct Command {
    std::string usage;
    std::string desc;
    std::function<int(const std::vector<std::string>&)> fn;
};

class Shell {
    AppConfig cfg_;
    std::map<std::string, Command> cmds_;
    bool running_ = true;

    void add(
        const std::string& name,
        const std::string& usage,
        const std::string& desc,
        std::function<int(const std::vector<std::string>&)> fn
    ) {
        cmds_[name] = { usage, desc, fn };
    }

public:
    Shell() {
        cfg_.load();

        add("help", "help [cmd]", "show commands", [this](const auto& a) {
            return help(a);
            });

        add("pe", "pe <file> [imports|exports|all]", "parse pe headers/sections/imports/exports", [](const auto& a) {
            if (a.size() < 2) {
                util::error("usage: pe <file> [imports|exports|all]");
                return 1;
            }

            bool imports = false;
            bool exports = false;

            if (a.size() > 2) {
                auto mode = util::lower(a[2]);
                imports = mode == "imports" || mode == "all";
                exports = mode == "exports" || mode == "all";
            }

            PEParser p;
            if (!p.load(a[1])) return 1;

            p.parse(imports, exports);
            return 0;
            });

        add("hex", "hex <file> [offset] [count]", "hex dump file bytes", [this](const auto& a) {
            if (a.size() < 2) {
                util::error("usage: hex <file> [offset] [count]");
                return 1;
            }

            HexViewer h;
            if (!h.load(a[1])) return 1;

            size_t off = a.size() > 2 ? (size_t)util::parse_u64(a[2]).value_or(0) : 0;
            size_t cnt = a.size() > 3 ? (size_t)util::parse_u64(a[3]).value_or(cfg_.hex_count) : cfg_.hex_count;

            h.dump(off, cnt, cfg_.hex_width);
            return 0;
            });

        add("strings", "strings <file> [min]", "extract printable strings", [](const auto& a) {
            if (a.size() < 2) {
                util::error("usage: strings <file> [min]");
                return 1;
            }

            HexViewer h;
            if (!h.load(a[1])) return 1;

            size_t min_len = a.size() > 2 ? (size_t)util::parse_u64(a[2]).value_or(4) : 4;
            h.strings(min_len);

            return 0;
            });

        add("dis", "dis <file> [offset] [count] [base]", "mini x86-64 disassembly from file offset", [this](const auto& a) {
            if (a.size() < 2) {
                util::error("usage: dis <file> [offset] [count] [base]");
                return 1;
            }

            HexViewer h;
            if (!h.load(a[1])) return 1;

            size_t off = a.size() > 2 ? (size_t)util::parse_u64(a[2]).value_or(0) : 0;
            size_t cnt = a.size() > 3 ? (size_t)util::parse_u64(a[3]).value_or(cfg_.dis_count) : cfg_.dis_count;
            uint64_t base = a.size() > 4 ? util::parse_u64(a[4]).value_or(0) : 0;

            if (off >= h.size()) {
                util::error("offset past eof");
                return 1;
            }

            MiniDisasm d(h.raw() + off, h.size() - off, base + off);
            MiniDisasm::print(d.disassemble(0, cnt));

            return 0;
            });

        add("ps", "ps [filter]", "list processes", [](const auto& a) {
            ProcessTools::list_processes(a.size() > 1 ? a[1] : "");
            return 0;
            });

        add("modules", "modules <pid>", "list modules for process", [](const auto& a) {
            if (a.size() < 2) {
                util::error("usage: modules <pid>");
                return 1;
            }

            ProcessTools::modules((DWORD)util::parse_u64(a[1]).value_or(0));
            return 0;
            });

        add("pinfo", "pinfo <pid>", "show process image/memory info", [](const auto& a) {
            if (a.size() < 2) {
                util::error("usage: pinfo <pid>");
                return 1;
            }

            ProcessTools::info((DWORD)util::parse_u64(a[1]).value_or(0));
            return 0;
            });

        add("mem", "mem <pid> <address> [count]", "read process memory", [this](const auto& a) {
            if (a.size() < 3) {
                util::error("usage: mem <pid> <address> [count]");
                return 1;
            }

            DWORD pid = (DWORD)util::parse_u64(a[1]).value_or(0);
            uint64_t addr = util::parse_u64(a[2]).value_or(0);
            size_t cnt = a.size() > 3 ? (size_t)util::parse_u64(a[3]).value_or(cfg_.hex_count) : cfg_.hex_count;

            ProcessTools::mem(pid, addr, cnt, cfg_.hex_width);
            return 0;
            });

        add("config", "config", "show config", [this](const auto&) {
            cfg_.show();
            return 0;
            });

        add("set", "set <key> <value>", "set config key", [this](const auto& a) {
            if (a.size() < 3) {
                util::error("usage: set <key> <value>");
                return 1;
            }

            if (!cfg_.set(a[1], a[2])) {
                util::error("unknown/invalid config key");
                return 1;
            }

            util::ok("set " + a[1]);
            return 0;
            });

        add("save", "save [path]", "save config", [this](const auto& a) {
            if (cfg_.save(a.size() > 1 ? a[1] : "")) util::ok("config saved");
            else util::error("could not save config");
            return 0;
            });

        add("load", "load [path]", "load config", [this](const auto& a) {
            cfg_.load(a.size() > 1 ? a[1] : "oslab.cfg");
            util::ok("config loaded");
            return 0;
            });

        add("clear", "clear", "clear screen", [](const auto&) {
            system("cls");
            return 0;
            });

        add("quit", "quit", "exit shell", [this](const auto&) {
            running_ = false;
            return 0;
            });

        add("exit", "exit", "exit shell", [this](const auto&) {
            running_ = false;
            return 0;
            });
    }

    int help(const std::vector<std::string>& a) const {
        if (a.size() > 1) {
            auto it = cmds_.find(a[1]);

            if (it == cmds_.end()) {
                util::error("unknown command");
                return 1;
            }

            std::cout << "  "
                << it->first
                << " - "
                << it->second.desc
                << "\n  usage: "
                << it->second.usage
                << "\n";

            return 0;
        }

        util::header("commands");

        for (const auto& [name, cmd] : cmds_) {
            std::cout << "  "
                << color::use(color::bright_green)
                << std::left
                << std::setw(10)
                << name
                << color::use(color::reset)
                << " "
                << std::setw(40)
                << cmd.usage
                << " "
                << cmd.desc
                << "\n";
        }

        return 0;
    }

    int execute(const std::string& line) {
        auto args = util::split_args(line);

        if (args.empty()) return 0;

        auto it = cmds_.find(args[0]);

        if (it == cmds_.end()) {
            util::error("unknown command: " + args[0]);
            return 1;
        }

        return it->second.fn(args);
    }

    int run() {
        util::enable_ansi();

        std::cout << color::use(color::bright_cyan)
            << "oslab windows x64 toolkit"
            << color::use(color::reset)
            << " | type help\n";

        running_ = true;

        std::string line;

        while (running_) {
            std::cout << cfg_.prompt;

            if (!std::getline(std::cin, line)) break;

            line = util::trim(line);

            if (line.empty() || line[0] == '#') continue;

            execute(line);
        }

        return 0;
    }
};

static void usage(const char* argv0) {
    std::cout
        << "usage:\n"
        << "  " << argv0 << "                         interactive shell\n"
        << "  " << argv0 << " --pe <file> [mode]       parse pe, mode: imports|exports|all\n"
        << "  " << argv0 << " --hex <file> [o] [n]     hex dump\n"
        << "  " << argv0 << " --dis <file> [o] [n]     disassemble\n"
        << "  " << argv0 << " --strings <file>         strings\n"
        << "  " << argv0 << " --ps [filter]            list processes\n"
        << "  " << argv0 << " --modules <pid>          list modules\n"
        << "  " << argv0 << " --pinfo <pid>            process info\n"
        << "  " << argv0 << " --mem <pid> <addr> [n]   read memory\n";
}

int main(int argc, char** argv) {
    util::enable_ansi();

    Shell sh;

    if (argc <= 1) {
        return sh.run();
    }

    std::string flag = argv[1];

    if (flag == "--help" || flag == "-h") {
        usage(argv[0]);
        return 0;
    }

    std::string cmd;

    if (flag == "--pe") cmd = "pe";
    else if (flag == "--hex") cmd = "hex";
    else if (flag == "--dis") cmd = "dis";
    else if (flag == "--strings") cmd = "strings";
    else if (flag == "--ps") cmd = "ps";
    else if (flag == "--modules") cmd = "modules";
    else if (flag == "--pinfo") cmd = "pinfo";
    else if (flag == "--mem") cmd = "mem";
    else {
        usage(argv[0]);
        return 1;
    }

    for (int i = 2; i < argc; ++i) {
        cmd += ' ';
        std::string a = argv[i];

        if (a.find(' ') != std::string::npos) {
            cmd += '"';
            cmd += a;
            cmd += '"';
        }
        else {
            cmd += a;
        }
    }

    return sh.execute(cmd);
}