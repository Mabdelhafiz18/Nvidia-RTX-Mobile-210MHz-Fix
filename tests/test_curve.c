#include <assert.h>
#include "curve.h"

/* The Windows reader permits repeated keys, unlike strict Linux parsing.
 * A later incomplete record must not inherit the previous validity flag. */
int main(void) {
    const char text[] = "[Profile1]\nVFCurve=00000200010000000000000000002F4400007A4400000000\n"
                        "VFCurve=000002000101000000000000\n";
    cfg_section_t section;
    size_t count;
    assert(!parse_cfg_sections(text, sizeof(text)-1, &section, 1, &count, 1));
    assert(parse_cfg_sections(text, sizeof(text)-1, &section, 1, &count, 0));
    assert(count == 1 && !section.has_vf && !section.vf_count);
    inspect_curves(&section, count);
    assert(check_targets(5, 850, 1850, 300) == 0);
    uint8_t *out = NULL;
    size_t size;
    assert(build_profile((const uint8_t *)text, sizeof(text)-1, &section,
                         count, 5, 850, 1850, 28, 300, &out, &size) == 1);
    assert(!out);
    puts("PASS: invalid replacement curve cannot retain a stale valid flag");
}
