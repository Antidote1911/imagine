// Retouche beauté pour Imagine. ABI PhotoCraft v1, RVBA droit entre 0 et 1.
//
// 1. Masque de peau : teinte et chaleur de chaque pixel, puis moyenne locale (adoucissement).
// 2. Lissage par filtre guidé à trois rayons. Les écarts entre deux rayons donnent les bandes fine, moyenne et
//    large, dosées séparément. Un filtre guidé suit les contours au lieu de les franchir.
// 3. Rougeurs et brillances, par comparaison avec la couleur moyenne de la peau voisine.
//
// Toutes les sommes sont entières : le résultat ne dépend pas du découpage de l'image en bandes.
#include <stdint.h>

#define EXPORT(name) __attribute__((export_name(name)))
#define MAX_RADIUS 10  // réglage « rayon » ; le rayon large vaut trois fois plus
#define MAX_FEATHER 12
#define MARGIN 72      // 2 × 3 × MAX_RADIUS + MAX_FEATHER, répété dans le manifeste (overlap)

_Static_assert(MARGIN == 6 * MAX_RADIUS + MAX_FEATHER, "marge insuffisante");

static const char manifest[] =
    "{\"id\":\"org.imagine.beauty-retouch\",\"name\":\"Retouche beauté\","
    "\"version\":\"2.1.0\",\"author\":\"Imagine\",\"kind\":\"filter\","
    "\"description\":\"Le résultat va sur une copie du calque.\",\"overlap\":72,\"imagineLayerCopy\":true,"
    "\"imaginePresets\":{"
    "\"Naturel\":{\"lissage_fin\":5,\"lissage_moyen\":25,\"lissage_large\":18,\"seuil\":28,\"rayon\":3,\"corriger_les_rougeurs\":20},"
    "\"Gros plan\":{\"lissage_fin\":8,\"lissage_moyen\":38,\"lissage_large\":32,\"seuil\":35,\"rayon\":8,\"corriger_les_rougeurs\":35,\"adoucissement_du_masque\":5},"
    "\"Rougeurs\":{\"lissage_fin\":0,\"lissage_moyen\":0,\"lissage_large\":0,\"corriger_les_rougeurs\":80},"
    "\"Brillances\":{\"lissage_fin\":0,\"lissage_moyen\":0,\"lissage_large\":0,\"corriger_les_rougeurs\":0,\"corriger_les_brillances\":70}},"
    "\"params\":{"
    "\"lissage_fin\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":15,\"imagineSection\":\"Lissage\"},"
    "\"lissage_moyen\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":50,\"imagineSection\":\"Lissage\"},"
    "\"lissage_large\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":40,\"imagineSection\":\"Lissage\"},"
    "\"seuil\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":40,\"imagineSection\":\"Lissage\"},"
    "\"rayon\":{\"type\":\"number\",\"min\":0,\"max\":10,\"default\":5,\"unit\":\"px\",\"imagineSection\":\"Lissage\"},"
    "\"corriger_les_rougeurs\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":50,\"imagineSection\":\"Teint\"},"
    "\"corriger_les_brillances\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":0,\"imagineSection\":\"Teint\"},"
    "\"cibler_la_peau\":{\"type\":\"bool\",\"default\":true,\"imagineSection\":\"Masque\"},"
    "\"teinte_de_peau\":{\"type\":\"int\",\"min\":0,\"max\":50,\"default\":22,\"imagineSection\":\"Masque\"},"
    "\"plage_de_teintes\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":50,\"imagineSection\":\"Masque\"},"
    "\"adoucissement_du_masque\":{\"type\":\"int\",\"min\":0,\"max\":12,\"default\":3,\"unit\":\"px\",\"imagineSection\":\"Masque\"},"
    "\"affichage\":{\"type\":\"choice\",\"options\":[\"Résultat\",\"Masque de peau\"],\"default\":\"Résultat\"}}}";

EXPORT("pc_abi_version") int pc_abi_version(void) { return 1; }

EXPORT("pc_manifest") uint64_t pc_manifest(void)
{
    return ((uint64_t)(sizeof manifest - 1) << 32) | (uintptr_t)manifest;
}

