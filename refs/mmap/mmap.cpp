// mmap.cpp - REFS shared-memory code generator.
//
//   mmap <config_esim> <output folder> [--quiet]
//
// Reads a config_esim file (format in refs/sim/config_mid1/config_esim) and
// writes into the output folder:
//   refs_shm_layout.h   the mega struct refs_shm_t: a header plus, for every
//                       section (DCM), two blocks of the DCM's own struct, each
//                       behind a sequence lock: toDcm (written by the sim) and
//                       fromDcm (written by the DCM); plus static inline
//                       read/write helpers for DCMs (C and C++)
//   scheduler2.cpp      bool scheduler(const SchedulerOptions&): creates the
//                       shared memory, binds every mapped variable, then runs
//                       cse's timing loop with
//                           readPhysicalInputs()   DCM -> sim
//                           <model>_step()
//                           writePhysicalOutputs() sim -> DCM
//                       each section at its io_cycle.
//
// The generator is split in three: Parser (config -> Config), the Config
// model, and Emitters. To generate something new from the same config (a
// logger, a Python ctypes layout, ...), add an Emitter and list it in main().
//
// Plain C++11, no third-party code, so it builds with MinGW 8.1 as well.

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

// ===========================================================================
// Config model
// ===========================================================================
enum class Dir { Out, In };          // Out: sim -> DCM, In: DCM -> sim
enum class Binding { Capi, Extern };

struct Mapping {
    std::string simVar;   // "orbitState.r_eci" (capi) or a C expression (extern)
    std::string alias;    // field of the DCM struct, "r_eci" or "a.b"
    Dir         dir = Dir::Out;
    int         line = 0;
};

struct Section {
    std::string name;          // DCM name, C identifier
    std::string header;        // as written in the config (relative to it)
    std::string headerPath;    // as seen from the current folder: <config dir>/<header>
    std::string structType;    // default <name>_t
    double      ioCycleHz = 0.0;
    Binding     binding = Binding::Capi;
    std::vector<Mapping> maps;
    int         line = 0;

    bool hasDir(Dir d) const {
        for (std::size_t i = 0; i < maps.size(); ++i) if (maps[i].dir == d) return true;
        return false;
    }
};

struct Config {
    std::string path;       // config file as given
    std::string dir;        // its folder ("." if none)
    std::string id;         // config folder name, e.g. config_mid1
    std::string shmName;
    std::vector<Section> sections;
    std::uint32_t hash = 0; // FNV-1a of the config and every DCM header
};

// ===========================================================================
// Helpers
// ===========================================================================
std::string trim(const std::string& s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> split(const std::string& s)
{
    std::vector<std::string> out;
    std::istringstream is(s);
    std::string tok;
    while (is >> tok) out.push_back(tok);
    return out;
}

bool isIdent(const std::string& s)
{
    if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (!(std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_')) return false;
    }
    return true;
}

// a, a.b, a[2].b ... : something that can follow "data." in C.
bool isFieldPath(const std::string& s)
{
    if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '[' || c == ']'))
            return false;
    }
    return true;
}

bool readFile(const std::string& path, std::string& out)
{
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

void fnv1a(std::uint32_t& h, const std::string& s)
{
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\r') continue;   // same hash for CRLF and LF checkouts
        h ^= static_cast<unsigned char>(s[i]);
        h *= 16777619u;
    }
}

std::string cString(const std::string& s)
{
    std::string o = "\"";
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '"' || s[i] == '\\') o += '\\';
        o += s[i];
    }
    return o + "\"";
}

std::string fmtDouble(double v)
{
    char b[64];
    std::snprintf(b, sizeof b, "%.17g", v);
    return b;
}

