#include "tracking_protection.h"

#include <glib.h>
#include <webkit2/webkit2.h>

#include "adblock.h"
#include "settings.h"

#include "tracking_params.inc"

#include <string>

static const std::string tracking_script =
    "(function() {\n"
    "  if (window.__kiteTrackingGuard) return;\n"
    "  window.__kiteTrackingGuard = true;\n"
    "  var rules = " + std::string(kTrackingParamsJson) + ";\n"
    "  var names = new Set(rules.exact_names);\n"
    "  var prefixes = rules.prefixes;\n"
    "  function isTracking(name) {\n"
    "    var lower = name.toLowerCase();\n"
    "    if (names.has(lower)) return true;\n"
    "    return prefixes.some(function(prefix) { return lower.indexOf(prefix) === 0; });\n"
    "  }\n"
    "  function clean(value) {\n"
    "    try {\n"
    "      var url = new URL(value, document.baseURI);\n"
    "      if (url.protocol !== 'http:' && url.protocol !== 'https:') return null;\n"
    "      var removed = false;\n"
    "      Array.from(url.searchParams.keys()).forEach(function(name) {\n"
    "        if (isTracking(name)) {\n"
    "          url.searchParams.delete(name);\n"
    "          removed = true;\n"
    "        }\n"
    "      });\n"
    "      return removed ? url.href : null;\n"
    "    } catch (error) {\n"
    "      return null;\n"
    "    }\n"
    "  }\n"
    "  function cleanAnchors(root) {\n"
    "    var links = root.querySelectorAll ? root.querySelectorAll('a[href]') : [];\n"
    "    Array.prototype.forEach.call(links, function(link) {\n"
    "      var cleaned = clean(link.href);\n"
    "      if (cleaned) link.setAttribute('href', cleaned);\n"
    "    });\n"
    "  }\n"
    "  document.addEventListener('click', function(event) {\n"
    "    if (event.defaultPrevented || event.button !== 0) return;\n"
    "    var element = event.target;\n"
    "    while (element && element.tagName !== 'A') element = element.parentElement;\n"
    "    if (!element || !element.href) return;\n"
    "    var cleaned = clean(element.href);\n"
    "    if (cleaned) element.setAttribute('href', cleaned);\n"
    "  }, true);\n"
    "  if (document.readyState === 'loading')\n"
    "    document.addEventListener('DOMContentLoaded', function() { cleanAnchors(document); });\n"
    "  else\n"
    "    cleanAnchors(document);\n"
    "})();\n";

static WebKitUserScript *tracking_script_handle = nullptr;

static void add_tracking_script() {
    if (tracking_script_handle)
        return;
    tracking_script_handle = webkit_user_script_new(
        tracking_script.c_str(), WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr,
        nullptr);
    adblock_add_script_to_all(tracking_script_handle);
}

static void remove_tracking_script() {
    if (!tracking_script_handle)
        return;
    adblock_remove_script_from_all(tracking_script_handle);
    webkit_user_script_unref(tracking_script_handle);
    tracking_script_handle = nullptr;
}

void tracking_protection_init() {
    if (settings_strip_tracking_params())
        add_tracking_script();
}

void tracking_protection_set_enabled(bool enabled) {
    if (enabled)
        add_tracking_script();
    else
        remove_tracking_script();
}
