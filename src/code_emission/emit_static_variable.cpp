//
// Created by dominik on 2/13/26.
//

#include "code_emitter.hpp"

void Code_emitter::emit_static_variable(const assem::Static_variable& svar) const {
    if (svar.global) os << "\t.globl " << svar.name << "\n";

    // the storage type of the initializer decides how many bytes are reserved and how strictly the object has to be
    // aligned: 4 bytes for 'int', 8 bytes for 'long' on x86-64 (the System V ABI aligns a scalar to its own size)
    const bool is_long = svar.init.kind == Static_init::Kind::Long;
    const int size = is_long ? 8 : 4;
    const char* directive = is_long ? ".quad" : ".long";

    // non-zero init
    if (svar.init.value() != 0) {
        os << "\t.data\n";
        os << "\t.align " << size << "\n";
        os << svar.name << ":\n";
        os << "\t" << directive << " " << svar.init.value() << "\n";

    // init to zero -> BSS
    } else  {
        os << "\t.bss\n";
        os << "\t.align " << size << "\n";
        os << svar.name << ":\n";
        os << "\t.zero " << size << "\n";
    }
}