// ===========================================================================
// Parser
// ===========================================================================
class Parser {
public:
    bool parse(const std::string& path, Config& cfg)
    {
        cfg.path = path;
        const std::size_t slash = path.find_last_of("/\\");
        cfg.dir = (slash == std::string::npos) ? "." : path.substr(0, slash);
        {
            const std::size_t s2 = cfg.dir.find_last_of("/\\");
            cfg.id = (s2 == std::string::npos) ? cfg.dir : cfg.dir.substr(s2 + 1);
            if (cfg.id == "." || cfg.id.empty()) cfg.id = "default";
        }

        std::string text;
        if (!readFile(path, text)) return fail(0, "cannot read " + path);
        cfg.hash = 2166136261u;
        fnv1a(cfg.hash, text);

        std::istringstream is(text);
        std::string raw;
        int lineNo = 0;
        Section* sec = nullptr;
        bool needHeader = false;
        while (std::getline(is, raw)) {
            ++lineNo;
            const std::size_t hashPos = raw.find('#');
            const std::string line = trim(hashPos == std::string::npos ? raw : raw.substr(0, hashPos));
            if (line.empty()) continue;
            const std::vector<std::string> tok = split(line);

            // "<name>:" starts a section
            if (tok.size() == 1 && line[line.size() - 1] == ':') {
                Section s;
                s.name = trim(line.substr(0, line.size() - 1));
                s.line = lineNo;
                if (!isIdent(s.name)) return fail(lineNo, "section name \"" + s.name + "\" is not a C identifier");
                for (std::size_t i = 0; i < cfg.sections.size(); ++i)
                    if (cfg.sections[i].name == s.name) return fail(lineNo, "section " + s.name + " defined twice");
                s.structType = s.name + "_t";
                cfg.sections.push_back(s);
                sec = &cfg.sections.back();
                needHeader = true;
                continue;
            }

            if (sec == nullptr) {   // global settings
                if (tok[0] == "shm_name" && tok.size() == 2) { cfg.shmName = tok[1]; continue; }
                return fail(lineNo, "expected a global setting (shm_name) or a section \"<name>:\"");
            }

            if (needHeader) {       // first line of a section: the DCM header
                if (tok.size() != 1) return fail(lineNo, "expected the DCM header path after \"" + sec->name + ":\"");
                sec->header = tok[0];
                const bool absolute = tok[0][0] == '/' || (tok[0].size() > 1 && tok[0][1] == ':');
                sec->headerPath = absolute ? tok[0] : cfg.dir + "/" + tok[0];
                std::string h;
                if (!readFile(sec->headerPath, h)) return fail(lineNo, "cannot read DCM header " + sec->headerPath);
                fnv1a(cfg.hash, h);
                needHeader = false;
                continue;
            }

            if (tok[0] == "io_cycle") {
                if (tok.size() != 2) return fail(lineNo, "io_cycle <Hz>");
                sec->ioCycleHz = std::atof(tok[1].c_str());
                if (!(sec->ioCycleHz > 0.0)) return fail(lineNo, "io_cycle must be > 0");
                continue;
            }
            if (tok[0] == "struct") {
                if (tok.size() != 2 || !isIdent(tok[1])) return fail(lineNo, "struct <C type name>");
                sec->structType = tok[1];
                continue;
            }
            if (tok[0] == "binding") {
                if (tok.size() != 2 || (tok[1] != "capi" && tok[1] != "extern"))
                    return fail(lineNo, "binding capi|extern");
                sec->binding = tok[1] == "capi" ? Binding::Capi : Binding::Extern;
                continue;
            }

            // <sim variable> <alias> [out|in]
            if (tok.size() < 2 || tok.size() > 3) return fail(lineNo, "expected <sim variable> <alias> [out|in]");
            Mapping m;
            m.simVar = tok[0];
            m.alias  = tok[1];
            m.line   = lineNo;
            if (tok.size() == 3) {
                if (tok[2] == "out") m.dir = Dir::Out;
                else if (tok[2] == "in") m.dir = Dir::In;
                else return fail(lineNo, "direction must be out or in, got " + tok[2]);
            }
            if (!isFieldPath(m.alias)) return fail(lineNo, "alias \"" + m.alias + "\" is not a struct field");
            for (std::size_t i = 0; i < sec->maps.size(); ++i)
                if (sec->maps[i].alias == m.alias) return fail(lineNo, "alias " + m.alias + " mapped twice");
            sec->maps.push_back(m);
        }

        if (needHeader) return fail(lineNo, "section " + sec->name + " has no header path");
        if (cfg.sections.empty()) return fail(lineNo, "no sections");
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const Section& s = cfg.sections[i];
            if (s.ioCycleHz <= 0.0) return fail(s.line, "section " + s.name + " has no io_cycle");
            if (s.maps.empty())     return fail(s.line, "section " + s.name + " maps no variable");
        }
        if (cfg.shmName.empty()) cfg.shmName = "/refs_" + cfg.id;
        return true;
    }

    const std::string& error() const { return error_; }

