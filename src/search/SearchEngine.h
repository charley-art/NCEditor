#pragma once

#include "search/SearchTypes.h"

#include <atomic>
#include <memory>

class SearchEngine {
public:
    static SearchResult search(const SearchRequest& request,
                               const std::shared_ptr<std::atomic_bool>& cancelFlag = {});
};
