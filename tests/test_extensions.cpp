#include "adblock.h"
#include "app_context.h"
#include "browser_window.h"
#include "extensions.h"
#include "profile.h"
#include "settings.h"

#include <filesystem>
#include <functional>
#include <libsoup/soup.h>
#include <string>

namespace {

bool wait_for(const std::function<bool()> &condition) {
    gint64 until = g_get_monotonic_time() + 15 * G_USEC_PER_SEC;
    while (!condition() && g_get_monotonic_time() < until) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return condition();
}

void write_file(const std::string &path, const char *contents) {
    g_assert_true(g_file_set_contents(path.c_str(), contents, -1, nullptr));
}

void serve_page(SoupServer *, SoupServerMessage *message, const char *path, GHashTable *, gpointer) {
    std::string page;
    if (g_str_equal(path, "/child")) {
        page = R"HTML(<body onload="parent.postMessage({topOnly:!!document.documentElement.dataset.top,
                    allFrames:document.documentElement.dataset.allFrames}, '*')">child</body>)HTML";
    } else {
        int port = g_uri_get_port(soup_server_message_get_uri(message));
        page = R"(<body><script>window.addEventListener('message', e => {
            if (e.origin !== location.origin)
                document.documentElement.dataset.crossFrame =
                    e.data.allFrames === 'yes' && !e.data.topOnly ? 'pass' : 'fail';
        });</script><iframe src='/child'></iframe><iframe src='http://localhost:)" +
            std::to_string(port) + "/child'></iframe></body>";
    }
    soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
    soup_server_message_set_response(message, "text/html", SOUP_MEMORY_COPY, page.data(), page.size());
}

GtkDialog *question_dialog() {
    GList *windows = gtk_window_list_toplevels();
    GtkDialog *dialog = nullptr;
    for (GList *item = windows; item; item = item->next) {
        if (GTK_IS_MESSAGE_DIALOG(item->data) && gtk_widget_get_visible(GTK_WIDGET(item->data))) {
            dialog = GTK_DIALOG(item->data);
            break;
        }
    }
    g_list_free(windows);
    return dialog;
}

gboolean intercept_retry(WebKitWebView *, WebKitPolicyDecision *decision, WebKitPolicyDecisionType kind,
                         gpointer data) {
    if (kind != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION)
        return FALSE;
    auto *action = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
    const char *uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(action));
    if (!g_str_has_prefix(uri, "https://html.duckduckgo.com/"))
        return FALSE;
    *static_cast<std::string *>(data) = uri;
    webkit_policy_decision_ignore(decision);
    return TRUE;
}

} // namespace