private:
    std::string error_;
    std::string file_;
    bool fail(int line, const std::string& msg)
    {
        std::ostringstream os;
        os << "line " << line << ": " << msg;
        error_ = os.str();
        return false;
    }
};

// ===========================================================================
// Emitters
// ===========================================================================
class Emitter {
public:
    virtual ~Emitter() {}
    virtual std::string fileName() const = 0;
    virtual std::string generate(const Config& cfg) const = 0;
};

std::string banner(const Config& cfg, const char* comment)
{
    std::ostringstream o;
    o << comment << " GENERATED by refs/mmap from " << cfg.path << " - do not edit.\n"
      << comment << " Layout hash 0x" << std::hex << cfg.hash << std::dec
      << " (config + DCM headers). Rebuild refs and every DCM after a change.\n";
    return o.str();
}

// --- refs_shm_layout.h ------------------------------------------------------
class LayoutEmitter : public Emitter {
public:
    std::string fileName() const { return "refs_shm_layout.h"; }

    std::string generate(const Config& cfg) const
    {
        std::ostringstream o;
        o << "/*\n" << banner(cfg, " *") << " *\n"
          << " * The mega struct refs_shm_t that the sim puts in shared memory "
             "(name REFS_SHM_NAME).\n"
          << " * Per DCM <name>: shm->name.toDcm (sim writes, DCM reads) and\n"
          << " * shm->name.fromDcm (DCM writes, sim reads), each a refs_seq + payload.\n"
          << " * DCM side:  refs_shm_attach(&h, REFS_SHM_NAME, sizeof(refs_shm_t)),\n"
          << " *            refs_shm_check(), then refs_<name>_read() / refs_<name>_write().\n"
          << " */\n"
          << "#ifndef REFS_SHM_LAYOUT_H\n#define REFS_SHM_LAYOUT_H\n\n"
          << "#include <stdint.h>\n#include \"refs_seqlock.h\"\n\n"
          << "/* DCM headers (paths relative to the folder refs/mmap ran in) */\n";
        std::vector<std::string> included;   // sections may share a header
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const std::string& p = cfg.sections[i].headerPath;
            bool seen = false;
            for (std::size_t k = 0; k < included.size(); ++k) seen = seen || included[k] == p;
            if (seen) continue;
            included.push_back(p);
            o << "#include " << cString(p) << "\n";
        }

