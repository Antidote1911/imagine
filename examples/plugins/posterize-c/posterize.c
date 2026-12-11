// Postérisation : un exemple de module externe WebAssembly pour Imagine (ABI v1 de PhotoCraft, voir
// docs/plugins.md). En C sans bibliothèque standard ni import : l'hôte donne un tampon de flottants entrelacés,
// le module le modifie sur place. Montre les quatre types de réglages (entier, nombre, case, liste).
//
// Construction : ./build.sh (clang --target=wasm32, wasm-ld).

typedef unsigned int u32;
typedef unsigned long long u64;

static const char MANIFEST[] =
    "{\"id\":\"org.imagine.example.posterize\","
    "\"name\":\"Postérisation (WebAssembly)\","
    "\"version\":\"1.0.0\",\"kind\":\"filter\",\"author\":\"Imagine\","
    "\"description\":\"Réduit chaque couche à quelques niveaux ; exemple de module externe WebAssembly.\","
    "\"params\":{"
    "\"niveaux\":{\"type\":\"int\",\"min\":2,\"max\":32,\"default\":4},"
    "\"intensite\":{\"type\":\"number\",\"min\":0,\"max\":100,\"default\":100},"
    "\"gris\":{\"type\":\"bool\",\"default\":false},"
    "\"couches\":{\"type\":\"choice\",\"options\":[\"rvb\",\"rouge\",\"vert\",\"bleu\"],\"default\":\"rvb\"}}}";

#define HAS_ALPHA (1u << 8)

__attribute__((export_name("pc_abi_version"))) int pc_abi_version(void) { return 1; }

__attribute__((export_name("pc_manifest"))) u64 pc_manifest(void)
{
    return ((u64)(sizeof MANIFEST - 1) << 32) | (u32)(unsigned long)MANIFEST;
}

// Des pages neuves à chaque appel : chaque bande a sa propre instance, rien n'est jamais libéré
__attribute__((export_name("pc_alloc"))) u32 pc_alloc(u32 size)
{
    const int old = __builtin_wasm_memory_grow(0, (size + 65535) / 65536);
    return old < 0 ? 0 : (u32)old * 65536;
}

// ---------------------------------------------------------------- lecture des paramètres (JSON validé par l'hôte)

static const char* find(const char* json, u32 len, const char* key)
{
    for (u32 i = 0; i + 1 < len; ++i) {
        if (json[i] != '"') continue;
        u32 k = 0;
        while (key[k] && i + 1 + k < len && json[i + 1 + k] == key[k]) ++k;
        if (!key[k] && i + 2 + k < len && json[i + 1 + k] == '"' && json[i + 2 + k] == ':') return json + i + 3 + k;
    }
    return 0;
}

static float number(const char* p, float fallback)
{
    if (!p) return fallback;
    float sign = 1, v = 0, scale = 0;
    if (*p == '-') sign = -1, ++p;
    for (; (*p >= '0' && *p <= '9') || *p == '.'; ++p) {
        if (*p == '.') scale = 1;
        else {
            v = v * 10 + (float)(*p - '0');
            if (scale) scale *= 10;
        }
    }
    return sign * (scale ? v / scale : v);
}

static int startsWith(const char* p, const char* word)
{
    if (!p) return 0;
    while (*word)
        if (*p++ != *word++) return 0;
    return 1;
}

__attribute__((export_name("pc_filter"))) int pc_filter(float* buf, u32 len, u32 width, u32 height, u32 channels, u32 format,
                                                         const char* params, u32 paramsLen)
{
    (void)width, (void)height;
    if (channels == 0) return 1;
    const float levels = number(find(params, paramsLen, "niveaux"), 4) - 1;
    const float amount = number(find(params, paramsLen, "intensite"), 100) / 100;
    const int gray = startsWith(find(params, paramsLen, "gris"), "true");
    const char* which = find(params, paramsLen, "couches");
    const int only = startsWith(which, "\"rouge\"") ? 0 : startsWith(which, "\"vert\"") ? 1 : startsWith(which, "\"bleu\"") ? 2 : -1;
    const u32 colour = (format & HAS_ALPHA) ? channels - 1 : channels;
    for (u32 i = 0; i + channels <= len / 4; i += channels) {
        float* p = buf + i;
        if (gray && colour >= 3) {
            const float l = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
            p[0] = p[1] = p[2] = l;
        }
        for (u32 c = 0; c < colour; ++c) {
            if (only >= 0 && (int)c != only) continue;
            const float q = (float)(int)(p[c] * levels + 0.5f) / levels;
            p[c] += (q - p[c]) * amount;
        }
    }
    return 0;
}
