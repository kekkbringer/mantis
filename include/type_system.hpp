//
// Created by dominik on 8/3/25.
//

#ifndef TYPE_SYSTEM_HPP
#define TYPE_SYSTEM_HPP

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

/**
 * Enum class of different kinds of types tracked in the type pool, namely:
 * Void, Int, Long, Pointer, Array, Function, Struct
 */
enum class Type_kind {
    Void, Int, Long, Pointer, Array, Function, Struct,
};

/**
 * Returns the name of the type kind as a string, mainly used for debug printing.
 * @param k type kind to be translated
 * @return name of the type kind as string
 */
inline const char* to_string(const Type_kind k) {
    switch (k) {
        case Type_kind::Void:     return "void";
        case Type_kind::Int:      return "int";
        case Type_kind::Long:     return "long";
        case Type_kind::Pointer:  return "pointer";
        case Type_kind::Array:    return "array";
        case Type_kind::Function: return "function";
        case Type_kind::Struct:   return "struct";
    }
    return "<unknown>";
}

struct Type {
    Type_kind kind; ///< kind of the type (Void, Int, Pointer, Array, Function, Struct)

    // TODO: slowly uncomment as new features are added
    //Type* base = nullptr;                              ///< base of pointers and arrays
    //size_t array_size = 0;                             ///< size of array
    std::vector<std::shared_ptr<Type>> params;         ///< parameter list of function
    const std::shared_ptr<Type> return_type = nullptr; ///< return type of function
    //std::string struct_name;                           ///< name of structure

    bool operator==(const Type& other) const {
        return kind == other.kind
            && return_type == other.return_type
            && params.size() == other.params.size()
            && params == other.params;
    }
};

struct Type_key_hash {
    size_t operator()(const Type& t) const {
        size_t hash = std::hash<int>()(static_cast<int>(t.kind));
        hash ^= std::hash<std::shared_ptr<Type>>()(t.return_type) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        for (const auto& param: t.params) {
            hash ^= std::hash<std::shared_ptr<Type>>()(param) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        }
        return hash;
    }
};

class Type_pool {
public:
    // build in singletons
    std::shared_ptr<Type> type_void;
    std::shared_ptr<Type> type_int;
    std::shared_ptr<Type> type_long;

    std::unordered_map<Type, std::shared_ptr<Type>, Type_key_hash> type_map;

    Type_pool() : type_void(std::make_shared<Type>(Type(Type_kind::Void, {}))),
                  type_int(std::make_shared<Type>(Type(Type_kind::Int, {}))),
                  type_long(std::make_shared<Type>(Type(Type_kind::Long, {}))) {}

    std::shared_ptr<Type> get_function(const std::shared_ptr<Type>& ret,
                                       const std::vector<std::shared_ptr<Type>>& params) {
        // make type
        Type t{Type_kind::Function, params, ret};

        // look for type in pool
        if (const auto it = type_map.find(t); it != type_map.end()) return it->second;

        // not found: build the shared value first (copying t, not moving it), so 't' is still fully valid when
        // it's used as the map key below. Using 't' as both the move-from source and the key in a single
        // 'type_map[t] = std::make_shared<Type>(std::move(t))' statement is undefined behavior (the order of
        // evaluation between the key lookup and the move is unspecified), which can silently corrupt the stored
        // key depending on how the compiler happens to sequence it.
        auto new_type = std::make_shared<Type>(t);
        type_map.emplace(std::move(t), new_type);
        return new_type;
    }
};

#endif //TYPE_SYSTEM_HPP
