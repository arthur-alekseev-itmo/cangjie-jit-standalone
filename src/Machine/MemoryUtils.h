#pragma once

#include "Context/FunctionContext.h"
#include "Location.h"
#include <optional>
#include <vector>

struct MemoryAccess {
    SizedMemoryAddress memory;
    bool isManaged;
};

class MemoryUtils final {
public:
    static void Move(
        FunctionContext* context,
        const Location& from,
        const Location& to,
        OperandWidth width,
        GPRegisterType workbench
    );

    static void MoveFrameAddress(
        FunctionContext* context,
        const Location& from,
        const Location& to,
        size_t size,
        GPRegisterType workbench
    );

    static void MoveImmediate(
        FunctionContext* context,
        uint64_t bits,
        const Location& to,
        OperandWidth width,
        GPRegisterType workbench
    );

    static void Load(
        FunctionContext* context,
        const MemoryAddress& from,
        const Location& to,
        OperandWidth width,
        GPRegisterType address_register
    );

    static void Store(
        FunctionContext* context,
        const Location& from,
        const MemoryAddress& to,
        OperandWidth width,
        GPRegisterType address_register,
        GPRegisterType workbench
    );

    static std::optional<MemoryAccess> ResolveAccess(FunctionContext* context, const CHIR::Value& address);

    static std::optional<MemoryAccess> ResolveFieldAccess(
        FunctionContext* context,
        const CHIR::Value& base,
        const std::vector<uint64_t>& path
    );

    static int32_t FrameDisplacement(const Location& location, size_t size, size_t offset = 0);

    static Location FrameField(const Location& frame, size_t frameSize, size_t fieldOffset, size_t fieldSize);

    static void CopyFromAddress(FunctionContext* context, const Location& address, const Location& to, size_t size);

    static void CopyToAddress(
        FunctionContext* context,
        const Location& from,
        const Location& to,
        size_t size,
        bool from_indirect
    );

    static void CopyStructField(
        FunctionContext* context,
        const Location& from,
        size_t object_size,
        size_t field_offset,
        const Location& to,
        size_t field_size,
        bool from_indirect
    );
};
