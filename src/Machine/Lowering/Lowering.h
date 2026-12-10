#pragma once

#include "cangjie/CHIR/IR/Value/Value.h"
#include <vector>
#include <optional>
#include "Context/TypeRegistry/TypeRegistry.h"

using namespace Cangjie;

enum class LoweredParamKind : uint8_t {                                                                                                                             
    ORIGINAL,                                                                                                                                                   
    BASE_POINTER,                                                                                                                                               
    GENERIC_TYPE_INFO,                                                                                                                                          
    OUTER_TYPE_INFO,                                                                                                                                            
    THIS_TYPE_INFO,                                                                                                                                             
    INDIRECT_RETURN,                                                                                                                                            
};                                                                                                                                                              

enum class LoweredParamTypeKind : uint8_t {                                                                                                                              
    INTEGER,                                                                                                                                                    
    FLOAT,                                                                                                                                                      
    POINTER,                                                                                                                                                    
};                                                                                                                                                              
                                                                                                                                                                
struct LoweredType {                                                                                                                                                
    LoweredParamTypeKind kind;                                                                                                                                           
    uint32_t bitWidth;                                                                                                                                          
}; 
                                                                                                                                                                
struct LoweredParam {                                                                                                                                               
    LoweredParamKind kind;                                                                                                                                          
    const CHIR::Parameter* param;                                                                                                                               
    const CHIR::Type* type;                                                                                                                                     
    LoweredType abiType;                                                                                                                                            
    size_t index;                                                                                                                                               
};   

using LoweredParams = std::vector<LoweredParam>;

struct LoweredSignature {
    LoweredParams params;
    const CHIR::Type* returnType;
    std::optional<LoweredType> directReturnType;
    bool indirectReturn;
};

enum class LoweredValueKind : uint8_t {
    PARAM,
    LOCAL,
    FRAME_STORAGE,
};

struct LoweredValue {
    LoweredValueKind kind;
    const CHIR::Value* value;
    const LoweredParam* param;
    const CHIR::Type* storage_type = nullptr;
};

class LowerSignature final {
public:
    explicit LowerSignature(TypeRegistry& types) : types(types) {}
    LoweredSignature Run(const CHIR::Function& function);
    LoweredSignature RunVirtual(const CHIR::FuncType& methodType);

private:
    LoweredSignature Run(const CHIR::FuncType& funcType, const CHIR::Function* function);
    TypeRegistry& types;
};
