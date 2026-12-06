#pragma once

#include "Context/FunctionContext.h"
#include "Location.h"

class MemoryUtils final {
public:
    static void Move(
        FunctionContext* context,
        const Location& from,
        const Location& to,
        OperandWidth width,
        GPRegisterType workbench
    );
    static void MoveImmediate(FunctionContext* context, uint64_t bits, const Location& to,
        OperandWidth width, GPRegisterType workbench);

    static void Load(FunctionContext* context, const Location& address, const Location& to,
        OperandWidth width, GPRegisterType address_register);
    static void Store(FunctionContext* context, const Location& from, const Location& address,
        OperandWidth width, GPRegisterType address_register, GPRegisterType workbench);
    static std::optional<OperandWidth> GetScalarMemoryWidth(FunctionContext* context, const CHIR::Value& address);

    static int32_t FrameDisplacement(const Location& location, size_t size, size_t offset = 0);
    static void CopyFromAddress(FunctionContext* context, const Location& address, const Location& to, size_t size);
    static void CopyToAddress(FunctionContext* context, const Location& from, const Location& address, size_t size);
    static void CopyFrameField(
        FunctionContext* context,
        const Location& from,
        size_t object_size,
        size_t field_offset,
        const Location& to,
        size_t field_size
    );
};
