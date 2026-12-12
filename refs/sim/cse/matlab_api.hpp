// matlab_api.hpp - look up the generated model's variables by name at run time.
//
// Built on the Simulink Coder C API (cubesat_adcs_capi.c, enabled with
// RTWCAPISignals/Params/States/RootIO in main_cfg). After init(), every
// variable the C API describes is in a table with its address, type and
// dimensions, and nested bus members are expanded, so a harness, a logger or a
// command line can say "plantState.q_true" or "nav.sig_att[2]" without being
// compiled against the model's headers.
//
// Names (keys):
//   signals, root I/O  <signal name>[.<element>...]        plantState.q_true
//   model parameters   <variable>[.<field>...]             sc.J
//   block parameters   <block path>/<parameter>             cubesat_adcs/Sensors/Noise_st/Seed
//   states             <block path>/<state name or "state">  cubesat_adcs/Plant/Int_q/state
// Any name can end with [i] to pick one element (0-based, column-major).
// Which signals are there is decided in the model: a signal appears if it is a
// test point (all BUS_* lines are) or otherwise has its own global storage.
#ifndef CSE_MATLAB_API_HPP
#define CSE_MATLAB_API_HPP

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace matlab_api {

enum class Kind { Signal, RootInput, RootOutput, BlockParameter, ModelParameter, State };

enum class Type { Double, Single, Int8, UInt8, Int16, UInt16, Int32, UInt32, Boolean,
                  Struct, Other };

struct Variable {
    std::string name;          // lookup key (see above)
    std::string blockPath;     // block that owns it ("" for model parameters)
    Kind        kind;
    Type        type;
    std::string typeName;      // C API type name, e.g. "real_T", "BUS_PlantState"
    void*       address;       // first element
    std::size_t elementSize;   // bytes per element (whole struct for a bus)
    std::size_t numel;         // number of elements (product of dims)
    std::vector<unsigned> dims;
    double      samplePeriod;  // s: 0 = continuous, < 0 = none (parameters)
    int         parent;        // index of the enclosing bus in variables(), or -1
    std::vector<int> children; // buses: indices of the members in variables()
};

// A resolved name: a variable plus the element range it designates.
struct Ref {
    const Variable* var   = nullptr;
    std::size_t     first = 0;   // first element
    std::size_t     count = 0;   // number of elements (numel, or 1 with [i])
};

// Builds the table from the model's C API map. Call after <model>_initialize().
// Returns false (and prints why) if the C API is missing.
bool init();

const std::vector<Variable>& variables();

// Exact key lookup (no [i]); nullptr if unknown.
const Variable* find(const std::string& name);

// "name", "name[i]"; returns false (with a message in *error if given) if unknown.
bool resolve(const std::string& path, Ref& out, std::string* error = nullptr);

// Element i of the ref (0 <= i < ref.count) converted to double. Buses: NaN.
double read(const Ref& ref, std::size_t i = 0);

// Writes element i. Refused (false) for buses. Note that a signal is
// recomputed by the next model step; parameters and states keep the value.
bool write(const Ref& ref, std::size_t i, double value);

// "[v0, v1, ...]" or "v" for one element; "{bus}" for a bus.
std::string format(const Ref& ref);

// Every non-bus variable of the given kind, bus members included.
// For Kind::Signal these are what a logger would record.
std::vector<const Variable*> leaves(Kind kind = Kind::Signal);

// One line per variable: name, type, dims, period, address.
void printCatalog(std::FILE* out, bool leavesOnly = false);

const char* kindName(Kind k);
const char* typeName(Type t);

}  // namespace matlab_api

#endif  // CSE_MATLAB_API_HPP
