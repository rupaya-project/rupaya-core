# The RandomX arm64 JIT copies the code between randomx_program_aarch64 and
# randomx_calc_dataset_item_aarch64_end into a buffer and runs it there, so no branch in it may go
# through the PLT: copied, a PLT branch lands outside the buffer (the in-app crash of 2026-12-16).
# Run: cmake -DOBJDUMP=<llvm-objdump> -DNM=<llvm-nm> -DLIB=<librupx.so> -P check_jit_template.cmake
execute_process(COMMAND ${NM} ${LIB} OUTPUT_VARIABLE syms RESULT_VARIABLE r)
if(r)
  message(FATAL_ERROR "nm failed on ${LIB}")
endif()
string(REGEX MATCH "([0-9a-f]+) [Tt] randomx_program_aarch64\n" m1 "${syms}")
set(start ${CMAKE_MATCH_1})
string(REGEX MATCH "([0-9a-f]+) [Tt] randomx_calc_dataset_item_aarch64_end\n" m2 "${syms}")
set(stop ${CMAKE_MATCH_1})
if(NOT start OR NOT stop)
  message(FATAL_ERROR "no RandomX arm64 template symbols in ${LIB} (stripped?)")
endif()
execute_process(COMMAND ${OBJDUMP} -d --no-show-raw-insn --start-address=0x${start} --stop-address=0x${stop} ${LIB}
                OUTPUT_VARIABLE dis RESULT_VARIABLE r)
if(r)
  message(FATAL_ERROR "objdump failed on ${LIB}")
endif()
string(REGEX MATCHALL "[^\n]*@plt>[^\n]*" bad "${dis}")
if(bad)
  message(FATAL_ERROR "RandomX JIT template branches through the PLT, the JIT would jump out of its buffer:\n${bad}")
endif()
message(STATUS "RandomX JIT template: no PLT branches (0x${start}-0x${stop})")
