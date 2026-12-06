#pragma once

#include "Types.h"

#include <optional>

namespace Cangjie::CHIR {
class Expression;
}

struct FunctionContext;

class SafepointRecorder final {
public:
    /// Call immediately after emission. An indirect result may already contain roots.
    static void Record(
        FunctionContext* context,
        Cangjie::CHIR::Expression* expression,
        std::optional<LowValID> indirect_result = std::nullopt
    );

    /// The prologue growth call happens before parameters are stored in the frame.
    static void RecordEntryStackGrow(FunctionContext* context);
};