        o << "\n#define REFS_SHM_NAME     " << cString(cfg.shmName) << "\n"
          << "#define REFS_CONFIG_ID    " << cString(cfg.id) << "\n"
          << "#define REFS_SHM_MAGIC    0x53464552u   /* \"REFS\" */\n"
          << "#define REFS_LAYOUT_HASH  0x" << std::hex << cfg.hash << std::dec << "u\n"
          << "#define REFS_NUM_DCM      " << cfg.sections.size() << "\n\n"
          << "enum { REFS_STATE_EMPTY = 0, REFS_STATE_RUNNING = 1, REFS_STATE_STOPPED = 2 };\n\n"
          << "typedef struct refs_shm_header {\n"
          << "    uint32_t magic;        /* REFS_SHM_MAGIC once the sim has set the block up */\n"
          << "    uint32_t layoutHash;   /* REFS_LAYOUT_HASH of the sim's build               */\n"
          << "    uint64_t size;         /* sizeof(refs_shm_t) of the sim's build             */\n"
          << "    uint32_t state;        /* REFS_STATE_*                                      */\n"
          << "    uint32_t simPid;\n"
          << "    uint64_t frame;        /* base steps done                                   */\n"
          << "    double   simTime;      /* model time of the last step, s                    */\n"
          << "    double   baseStep;     /* model base step, s                                */\n"
          << "    char     configId[32];\n"
          << "} refs_shm_header;\n\n";

        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const Section& s = cfg.sections[i];
            o << "/* ---- " << s.name << ": " << s.structType << " from " << s.header
              << ", " << s.ioCycleHz << " Hz ---- */\n"
              << "typedef struct refs_" << s.name << "_payload {\n"
              << "    double   time;    /* toDcm: model time; fromDcm: DCM's own stamp */\n"
              << "    uint64_t count;   /* updates written                            */\n"
              << "    " << s.structType << " data;\n"
              << "} refs_" << s.name << "_payload;\n"
              << "typedef struct refs_" << s.name << "_block {\n"
              << "    refs_seq seq;\n"
              << "    refs_" << s.name << "_payload p;\n"
              << "} refs_" << s.name << "_block;\n\n";
        }

        o << "typedef struct refs_shm_t {\n"
          << "    refs_shm_header hdr;\n";
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const std::string& n = cfg.sections[i].name;
            o << "    struct { refs_" << n << "_block toDcm; refs_" << n << "_block fromDcm; } " << n << ";\n";
        }
        o << "} refs_shm_t;\n\n";

        o << "/* 1 if the attached block was set up by a sim built from the same layout. */\n"
          << "static inline int refs_shm_check(const refs_shm_t* s)\n{\n"
          << "    return __atomic_load_n(&s->hdr.magic, __ATOMIC_ACQUIRE) == REFS_SHM_MAGIC &&\n"
          << "           s->hdr.layoutHash == REFS_LAYOUT_HASH &&\n"
          << "           s->hdr.size == (uint64_t)sizeof(refs_shm_t);\n}\n\n"
          << "static inline uint32_t refs_shm_state(const refs_shm_t* s)\n{\n"
          << "    return __atomic_load_n(&s->hdr.state, __ATOMIC_ACQUIRE);\n}\n\n";

        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const std::string& n = cfg.sections[i].name;
            const std::string& t = cfg.sections[i].structType;
            o << "/* " << n << ": latest consistent toDcm copy. Returns its sequence number\n"
              << " * (changes on every update), 0 if nothing written yet / no clean copy. */\n"
              << "static inline uint32_t refs_" << n << "_read(const refs_shm_t* s, " << t
              << "* out, double* simTime, uint64_t* count)\n{\n"
              << "    refs_" << n << "_payload p;\n"
              << "    uint32_t v = refs_seq_read(&s->" << n << ".toDcm.seq, &p, &s->" << n
              << ".toDcm.p, sizeof p, 1000);\n"
              << "    if (v == 0 || p.count == 0) return 0;\n"
              << "    *out = p.data;\n"
              << "    if (simTime) *simTime = p.time;\n"
              << "    if (count) *count = p.count;\n"
              << "    return v;\n}\n\n"
              << "/* " << n << ": publishes the fields mapped \"in\" (DCM -> sim). */\n"
              << "static inline void refs_" << n << "_write(refs_shm_t* s, const " << t
              << "* in, double dcmTime)\n{\n"
              << "    refs_" << n << "_block* b = &s->" << n << ".fromDcm;\n"
              << "    refs_seq_write_begin(&b->seq);\n"
              << "    b->p.time = dcmTime;\n"
              << "    b->p.count++;\n"
              << "    b->p.data = *in;\n"
              << "    refs_seq_write_end(&b->seq);\n}\n\n";
        }
        o << "#endif /* REFS_SHM_LAYOUT_H */\n";
        return o.str();
    }
};

