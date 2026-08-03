//
// Created by dominik on 8/3/25.
//

#ifndef TYPE_SYSTEM_HPP
#define TYPE_SYSTEM_HPP

#include <cstdint>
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

/**
 * Compile-time value of a static/file-scope variable's initializer. Kept separate from a general (Cast-wrapped)
 * expression because a static initializer is baked directly into the object file at compile time rather than
 * evaluated at runtime; used for Symbol::static_init_value and, later, for TAC constant folding.
 */
struct Static_init {
    enum class Kind {Int, Long} kind = Kind::Int;
    union {
        int32_t int_val = 0;
        int64_t long_val;
    };

    /**
     * Reads the active union member and widens it to 64 bits, so consumers that only care about the numeric value
     * (debug printing, the zero check that decides between .data and .bss) don't have to switch on the kind.
     * @return the initializer value, sign-extended to 64 bits if it is an 'int'
     */
    [[nodiscard]] int64_t value() const {
        return kind == Kind::Long ? long_val : static_cast<int64_t>(int_val);
    }
};

/**
 * Returns the name of the static initializer kind as a string, mainly used for debug printing.
 * @param k static initializer kind to be translated
 * @return name of the static initializer kind as string
 */
inline const char* to_string(const Static_init::Kind k) {
    switch (k) {
        case Static_init::Kind::Int:  return "int";
        case Static_init::Kind::Long: return "long";
    }
    return "<unknown>";
}

/**
 * Converts a compile-time integer value (already widened to 64 bits) to a Static_init of 'target_kind', applying
 * the same signed-integer conversion mantis uses for a runtime cast: sign-extension when widening to 'long', and
 * well-defined modulo-2^32 truncation when narrowing to 'int'. Deliberately independent of the AST so it can be
 * reused for constant folding later, not just for converting a Constant node's value here.
 * @param target_kind either Type_kind::Int or Type_kind::Long
 * @param val value to convert, already widened to 64 bits
 * @return the converted Static_init
 */
inline Static_init to_static_init(const Type_kind target_kind, const int64_t val) {
    Static_init s{};
    if (target_kind == Type_kind::Long) {
        s.kind = Static_init::Kind::Long;
        s.long_val = val;
    } else {
        s.kind = Static_init::Kind::Int;
        s.int_val = static_cast<int32_t>(val);
    }
    return s;
}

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
