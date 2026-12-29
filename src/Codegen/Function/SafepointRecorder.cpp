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

void AddStackPointer(const FunctionContext& context, Safepoint& point, const Location& location) {
    if (context.global->runtime.IsStackGrowthEnabled()) {
        point.stackPointers.push_back(RootLocation(location));
    }
}

void RecordParameterLocation(
    FunctionContext& context,
    Safepoint& point,
    const LoweredParam& param,
    const Location& location
) {
    if (param.kind == LoweredParamKind::INDIRECT_RETURN || param.kind == LoweredParamKind::BASE_POINTER) {
        AddStackPointer(context, point, location);
        return;
    }
    if (param.kind != LoweredParamKind::ORIGINAL || param.abiType.kind != LoweredParamTypeKind::POINTER) {
        return;
    }
    const auto& type = *param.type;
    if (IsIndirectAggregate(type)) {
        AddStackPointer(context, point, location);
        return;
    }
    const auto& layout = context.global->types.GetValueLayout(&type);
    if (!layout.referenceOffsets.empty()) {
        point.heap.roots.push_back(RootLocation(location));
    } else if (type.IsRef() || !layout.size) {
        AddStackPointer(context, point, location);
    }
}

void RecordParameter(FunctionContext& context, Safepoint& point, LowValID id, const LoweredParam& param) {
    if (param.kind == LoweredParamKind::BASE_POINTER) {
        return;
    }
    const auto& location = context.placement.GetLocation(id);
    if (param.kind == LoweredParamKind::ORIGINAL && param.type->IsRef()) {
        const auto* baseType = TypeUtils::StripRef(param.type);
        if (baseType->IsStruct() || baseType->IsTuple()) {
            const auto base = RootLocation(context.placement.GetLocation(id + 1));
            point.heap.roots.push_back(base);
            point.heap.derived.push_back({base, RootLocation(location)});
            return;
        }
    }
    RecordParameterLocation(context, point, param, location);
}

void RecordLocal(FunctionContext& context, Safepoint& point, LowValID id, const CHIR::Type& type) {
    const auto& layout = context.global->types.GetValueLayout(&type);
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
            RecordParameter(*context, point, id, *value.param);
        } else if (value.kind == LoweredValueKind::LOCAL) {
            const auto* local = static_cast<const CHIR::LocalVar*>(value.value);
            const auto* expr = local->GetExpr();
            if (expr->GetExprKind() == CHIR::ExprKind::GET_EXCEPTION) {
                continue; // Runtime-owned ExceptionWrapper, not a managed object.
            }
            if (expr->GetExprKind() == CHIR::ExprKind::ALLOCATE &&
                !static_cast<const CHIR::Allocate*>(expr)->GetType()->IsClass()) {
                AddStackPointer(*context, point, context->placement.GetLocation(id));
            } else {
                RecordLocal(*context, point, id, *value.value->GetType());
            }
        }
    }
    Append(*context, std::move(point));
}

void SafepointRecorder::RecordEntryStackGrow(FunctionContext* context) {
    auto point = MakeSafepoint(*context);
    const auto& params = context->signature.params;
    const auto& locations = context->argumentLocations.parameterLocations;
    for (size_t i = 0; i < params.size(); ++i) {
        RecordParameterLocation(*context, point, params[i], locations[i]);
    }
    Append(*context, std::move(point));
}