// --- scheduler2.cpp ---------------------------------------------------------
class Scheduler2Emitter : public Emitter {
public:
    std::string fileName() const { return "scheduler2.cpp"; }

    std::string generate(const Config& cfg) const
    {
        std::ostringstream o;
        o << banner(cfg, "//") << "//\n"
          << "// Replaces cse's scheduler(): links with cse's main.cpp. cse's own timing loop\n"
          << "// (refs/sim/cse/scheduler.cpp, compiled as cse_scheduler) does the pacing; this\n"
          << "// file adds the shared memory exchange around each model step:\n"
          << "//     readPhysicalInputs()   DCM -> sim   (fromDcm blocks)\n"
          << "//     <model>_step()\n"
          << "//     writePhysicalOutputs() sim -> DCM   (toDcm blocks)\n"
          << "// Each DCM section runs every N base steps, N = base rate / io_cycle.\n"
          << "//\n"
          << "// Nothing of cse is copied here, so nothing can fall behind: the refs\n"
          << "// executable links cse's own main.cpp and scheduler.cpp, and gets all of\n"
          << "// their features unchanged: the RTOS-style task table (priorities, budgets,\n"
          << "// load shedding, overrun detection), SCHED_FIFO + mlockall, the no-heap\n"
          << "// check, --seed, --hash-every / --hash-log / --hash-detail, --udp, --burn.\n"
          << "// The exchange below runs in cse's onStep hook, at the model step's\n"
          << "// priority (0), before the periodic tasks; its time counts in the frame.\n"
          << "// When cse/*.hpp changes, the Makefile rebuilds this file's object too.\n"
          << "// Shared memory name: REFS_SHM_NAME, or the REFS_SHM_NAME environment variable.\n\n"
          << "#include \"scheduler.hpp\"\n#include \"model_binding.hpp\"\n#include \"refs_io.hpp\"\n"
          << "#include \"refs_shm.h\"\n#include \"refs_shm_layout.h\"\n\n"
          << "#include <cmath>\n#include <cstdint>\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n"
          << "#if defined(_WIN32)\n#  include <process.h>\n#  define REFS_GETPID _getpid\n"
          << "#else\n#  include <unistd.h>\n#  define REFS_GETPID getpid\n#endif\n\n"
          << "// cse's loop: refs/sim/cse/scheduler.cpp built with -Dscheduler=cse_scheduler.\n"
          << "bool cse_scheduler(const SchedulerOptions& opts);\n\n"
          << "namespace {\n\n"
          << "refs_shm    g_handle;\n"
          << "refs_shm_t* g_shm = nullptr;\n\n";

        // Per-section state
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const Section& s = cfg.sections[i];
            const std::size_t nOut = count(s, Dir::Out), nIn = count(s, Dir::In);
            o << "// ---- " << s.name << " (" << s.ioCycleHz << " Hz, "
              << (s.binding == Binding::Capi ? "capi" : "extern") << " binding, "
              << nOut << " out, " << nIn << " in)\n"
              << "const double kIoHz_" << s.name << " = " << fmtDouble(s.ioCycleHz) << ";\n"
              << "unsigned g_div_" << s.name << " = 1, g_cnt_" << s.name << " = 0;\n";
            if (nIn) {
                o << "refs_" << s.name << "_payload g_in_" << s.name << ";   // staging copy of fromDcm\n"
                  << "std::uint32_t g_inSeq_" << s.name << " = 0;\n";
            }
            if (s.binding == Binding::Capi) {
                if (nOut) o << "refs_io::Link g_out_" << s.name << "[" << nOut << "];\n";
                if (nIn)  o << "refs_io::Link g_inl_" << s.name << "[" << nIn << "];\n";
            }
            o << "\n";
        }

