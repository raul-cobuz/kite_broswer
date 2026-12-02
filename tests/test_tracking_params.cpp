#include "tracking_params.inc"
#include "url_utils.h"

#include <jsc/jsc.h>

template<size_t N>
static void check_list(JSCValue *rules, const char *property, const std::array<const char *, N> &native,
                       bool prefixes) {
    g_autoptr(JSCValue) list = jsc_value_object_get_property(rules, property);
    g_assert_true(jsc_value_is_array(list));
    g_autoptr(JSCValue) length = jsc_value_object_get_property(list, "length");
    g_assert_cmpuint(jsc_value_to_int32(length), ==, N);
    for (size_t i = 0; i < N; ++i) {
        g_autoptr(JSCValue) item = jsc_value_object_get_property_at_index(list, i);
        g_autofree char *value = jsc_value_to_string(item);
        g_assert_cmpstr(value, ==, native[i]);
        std::string url = "https://example.test/?keep=1&" + std::string(value);
        url += prefixes ? "example=x" : "=x";
        g_assert_true(strip_tracking_params(url) == "https://example.test/?keep=1");
    }
}

int main() {
    g_autoptr(JSCContext) context = jsc_context_new();
    g_autoptr(JSCValue) rules = jsc_value_new_from_json(context, kTrackingParamsJson);
    check_list(rules, "exact_names", kTrackingNames, false);
    check_list(rules, "prefixes", kTrackingPrefixes, true);
}
