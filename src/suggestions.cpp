#include "suggestions.h"

#include "url_utils.h"

std::string lower_ascii(const std::string &text) {
    gchar *lower = g_ascii_strdown(text.c_str(), -1);
    std::string result = lower ? lower : "";
    g_free(lower);
    return result;
}

int match_score(const std::string &text, const std::string &needle, int prefix_score, int contains_score) {
    if (needle.empty())
        return contains_score;
    std::string haystack = lower_ascii(text);
    if (haystack.rfind(needle, 0) == 0)
        return prefix_score;
    if (haystack.find(needle) != std::string::npos)
        return contains_score;
    return 0;
}

namespace {

bool contains(const std::string &haystack, const std::string &needle) {
    return lower_ascii(haystack).find(needle) != std::string::npos;
}

int kind_bonus(OmniboxKind kind) {
    switch (kind) {
    case OmniboxKind::Pin:
        return 30;
    case OmniboxKind::Bookmark:
        return 20;
    case OmniboxKind::History:
        return 10;
    case OmniboxKind::Page:
        return 5;
    default:
        return 0;
    }
}

} // namespace

bool suggestion_matches(const OmniboxSuggestion &suggestion, const std::string &needle) {
    return contains(suggestion.title, needle) || contains(suggestion.url, needle) ||
           contains(suggestion.detail, needle);
}

int match_bonus(const OmniboxSuggestion &suggestion, const std::string &needle) {
    return match_score(suggestion.title, needle, 8, 4) + match_score(suggestion.url, needle, 6, 2);
}

void add_candidate(std::vector<SuggestionCandidate> &candidates, OmniboxSuggestion suggestion, int base_score) {
    if (suggestion.url.empty())
        return;
    if (suggestion.title.empty())
        suggestion.title = suggestion.url;
    int score = base_score + kind_bonus(suggestion.kind);
    candidates.push_back({std::move(suggestion), score});
}

std::vector<OmniboxSuggestion> rank_suggestions(const std::vector<SuggestionCandidate> &candidates, int limit) {
    return rank_suggestions(candidates, limit, [](const OmniboxSuggestion &item) { return item.url; });
}
