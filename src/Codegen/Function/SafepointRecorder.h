#pragma once

namespace Cangjie::CHIR {
class Expression;
}

struct FunctionContext;

class SafepointRecorder final {
public:
    /// Call immediately after emitting the call, before writing its result.
    static void Record(FunctionContext* context, Cangjie::CHIR::Expression* expression);

    /// The prologue growth call happens before parameters are stored in the frame.
    static void RecordEntryStackGrow(FunctionContext* context);
};