        // bindLinks
        o << "// Resolves every capi-mapped name and checks its size against the DCM field.\n"
          << "bool bindLinks()\n{\n    bool ok = true;\n";
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const Section& s = cfg.sections[i];
            if (s.binding != Binding::Capi) continue;
            std::size_t kOut = 0, kIn = 0;
            for (std::size_t m = 0; m < s.maps.size(); ++m) {
                const Mapping& mp = s.maps[m];
                if (mp.dir == Dir::Out) {
                    o << "    ok &= refs_io::bind(g_out_" << s.name << "[" << kOut++ << "], "
                      << cString(mp.simVar) << ", g_shm->" << s.name << ".toDcm.p.data." << mp.alias
                      << ", refs_io::Dir::Out, " << cString(s.name + "." + mp.alias) << ");\n";
                } else {
                    o << "    ok &= refs_io::bind(g_inl_" << s.name << "[" << kIn++ << "], "
                      << cString(mp.simVar) << ", g_in_" << s.name << ".data." << mp.alias
                      << ", refs_io::Dir::In, " << cString(s.name + "." + mp.alias) << ");\n";
                }
            }
        }
        o << "    return ok;\n}\n\n";

        // readPhysicalInputs
        o << "// DCM -> sim, before the model step.\n"
          << "void readPhysicalInputs()\n{\n";
        bool anyIn = false;
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const Section& s = cfg.sections[i];
            if (!s.hasDir(Dir::In)) continue;
            anyIn = true;
            o << "    if (g_cnt_" << s.name << " == 0) {   // " << s.name << "\n"
              << "        const refs_" << s.name << "_block& b = g_shm->" << s.name << ".fromDcm;\n"
              << "        if (refs_seq_load(&b.seq) != g_inSeq_" << s.name << ") {\n"
              << "            const std::uint32_t v = refs_seq_read(&b.seq, &g_in_" << s.name
              << ", &b.p, sizeof b.p, 100);\n"
              << "            if (v != 0 && g_in_" << s.name << ".count != 0) {\n"
              << "                g_inSeq_" << s.name << " = v;\n";
            if (s.binding == Binding::Capi) {
                o << "                for (unsigned k = 0; k < " << count(s, Dir::In) << "; ++k) refs_io::copy(g_inl_"
                  << s.name << "[k]);\n";
            } else {
                for (std::size_t m = 0; m < s.maps.size(); ++m) {
                    if (s.maps[m].dir != Dir::In) continue;
                    o << "                refs_io::assign(" << s.maps[m].simVar << ", g_in_" << s.name
                      << ".data." << s.maps[m].alias << ");\n";
                }
            }
            o << "            }\n        }\n    }\n";
        }
        if (!anyIn) o << "    // no section maps a variable \"in\"\n";
        o << "}\n\n";

        // writePhysicalOutputs
        o << "// sim -> DCM, after the model step; t = model time of that step.\n"
          << "void writePhysicalOutputs(double t)\n{\n";
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const Section& s = cfg.sections[i];
            if (s.hasDir(Dir::Out)) {
                o << "    if (g_cnt_" << s.name << " == 0) {   // " << s.name << "\n"
                  << "        refs_" << s.name << "_block& b = g_shm->" << s.name << ".toDcm;\n"
                  << "        refs_seq_write_begin(&b.seq);\n"
                  << "        b.p.time = t;\n"
                  << "        ++b.p.count;\n";
                if (s.binding == Binding::Capi) {
                    o << "        for (unsigned k = 0; k < " << count(s, Dir::Out) << "; ++k) refs_io::copy(g_out_"
                      << s.name << "[k]);\n";
                } else {
                    for (std::size_t m = 0; m < s.maps.size(); ++m) {
                        if (s.maps[m].dir != Dir::Out) continue;
                        o << "        refs_io::assign(b.p.data." << s.maps[m].alias << ", "
                          << s.maps[m].simVar << ");\n";
                    }
                }
                o << "        refs_seq_write_end(&b.seq);\n    }\n";
            }
        }
        o << "    // advance each section's io_cycle divider\n";
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const std::string& n = cfg.sections[i].name;
            o << "    if (++g_cnt_" << n << " >= g_div_" << n << ") g_cnt_" << n << " = 0;\n";
        }
        o << "    g_shm->hdr.simTime = t;\n"
          << "    __atomic_store_n(&g_shm->hdr.frame, g_shm->hdr.frame + 1, __ATOMIC_RELEASE);\n"
          << "}\n\n";

        // dividers
        o << "unsigned divider(const char* name, double hz, double baseStep)\n{\n"
          << "    const double ratio = 1.0 / (hz * baseStep);\n"
          << "    long n = std::lround(ratio);\n"
          << "    if (n < 1) {\n"
          << "        std::fprintf(stderr, \"refs: %s io_cycle %g Hz is above the base rate %g Hz: \"\n"
          << "                     \"exchanging every step\\n\", name, hz, 1.0 / baseStep);\n"
          << "        n = 1;\n"
          << "    } else if (std::fabs(ratio - static_cast<double>(n)) > 1e-6) {\n"
          << "        std::fprintf(stderr, \"refs: %s io_cycle %g Hz is not the base rate divided by an \"\n"
          << "                     \"integer: using %g Hz\\n\", name, hz, 1.0 / (baseStep * n));\n"
          << "    }\n"
          << "    return static_cast<unsigned>(n);\n}\n\n";

        o << "}  // namespace\n\n";

        // scheduler()
        o << "bool scheduler(const SchedulerOptions& opts)\n{\n"
          << "    const char* env = std::getenv(\"REFS_SHM_NAME\");\n"
          << "    const char* shmName = (env != nullptr && env[0] != '\\0') ? env : REFS_SHM_NAME;\n"
          << "    if (!refs_shm_create(&g_handle, shmName, sizeof(refs_shm_t))) {\n"
          << "        std::fprintf(stderr, \"refs: %s\\n\", g_handle.error);\n"
          << "        return false;\n    }\n"
          << "    g_shm = static_cast<refs_shm_t*>(g_handle.base);\n\n"
          << "    const double baseStep = MODEL_RTM->Timing.stepSize0;\n";
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const std::string& n = cfg.sections[i].name;
            o << "    g_div_" << n << " = divider(" << cString(n) << ", kIoHz_" << n << ", baseStep);\n";
        }
        o << "\n    if (!bindLinks()) {\n"
          << "        refs_shm_close(&g_handle);\n"
          << "        return false;\n    }\n\n"
          << "    refs_shm_header& h = g_shm->hdr;\n"
          << "    h.layoutHash = REFS_LAYOUT_HASH;\n"
          << "    h.size       = sizeof(refs_shm_t);\n"
          << "    h.simPid     = static_cast<std::uint32_t>(REFS_GETPID());\n"
          << "    h.baseStep   = baseStep;\n"
          << "    std::strncpy(h.configId, REFS_CONFIG_ID, sizeof h.configId - 1);\n"
          << "    __atomic_store_n(&h.state, static_cast<std::uint32_t>(REFS_STATE_RUNNING), __ATOMIC_RELEASE);\n"
          << "    __atomic_store_n(&h.magic, REFS_SHM_MAGIC, __ATOMIC_RELEASE);   // last: DCMs may go\n\n"
          << "    std::printf(\"refs: shared memory %s, %lu bytes, layout 0x%08x, \" REFS_CONFIG_ID \"\\n\",\n"
          << "                shmName, static_cast<unsigned long>(sizeof(refs_shm_t)), REFS_LAYOUT_HASH);\n";
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const Section& s = cfg.sections[i];
            o << "    std::printf(\"  DCM %-16s %s, every %u step(s), " << count(s, Dir::Out) << " out / "
              << count(s, Dir::In) << " in, %s binding\\n\", " << cString(s.name) << ", "
              << cString(s.structType) << ", g_div_" << s.name << ", "
              << cString(s.binding == Binding::Capi ? "capi" : "extern") << ");\n";
        }
        o << "\n    // The order per base step: inputs, step, outputs. cse's loop calls onStep\n"
          << "    // after each step, so outputs of step k and the inputs of step k+1 go there;\n"
          << "    // the inputs of the very first step are read here.\n"
          << "    SchedulerOptions o = opts;\n"
          << "    const std::function<void(double)> userOnStep = opts.onStep;\n"
          << "    o.onStep = [&userOnStep](double t) {\n"
          << "        writePhysicalOutputs(t);\n"
          << "        readPhysicalInputs();\n"
          << "        if (userOnStep) userOnStep(t);\n"
          << "    };\n"
          << "    readPhysicalInputs();\n\n"
          << "    const bool ok = cse_scheduler(o);\n\n"
          << "    __atomic_store_n(&h.state, static_cast<std::uint32_t>(REFS_STATE_STOPPED), __ATOMIC_RELEASE);\n"
          << "    std::printf(\"refs: %llu frames written to shared memory\\n\",\n"
          << "                static_cast<unsigned long long>(h.frame));\n"
          << "    refs_shm_close(&g_handle);\n"
          << "    g_shm = nullptr;\n"
          << "    return ok;\n}\n";
        return o.str();
    }

