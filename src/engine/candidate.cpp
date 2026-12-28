#include "candidate.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace yunhan {

void apply_display_text(Candidate& candidate, bool show_wubi_code) {
  if (show_wubi_code && !candidate.annotation.empty()) {
    candidate.display_text = candidate.commit_text + "  " + candidate.annotation;
  } else {
    candidate.display_text = candidate.commit_text;
  }
}

std::vector<Candidate> merge_candidates(std::vector<Candidate> wubi,
                                        std::vector<Candidate> pinyin,
                                        std::size_t max_count) {
  std::vector<Candidate> merged;
  merged.reserve(std::min(max_count, wubi.size() + pinyin.size()));
  std::unordered_set<std::string> seen;
  auto append = [&](std::vector<Candidate>& list) {
    for (auto& candidate : list) {
      if (merged.size() >= max_count) {
        return;
      }
      if (seen.insert(candidate.commit_text).second) {
        merged.push_back(std::move(candidate));
      }
    }
  };
  append(wubi);
  append(pinyin);
  return merged;
}

void CandidateList::set_items(std::vector<Candidate> items, std::size_t page_size) {
  items_ = std::move(items);
  page_size_ = page_size == 0 ? 1 : page_size;
  page_ = 0;
  selected_ = 0;
}

void CandidateList::clear() {
  items_.clear();
  page_ = 0;
  selected_ = 0;
}

std::size_t CandidateList::page_count() const {
  if (items_.empty()) {
    return 0;
  }
  return (items_.size() + page_size_ - 1) / page_size_;
}

std::size_t CandidateList::page_end() const {
  return std::min(items_.size(), page_begin() + page_size_);
}

const Candidate* CandidateList::candidate_at(std::size_t index) const {
  if (index >= items_.size()) {
    return nullptr;
  }
  return &items_[index];
}

const Candidate* CandidateList::page_first() const {
  if (items_.empty() || page_begin() >= items_.size()) {
    return nullptr;
  }
  return &items_[page_begin()];
}

const Candidate* CandidateList::selected_candidate() const {
  return candidate_at(page_begin() + selected_);
}

bool CandidateList::next_page() {
  if (page_ + 1 >= page_count()) {
    return false;
  }
  ++page_;
  selected_ = 0;
  return true;
}

bool CandidateList::prev_page() {
  if (page_ == 0) {
    return false;
  }
  --page_;
  selected_ = 0;
  return true;
}

bool CandidateList::move_selection(int delta) {
  const std::size_t count = page_end() - page_begin();
  if (count == 0) {
    return false;
  }
  const long long next =
      std::clamp<long long>(static_cast<long long>(selected_) + delta, 0,
                            static_cast<long long>(count - 1));
  if (static_cast<std::size_t>(next) == selected_) {
    return false;
  }
  selected_ = static_cast<std::size_t>(next);
  return true;
}

void CandidateList::reset() {
  page_ = 0;
  selected_ = 0;
}

}  // namespace yunhan
