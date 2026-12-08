#include "SafepointRecorder.h"

#include "Analysis/Liveness.h"
#include "Context/FunctionContext.h"
#include "Machine/MemoryUtils.h"
#include "JitAssert.h"
#include "Utils/TypeUtils.h"

#include <limits>

namespace {
using namespace JitMetadata;
constexpr size_t WORD_SIZE = sizeof(uint64_t);
constexpr auto MAX_OFFSET = static_cast<size_t>(std::numeric_limits<int32_t>::max());

Safepoint MakeSafepoint(const FunctionContext& context) {
    const auto& codegen = context.codegen;
    const auto entry = codegen.code.labelOffset(context.labels.entry);
    const auto resume = codegen.assembler.offset();
    return Safepoint{
        .resumePC = static_cast<PcOffset>(resume - entry), 
        .heap = {},
        .stackPointers {},
        .sourceLine = {}
    };
}

FrameLocation RootLocation(const Location& location, size_t size = WORD_SIZE, size_t leaf = 0) {
    if (const auto* reg = location.AsGpRegister()) {
        return reg->type;
    }
    if (const auto* incoming = location.AsIncomingStack()) {
        return FrameSlot{static_cast<int32_t>((2 + incoming->index) * WORD_SIZE)};
    }
    return FrameSlot{MemoryUtils::FrameDisplacement(location, size, leaf)};
}

bool IsIndirectAggregate(const CHIR::Type& type) {
    return type.IsStruct() || type.IsTuple() || type.IsVArray();
}

void AddStackPointer(Safepoint& point, const Location& location, bool stackGrowth) {
    if (stackGrowth) {
        point.stackPointers.push_back(RootLocation(location));
    }
}

void RecordParameter(FunctionContext& context, Safepoint& point, LowValID id, const LoweredParam& param, bool stackGrowth) {
    const auto& location = context.placement.GetLocation(id);
    if (param.kind == LoweredParamKind::INDIRECT_RETURN) {
        AddStackPointer(point, location, stackGrowth);
        return;
    }
    if (param.kind != LoweredParamKind::ORIGINAL) {
        return;
    }
    const auto& type = *param.type;
    if (type.IsRef() && (TypeUtils::StripRef(&type)->IsStruct() || TypeUtils::StripRef(&type)->IsTuple())) {
        const auto* baseParam = context.numeration->GetValue(id + 1).param;
        const auto base = RootLocation(context.placement.GetLocation(id + 1));
        point.heap.roots.push_back(base);
        point.heap.derived.push_back({base, RootLocation(location)});
        return;
    }
    if (IsIndirectAggregate(type)) {
        AddStackPointer(point, location, stackGrowth);
        return;
    }
    const auto& layout = context.global->types.Get(&type);
    JIT_ASSERT(layout.size.has_value());
    if (!layout.referenceOffsets.empty()) {
        point.heap.roots.push_back(RootLocation(location));
    } else if (type.IsRef()) {
        AddStackPointer(point, location, stackGrowth);
    }
}

void RecordLocal(FunctionContext& context, Safepoint& point, LowValID id, const CHIR::Type& type) {
    const auto& layout = context.global->types.Get(&type);
    const auto& location = context.placement.GetLocation(id);
    for (auto leaf : layout.referenceOffsets) {
        point.heap.roots.push_back(RootLocation(location, *layout.size, leaf));
    }
}

void Append(FunctionContext& context, Safepoint point) {
    auto& points = context.metadata.stackMap.safepoints;
    points.push_back(std::move(point));
}
} // namespace

void SafepointRecorder::Record(
    FunctionContext* context,
    CHIR::Expression* expression,
    std::optional<LowValID> indirect_result
) {
    auto point = MakeSafepoint(*context);
    const auto stackGrowth = context->global->runtime.IsStackGrowthEnabled();
    if (indirect_result) {
        RecordLocal(*context, point, *indirect_result, *expression->GetResult()->GetType());
    }
    for (auto id = context->numeration->GetLocalOffset(); id < context->numeration->GetValueCount(); ++id) {
        const auto& value = context->numeration->GetValue(id);
        if (value.kind == LoweredValueKind::FRAME_STORAGE) {
            RecordLocal(*context, point, id, *value.storage_type);
        }
    }
    for (auto id : context->liveness->GetLiveBefore(expression).GetValues()) {
        const auto& value = context->numeration->GetValue(id);
        if (value.kind == LoweredValueKind::PARAM) {
            RecordParameter(*context, point, id, *value.param, stackGrowth);
        } else if (value.kind == LoweredValueKind::LOCAL) {
            const auto* local = static_cast<const CHIR::LocalVar*>(value.value);
            const auto* expr = local->GetExpr();
            if (expr->GetExprKind() == CHIR::ExprKind::GET_EXCEPTION) {
                continue; // Runtime-owned ExceptionWrapper, not a managed object.
            }
            if (expr->GetExprKind() == CHIR::ExprKind::ALLOCATE &&
                !static_cast<const CHIR::Allocate*>(expr)->GetType()->IsClass()) {
                AddStackPointer(point, context->placement.GetLocation(id), stackGrowth);
            } else {
                RecordLocal(*context, point, id, *value.value->GetType());
            }
        }
    }
    Append(*context, std::move(point));
}

void SafepointRecorder::RecordEntryStackGrow(FunctionContext* context) {
    auto point = MakeSafepoint(*context);
    const auto stack_growth = context->global->runtime.IsStackGrowthEnabled();

    const auto& placement = context->argumentLocations;
    const auto& params = context->signature.params;
    for (size_t i = 0; i < params.size(); ++i) {
        const auto& param = params[i];
        const bool isBasePointer = param.kind == LoweredParamKind::BASE_POINTER;
        const bool isIndirectReturn = param.kind == LoweredParamKind::INDIRECT_RETURN;
        const bool isOriginal = param.kind == LoweredParamKind::ORIGINAL;
        if (isOriginal && (param.type->IsClass() || param.type->IsRef()) &&
            !context->global->types.Get(param.type).referenceOffsets.empty()) {
            point.heap.roots.push_back(RootLocation(placement.GetLocation(i)));
            continue;
        }
        const bool isReferenceOrAggregate = isOriginal && (param.type->IsRef() || IsIndirectAggregate(*param.type));
        const bool isOpaquePointer = isOriginal &&
            !isReferenceOrAggregate &&
            param.abiType.kind == LoweredParamTypeKind::POINTER &&
            !context->global->types.Get(param.type).size;
        if (stack_growth && (isBasePointer || isIndirectReturn || isReferenceOrAggregate || isOpaquePointer)) {
            point.stackPointers.push_back(RootLocation(placement.GetLocation(i)));
        }
    }
    Append(*context, std::move(point));
}