EXPORT("pc_alloc") uint32_t pc_alloc(uint32_t size)
{
    int old = __builtin_wasm_memory_grow(0, size / 65536 + (size % 65536 != 0));
    return old < 0 ? 0 : (uint32_t)old * 65536;
}

// L'hôte sérialise les réglages validés en JSON compact (nombres positifs,
// booléen, choix). Un booléen rend 0 ou 1, un choix rend sa première lettre.
static float setting(const char *json, uint32_t len, const char *key, float fallback)
{
    for (uint32_t i = 0; i < len; ++i) {
        if (json[i] != '"') continue;
        uint32_t j = i + 1, k = 0;
        while (j < len && key[k] && json[j] == key[k]) {
            ++j;
            ++k;
        }
        if (key[k] || len - j < 3 || json[j] != '"' || json[j + 1] != ':') continue;
        j += 2;
        if (json[j] == 't' || json[j] == 'f') return json[j] == 't';
        if (json[j] == '"') return json[j + 1];
        float value = 0, place = 1;
        for (; j < len && json[j] >= '0' && json[j] <= '9'; ++j)
            value = value * 10 + json[j] - '0';
        if (j < len && json[j] == '.')
            for (++j; j < len && json[j] >= '0' && json[j] <= '9'; ++j)
                value += (place *= 0.1f) * (json[j] - '0');
        return value; // un exposant (« 1e-05 ») ne vient que d'une longueur négligeable
    }
    return fallback;
}

