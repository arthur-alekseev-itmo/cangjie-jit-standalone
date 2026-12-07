// Instructions not listed here have no implicit register clobbers.
INSTRUCTION_DEPS(APPLY, CallClobbers())
INSTRUCTION_DEPS(TRY_APPLY, CallClobbers())
INSTRUCTION_DEPS(INVOKE, CallClobbers())
INSTRUCTION_DEPS(TRY_INVOKE, CallClobbers())
INSTRUCTION_DEPS(INVOKESTATIC, CallClobbers())
INSTRUCTION_DEPS(TRY_INVOKESTATIC, CallClobbers())
INSTRUCTION_DEPS(START_REGION, CallClobbers())
INSTRUCTION_DEPS(END_REGION, CallClobbers())
INSTRUCTION_DEPS(RAISE_EXCEPTION, CallClobbers())
INSTRUCTION_DEPS(RAW_ARRAY_ALLOCATE, CallClobbers())
INSTRUCTION_DEPS(TRY_RAW_ARRAY_ALLOCATE, CallClobbers())

// Stack Allocate uses a scratch register; class Allocate calls the runtime.
INSTRUCTION_DEPS(ALLOCATE, IsClassAllocation(instruction) ? CallClobbers() : std::vector<Location>{GpClobber(GPRegisterType::R11)})
INSTRUCTION_DEPS(TRY_ALLOCATE, IsClassAllocation(instruction) ? CallClobbers() : std::vector<Location>{})

INSTRUCTION_DEPS(CONSTANT, {GpClobber(GPRegisterType::R11)})
INSTRUCTION_DEPS(BRANCH, {GpClobber(GPRegisterType::R11)})
INSTRUCTION_DEPS(LOAD, {GpClobber(GPRegisterType::R11), GpClobber(GPRegisterType::R10)})
INSTRUCTION_DEPS(STORE, {GpClobber(GPRegisterType::R11), GpClobber(GPRegisterType::R10)})
INSTRUCTION_DEPS(FIELD, {GpClobber(GPRegisterType::R10)})
INSTRUCTION_DEPS(FIELD_BY_NAME, {GpClobber(GPRegisterType::R10)})
INSTRUCTION_DEPS(NUMERIC_CAST, {GpClobber(GPRegisterType::R11), GpClobber(GPRegisterType::R10),
    Location::SimdRegister(0, OperandWidth::QWORD)})
