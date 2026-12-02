#pragma once

#include "cangjie/CHIR/CHIR.h"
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

class LowerSignature final {
public:
    explicit LowerSignature(TypeRegistry& types) : types(types) {}
    LoweredSignature Run(const CHIR::Function& function);

private:
    TypeRegistry& types;
};
