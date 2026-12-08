#pragma once

#include <cstddef>

namespace Cangjie::CHIR {
class Block;
}

struct FunctionContext;

namespace ExceptionEmission {

void BindLandingPad(FunctionContext& context, const Cangjie::CHIR::Block& block);
void RecordCall(FunctionContext& context, size_t begin, const Cangjie::CHIR::Block* handler);
void Finalize(FunctionContext& context);

} // namespace ExceptionEmission
