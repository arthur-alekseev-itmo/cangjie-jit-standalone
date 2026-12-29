#include "LoweredInstruction.h"

#include "JitAssert.h"
#include "Machine/CpuFeatures.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "cangjie/CHIR/Utils/CHIRCasting.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace {
using namespace Cangjie;

const std::vector<GPRegisterType> CLOBBERED_REGS = {
    GPRegisterType::RAX, GPRegisterType::RCX, GPRegisterType::RDX, GPRegisterType::RSI,
    GPRegisterType::RDI, GPRegisterType::R8, GPRegisterType::R9, GPRegisterType::R10, GPRegisterType::R11
};
constexpr size_t CALL_CLOBBERED_SIMD_COUNT = 16;

Location GpClobber(GPRegisterType reg) {
    return Location::GpRegister(static_cast<size_t>(reg), reg, OperandWidth::QWORD);
}

std::vector<Location> CallClobbers();

std::vector<Location> FloatBinopClobbers(const CHIR::BinaryExpressionBase& binop) {
    const bool half = binop.GetLHSOperand()->GetType()->GetTypeKind() == CHIR::Type::TYPE_FLOAT16;
    if (binop.GetOpKind() == CHIR::BinaryExprKind::EXP || (half && !HasF16C())) {
        return CallClobbers();
    }
    const auto left = Location::SimdRegister(0, OperandWidth::QWORD);
    const auto right = Location::SimdRegister(1, OperandWidth::QWORD);
    if (binop.IsComparisonOperator()) {
        return {left, right, GpClobber(GPRegisterType::R10), GpClobber(GPRegisterType::R11)};
    }
    if (half) {
        return {left, right, GpClobber(GPRegisterType::R11)};
    }
    return {left, right};
}

std::vector<Location> BinopClobbers(const CHIR::Expression& instruction) {
    const auto& binop = static_cast<const CHIR::BinaryExpressionBase&>(instruction);
    if (TypeUtils::IsFloatingRepresentation(binop.GetLHSOperand()->GetType())) {
        return FloatBinopClobbers(binop);
    }
    using Kind = CHIR::BinaryExprKind;
    switch (binop.GetOpKind()) {
        case Kind::EXP:
            return {GpClobber(GPRegisterType::RAX), GpClobber(GPRegisterType::RDX),
                GpClobber(GPRegisterType::R10), GpClobber(GPRegisterType::R11)};
        case Kind::DIV:
        case Kind::MOD:
            return {GpClobber(GPRegisterType::RAX), GpClobber(GPRegisterType::RDX), GpClobber(GPRegisterType::R11)};
        case Kind::LSHIFT:
        case Kind::RSHIFT:
            return {GpClobber(GPRegisterType::R10), GpClobber(GPRegisterType::RCX)};
        default:
            return {GpClobber(GPRegisterType::R10), GpClobber(GPRegisterType::R11)};
    }
}

bool IsClassAllocation(const CHIR::Expression& instruction) {
    return static_cast<const CHIR::AllocateBase&>(instruction).GetType()->IsClass();
}

std::vector<Location> CallClobbers() {
    std::vector<Location> clobbers;
    clobbers.reserve(CLOBBERED_REGS.size() + CALL_CLOBBERED_SIMD_COUNT);
    for (auto reg : CLOBBERED_REGS) {
        clobbers.push_back(GpClobber(reg));
    }
    for (size_t reg = 0; reg < CALL_CLOBBERED_SIMD_COUNT; ++reg) {
        clobbers.push_back(Location::SimdRegister(reg, OperandWidth::QWORD));
    }
    return clobbers;
}

bool IsManagedFieldType(const CHIR::Type* type) {
    return TypeUtils::AsClassType(type) || TypeUtils::ClassOptionPayload(type);
}

bool IsManagedFieldAddress(const CHIR::Value& address) {
    return GetRematerializedFieldAddress(address) && IsManagedFieldType(TypeUtils::StripRef(address.GetType()));
}

std::vector<Location> MemoryClobbers(bool managedField) {
    if (managedField) {
        return CallClobbers();
    }
    return {GpClobber(GPRegisterType::R11), GpClobber(GPRegisterType::R10)};
}

std::vector<Location> StoreClobbers(const CHIR::Store& store) {
    auto clobbers = MemoryClobbers(IsManagedFieldAddress(*store.GetLocation()));
    if (store.GetValue()->IsParameter() && store.GetValue()->GetType()->IsStruct()) {
        clobbers.push_back(GpClobber(GPRegisterType::RAX));
    }
    return clobbers;
}

