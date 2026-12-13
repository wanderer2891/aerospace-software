// refs_io.hpp - copies between sim variables and DCM struct fields, used by the
// generated scheduler2.cpp.
//
// Two bindings, chosen per section in config_esim:
//
//   capi   - bind() resolves the name ("orbitState.r_eci") once through the
//            C API (matlab_api) and checks its element count against the DCM
//            field; copy() then moves the data each io_cycle. Double -> double
//            is a memcpy; other type pairs convert element by element.
//            Works with today's model as is (test points, bus members,
//            parameters, states).
//
//   extern - assign(dst, src) on C expressions compiled into scheduler2.cpp,
//            e.g. a Data Store exported as a global (ExportedGlobal storage
//            class) or cubesat_adcs_B.orbitState.r_eci. Sizes are checked at
//            compile time, no lookup at run time.
#ifndef REFS_IO_HPP
#define REFS_IO_HPP

#include "matlab_api.hpp"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>

namespace refs_io {

enum class Dir { Out, In };   // Out: sim -> DCM field, In: DCM field -> sim

struct Link {
    matlab_api::Ref ref;
    void*           field = nullptr;   // DCM field (in shared memory for Out, staging copy for In)
    std::size_t     n     = 0;         // elements
    void          (*fn)(const Link&) = nullptr;
};

namespace detail {

template <class E> void copyOut(const Link& l)
{
    E* dst = static_cast<E*>(l.field);
    const matlab_api::Variable* v = l.ref.var;
    if (std::is_same<E, double>::value && v->type == matlab_api::Type::Double) {
        std::memcpy(dst, static_cast<const char*>(v->address) + l.ref.first * sizeof(double),
                    l.n * sizeof(double));
        return;
    }
    for (std::size_t i = 0; i < l.n; ++i) dst[i] = static_cast<E>(matlab_api::read(l.ref, i));
}

template <class E> void copyIn(const Link& l)
{
    const E* src = static_cast<const E*>(l.field);
    for (std::size_t i = 0; i < l.n; ++i) matlab_api::write(l.ref, i, static_cast<double>(src[i]));
}

}  // namespace detail

// Binds a DCM field (scalar or fixed-size array of arithmetic type) to a sim
// variable by C API name. `label` is used in messages. Returns false (and
// prints why) if the name is unknown, a bus, or of another size.
template <class T>
bool bind(Link& l, const char* simName, T& field, Dir dir, const char* label)
{
    typedef typename std::remove_all_extents<T>::type E;
    static_assert(std::is_arithmetic<E>::value,
                  "a DCM field mapped in config_esim must be arithmetic or an array of it");
    std::string err;
    if (!matlab_api::resolve(simName, l.ref, &err)) {
        std::fprintf(stderr, "refs: %s: %s\n", label, err.c_str());
        return false;
    }
    if (l.ref.var->type == matlab_api::Type::Struct || l.ref.var->type == matlab_api::Type::Other) {
        std::fprintf(stderr, "refs: %s: %s is a bus or of an unsupported type; map its members\n",
                     label, simName);
        return false;
    }
    l.n = sizeof(T) / sizeof(E);
    if (l.ref.count != l.n) {
        std::fprintf(stderr, "refs: %s has %lu element(s) but %s has %lu\n", label,
                     static_cast<unsigned long>(l.n), simName, static_cast<unsigned long>(l.ref.count));
        return false;
    }
    l.field = static_cast<void*>(&field);
    l.fn    = (dir == Dir::Out) ? &detail::copyOut<E> : &detail::copyIn<E>;
    return true;
}

inline void copy(const Link& l) { l.fn(l); }

// extern binding: dst = src for scalars, arrays (same element count, any
// arithmetic types) and identical structs (e.g. a whole bus).
template <class D, class S>
inline void assign(D& dst, const S& src)
{
    typedef typename std::remove_all_extents<D>::type ED;
    typedef typename std::remove_all_extents<S>::type ES;
    static_assert((std::is_arithmetic<ED>::value && std::is_arithmetic<ES>::value) ||
                  std::is_same<D, S>::value,
                  "config_esim extern mapping: types differ (map arithmetic arrays or identical structs)");
    static_assert(sizeof(D) / sizeof(ED) == sizeof(S) / sizeof(ES),
                  "config_esim extern mapping: element counts differ");
    const std::size_t n = sizeof(D) / sizeof(ED);
    if (std::is_same<D, S>::value) {
        std::memcpy(&dst, &src, sizeof(D));
    } else {
        ED* d = reinterpret_cast<ED*>(&dst);
        const ES* s = reinterpret_cast<const ES*>(&src);
        for (std::size_t i = 0; i < n; ++i) d[i] = static_cast<ED>(s[i]);
    }
}

}  // namespace refs_io

#endif  // REFS_IO_HPP
