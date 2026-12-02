#pragma once

#include "omnibox.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

template<typename T>
struct ScoredSuggestion {
    T suggestion;
    int base_score;
};

using SuggestionCandidate = ScoredSuggestion<OmniboxSuggestion>;

// Keep the first candidate for each identity, then preserve insertion order on ties.
template<typename T, typename Key>
std::vector<T> rank_suggestions(std::vector<ScoredSuggestion<T>> candidates, int limit, Key key) {
    std::unordered_set<std::string> seen;
    auto duplicate = [&](const ScoredSuggestion<T> &candidate) {
        return !seen.insert(key(candidate.suggestion)).second;
    };
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(), duplicate), candidates.end());
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        return a.base_score > b.base_score;
    });

    std::vector<T> results;
    for (auto &candidate : candidates) {
        if (static_cast<int>(results.size()) >= limit)
            break;
        results.push_back(std::move(candidate.suggestion));
    }
    return results;
}

std::vector<OmniboxSuggestion> rank_suggestions(const std::vector<SuggestionCandidate> &candidates, int limit);
void add_candidate(std::vector<SuggestionCandidate> &candidates, OmniboxSuggestion suggestion, int base_score);
bool suggestion_matches(const OmniboxSuggestion &suggestion, const std::string &needle);
int match_bonus(const OmniboxSuggestion &suggestion, const std::string &needle);
int match_score(const std::string &text, const std::string &needle, int prefix_score, int contains_score);
