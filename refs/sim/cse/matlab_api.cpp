// matlab_api.cpp - name -> address table built from the Simulink Coder C API.
// See matlab_api.hpp for the naming rules.

#include "matlab_api.hpp"
#include "model_binding.hpp"   // <model>.h, which includes rtw_modelmap.h / rtw_capi.h

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <sstream>

namespace matlab_api {

namespace {

std::vector<Variable>      g_vars;
std::map<std::string, int> g_index;   // key -> index in g_vars

const rtwCAPI_ModelMappingInfo* g_mmi = nullptr;

Type typeFromSlId(unsigned slId, bool isStruct, bool isComplex, bool isPointer)
{
    if (isStruct)              return Type::Struct;
    if (isComplex || isPointer) return Type::Other;
    // Simulink built-in type ids (BuiltInDTypeId in sl_types_def.h /
    // builtin_typeid_types.h; fixed values, spelled out to avoid the header).
    switch (slId) {
        case 0:  return Type::Double;    // SS_DOUBLE
        case 1:  return Type::Single;    // SS_SINGLE
        case 2:  return Type::Int8;      // SS_INT8
        case 3:  return Type::UInt8;     // SS_UINT8
        case 4:  return Type::Int16;     // SS_INT16
        case 5:  return Type::UInt16;    // SS_UINT16
        case 6:  return Type::Int32;     // SS_INT32
        case 7:  return Type::UInt32;    // SS_UINT32
        case 8:  return Type::Boolean;   // SS_BOOLEAN
        default:         return Type::Other;
    }
}

double samplePeriod(int sTimeIdx)
{
    const rtwCAPI_SampleTimeMap* st = rtwCAPI_GetSampleTimeMap(g_mmi);
    if (st == nullptr || sTimeIdx < 0) {
        return -1.0;
    }
    const void* p = rtwCAPI_GetSamplePeriodPtr(st, sTimeIdx);
    return p != nullptr ? *static_cast<const real_T*>(p) : -1.0;
}

void* dataAddress(int addrIdx)
{
    void** map = rtwCAPI_GetDataAddressMap(g_mmi);
    return map != nullptr ? rtwCAPI_GetDataAddress(map, addrIdx) : nullptr;
}

std::string uniqueKey(const std::string& wanted, const std::string& blockPath)
{
    if (g_index.find(wanted) == g_index.end()) {
        return wanted;
    }
    std::string key = blockPath + ":" + wanted;
    for (int n = 2; g_index.find(key) != g_index.end(); ++n) {
        key = blockPath + ":" + wanted + "#" + std::to_string(n);
    }
    std::fprintf(stderr, "matlab_api: duplicate name \"%s\", registered as \"%s\"\n",
                 wanted.c_str(), key.c_str());
    return key;
}

// Adds one variable and, for a bus, all its members (recursively).
int add(const std::string& name, const std::string& blockPath, Kind kind,
        int dtIdx, int dimIdx, void* address, double period, int parent)
{
    const rtwCAPI_DataTypeMap*  dt      = rtwCAPI_GetDataTypeMap(g_mmi);
    const rtwCAPI_DimensionMap* dimMap  = rtwCAPI_GetDimensionMap(g_mmi);
    const uint_T*               dimArr  = rtwCAPI_GetDimensionArray(g_mmi);
    const rtwCAPI_ElementMap*   elemMap = rtwCAPI_GetElementMap(g_mmi);

    Variable v;
    v.name      = uniqueKey(name, blockPath);
    v.blockPath = blockPath;
    v.kind      = kind;
    v.address   = address;
    v.samplePeriod = period;
    v.parent    = parent;

    const unsigned nElems   = rtwCAPI_GetDataTypeNumElements(dt, dtIdx);
    const bool     isStruct = nElems > 0;
    v.type        = typeFromSlId(rtwCAPI_GetDataTypeSLId(dt, dtIdx), isStruct,
                                 rtwCAPI_GetDataIsComplex(dt, dtIdx) != 0,
                                 rtwCAPI_GetDataIsPointer(dt, dtIdx) != 0);
    v.typeName    = rtwCAPI_GetDataTypeMWName(dt, dtIdx);
    v.elementSize = rtwCAPI_GetDataTypeSize(dt, dtIdx);

    const unsigned nDims  = rtwCAPI_GetNumDims(dimMap, dimIdx);
    const unsigned first  = rtwCAPI_GetDimArrayIndex(dimMap, dimIdx);
    v.numel = 1;
    for (unsigned d = 0; d < nDims; ++d) {
        v.dims.push_back(dimArr[first + d]);
        v.numel *= dimArr[first + d];
    }

    const int idx = static_cast<int>(g_vars.size());
    g_index[v.name] = idx;
    g_vars.push_back(v);

    if (isStruct && address != nullptr) {
        const unsigned firstElem = rtwCAPI_GetDataTypeElemMapIndex(dt, dtIdx);
        const std::string base   = g_vars[idx].name;
        const std::size_t size   = g_vars[idx].elementSize;
        const std::size_t count  = g_vars[idx].numel;
        for (std::size_t i = 0; i < count; ++i) {
            char* elemBase = static_cast<char*>(address) + i * size;
            const std::string prefix =
                count > 1 ? base + "[" + std::to_string(i) + "]" : base;
            for (unsigned e = 0; e < nElems; ++e) {
                const unsigned em = firstElem + e;
                const int child = add(prefix + "." + rtwCAPI_GetElementName(elemMap, em),
                                      blockPath, kind,
                                      rtwCAPI_GetElementDataTypeIdx(elemMap, em),
                                      rtwCAPI_GetElementDimensionIdx(elemMap, em),
                                      elemBase + rtwCAPI_GetElementOffset(elemMap, em),
                                      period, idx);
                g_vars[idx].children.push_back(child);
            }
        }
    }
    return idx;
}

std::string str(const char* s)
{
    return s != nullptr ? std::string(s) : std::string();
}

void addSignals(const rtwCAPI_Signals* sigs, unsigned n, Kind kind)
{
    for (unsigned i = 0; i < n; ++i) {
        const std::string path = str(rtwCAPI_GetSignalBlockPath(sigs, i));
        std::string name = str(rtwCAPI_GetSignalName(sigs, i));
        if (name.empty()) {
            name = path + ":" + std::to_string(rtwCAPI_GetSignalPortNumber(sigs, i) + 1);
        }
        add(name, path, kind,
            rtwCAPI_GetSignalDataTypeIdx(sigs, i), rtwCAPI_GetSignalDimensionIdx(sigs, i),
            dataAddress(rtwCAPI_GetSignalAddrIdx(sigs, i)),
            samplePeriod(rtwCAPI_GetSignalSampleTimeIdx(sigs, i)), -1);
    }
}

template <typename T>
bool readAs(const void* p, double& out) { T v; std::memcpy(&v, p, sizeof v); out = static_cast<double>(v); return true; }

template <typename T>
void writeAs(void* p, double in) { const T v = static_cast<T>(in); std::memcpy(p, &v, sizeof v); }

}  // namespace

// ---------------------------------------------------------------------------

bool init()
{
    g_vars.clear();
    g_index.clear();
    g_mmi = &(rtmGetDataMapInfo(MODEL_RTM).mmi);
    if (g_mmi->staticMap == nullptr) {
        std::fprintf(stderr, "matlab_api: no C API map in %s. Turn on RTWCAPISignals/Params/"
                             "States in main_cfg and regenerate.\n", MODEL_NAME);
        g_mmi = nullptr;
        return false;
    }

    addSignals(rtwCAPI_GetSignals(g_mmi),     rtwCAPI_GetNumSignals(g_mmi),     Kind::Signal);
    addSignals(rtwCAPI_GetRootInputs(g_mmi),  rtwCAPI_GetNumRootInputs(g_mmi),  Kind::RootInput);
    addSignals(rtwCAPI_GetRootOutputs(g_mmi), rtwCAPI_GetNumRootOutputs(g_mmi), Kind::RootOutput);

    const rtwCAPI_ModelParameters* mp = rtwCAPI_GetModelParameters(g_mmi);
    for (unsigned i = 0; i < rtwCAPI_GetNumModelParameters(g_mmi); ++i) {
        add(str(rtwCAPI_GetModelParameterName(mp, i)), "", Kind::ModelParameter,
            rtwCAPI_GetModelParameterDataTypeIdx(mp, i),
            rtwCAPI_GetModelParameterDimensionIdx(mp, i),
            dataAddress(rtwCAPI_GetModelParameterAddrIdx(mp, i)), -1.0, -1);
    }

    const rtwCAPI_BlockParameters* bp = rtwCAPI_GetBlockParameters(g_mmi);
    for (unsigned i = 0; i < rtwCAPI_GetNumBlockParameters(g_mmi); ++i) {
        const std::string path = str(rtwCAPI_GetBlockParameterBlockPath(bp, i));
        add(path + "/" + str(rtwCAPI_GetBlockParameterName(bp, i)), path, Kind::BlockParameter,
            rtwCAPI_GetBlockParameterDataTypeIdx(bp, i),
            rtwCAPI_GetBlockParameterDimensionIdx(bp, i),
            dataAddress(rtwCAPI_GetBlockParameterAddrIdx(bp, i)), -1.0, -1);
    }

    const rtwCAPI_States* st = rtwCAPI_GetStates(g_mmi);
    for (unsigned i = 0; i < rtwCAPI_GetNumStates(g_mmi); ++i) {
        const std::string path  = str(rtwCAPI_GetStateBlockPath(st, i));
        std::string       sname = str(rtwCAPI_GetStateName(st, i));
        if (sname.empty()) {
            sname = "state";
        }
        const double period = rtwCAPI_IsAContinuousState(st, i) ? 0.0
                            : samplePeriod(rtwCAPI_GetStateSampleTimeIdx(st, i));
        add(path + "/" + sname, path, Kind::State,
            rtwCAPI_GetStateDataTypeIdx(st, i), rtwCAPI_GetStateDimensionIdx(st, i),
            dataAddress(rtwCAPI_GetStateAddrIdx(st, i)), period, -1);
    }
    return true;
}

const std::vector<Variable>& variables()
{
    return g_vars;
}

const Variable* find(const std::string& name)
{
    std::map<std::string, int>::const_iterator it = g_index.find(name);
    return it != g_index.end() ? &g_vars[it->second] : nullptr;
}

bool resolve(const std::string& path, Ref& out, std::string* error)
{
    out = Ref();
    if (const Variable* v = find(path)) {          // exact (also "x[1]" keys of bus arrays)
        out.var = v;  out.first = 0;  out.count = v->numel;
        return true;
    }
    const std::size_t open = path.rfind('[');
    if (open != std::string::npos && !path.empty() && path[path.size() - 1] == ']') {
        const std::string base = path.substr(0, open);
        const std::string num  = path.substr(open + 1, path.size() - open - 2);
        char* end = nullptr;
        const unsigned long i = std::strtoul(num.c_str(), &end, 10);
        const Variable* v = find(base);
        if (v != nullptr && !num.empty() && end != nullptr && *end == '\0') {
            if (i < v->numel) {
                out.var = v;  out.first = i;  out.count = 1;
                return true;
            }
            if (error) *error = path + ": index out of range (" + std::to_string(v->numel) + " elements)";
            return false;
        }
    }
    if (error) *error = path + ": unknown name";
    return false;
}

double read(const Ref& ref, std::size_t i)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (ref.var == nullptr || i >= ref.count || ref.var->address == nullptr) {
        return nan;
    }
    const void* p = static_cast<const char*>(ref.var->address) +
                    (ref.first + i) * ref.var->elementSize;
    double out = nan;
    switch (ref.var->type) {
        case Type::Double:  readAs<real_T>(p, out);    break;
        case Type::Single:  readAs<real32_T>(p, out);  break;
        case Type::Int8:    readAs<int8_T>(p, out);    break;
        case Type::UInt8:   readAs<uint8_T>(p, out);   break;
        case Type::Int16:   readAs<int16_T>(p, out);   break;
        case Type::UInt16:  readAs<uint16_T>(p, out);  break;
        case Type::Int32:   readAs<int32_T>(p, out);   break;
        case Type::UInt32:  readAs<uint32_T>(p, out);  break;
        case Type::Boolean: readAs<boolean_T>(p, out); break;
        default: break;
    }
    return out;
}