std::vector<Location> FieldClobbers(const CHIR::Value& base) {
    return base.IsParameter() ? MemoryClobbers(false) : std::vector<Location>{GpClobber(GPRegisterType::R10)};
}

std::vector<Location> GetInstructionClobbers(const CHIR::Expression& instruction) {
    switch (instruction.GetExprKind()) {
#define INSTRUCTION_DEPS(kind, ...) case CHIR::ExprKind::kind: return __VA_ARGS__;
#include "InstructionDeps.inc"
#undef INSTRUCTION_DEPS
        default:
            return {};
    }
}

class BodyLowering {
public:
    explicit BodyLowering(TypeRegistry& types) : types(types) {}
    LoweredFunctionBody Run(const CHIR::Function& function, const LoweredSignature& signature);

private:
    LowValID Number(const CHIR::Value* value);
    void CollectBlocks(const CHIR::BlockGroup& body, const CHIR::Value* return_buffer);
    LoweredBlockID Entry(const CHIR::BlockGroup* group) const;
    void Connect(LoweredBlockID from, LoweredBlockID to);
    void ConnectSuccessors();
    void AddUse(LoweredInstruction& instruction, const CHIR::Value* value);
    void LowerInstructionInputs(LoweredInstruction& instruction, const CHIR::Value* return_value);

    TypeRegistry& types;
    LoweredFunctionBody lowered{};
    std::unordered_map<const CHIR::Value*, LowValID> value_ids;
    std::unordered_map<const CHIR::Block*, LoweredBlockID> entries;
};

LowValID BodyLowering::Number(const CHIR::Value* value) {
    const auto id = lowered.values.size();
    JIT_CHECKED(value_ids.emplace(value, id).second);
    lowered.values.push_back({value, nullptr});
    return id;
}

void BodyLowering::CollectBlocks(const CHIR::BlockGroup& body, const CHIR::Value* return_buffer) {
    auto pending = body.GetBlocks();
    for (size_t i = 0; i < pending.size(); ++i) {
        auto* block = pending[i];
        if (block->GetFuncOrLambdaBody() != &body || entries.count(block)) {
            continue;
        }
        entries.emplace(block, lowered.blocks.size());
        lowered.blocks.emplace_back();
        if (block->IsLandingPadBlock()) {
            lowered.blocks.back().landingPad = block;
        }
        const auto expressions = block->GetExpressions();
        for (auto* expression : expressions) {
            JIT_ASSERT(!Is<CHIR::ForIn>(expression));
            if (expression->GetExprKind() == CHIR::ExprKind::GET_ELEMENT_REF) {
                continue;
            }
            LoweredInstruction instruction{{}, {}, expression, GetInstructionClobbers(*expression)};
            if (expression->GetExprKind() == CHIR::ExprKind::ALLOCATE) {
                const auto* type = static_cast<CHIR::Allocate*>(expression)->GetType();
                if (!type->IsClass() && expression->GetResult() != return_buffer) {
                    instruction.defs.push_back(lowered.values.size());
                    lowered.values.push_back({nullptr, type});
                }
            }
            if (auto* result = expression->GetResult()) {
                instruction.defs.push_back(Number(result));
            }
            lowered.blocks.back().instructions.push_back(std::move(instruction));
            if (!Is<CHIR::Lambda>(expression)) {
                for (auto* group : expression->GetBlockGroups()) {
                    const auto nested = group->GetBlocks();
                    pending.insert(pending.end(), nested.begin(), nested.end());
                }
            }
        }
    }
    lowered.entrypoint = Entry(&body);
}

LoweredBlockID BodyLowering::Entry(const CHIR::BlockGroup* group) const {
    return entries.at(group->GetEntryBlock());
}

void BodyLowering::Connect(LoweredBlockID from, LoweredBlockID to) {
    auto& successors = lowered.blocks[from].successors;
    if (std::find(successors.begin(), successors.end(), to) == successors.end()) {
        successors.push_back(to);
        lowered.blocks[to].predecessors.push_back(from);
    }
}

void BodyLowering::ConnectSuccessors() {
    for (LoweredBlockID id = 0; id < lowered.blocks.size(); ++id) {
        auto& block = lowered.blocks[id];
        if (block.instructions.empty()) {
            continue;
        }
        auto* last = block.instructions.back().instruction;
        if (auto* exclave = DynamicCast<CHIR::Exclave*>(last)) {
            Connect(id, Entry(exclave->GetBody()));
            continue;
        }
        for (auto* successor : last->GetSuccessors()) {
            Connect(id, entries.at(successor));
        }
    }
}

