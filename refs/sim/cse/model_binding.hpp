// model_binding.hpp - binds the harness to the generated GRT model by name.
//
// The Makefile passes -DMODEL=<name> (read from the generated <name>.mk), so
// the same harness builds against any GRT model without editing the sources:
//   MODEL_HEADER     "<name>.h"
//   MODEL_FN(step)   <name>_step       (also initialize, terminate)
//   MODEL_RTM        <name>_M          (the RT_MODEL pointer)
//   MODEL_NAME       "<name>"
#ifndef CSE_MODEL_BINDING_HPP
#define CSE_MODEL_BINDING_HPP

#ifndef MODEL
#  error "MODEL is not defined: build with the cse Makefile (it passes -DMODEL=<name>)."
#endif

#define CSE_CAT2(a, b) a##b
#define CSE_CAT(a, b)  CSE_CAT2(a, b)
#define CSE_STR2(x)    #x
#define CSE_STR(x)     CSE_STR2(x)

#define MODEL_HEADER   CSE_STR(MODEL.h)
#define MODEL_NAME     CSE_STR(MODEL)
#define MODEL_FN(fn)   CSE_CAT(MODEL, CSE_CAT(_, fn))
#define MODEL_RTM      CSE_CAT(MODEL, _M)
// The GRT global structs (state_hash.cpp hashes them):
#define MODEL_B        CSE_CAT(MODEL, _B)     // block outputs
#define MODEL_DW       CSE_CAT(MODEL, _DW)    // discrete states / work vectors
#define MODEL_X        CSE_CAT(MODEL, _X)     // continuous states

// The generated headers have no __cplusplus guards, so give them C linkage.
extern "C" {
#include MODEL_HEADER
}

#endif  // CSE_MODEL_BINDING_HPP