bool write(const Ref& ref, std::size_t i, double value)
{
    if (ref.var == nullptr || i >= ref.count || ref.var->address == nullptr) {
        return false;
    }
    void* p = static_cast<char*>(ref.var->address) + (ref.first + i) * ref.var->elementSize;
    switch (ref.var->type) {
        case Type::Double:  writeAs<real_T>(p, value);    return true;
        case Type::Single:  writeAs<real32_T>(p, value);  return true;
        case Type::Int8:    writeAs<int8_T>(p, value);    return true;
        case Type::UInt8:   writeAs<uint8_T>(p, value);   return true;
        case Type::Int16:   writeAs<int16_T>(p, value);   return true;
        case Type::UInt16:  writeAs<uint16_T>(p, value);  return true;
        case Type::Int32:   writeAs<int32_T>(p, value);   return true;
        case Type::UInt32:  writeAs<uint32_T>(p, value);  return true;
        case Type::Boolean: writeAs<boolean_T>(p, value != 0.0); return true;
        default:            return false;
    }
}

std::string format(const Ref& ref)
{
    if (ref.var == nullptr) {
        return "?";
    }
    std::ostringstream os;
    if (ref.var->type == Type::Struct) {
        os << "{";
        for (std::size_t c = 0; c < ref.var->children.size(); ++c) {
            const std::string& n = g_vars[ref.var->children[c]].name;
            os << (c ? ", " : "") << n.substr(n.rfind('.') + 1);
        }
        os << "}";
        return os.str();
    }
    os.precision(10);
    if (ref.count != 1) os << "[";
    for (std::size_t i = 0; i < ref.count; ++i) {
        os << (i ? ", " : "") << read(ref, i);
    }
    if (ref.count != 1) os << "]";
    return os.str();
}

