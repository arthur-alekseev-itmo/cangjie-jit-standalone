cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED CMAKE_CXX_COMPILER)
    set(CMAKE_CXX_COMPILER clang++)
endif()
project(cangjie_jit_standalone LANGUAGES CXX)
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Clang is required; configure a new build directory with clang++")
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(FetchContent)
FetchContent_Declare(asmjit
    GIT_REPOSITORY https://github.com/asmjit/asmjit.git
    GIT_TAG d6c5be2212b9a50ba56ec6d1e9b68693c62136c1
)
FetchContent_MakeAvailable(asmjit)


# Upstream cannot be included as a subdirectory because it uses CMAKE_SOURCE_DIR
# as its own root. Use the installed frontend and LSP libraries and their SDK
# headers together, since Cangjie's C++ interfaces are not ABI-stable.
set(CANGJIE_SDK_ROOT "$ENV{CANGJIE_HOME}" CACHE PATH
    "Cangjie SDK containing compiler libraries and their matching headers")
if(NOT CANGJIE_SDK_ROOT)
    message(FATAL_ERROR "Set CANGJIE_SDK_ROOT (or CANGJIE_HOME) to a Cangjie SDK")
endif()

if(NOT EXISTS "${CANGJIE_SDK_ROOT}/include/cangjie/Driver/Driver.h")
    message(FATAL_ERROR "CANGJIE_SDK_ROOT must contain compiler headers in include/cangjie")
endif()

# Re-resolve these when the SDK root changes in an existing build directory.
unset(CANGJIE_FRONTEND_LIBRARY CACHE)
unset(CANGJIE_LSP_LIBRARY CACHE)
unset(CANGJIE_LLVM_LIBRARY CACHE)
find_library(CANGJIE_FRONTEND_LIBRARY NAMES cangjie-frontend
    PATHS "${CANGJIE_SDK_ROOT}/tools/lib" NO_DEFAULT_PATH)
find_library(CANGJIE_LSP_LIBRARY NAMES cangjie-lsp
    PATHS "${CANGJIE_SDK_ROOT}/tools/lib" NO_DEFAULT_PATH)
find_library(CANGJIE_LLVM_LIBRARY NAMES LLVM-15 LLVM
    PATHS "${CANGJIE_SDK_ROOT}/third_party/llvm/lib" NO_DEFAULT_PATH)
if(NOT CANGJIE_FRONTEND_LIBRARY OR NOT CANGJIE_LSP_LIBRARY OR NOT CANGJIE_LLVM_LIBRARY)
    message(FATAL_ERROR "CANGJIE_SDK_ROOT must contain the compiler frontend, LSP and patched LLVM libraries")
endif()

add_library(CompilerFrontend
    src/Analysis/InterferenceGraph.cpp
    src/Analysis/Liveness.cpp
    src/Analysis/LivenessAnalysis.cpp
    src/Analysis/StackRegAlloc.cpp
    src/Analysis/ValueNumeration.cpp
    src/Machine/ArgPlacement.cpp
    src/Machine/CallingConvention.cpp
    src/Machine/MemoryUtils.cpp
    src/Machine/ValuePlacement.cpp
    src/Context/TypeRegistry/TypeRegistry.cpp
    src/Utils/BitSet.cpp
    src/Utils/TypeUtils.cpp
    src/FrontendBindings/CompilerFrontend.cpp
    src/Config/JitConfig.cpp
    src/Diagnostics/StreamLogger.cpp
    src/Codegen/Runner.cpp
    src/Codegen/RuntimeCalls.cpp
    src/Codegen/Expression/Call/CallEmission.cpp
    src/Codegen/Expression/Memory/CompileAllocate.cpp
    src/Codegen/Expression/Call/CompileApply.cpp
    src/Codegen/Expression/Math/CompileBinop.cpp
    src/Codegen/Expression/Control/CompileBranch.cpp
    src/Codegen/Expression/Class/CompileClassStaticCast.cpp
    src/Codegen/Expression/Memory/CompileConstant.cpp
    src/Codegen/Expression/Control/CompileDebug.cpp
    src/Codegen/Expression/Exception/CompileException.cpp
    src/Codegen/Expression/Control/CompileExit.cpp
    src/Codegen/Expression/Memory/CompileField.cpp
    src/Codegen/Expression/Control/CompileGoTo.cpp
    src/Codegen/Expression/Memory/CompileLoad.cpp
    src/Codegen/Expression/Class/CompileInstanceOf.cpp
    src/Codegen/Expression/Call/CompileIntrinsic.cpp
    src/Codegen/Expression/Call/CompileInvoke.cpp
    src/Codegen/Expression/Math/CompileNumericCast.cpp
    src/Codegen/Expression/Memory/CompileStore.cpp
    src/Codegen/Expression/Memory/CompileTuple.cpp
    src/Codegen/Expression/Math/CompileUnary.cpp
    src/Codegen/Function/CompileBlock.cpp
    src/Codegen/Function/CompileFunction.cpp
    src/Codegen/Function/CompileFunctionStub.cpp
    src/Codegen/Function/PublishFunction.cpp
    src/Codegen/Function/FunctionAbi.cpp
    src/Codegen/Function/SafepointRecorder.cpp
    src/Codegen/Metadata/FunctionEncoding.cpp
    src/Codegen/Metadata/ExceptionEmission.cpp
    src/Codegen/Metadata/ModuleEncoding.cpp
    src/Codegen/Metadata/ReflectionEncoding.cpp
    src/Codegen/Metadata/StackMapEncoding.cpp
    src/Codegen/Metadata/TypeEncoding.cpp
    src/Machine/Lowering/CallLowering.cpp
    src/Machine/Lowering/Lowering.cpp
    src/Machine/Lowering/LoweredInstruction.cpp
    src/Context/FunctionContext.cpp
    src/Runtime/CangjieRuntime.cpp
    src/Runtime/CangjieRuntimeBindings.cpp
    src/Runtime/NativePackageLoader.cpp
    src/Context/FunctionRegistry/FunctionEntry.cpp
    src/Context/FunctionRegistry/FunctionRegistry.cpp
)
target_compile_features(CompilerFrontend PUBLIC cxx_std_17)
target_compile_definitions(CompilerFrontend PUBLIC CANGJIE_CODEGEN_CJNATIVE_BACKEND)
target_include_directories(CompilerFrontend PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CANGJIE_SDK_ROOT}/include"
)
target_link_libraries(CompilerFrontend PUBLIC
    asmjit::asmjit "${CANGJIE_FRONTEND_LIBRARY}" "${CANGJIE_LSP_LIBRARY}" "${CANGJIE_LLVM_LIBRARY}" ${CMAKE_DL_LIBS}
)

add_executable(cangjie-jit src/main.cpp)
target_link_libraries(cangjie-jit PRIVATE CompilerFrontend)
# The SDK frontend's dependencies may lack their own relative RUNPATH.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(cangjie-jit PRIVATE "-Wl,--disable-new-dtags")
endif()
set_property(TARGET cangjie-jit APPEND PROPERTY BUILD_RPATH
    "${CANGJIE_SDK_ROOT}/tools/lib" "${CANGJIE_SDK_ROOT}/third_party/llvm/lib")