bool UsesAsMemoryAddress(const CHIR::Expression& expression, const CHIR::Value* value) {
    switch (expression.GetExprKind()) {
        case CHIR::ExprKind::LOAD:
            return static_cast<const CHIR::Load&>(expression).GetLocation() == value;
        case CHIR::ExprKind::STORE:
            return static_cast<const CHIR::Store&>(expression).GetLocation() == value;
        default:
            return false;
    }
}

// For rematerialized field addresses, keep the owning object live until the memory
// access instead of keeping a derived heap pointer live across safepoints.
void BodyLowering::AddUse(LoweredInstruction& instruction, const CHIR::Value* value) {
    if (!value) {
        return;
    }
    if (const auto* field = GetRematerializedFieldAddress(*value)) {
        const auto* type = TypeUtils::StripRef(value->GetType());
        const bool supported = type->IsPrimitive() || IsManagedFieldType(type);
        if (!supported || !UsesAsMemoryAddress(*instruction.instruction, value)) {
            JIT_FAIL("unsupported load or store through a field reference");
        }
        value = field->GetBase();
    }
    if (auto it = value_ids.find(value); it != value_ids.end()) {
        instruction.uses.push_back(it->second);
    }
}

void BodyLowering::LowerInstructionInputs(
    LoweredInstruction& instruction, const CHIR::Value* return_value) {
    auto* expression = instruction.instruction;
    const auto kind = expression->GetExprKind();
    if (kind == CHIR::ExprKind::APPLY || kind == CHIR::ExprKind::TRY_APPLY) {
        const auto& call = static_cast<const CHIR::ApplyBase&>(*expression);
        instruction.directCall = std::make_unique<LoweredCall>(CallLowering::Lower(types, call));
    }
    for (size_t i = 0; i < expression->GetNumOfNonSuccessorOperands(); ++i) {
        AddUse(instruction, expression->GetOperand(i));
    }
    if (auto* lambda = DynamicCast<CHIR::Lambda*>(expression)) {
        for (auto* captured : lambda->GetCapturedVariables()) {
            AddUse(instruction, captured);
        }
    }
    if (kind == CHIR::ExprKind::EXIT) {
        AddUse(instruction, return_value);
    }
}

LoweredFunctionBody BodyLowering::Run(const CHIR::Function& function, const LoweredSignature& signature) {
    for (auto* param : function.GetParams()) {
        Number(param);
    }
    CollectBlocks(*function.GetBody(), signature.indirectReturn ? function.GetReturnValue() : nullptr);
    ConnectSuccessors();
    const auto* return_value = function.GetReturnValue();
    for (auto& block : lowered.blocks) {
        for (auto& instruction : block.instructions) {
            LowerInstructionInputs(instruction, return_value);
        }
    }
    return std::move(lowered);
}
} // namespace

bool IsFullCallClobberSet(const std::vector<Location>& clobbers) {
    if (clobbers.size() != CLOBBERED_REGS.size() + CALL_CLOBBERED_SIMD_COUNT) {
        return false;
    }
    uint32_t gp_mask = 0;
    uint32_t simd_mask = 0;
    for (const auto& location : clobbers) {
        if (const auto* gp = location.AsGpRegister(); gp && gp->width == OperandWidth::QWORD &&
            gp->type < GPRegisterType::COUNT) {
            gp_mask |= uint32_t{1} << static_cast<unsigned>(gp->type);
        } else if (const auto* simd = location.AsSimdRegister(); simd && simd->width == OperandWidth::QWORD &&
            simd->index < CALL_CLOBBERED_SIMD_COUNT) {
            simd_mask |= uint32_t{1} << simd->index;
        } else {
            return false;
        }
    }
    uint32_t expected_gp_mask = 0;
    for (auto reg : CLOBBERED_REGS) {
        expected_gp_mask |= uint32_t{1} << static_cast<unsigned>(reg);
    }
    return gp_mask == expected_gp_mask && simd_mask == (uint32_t{1} << CALL_CLOBBERED_SIMD_COUNT) - 1;
}

LoweredFunctionBody LowerBody(const CHIR::Function& function, const LoweredSignature& signature, TypeRegistry& types) {
    return BodyLowering(types).Run(function, signature);
}

const Cangjie::CHIR::GetElementRef* GetRematerializedFieldAddress(const Cangjie::CHIR::Value& value) {
    namespace CHIR = Cangjie::CHIR;
    if (!value.IsLocalVar()) {
        return nullptr;
    }
    const auto* expression = static_cast<const CHIR::LocalVar&>(value).GetExpr();
    return expression->GetExprKind() == CHIR::ExprKind::GET_ELEMENT_REF
        ? static_cast<const CHIR::GetElementRef*>(expression) : nullptr;
}