std::vector<const Variable*> leaves(Kind kind)
{
    std::vector<const Variable*> out;
    for (std::size_t i = 0; i < g_vars.size(); ++i) {
        if (g_vars[i].kind == kind && g_vars[i].type != Type::Struct) {
            out.push_back(&g_vars[i]);
        }
    }
    return out;
}

void printCatalog(std::FILE* out, bool leavesOnly)
{
    std::fprintf(out, "%-52s %-15s %-20s %-7s %-9s %s\n",
                 "name", "kind", "type", "dims", "period", "address");
    for (std::size_t i = 0; i < g_vars.size(); ++i) {
        const Variable& v = g_vars[i];
        if (leavesOnly && v.type == Type::Struct) {
            continue;
        }
        std::string dims;
        for (std::size_t d = 0; d < v.dims.size(); ++d) {
            dims += (d ? "x" : "") + std::to_string(v.dims[d]);
        }
        char period[32];
        if (v.samplePeriod < 0.0)       std::snprintf(period, sizeof period, "-");
        else if (v.samplePeriod == 0.0) std::snprintf(period, sizeof period, "cont");
        else                            std::snprintf(period, sizeof period, "%g s", v.samplePeriod);
        std::fprintf(out, "%-52s %-15s %-20s %-7s %-9s %p\n", v.name.c_str(), kindName(v.kind),
                     v.typeName.c_str(), dims.c_str(), period, v.address);
    }
}

const char* kindName(Kind k)
{
    switch (k) {
        case Kind::Signal:         return "signal";
        case Kind::RootInput:      return "root input";
        case Kind::RootOutput:     return "root output";
        case Kind::BlockParameter: return "block param";
        case Kind::ModelParameter: return "model param";
        case Kind::State:          return "state";
    }
    return "?";
}

const char* typeName(Type t)
{
    switch (t) {
        case Type::Double:  return "double";
        case Type::Single:  return "single";
        case Type::Int8:    return "int8";
        case Type::UInt8:   return "uint8";
        case Type::Int16:   return "int16";
        case Type::UInt16:  return "uint16";
        case Type::Int32:   return "int32";
        case Type::UInt32:  return "uint32";
        case Type::Boolean: return "boolean";
        case Type::Struct:  return "struct";
        case Type::Other:   return "other";
    }
    return "?";
}

}  // namespace matlab_api