int main(int argc, char **argv) {
    if (!gtk_init_check(&argc, &argv))
        return 77;

    g_autofree gchar *tmp = g_dir_make_tmp("kite-extension-test-XXXXXX", nullptr);
    g_assert_nonnull(tmp);
    for (const char *key : {"XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME"})
        g_setenv(key, tmp, TRUE);
    // GTK may already have cached XDG paths. Guest data is always isolated.
    g_assert_true(profile_init_guest());
    load_settings();
    init_adblocker();
    app_context_init();
    std::string dir = std::string(extensions_directory()) + "/fixture";
    g_assert_cmpint(g_mkdir_with_parents(dir.c_str(), 0700), ==, 0);
    write_file(dir + "/manifest.json", R"({
        "name":"Fixture","version":"1","manifest_version":2,"permissions":["storage"],
        "content_scripts":[{"matches":["<all_urls>"],"js":["top.js"]}]
    })");
    std::string all_frames_dir = std::string(extensions_directory()) + "/all-frames";
    g_assert_cmpint(g_mkdir_with_parents(all_frames_dir.c_str(), 0700), ==, 0);
    write_file(all_frames_dir + "/manifest.json", R"({
        "name":"All Frames","version":"1","manifest_version":2,
        "content_scripts":[{"matches":["<all_urls>"],"js":["frames.js"],"all_frames":true}]
    })");
    write_file(all_frames_dir + "/frames.js", "document.documentElement.dataset.allFrames = 'yes';");
    write_file(dir + "/top.js", R"JS(
        document.documentElement.dataset.top = 'yes';
        if (window === top) addEventListener('load', async () => {
            try {
                const child = frames[0].document.documentElement.dataset;
                if (child.top || child.allFrames !== 'yes') throw Error('incorrect frame scope');
                if (frames[0].__kiteExtensionShim) throw Error('top-only shim present in child frame');
                const local = chrome.storage.local;
                const quota = chrome.storage.QUOTA_BYTES;
                if (quota !== 5242880) throw Error('incorrect advertised quota');
                await local.set({v: 'x'.repeat(quota - '{"v":""}'.length)});
                let error;
                try { await chrome.storage.sync.set({extra: 'x'.repeat(6 * 1024 * 1024)}); }
                catch (e) { error = e.message; }
                if (error !== 'Extension storage quota exceeded (5 MB)') throw Error('quota error: ' + error);
                const stored = await local.get(null);
                if (stored.extra || JSON.stringify(stored).length !== quota) throw Error('failed write changed data');
                await local.clear();
                await local.set({small: 1});
                if ((await local.get('small')).small !== 1) throw Error('clear did not release quota');
                if (document.documentElement.dataset.crossFrame !== 'pass') throw Error('cross-origin frame scope');
                document.title = 'PASS';
            } catch (e) { document.title = 'FAIL ' + e; }
        });
    )JS");
    extensions_init(app_webkit_context());

    g_autoptr(SoupServer) server = soup_server_new(nullptr, nullptr);
    soup_server_add_handler(server, nullptr, serve_page, nullptr, nullptr);
    g_assert_true(soup_server_listen_local(server, 0, SOUP_SERVER_LISTEN_IPV4_ONLY, nullptr));
    GSList *uris = soup_server_get_uris(server);
    g_autofree gchar *url = g_uri_to_string(static_cast<GUri *>(uris->data));
    g_slist_free_full(uris, reinterpret_cast<GDestroyNotify>(g_uri_unref));
    create_browser_window(url);
    auto *view = get_active_webview();
    g_assert_true(wait_for([&] {
        const char *title = webkit_web_view_get_title(view);
        return title && (g_str_equal(title, "PASS") || g_str_has_prefix(title, "FAIL"));
    }));
    g_assert_cmpstr(webkit_web_view_get_title(view), ==, "PASS");

    // Supply a local document with a Google challenge URL and intercept outgoing retries.
    std::string retry;
    g_signal_connect(view, "decide-policy", G_CALLBACK(intercept_retry), &retry);
    for (int response : {GTK_RESPONSE_CANCEL, GTK_RESPONSE_APPLY, GTK_RESPONSE_YES}) {
        std::string challenge = "https://www.google.com/sorry/index?continue=https%3A%2F%2Fwww.google.com"
                                "%2Fsearch%3Fq%3Dtest" + std::to_string(-response);
        webkit_web_view_load_html(view, "<title>Challenge</title>", challenge.c_str());
        g_assert_true(wait_for([] { return question_dialog() != nullptr; }));
        g_assert_true(retry.empty());
        gtk_dialog_response(question_dialog(), response);
        if (response != GTK_RESPONSE_CANCEL) {
            g_assert_true(wait_for([&] { return !retry.empty(); }));
            std::string expected = "https://html.duckduckgo.com/html/?q=test" + std::to_string(-response);
            g_assert_cmpstr(retry.c_str(), ==, expected.c_str());
            retry.clear();
        } else {
            g_assert_cmpstr(webkit_web_view_get_uri(view), ==, challenge.c_str());
        }
        load_settings();
        g_assert_cmpint(settings_google_fallback(), ==, response == GTK_RESPONSE_YES);
    }
    profile_cleanup_guest();
    std::filesystem::remove_all(tmp);
}
