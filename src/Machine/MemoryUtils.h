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
};
