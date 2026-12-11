// Petit assembleur de modules WebAssembly pour les tests des modules externes (ABI v1 de PhotoCraft) : un
// module dont on change le manifeste, la version, le corps de pc_filter (code binaire) et les fonctions en plus.
// Équivalent du gabarit WAT de PhotoCraft (crates/plugins/tests/it/abi.rs), sans dépendre de wat2wasm.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace wasmtest {

using Bytes = std::vector<uint8_t>;

inline void uleb(Bytes& b, uint64_t v)
{
    do {
        uint8_t byte = v & 0x7F;
        v >>= 7;
        if (v) byte |= 0x80;
        b.push_back(byte);
    } while (v);
}

inline void sleb(Bytes& b, int64_t v)
{
    while (true) {
        uint8_t byte = v & 0x7F;
        v >>= 7;
        const bool done = (v == 0 && !(byte & 0x40)) || (v == -1 && (byte & 0x40));
        if (!done) byte |= 0x80;
        b.push_back(byte);
        if (done) break;
    }
}

inline void name(Bytes& b, const std::string& s)
{
    uleb(b, s.size());
    b.insert(b.end(), s.begin(), s.end());
}

inline void section(Bytes& out, uint8_t id, const Bytes& payload)
{
    out.push_back(id);
    uleb(out, payload.size());
    out.insert(out.end(), payload.begin(), payload.end());
}

struct Options {
    std::string manifest = R"({"id":"test.plugin","name":"Test","version":"1","kind":"filter"})";
    int version = 1;
    Bytes filter = {0x41, 0x00, 0x0B}; // corps de pc_filter (sans les locales) : i32.const 0
    int filterLocals = 0;              // locales i32 en plus des 8 paramètres (index 8, 9…)
    std::vector<Bytes> extra;          // fonctions () -> () en plus, index 4, 5… (5, 6… avec un import)
    int startExtra = -1;               // fonction de démarrage : une des fonctions en plus
    bool import = false;               // importe wasi_snapshot_preview1.fd_write
    int memoryPages = 1;
};

// Le module : mémoire exportée, manifeste à l'adresse 16, pc_abi_version, pc_manifest, pc_alloc (memory.grow),
// pc_filter
inline Bytes module(const Options& o)
{
    Bytes out = {0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00};
    // Types : 0 () -> i32, 1 () -> i64, 2 (i32) -> i32, 3 (i32 × 8) -> i32, 4 () -> (), 5 (i32 × 4) -> i32
    Bytes types;
    uleb(types, 6);
    types.insert(types.end(), {0x60, 0x00, 0x01, 0x7F});
    types.insert(types.end(), {0x60, 0x00, 0x01, 0x7E});
    types.insert(types.end(), {0x60, 0x01, 0x7F, 0x01, 0x7F});
    types.insert(types.end(), {0x60, 0x08, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x01, 0x7F});
    types.insert(types.end(), {0x60, 0x00, 0x00});
    types.insert(types.end(), {0x60, 0x04, 0x7F, 0x7F, 0x7F, 0x7F, 0x01, 0x7F});
    section(out, 1, types);
    const int base = o.import ? 1 : 0;
    if (o.import) {
        Bytes imports;
        uleb(imports, 1);
        name(imports, "wasi_snapshot_preview1");
        name(imports, "fd_write");
        imports.push_back(0x00);
        uleb(imports, 5);
        section(out, 2, imports);
    }
    Bytes funcs;
    uleb(funcs, 4 + o.extra.size());
    funcs.insert(funcs.end(), {0, 1, 2, 3});
    for (size_t i = 0; i < o.extra.size(); ++i) funcs.push_back(4);
    section(out, 3, funcs);
    Bytes memory;
    uleb(memory, 1);
    memory.push_back(0x00);
    uleb(memory, static_cast<uint64_t>(o.memoryPages));
    section(out, 5, memory);
    Bytes exports;
    uleb(exports, 5);
    name(exports, "memory");
    exports.push_back(0x02);
    uleb(exports, 0);
    const char* names[] = {"pc_abi_version", "pc_manifest", "pc_alloc", "pc_filter"};
    for (int i = 0; i < 4; ++i) {
        name(exports, names[i]);
        exports.push_back(0x00);
        uleb(exports, static_cast<uint64_t>(base + i));
    }
    section(out, 7, exports);
    if (o.startExtra >= 0) {
        Bytes start;
        uleb(start, static_cast<uint64_t>(base + 4 + o.startExtra));
        section(out, 8, start);
    }
    Bytes code;
    uleb(code, 4 + o.extra.size());
    const auto body = [&](int locals, const Bytes& instr) {
        Bytes f;
        if (locals > 0) {
            uleb(f, 1);
            uleb(f, static_cast<uint64_t>(locals));
            f.push_back(0x7F);
        } else {
            uleb(f, 0);
        }
        f.insert(f.end(), instr.begin(), instr.end());
        uleb(code, f.size());
        code.insert(code.end(), f.begin(), f.end());
    };
    Bytes version = {0x41};
    sleb(version, o.version);
    version.push_back(0x0B);
    body(0, version);
    Bytes manifest = {0x42};
    sleb(manifest, static_cast<int64_t>((static_cast<uint64_t>(o.manifest.size()) << 32) | 16u));
    manifest.push_back(0x0B);
    body(0, manifest);
    // pc_alloc : memory.grow de (n + 65535) >> 16 pages ; 0 si la mémoire refuse
    body(1, {0x20, 0x00, 0x41, 0xFF, 0xFF, 0x03, 0x6A, 0x41, 0x10, 0x76, 0x40, 0x00, 0x22, 0x01, 0x41, 0x7F, 0x46, 0x04, 0x7F,
             0x41, 0x00, 0x05, 0x20, 0x01, 0x41, 0x80, 0x80, 0x04, 0x6C, 0x0B, 0x0B});
    body(o.filterLocals, o.filter);
    for (const Bytes& e : o.extra) body(0, e);
    section(out, 10, code);
    Bytes data;
    uleb(data, 1);
    data.insert(data.end(), {0x00, 0x41, 0x10, 0x0B});
    name(data, o.manifest);
    section(out, 11, data);
    return out;
}

inline Bytes withFilter(Bytes filter, int locals = 0)
{
    Options o;
    o.filter = std::move(filter);
    o.filterLocals = locals;
    return module(o);
}

// pc_filter qui remplit tout le tampon avec params_len / 10000 (pour vérifier ce qui arrive au module)
inline Bytes fillWithParamsLength()
{
    return {0x02, 0x40, 0x03, 0x40, 0x20, 0x08, 0x20, 0x01, 0x4F, 0x0D, 0x01, 0x20, 0x00, 0x20, 0x08, 0x6A, 0x20, 0x07, 0xB2,
            0x43, 0x00, 0x40, 0x1C, 0x46, 0x95, 0x38, 0x02, 0x00, 0x20, 0x08, 0x41, 0x04, 0x6A, 0x21, 0x08, 0x0C, 0x00, 0x0B, 0x0B,
            0x41, 0x00, 0x0B};
}

} // namespace wasmtest
