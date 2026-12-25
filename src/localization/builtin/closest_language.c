// The one of a game's languages closest to the player's (architecture.md, The closest language).
//
// A short method in place of CLDR's whole one, whose data alone is far larger than all of localization. Each tag is
// read into its language, its script where that tells two forms apart, and its region, filled up where it has none.
// The same language is always close and another never; script, region, side of the language's divide and name rank
// those of one language. A subtag is a number, a byte for each lower-case letter, the last one lowest, 0 for none: the
// tables are then strings and comparing is one instruction, since the web's size comes first. The lists are CLDR 49.1's.

#include "core/api.h"
#include "localization/builtin/localization.h"

#include <inttypes.h>

constexpr uint32_t language_en = 'e' << 8 | 'n', language_es = 'e' << 8 | 's',
                   language_fil = 'f' << 16 | 'i' << 8 | 'l', language_pt = 'p' << 8 | 't',
                   language_sr = 's' << 8 | 'r', language_tl = 't' << 8 | 'l',
                   language_yue = 'y' << 16 | 'u' << 8 | 'e', language_zh = 'z' << 8 | 'h';
constexpr uint32_t script_hant = 'h' << 24 | 'a' << 16 | 'n' << 8 | 't',
                   script_latn = 'l' << 24 | 'a' << 16 | 't' << 8 | 'n';
constexpr uint32_t region_419 = '4' << 16 | '1' << 8 | '9', region_cn = 'c' << 8 | 'n', region_me = 'm' << 8 | 'e',
                   region_tw = 't' << 8 | 'w';

typedef struct parsed_tag {
    uint32_t name;          // the language as written
    uint32_t language;      // under the one name its names share; 0 for a tag that names none
    uint32_t region;        // never 0 where language is not
    bool has_second_script; // Chinese in Hant, Serbian in Latn
} parsed_tag;

// Languages' other names of two letters, each followed by the one they share.
static const char shared_names[] = "iwheinidnbnonnno";

// Languages, each followed by the region it counts as with none, where that is not the language's own letters, as es's
// and de's are: those of the languages games ship in.
static const char main_regions[] = "aregcsczdadkelgrenusheilhiinjajpkokrmsmyptbrsrrssvseukuavivn";

// One side of the divide of Spanish and Portuguese, and of English: these regions, and the rest are the other.
static const char americas[] = "agaiarawbbblbmbobqbrbsbzcaclcocrcucwdmdoecfkgdgfglgpgsgtgyhnhtjmknkylcmfmqmsmxni"
                               "papepmprpysrsvsxtcttusuyvcvevgvi";
static const char american_english[] = "ascagumhmpphprumusvi";

// The subtag of a table's next two letters.
static uint32_t read_pair(const char *letters) {
    return (uint32_t)(letters[0] << 8 | letters[1]);
}

// The two letters after word in a table of pairs, or word itself where it has none.
static uint32_t find_paired(const char *pairs, uint32_t word) {
    for (; *pairs; pairs += 4)
        if (read_pair(pairs) == word) return read_pair(pairs + 2);
    return word;
}

static bool is_region_in(const char *regions, uint32_t region) {
    for (; *regions; regions += 2)
        if (read_pair(regions) == region) return true;
    return false;
}

// Reads the letters and digits at *text, moving it past them, and gives how many there were in *size.
static uint32_t read_subtag(const char **text, uint32_t *size) {
    uint32_t subtag = 0;
    for (*size = 0;; ++*size, ++*text) {
        char c = **text;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')) return subtag;
        subtag = subtag << 8 | (uint32_t)c;
    }
}

// Reads a tag in any case, its parts after "-" or "_". An encoding or a modifier, as in "ru_RU.UTF-8", ends it, and so
// does an extension, "-u-" or "-x-", whose parts look like regions.
static parsed_tag parse_tag(const char *text) {
    parsed_tag tag = {0};
    uint32_t script = 0, size;
    tag.name = read_subtag(&text, &size);
    if (size != 2 && size != 3) return tag;
    while (*text == '-' || *text == '_') {
        text++;
        uint32_t subtag = read_subtag(&text, &size);
        if (size == 1) break;
        // Of three letters it is no region but a language's extension, as in zh-yue; of three digits it is.
        if (!tag.region && (size == 2 || (size == 3 && subtag >> 16 <= '9'))) tag.region = subtag;
        if (!script && size == 4) script = subtag;
    }
    tag.language = find_paired(shared_names, tag.name);
    if (tag.language == language_fil) tag.language = language_tl;
    if (tag.language == language_yue) {
        tag.language = language_zh;
        if (!script) script = script_hant;
    }
    uint32_t main_region = find_paired(main_regions, tag.language);
    if (tag.language == language_zh) {
        tag.has_second_script = script ? script == script_hant : is_region_in("hkmotw", tag.region);
        main_region = tag.has_second_script ? region_tw : region_cn;
    }
    if (tag.language == language_sr) tag.has_second_script = script ? script == script_latn : tag.region == region_me;
    if (!tag.region) tag.region = main_region;
    return tag;
}

// Which side of its language's divide a tag is on; the same for every tag of a language with none.
static bool is_across_divide(const parsed_tag *tag) {
    if (tag->language == language_en) return is_region_in(american_english, tag->region);
    if (tag->language != language_es && tag->language != language_pt) return false;
    return tag->region == region_419 || is_region_in(americas, tag->region);
}

// How near two tags of one language are, more for nearer: each thing alike counts for more than all those after it.
static int measure_nearness(const parsed_tag *a, const parsed_tag *b) {
    return (a->has_second_script == b->has_second_script) << 3 | (a->region == b->region) << 2 |
           (is_across_divide(a) == is_across_divide(b)) << 1 | (a->name == b->name);
}

const char *localization_find_closest(const char *wanted, const char *const *languages, uint32_t count) {
    static const char call[] = "localization_api->find_closest";
    if (!wanted || (!languages && count)) {
        core_api->fail_at_call(call, "%s is NULL", wanted ? "languages" : "wanted");
        return nullptr;
    }
    parsed_tag wanted_tag = parse_tag(wanted);
    const char *closest = nullptr;
    int best_nearness = -1;
    for (uint32_t i = 0; i < count; i++) {
        if (!languages[i]) {
            core_api->fail_at_call(call, "languages[%" PRIu32 "] is NULL", i);
            return nullptr;
        }
        parsed_tag tag = parse_tag(languages[i]);
        if (!wanted_tag.language || tag.language != wanted_tag.language) continue;
        int nearness = measure_nearness(&wanted_tag, &tag);
        if (nearness <= best_nearness) continue;
        best_nearness = nearness;
        closest = languages[i];
    }
    return closest;
}