static float unit(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

// Appartenance à la peau d'après la chromaticité : la luminance n'écarte ni carnation claire ni foncée. Seuls les
// noirs, dont la teinte n'est que du bruit, et les gris à peine rosés sont exclus.
// hue est la teinte en degrés entre le rouge (0) et le jaune (60).
static float skin(const float *p, float center, float range)
{
    float warmth = (p[0] - p[2]) / (p[0] + p[1] + p[2] + 0.001f);
    if (warmth <= 0.025f || p[0] <= 0.08f) return 0;
    float hue = 60 * (p[1] - p[2]) / (p[0] - p[2]);
    float away = hue < center ? center - hue : hue - center;
    return unit((p[0] - 0.08f) * 12) * unit((warmth - 0.025f) * 25) * unit((0.55f - warmth) * 10) * unit((range + 8 - away) / 8);
}

// Tables de sommes intégrales : un rectangle coûte quatre lectures quel que soit le rayon.
static uint32_t w, h, stride;
static uint32_t lo, right, bottom; // zone utile : [lo, right[ × [lo, bottom[, le centre et le contexte des réglages choisis

static void *table(uint32_t cell)
{
    uint64_t bytes = (uint64_t)stride * (h + 1) * cell;
    // pc_alloc fournit des pages neuves à zéro
    return bytes > UINT32_MAX ? 0 : (void *)(uintptr_t)pc_alloc((uint32_t)bytes);
}

// Fenêtre de rayon r : adresses des quatre coins de la table t (terms valeurs par case).
#define WINDOW(type, t, terms, x, y, r)                                                                                \
    const type *a = (t) + (((y) - (r)) * stride + (x) - (r)) * (terms), *b = a + (2 * (r) + 1) * (terms),              \
               *c = a + (2 * (r) + 1) * stride * (terms), *d = c + (2 * (r) + 1) * (terms)
#define SUM(term) ((float)(d[term] - b[term] - c[term] + a[term]))

static inline int byte(float v) { return (int)(255 * v + 0.5f); }
static inline int luma(const float *p) { return byte(p[0]) + 2 * byte(p[1]) + byte(p[2]); }

// Couverture du masque (0 à 255) : moyenne de la peau sur le rayon d'adoucissement, pondérée par l'alpha. Rend 0 si
// la mémoire manque, 1 sans peau dans la zone utile, 2 sinon.
static int coverage(const float *pixels, uint8_t *cover, int mask, float center, float range, uint32_t feather)
{
    // Sommes modulo 2³² : une fenêtre tient toujours dans 32 bits
    uint32_t *t = table(2 * sizeof(uint32_t));
    if (!t) return 0;
    uint32_t any = 0;
    for (uint32_t y = lo; y < bottom; ++y) {
        uint32_t alphas = 0, skins = 0;
        const float *p = pixels + 4 * (y * w + lo);
        uint32_t *at = t + ((y + 1) * stride + lo + 1) * 2, *above = at - 2 * stride;
        for (uint32_t x = lo; x < right; ++x, p += 4, at += 2, above += 2) {
            if (p[3] > 0) {
                uint32_t alpha = byte(p[3]);
                alphas += alpha;
                skins += alpha * (mask ? (uint32_t)(255 * skin(p, center, range) + 0.5f) : 255);
            }
            at[0] = above[0] + alphas;
            at[1] = above[1] + skins;
        }
        any |= skins;
    }
    if (!any) return 1;
    for (uint32_t y = lo + feather; y + feather < bottom; ++y) {
        for (uint32_t x = lo + feather; x + feather < right; ++x) {
            if (pixels[4 * (y * w + x) + 3] <= 0) continue;
            WINDOW(uint32_t, t, 2, x, y, feather);
            uint32_t skins = d[1] - b[1] - c[1] + a[1];
            if (skins) cover[y * w + x] = (uint8_t)((float)skins / SUM(0) + 0.5f);
        }
    }
    return 2;
}

enum { WEIGHT, LUMA, SQUARE, RED, BLUE, MOMENTS }; // luminance = R + 2V + B, de 0 à 1020
enum { COUNT, SLOPE, OFFSET, LINES };                 // sommes modulo 2³², exactes jusqu'au rayon 30

// Ajoute à out la luminance filtrée au rayon r, multipliée par amount. Le filtre guidé approche l'image par une
// droite dans chaque fenêtre (pente proche de 1 sur un contour, de 0 sur une zone unie), puis moyenne ces droites.
static void guided(const float *pixels, const uint8_t *weights, const int64_t *moments, uint32_t *lines, uint32_t r,
                   float eps, float amount, float *out)
{
    for (uint32_t y = MARGIN - r; y < h - MARGIN + r; ++y) {
        uint32_t count = 0, slopes = 0, offsets = 0;
        uint32_t *at = lines + ((y + 1) * stride + MARGIN - r + 1) * LINES, *above = at - stride * LINES;
        const uint8_t *weigh = weights + y * w + MARGIN - r;
        for (uint32_t x = MARGIN - r; x < w - MARGIN + r; ++x, at += LINES, above += LINES) {
            uint32_t weight = *weigh++;
            if (weight) {
                WINDOW(int64_t, moments, MOMENTS, x, y, r);
                float inverse = 1 / SUM(WEIGHT);
                float mean = SUM(LUMA) * inverse;
                float variance = SUM(SQUARE) * inverse - mean * mean;
                float slope = variance > 0 ? variance / (variance + eps) : 0;
                count += weight;
                slopes += weight * (uint32_t)(4096 * slope + 0.5f);
                offsets += weight * (uint32_t)(4 * (1 - slope) * mean + 0.5f);
            }
            at[COUNT] = above[COUNT] + count;
            at[SLOPE] = above[SLOPE] + slopes;
            at[OFFSET] = above[OFFSET] + offsets;
        }
    }
    for (uint32_t y = MARGIN; y < h - MARGIN; ++y) {
        for (uint32_t x = MARGIN; x < w - MARGIN; ++x) {
            if (!weights[y * w + x]) continue;
            WINDOW(uint32_t, lines, LINES, x, y, r);
            float value = (float)luma(pixels + 4 * (y * w + x));
            out[y * w + x] += amount * (SUM(SLOPE) * value * (1.f / 4096) + SUM(OFFSET) * 0.25f) / SUM(COUNT);
        }
    }
}

EXPORT("pc_filter")
int pc_filter(float *pixels, uint32_t len, uint32_t width, uint32_t height, uint32_t channels, uint32_t format,
              const char *params, uint32_t plen)
{
    w = width, h = height, stride = w + 1;
    if (channels != 4 || !(format & 256) || (uint64_t)w * h != len / 16 || len % 16) return 1;
    if (!w || !h) return 0;
    if (w <= 2 * MARGIN || h <= 2 * MARGIN) return 1; // l'hôte doit fournir la marge demandée
    const float fine = setting(params, plen, "lissage_fin", 15) * 0.01f;
    const float medium = setting(params, plen, "lissage_moyen", 50) * 0.01f;
    const float large = setting(params, plen, "lissage_large", 40) * 0.01f;
    const float redness = setting(params, plen, "corriger_les_rougeurs", 50) * 0.01f;
    const float shine = setting(params, plen, "corriger_les_brillances", 0) * 0.01f;
    // Sur un aperçu réduit, l'hôte réduit aussi ces longueurs : un rayon peut tomber à zéro, sans effet.
    const float size = setting(params, plen, "rayon", 5);
    const uint32_t feather = (uint32_t)(setting(params, plen, "adoucissement_du_masque", 3) + 0.5f);
    const int show = setting(params, plen, "affichage", 'R') == 'M';
    if (size > MAX_RADIUS || feather > MAX_FEATHER) return 1;
    const uint32_t radii[3] = {(uint32_t)(size / 3 + 0.5f), (uint32_t)(size + 0.5f), (uint32_t)(3 * size + 0.5f)};
    const uint32_t near = (uint32_t)(2 * size + 0.5f), wide = radii[2];
    const int smooth = fine > 0 || medium > 0 || large > 0;
    if (!show && !smooth && !redness && !shine) return 0;

    // Contexte vraiment lu avec ces réglages : souvent bien moins que la marge
    uint32_t reach = show ? 0 : smooth ? 2 * wide : shine > 0 ? wide : near;
    lo = MARGIN - reach - feather, right = w - lo, bottom = h - lo;

    uint8_t *cover = (uint8_t *)(uintptr_t)pc_alloc(w * h);
    if (!cover) return 2;
    const int found = coverage(pixels, cover, setting(params, plen, "cibler_la_peau", 1), setting(params, plen, "teinte_de_peau", 22),
                  4 + 0.24f * setting(params, plen, "plage_de_teintes", 50), feather);
    if (!found) return 2;
    if (found == 1 && !show) return 0; // pas de peau ici
    if (show) {
        for (uint32_t i = 0; i < w * h; ++i)
            pixels[4 * i] = pixels[4 * i + 1] = pixels[4 * i + 2] = cover[i] * (1.f / 255);
        return 0;
    }

    uint8_t *weights = (uint8_t *)(uintptr_t)pc_alloc(w * h);
    int64_t *moments = table(MOMENTS * sizeof(int64_t));
    if (!weights || !moments) return 2;
    for (uint32_t y = lo + feather; y < bottom - feather; ++y) {
        int64_t row[MOMENTS] = {0};
        int64_t *at = moments + ((y + 1) * stride + lo + feather + 1) * MOMENTS, *above = at - stride * MOMENTS;
        for (uint32_t x = lo + feather; x < right - feather; ++x, at += MOMENTS, above += MOMENTS) {
            const uint32_t i = y * w + x;
            const float *p = pixels + 4 * i;
            int weight = cover[i] ? (int)(cover[i] * p[3] + 0.5f) : 0;
            weights[i] = (uint8_t)weight;
            if (weight) {
                int value = luma(p);
                row[WEIGHT] += weight;
                row[LUMA] += weight * value;
                row[SQUARE] += weight * value * value;
                row[RED] += weight * byte(p[0]);
                row[BLUE] += weight * byte(p[2]);
            }
            for (int k = 0; k < MOMENTS; ++k)
                at[k] = above[k] + row[k];
        }
    }

    // Écart-type au-delà duquel un relief compte comme un contour : de 2 à 32 niveaux sur 255.
    const float edge = 4 * (2 + 0.3f * setting(params, plen, "seuil", 40));
    const float eps = edge * edge;
    float *filtered = 0;
    if (smooth) {
        // luminance − fin·(bande fine) − moyen·(bande moyenne) − large·(bande large), regroupé par rayon
        const float amounts[3] = {fine - medium, medium - large, large};
        uint32_t *lines = table(LINES * sizeof(uint32_t));
        filtered = (float *)(uintptr_t)pc_alloc(w * h * 4);
        if (!lines || !filtered) return 2;
        for (int k = 0; k < 3; ++k)
            if (amounts[k] != 0) guided(pixels, weights, moments, lines, radii[k], eps, amounts[k], filtered);
    }

    const float area = 255.f * (2 * wide + 1) * (2 * wide + 1);
    for (uint32_t y = MARGIN; y < h - MARGIN; ++y) {
        for (uint32_t x = MARGIN; x < w - MARGIN; ++x) {
            const uint32_t i = y * w + x;
            float *p = pixels + 4 * i;
            if (p[3] <= 0) continue;
            float tone = 0, dr = 0, dg = 0, db = 0;
            if (smooth && weights[i]) {
                tone = filtered[i] - fine * luma(p);
                // Un cil isolé pèse peu dans sa fenêtre : un écart bien au-delà du seuil n'est pas une irrégularité.
                tone *= cover[i] * (1.f / 255) * 4 * eps / (4 * eps + tone * tone) * (1.f / 1020);
            }
            const float value = 255 * (p[0] + 2 * p[1] + p[2]) * 0.25f;
            if (redness && weights[i]) {
                // L'excès de rouge se mesure à luminance égale et la correction conserve la luminance. Une joue
                // uniformément chaude reste intacte.
                WINDOW(int64_t, moments, MOMENTS, x, y, near);
                float inverse = 1 / SUM(WEIGHT), mean = 0.25f * SUM(LUMA) * inverse;
                float variance = SUM(SQUARE) * inverse - 16 * mean * mean;
                float r0 = SUM(RED) * inverse - mean - (255 * p[0] - value);
                float b0 = SUM(BLUE) * inverse - mean - (255 * p[2] - value);
                float chroma = redness * unit((-r0 - 2) / 8) * cover[i] * (1.f / 255) * eps /
                               (eps + (variance > 0 ? variance : 0)) * (1.f / 255);
                dr = chroma * r0;
                db = chroma * b0;
                dg = -0.5f * (dr + db);
            }
            if (shine) {
                // Un reflet ajoute du blanc : plus clair que la peau voisine et moins coloré qu'elle. Il sort donc
                // du masque, et c'est la part de peau autour de lui qui l'identifie.
                WINDOW(int64_t, moments, MOMENTS, x, y, wide);
                float weight = SUM(WEIGHT), inverse = weight > 0 ? 1 / weight : 0;
                float mean = 0.25f * SUM(LUMA) * inverse, red = SUM(RED) * inverse, blue = SUM(BLUE) * inverse;
                // Dents, yeux et mèches ont du noir à côté d'eux : un voisinage très contrasté n'est pas un reflet.
                float variance = (SUM(SQUARE) * inverse * 0.0625f - mean * mean) * (1.f / 400);
                float excess = value - mean, colour = red - blue;
                if (excess > 0 && colour > 4) {
                    float ratio = 255 * (p[0] - p[2]) / colour;
                    float white = value - mean * (ratio > 1 ? ratio : 1);
                    float amount = shine * unit(white / 24) * unit((1.25f - ratio) * 4) * unit((weight / (area * p[3]) - 0.55f) * 5) /
                                   (1 + variance * variance);
                    if (amount > 0) {
                        // Teinte de la peau voisine ; un quart de l'excès reste, pour le modelé et le grain.
                        float scale = (mean + 0.25f * excess) / mean * (1.f / 255);
                        dr += amount * (red * scale - p[0]);
                        dg += amount * ((4 * mean - red - blue) * 0.5f * scale - p[1]);
                        db += amount * (blue * scale - p[2]);
                        tone *= 1 - amount;
                    }
                }
            }
            p[0] = unit(p[0] + tone + dr);
            p[1] = unit(p[1] + tone + dg);
            p[2] = unit(p[2] + tone + db);
        }
    }
    return 0;
}
