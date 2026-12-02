#include "profile.h"

#include <glib.h>
#include <glib/gstdio.h>

#include <cstdio>
#include <sys/wait.h>
#include <unistd.h>
#include <utime.h>
#include <string>

static int failures = 0;

static void check(bool condition, const char *label) {
    if (!condition) {
        std::fprintf(stderr, "FAIL %s\n", label);
        failures++;
    }
}

int main() {
    GError *error = nullptr;
    gchar *tmp = g_dir_make_tmp("kite-profile-XXXXXX", &error);
    if (!tmp) {
        std::fprintf(stderr, "Could not create temp dir: %s\n", error ? error->message : "unknown error");
        if (error)
            g_error_free(error);
        return 1;
    }

    gchar *config_home = g_build_filename(tmp, "config", nullptr);
    gchar *data_home = g_build_filename(tmp, "data", nullptr);
    gchar *cache_home = g_build_filename(tmp, "cache", nullptr);
    g_mkdir_with_parents(config_home, 0700);
    g_mkdir_with_parents(data_home, 0700);
    g_mkdir_with_parents(cache_home, 0700);
    g_setenv("XDG_CONFIG_HOME", config_home, TRUE);
    g_setenv("XDG_DATA_HOME", data_home, TRUE);
    g_setenv("XDG_CACHE_HOME", cache_home, TRUE);
    g_setenv("TMPDIR", tmp, TRUE);

    profile_init(nullptr);
    check(std::string(profile_current_id()) == "default", "default profile selected");
    check(profile_is_default(), "default profile flag");
    check(std::string(profile_config_dir()) == std::string(config_home) + "/kite", "default config dir");
    check(std::string(profile_data_dir()) == std::string(data_home) + "/kite", "default data dir");

    std::string create_error;
    std::string work_id;
    check(profile_create("Work", &create_error, &work_id), "profile created");
    check(work_id == "work", "profile id sanitized");
    check(profile_exists("work"), "profile exists after creation");

    std::vector<ProfileInfo> profiles = profile_list();
    check(profiles.size() == 2, "two profiles listed");
    if (profiles.size() == 2) {
        check(profiles[0].is_default, "default profile sorted first");
        check(profiles[0].current, "default profile is current");
        check(profiles[1].id == "work", "named profile listed");
    }

    profile_init("work");
    check(std::string(profile_current_id()) == "work", "named profile selected");
    check(!profile_is_default(), "named profile is not default");
    std::string expected_config = std::string(config_home) + "/kite/profiles/work";
    std::string expected_data = std::string(data_home) + "/kite/profiles/work";
    check(std::string(profile_config_dir()) == expected_config, "named config dir isolated");
    check(std::string(profile_data_dir()) == expected_data, "named data dir isolated");
    check(std::string(profile_webkit_data_dir()).rfind(expected_data, 0) == 0, "named WebKit data dir isolated");

    std::string rename_error;
    check(profile_rename("work", "Office", &rename_error), "profile renamed");
    profiles = profile_list();
    bool found_office = false;
    for (const auto &profile : profiles) {
        if (profile.id == "work" && profile.name == "Office")
            found_office = true;
    }
    check(found_office, "renamed profile keeps its id");
    check(std::string(profile_current_name()) == "Office", "current profile name updated");

    std::string delete_error;
    check(!profile_delete("default", &delete_error), "default profile cannot be deleted");
    check(!profile_delete("work", &delete_error), "current profile cannot be deleted");

    profile_init("default");
    int ready[2];
    int finish[2];
    if (pipe(ready) != 0 || pipe(finish) != 0)
        return 1;
    pid_t child = fork();
    if (child == 0) {
        close(ready[0]);
        close(finish[1]);
        if (!profile_init("work") || write(ready[1], "1", 1) != 1)
            _exit(1);
        char byte = 0;
        _exit(read(finish[0], &byte, 1) == 1 ? 0 : 1);
    }
    close(ready[1]);
    close(finish[0]);
    if (child < 0)
        return 1;
    char byte = 0;
    if (read(ready[0], &byte, 1) != 1)
        return 1;
    check(!profile_delete("work", &delete_error), "another process prevents deletion");
    check(delete_error == "Profile in use by another Kite window", "locked profile deletion error");
    check(!profile_init("work"), "another process prevents opening the same profile");
    check(std::string(profile_current_id()) == "default", "failed switch keeps the previous profile");
    if (write(finish[1], "1", 1) != 1)
        return 1;
    int status = 0;
    check(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "profile holder exited successfully");
    close(ready[0]);
    close(finish[1]);
    const auto now = g_get_real_time() / G_USEC_PER_SEC;
    const struct utimbuf old = {now - 25 * 60 * 60, now - 25 * 60 * 60};
    std::string work_lock = std::string(data_home) + "/kite/profiles/work/profile.lock";
    std::string stale_record = std::to_string(child) + " " + std::to_string(old.modtime);
    check(g_file_set_contents(work_lock.c_str(), stale_record.c_str(), -1, nullptr) &&
          utime(work_lock.c_str(), &old) == 0, "stale named profile lock metadata written");
    check(profile_init("default"), "startup checks stale profile locks");
    GStatBuf lock_info{};
    check(g_stat(work_lock.c_str(), &lock_info) == 0 && lock_info.st_size == 0,
          "stale metadata is cleared while keeping the lock inode");

    check(profile_delete("work", &delete_error), "non-current profile deleted");
    check(!profile_exists("work"), "deleted profile is gone");

    profile_init(nullptr);
    check(std::string(profile_current_id()) == "default", "active marker returns to default");

    check(profile_avatar_text("Work") == "W", "single-word avatar initial");
    check(profile_avatar_text("Ada Lovelace") == "AL", "two-word avatar initials");
    check(profile_avatar_text("  ") == "?", "empty avatar name fallback");
    int default_color = profile_avatar_color("default");
    check(default_color >= 0 && default_color < 8, "avatar color is in range");
    check(profile_avatar_color("default") == default_color, "avatar color is deterministic");
    check(profile_avatar_color("guest") == -1, "guest uses the neutral avatar color");
    double red = 0, green = 0, blue = 0;
    profile_avatar_rgb("guest", &red, &green, &blue);
    check(red == 0.45 && green == 0.50 && blue == 0.56, "guest avatar RGB fallback");
    profile_avatar_rgb("default", &red, &green, &blue);
    check(red >= 0 && red <= 1 && green >= 0 && green <= 1 && blue >= 0 && blue <= 1,
          "named avatar RGB is normalized");

    std::string stale = std::string(cache_home) + "/kite/kite-guest-stale";
    std::string live = std::string(cache_home) + "/kite/kite-guest-live";
    std::string fresh = std::string(cache_home) + "/kite/kite-guest-fresh";
    check(g_mkdir_with_parents(stale.c_str(), 0700) == 0 &&
          g_mkdir_with_parents(live.c_str(), 0700) == 0 &&
          g_mkdir_with_parents(fresh.c_str(), 0700) == 0, "guest cleanup fixtures created");
    std::string pid = std::to_string(getpid());
    std::string live_pid = live + "/.pid";
    check(g_file_set_contents(live_pid.c_str(), pid.c_str(), -1, nullptr), "live guest PID written");
    check(utime(stale.c_str(), &old) == 0 && utime(live.c_str(), &old) == 0, "guest fixtures aged");
    check(profile_init_guest(), "guest profile initializes");
    check(!g_file_test(stale.c_str(), G_FILE_TEST_EXISTS), "old unowned guest removed");
    check(g_file_test(live.c_str(), G_FILE_TEST_IS_DIR), "old live guest retained");
    check(g_file_test(fresh.c_str(), G_FILE_TEST_IS_DIR), "fresh guest retained");
    g_remove(live_pid.c_str());
    g_rmdir(live.c_str());
    g_rmdir(fresh.c_str());
    check(profile_is_guest(), "guest profile becomes current");
    check(std::string(profile_current_id()) == "guest", "guest profile id");
    check(std::string(profile_current_name()) == "Guest", "guest profile display name");
    check(std::string(profile_data_dir()) != expected_data, "guest data does not use the named profile directory");
    std::string guest_data = profile_data_dir();
    check(g_file_test(guest_data.c_str(), G_FILE_TEST_IS_DIR), "guest data directory created");
    gchar *guest_pid = nullptr;
    check(g_file_get_contents((guest_data + "/.pid").c_str(), &guest_pid, nullptr, nullptr) &&
          std::string(g_strstrip(guest_pid)) == pid, "new guest records owner PID");
    g_free(guest_pid);
    size_t registry_count = profile_list().size();
    check(registry_count <= 2, "guest profiles stay out of the registry");
    bool guest_listed = false;
    for (const auto &profile : profile_list()) {
        if (profile.id == "guest")
            guest_listed = true;
    }
    check(!guest_listed, "guest profile is not listed with named profiles");
    profile_cleanup_guest();
    check(!profile_is_guest(), "guest profile cleared");
    check(!g_file_test(guest_data.c_str(), G_FILE_TEST_EXISTS), "guest data removed on cleanup");
    check(std::string(profile_current_id()) == "default", "cleanup returns to the default profile");

    g_free(cache_home);
    g_free(data_home);
    g_free(config_home);
    g_free(tmp);

    if (failures) {
        std::fprintf(stderr, "%d profile test(s) failed\n", failures);
        return 1;
    }
    std::printf("profile tests passed\n");
    return 0;
}