private:
    static std::size_t count(const Section& s, Dir d)
    {
        std::size_t n = 0;
        for (std::size_t i = 0; i < s.maps.size(); ++i) if (s.maps[i].dir == d) ++n;
        return n;
    }
};

bool writeIfChanged(const std::string& path, const std::string& content, bool quiet)
{
    std::string old;
    if (readFile(path, old) && old == content) {
        if (!quiet) std::printf("mmap: %s unchanged\n", path.c_str());
        return true;   // keep the timestamp: no needless rebuild
    }
    std::ofstream f(path.c_str(), std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "mmap: cannot write %s\n", path.c_str());
        return false;
    }
    f << content;
    if (!quiet) std::printf("mmap: wrote %s\n", path.c_str());
    return static_cast<bool>(f);
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "Usage: %s <config_esim> <output folder> [--quiet]\n", argv[0]);
        return 2;
    }
    const std::string cfgPath = argv[1];
    const std::string outDir  = argv[2];
    const bool quiet = argc > 3 && std::string(argv[3]) == "--quiet";

    Config cfg;
    Parser parser;
    if (!parser.parse(cfgPath, cfg)) {
        std::fprintf(stderr, "%s: %s\n", cfgPath.c_str(), parser.error().c_str());
        return 1;
    }
    if (!quiet) {
        std::printf("mmap: %s -> shm %s, layout 0x%08x, %lu DCM(s)\n", cfgPath.c_str(),
                    cfg.shmName.c_str(), cfg.hash, static_cast<unsigned long>(cfg.sections.size()));
        for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
            const Section& s = cfg.sections[i];
            std::printf("  %-16s %-20s %6g Hz  %lu variable(s)  %s\n", s.name.c_str(),
                        s.structType.c_str(), s.ioCycleHz, static_cast<unsigned long>(s.maps.size()),
                        s.binding == Binding::Capi ? "capi" : "extern");
        }
    }

    // Add new generators here.
    std::vector<std::unique_ptr<Emitter> > emitters;
    emitters.push_back(std::unique_ptr<Emitter>(new LayoutEmitter()));
    emitters.push_back(std::unique_ptr<Emitter>(new Scheduler2Emitter()));

    for (std::size_t i = 0; i < emitters.size(); ++i) {
        if (!writeIfChanged(outDir + "/" + emitters[i]->fileName(), emitters[i]->generate(cfg), quiet))
            return 1;
    }
    return 0;
}
