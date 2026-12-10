#include "LoweredInstruction.h"

#include "JitAssert.h"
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

std::vector<Location> BinopClobbers(const CHIR::Expression& instruction) {
    const auto& binop = static_cast<const CHIR::BinaryExpressionBase&>(instruction);
    if (binop.GetOpKind() == CHIR::BinaryExprKind::EXP) {
        if (TypeUtils::IsFloating(binop.GetLHSOperand()->GetType())) {
            return CallClobbers();
        }
        return {GpClobber(GPRegisterType::RAX), GpClobber(GPRegisterType::RDX),
            GpClobber(GPRegisterType::R10), GpClobber(GPRegisterType::R11)};
    }
    if (!TypeUtils::IsFloating(binop.GetLHSOperand()->GetType())) {
        using Kind = CHIR::BinaryExprKind;
        switch (binop.GetOpKind()) {
            case Kind::DIV:
            case Kind::MOD:
                return {GpClobber(GPRegisterType::RAX), GpClobber(GPRegisterType::RDX), GpClobber(GPRegisterType::R11)};
            case Kind::LSHIFT:
            case Kind::RSHIFT:
                return {GpClobber(GPRegisterType::R10), GpClobber(GPRegisterType::RCX)};
            default:
                break;
        }
        return {GpClobber(GPRegisterType::R10), GpClobber(GPRegisterType::R11)};
    }
    const auto left = Location::SimdRegister(0, OperandWidth::QWORD);
    const auto right = Location::SimdRegister(1, OperandWidth::QWORD);
    if (binop.IsComparisonOperator()) {
        return {left, right, GpClobber(GPRegisterType::R10), GpClobber(GPRegisterType::R11)};
    }
    return {left, right};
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

bool IsManagedFieldAddress(const CHIR::Value& address) {
    return GetRematerializedFieldAddress(address) && TypeUtils::AsClassType(TypeUtils::StripRef(address.GetType()));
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

struct GroupExit {
    std::vector<LoweredBlockID> successors;
    CHIR::Value* condition = nullptr;
};

class BodyLowering {
public:
    LoweredFunctionBody Run(const CHIR::Function& function, bool indirect_return);

private:
    LowValID Number(const CHIR::Value* value);
    void CollectBlocks(const CHIR::BlockGroup& body, const CHIR::Value* return_buffer);
    LoweredBlockID Entry(const CHIR::BlockGroup* group) const;
    void Connect(LoweredBlockID from, LoweredBlockID to);
    void ConnectLoop(LoweredBlockID id, CHIR::ForIn& loop);
    void ConnectSuccessors();
    void AddUse(LoweredInstruction& instruction, const CHIR::Value* value);
    void LowerInstructionInputs(LoweredBlockID id, LoweredInstruction& instruction, const CHIR::Value* return_value);

    LoweredFunctionBody lowered{};
    std::unordered_map<const CHIR::Value*, LowValID> value_ids;
    std::unordered_map<const CHIR::Block*, LoweredBlockID> entries;
    std::vector<const CHIR::Block*> source_blocks;
    std::unordered_map<const CHIR::BlockGroup*, GroupExit> group_exits;
};

LowValID BodyLowering::Number(const CHIR::Value* value) {
    const auto id = lowered.values.size();
    JIT_CHECKED(value_ids.emplace(value, id).second);
    lowered.values.push_back({value, nullptr});
    return id;
}

void BodyLowering::CollectBlocks(const CHIR::BlockGroup& body, const CHIR::Value* return_buffer) {
    // Split around structured loops so their continuation has its own block.
    auto pending = body.GetBlocks();
    for (size_t i = 0; i < pending.size(); ++i) {
        auto* block = pending[i];
        if (block->GetFuncOrLambdaBody() != &body || entries.count(block)) {
            continue;
        }
        entries.emplace(block, lowered.blocks.size());
        source_blocks.push_back(block);
        lowered.blocks.emplace_back();
        if (block->IsLandingPadBlock()) {
            lowered.blocks.back().landingPad = block;
        }
        const auto expressions = block->GetExpressions();
        for (size_t j = 0; j < expressions.size(); ++j) {
            auto* expression = expressions[j];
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
            if (Is<CHIR::ForIn>(expression)) {
                JIT_CHECKED(j + 1 < expressions.size());
                source_blocks.push_back(block);
                lowered.blocks.emplace_back();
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

void BodyLowering::ConnectLoop(LoweredBlockID id, CHIR::ForIn& loop) {
    const auto body_entry = Entry(loop.GetBody());
    const auto latch_entry = Entry(loop.GetLatch());
    const auto cond_entry = Entry(loop.GetCond());
    const auto continuation = id + 1;
    Connect(id, Entry(*loop.GetExecutionOrder().begin()));
    if (Is<CHIR::ForInClosedRange>(&loop)) {
        group_exits.emplace(loop.GetBody(), GroupExit{{cond_entry}});
        group_exits.emplace(loop.GetCond(), GroupExit{{latch_entry, continuation}, loop.GetLoopCondVar()});
        group_exits.emplace(loop.GetLatch(), GroupExit{{body_entry}});
    } else if (Is<CHIR::ForInRange>(&loop)) {
        group_exits.emplace(loop.GetCond(), GroupExit{{body_entry, continuation}, loop.GetLoopCondVar()});
        group_exits.emplace(loop.GetBody(), GroupExit{{latch_entry}});
        group_exits.emplace(loop.GetLatch(), GroupExit{{cond_entry}});
    } else {
        group_exits.emplace(loop.GetLatch(), GroupExit{{cond_entry}});
        group_exits.emplace(loop.GetCond(), GroupExit{{body_entry}});
        group_exits.emplace(loop.GetBody(), GroupExit{{latch_entry, continuation}, loop.GetLoopCondVar()});
    }
}

void BodyLowering::ConnectSuccessors() {
    for (LoweredBlockID id = 0; id < lowered.blocks.size(); ++id) {
        auto& block = lowered.blocks[id];
        if (block.instructions.empty()) {
            continue;
        }
        auto* last = block.instructions.back().instruction;
        if (auto* loop = DynamicCast<CHIR::ForIn*>(last)) {
            ConnectLoop(id, *loop);
            continue;
        }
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
        const bool scalar = type->IsPrimitive() || TypeUtils::AsClassType(type);
        if (!scalar || !UsesAsMemoryAddress(*instruction.instruction, value)) {
            JIT_FAIL("field reference requires a primitive or class load or store");
        }
        value = field->GetBase();
    }
    if (auto it = value_ids.find(value); it != value_ids.end()) {
        instruction.uses.push_back(it->second);
    }
}

void BodyLowering::LowerInstructionInputs(
    LoweredBlockID id, LoweredInstruction& instruction, const CHIR::Value* return_value) {
    auto* expression = instruction.instruction;
    for (size_t i = 0; i < expression->GetNumOfNonSuccessorOperands(); ++i) {
        AddUse(instruction, expression->GetOperand(i));
    }
    if (auto* lambda = DynamicCast<CHIR::Lambda*>(expression)) {
        for (auto* captured : lambda->GetCapturedVariables()) {
            AddUse(instruction, captured);
        }
    }
    if (expression->GetExprKind() == CHIR::ExprKind::EXIT) {
        const auto* group = source_blocks[id]->GetParentBlockGroup();
        if (auto it = group_exits.find(group); it != group_exits.end()) {
            for (auto successor : it->second.successors) {
                Connect(id, successor);
            }
            AddUse(instruction, it->second.condition);
        } else {
            AddUse(instruction, return_value);
        }
    }
}

LoweredFunctionBody BodyLowering::Run(const CHIR::Function& function, bool indirect_return) {
    for (auto* param : function.GetParams()) {
        Number(param);
    }
    CollectBlocks(*function.GetBody(), indirect_return ? function.GetReturnValue() : nullptr);
    ConnectSuccessors();
    const auto* return_value = function.GetReturnValue();
    for (LoweredBlockID id = 0; id < lowered.blocks.size(); ++id) {
        for (auto& instruction : lowered.blocks[id].instructions) {
            LowerInstructionInputs(id, instruction, return_value);
        }
    }
    return lowered;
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

LoweredFunctionBody LowerBody(const CHIR::Function* function, bool indirect_return) {
    return BodyLowering().Run(*function, indirect_return);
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
